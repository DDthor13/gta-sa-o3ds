#include "counters_3ds.h"

#include <3ds.h>
#include <citro3d.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "frame_tail_3ds.h"
#include "fx_fill_3ds.h"
#include "memory_3ds.h"
#include "render_stage_3ds.h"
#include "startup_3ds.h"
#include "stream_counters_3ds.h"
#include "threads_3ds.h"
#include "update_stage_3ds.h"
#include "visibility_3ds.h"

extern "C" {
extern u32 __ctru_linear_heap;
extern u32 __ctru_linear_heap_size;
}

namespace {

// Test switch: frame end skips the blanket flush
bool explicitFlush;

// As C3D_FrameEnd(0) does (renderqueue.c)
void FlushLinearHeap()
{
    GSPGPU_FlushDataCache((const void *)__ctru_linear_heap, __ctru_linear_heap_size);
}

}  // namespace

void PortGpuSetExplicitFlush(bool explicitOnly)
{
    explicitFlush = explicitOnly;
}

unsigned int PortStreamMs()
{
    return (unsigned int)osGetTime();
}

// task-6.34: about 268 ticks per microsecond
unsigned int PortStreamUs()
{
    return (unsigned int)(svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000));
}

namespace {
bool streamLegacy;
// task-8.56: on unless the order step clears it
bool streamReadOrder = true;
}

void PortStreamSetLegacy(bool legacy)
{
    streamLegacy = legacy;
}

bool PortStreamLegacy()
{
    return streamLegacy;
}

void PortStreamSetReadOrder(bool readOrder)
{
    streamReadOrder = readOrder;
}

bool PortStreamReadOrder()
{
    return streamReadOrder;
}

#ifndef GTASA_3DS_COUNTERS

void PortGpuFlush(const void *data, size_t bytes)
{
    if (data && bytes)
        GSPGPU_FlushDataCache(data, bytes);
}

void PortGpuFrameFlush()
{
    if (!explicitFlush)
        FlushLinearHeap();
}

#else

namespace {

// Screen interval, and log lines per interval count
const unsigned long long INTERVAL_TICKS = SYSCLOCK_ARM11;
// task-6.29: superseded 5 s log
// const unsigned LOG_INTERVALS = 5;
const unsigned LOG_INTERVALS = 10;
// task-6.31: frames this long count as slow
const unsigned long long SLOW_FRAME_TICKS = SYSCLOCK_ARM11 / 2;
// A longer step between frames is a teleport
const float MAX_FRAME_STEP = 30.0f;
// task-8.10: as GX_COMMAND_BUFFER_BYTES in render_3ds.cpp
const unsigned long long GX_BUFFER_BYTES = C3D_DEFAULT_CMDBUF_SIZE * 8;
// Application VRAM, 6 MiB
const unsigned long long VRAM_BYTES = 0x600000;

// task-6.35: visibility counts, per frame
enum VisibilityCount {
    // Entities reaching a visibility decision
    VIS_CONSIDERED,
    // Of those, view-volume tests and failures
    VIS_TESTED,
    VIS_OFFSCREEN,
    VIS_OCCLUDED,
    VIS_OCCLUDERS,
    // Map models rejected below the pixel threshold
    VIS_SMALL_CUT,
    // Distinct entities drawn, and small ones
    VIS_SUBMITTED,
    VIS_SMALL,
    // Entity draws after its first this frame
    VIS_REPEATS,
    // Detail models drawn with their far model
    VIS_PAIRS,
    // Triangles of those far models
    VIS_PAIR_TRIANGLES,
    // World draws culling back faces
    VIS_CULLED,
    VIS_COUNTS
};

// task-6.113: GPU operations by completion event
// - fills: colour on PSC0, depth on PSC1, at once
// - a depth-only fill runs on PSC0
enum GpuPart { GPU_FILL0, GPU_FILL1, GPU_LIST, GPU_XFER, GPU_PARTS };
const GSPGPU_Event GPU_PART_EVENTS[GPU_PARTS] = {GSPGPU_EVENT_PSC0, GSPGPU_EVENT_PSC1, GSPGPU_EVENT_P3D,
                                                 GSPGPU_EVENT_PPF};
// A difference beyond the time between reads: a reset log
const unsigned long long GPU_PART_SLACK_US = 1000;

// Sums over frames; times in ticks
#ifdef GTASA_3DS_COLL_PARTS
// task-6.81: collision callers and parts, counted from the first
const int COLL_CALLERS = PORT_UPDATE_COLL_PARTS - PORT_UPDATE_COLL_FIRST;
const int COLL_PART_STAGES = PORT_UPDATE_STAGES - PORT_UPDATE_COLL_PARTS;
#endif

struct Totals {
    unsigned frames;
    unsigned long long frame;
    unsigned long long maxFrame;
    unsigned long long update;
    unsigned long long sync;
    unsigned long long gpuWait;
    unsigned long long render;
    unsigned long long end;
    unsigned long long rest;
    unsigned long long cost[PORT_COSTS];
    unsigned long long gpuDrawUs;
    // task-6.113: the GSP's operation times, frames counted
    unsigned gpuPartFrames;
    unsigned long long gpuPartUs[GPU_PARTS];
    unsigned flushes;
    unsigned worldDraws;
    unsigned im2dDraws;
    unsigned long long triangles;
    unsigned long long vertices;
    unsigned long long commandBytes;
    unsigned long long commandPeak;
    unsigned presents;
    // task-6.99: command list parts, first part's lead
    unsigned parts;
    unsigned long long partLead;
    // task-6.106: parts sent at each tail point
    unsigned partTail[3];
    unsigned skinned;
    unsigned long long skinVertices;
    unsigned streamReads;
    unsigned long long streamKiB;
    unsigned long long streamUs;
    unsigned logLines;
    unsigned long long logUs;
    // task-6.42: longest single log write
    unsigned long long logMaxUs;
    // Counter overhead: tick reads, block print, log
    unsigned long long self;
    // task-6.33: node calls, sampled stage ticks
    unsigned nodes;
    unsigned timedNodes;
    unsigned timedDraws;
    unsigned long long stage[PORT_STAGES];
    unsigned long long changes[PORT_CHANGES];
    unsigned long long uniforms;
    // task-6.70: the same by list class
    // - task-6.71: alpha-list map models count as rest
    // - timed nodes: stage ticks, nodes, draws
    unsigned listNodes[PORT_ENTITY_CLASSES];
    unsigned listDraws[PORT_ENTITY_CLASSES];
    unsigned listTimedNodes[PORT_ENTITY_CLASSES];
    unsigned listTimedDraws[PORT_ENTITY_CLASSES];
    unsigned long long listStage[PORT_ENTITY_CLASSES][PORT_STAGES];
    unsigned long long listChanges[PORT_ENTITY_CLASSES][PORT_CHANGES];
    unsigned long long listUniforms[PORT_ENTITY_CLASSES];
    // Vehicles' lighting and material setup, inside veh
    unsigned long long vehicleSetup;
    // Untimed nodes timed whole, draw-cost-whole
    unsigned long long listWholeTicks[PORT_ENTITY_CLASSES];
    unsigned listWholeNodes[PORT_ENTITY_CLASSES];
    // task-6.35: visibility and draw classes
    unsigned long long visibility[VIS_COUNTS];
    unsigned long long classDraws[PORT_ENTITY_CLASSES];
    unsigned long long classTriangles[PORT_ENTITY_CLASSES];
    // Model triangles; strips above add degenerates
    unsigned long long classModelTriangles[PORT_ENTITY_CLASSES];
    // task-6.40: vehicles by camera distance band
    // - distinct vehicles, draws, primitives, model triangles
    unsigned long long bandVehicles[GTASA_3DS_VEHICLE_BANDS];
    unsigned long long bandDraws[GTASA_3DS_VEHICLE_BANDS];
    unsigned long long bandTriangles[GTASA_3DS_VEHICLE_BANDS];
    unsigned long long bandModelTriangles[GTASA_3DS_VEHICLE_BANDS];
    // task-6.79: vehicle atomics and draws by part
    unsigned long long partAtomics[PORT_VEHICLE_PARTS];
    unsigned long long partDraws[PORT_VEHICLE_PARTS];
    // task-6.53: rest class draws and primitives by render stage
    unsigned long long restDraws[PORT_RENDER_STAGES];
    unsigned long long restTriangles[PORT_RENDER_STAGES];
    // Grass plants batched and drawn alone, batch draws
    unsigned grassBatched;
    unsigned grassAlone;
    unsigned grassDraws;
    unsigned long long grassTransform;
    // task-6.78: kept plants drawn, built; pages at most
    unsigned grassKept;
    unsigned grassBuilt;
    unsigned grassNear;
    unsigned grassPages;
    // task-6.31: frames of half a second or more
    unsigned slowFrames;
    // task-6.46: timed draws' commands, registers, words
    unsigned long long drawCommands;
    unsigned long long drawRegisters;
    unsigned long long drawWords;
    unsigned long long directDraws;
    // Im2D primitives: triangles without strip joins
    unsigned long long im2dTriangles;
    // task-8.8: update time and entries per stage, and counts
    // - a switch is one tick read
    unsigned long long updateStage[PORT_UPDATE_STAGES];
    unsigned updateCalls[PORT_UPDATE_STAGES];
    unsigned updateCounts[PORT_UPDATE_COUNTS];
    // task-8.66: airborne pedestrian episodes
    unsigned thrown;
    unsigned updateSwitches;
    // task-6.52: part visits in decisions; timed entries inside
    unsigned visVisits[PORT_UPDATE_STAGES];
    unsigned visNested[PORT_UPDATE_STAGES];
#ifdef GTASA_3DS_COLL_PARTS
    // task-6.81: calls, timed calls and their time, per caller
    // - inclusive ticks, and the switches inside them
    unsigned collCalls[COLL_CALLERS];
    unsigned collTimed[COLL_CALLERS];
    unsigned long long collInclusive[COLL_CALLERS];
    unsigned collSwitches[COLL_CALLERS];
    // Parts inside timed calls, per caller: ticks, entries, visits
    // - entries count those into stages inside, for the correction
    unsigned long long collPartTicks[COLL_CALLERS][COLL_PART_STAGES];
    unsigned collPartEntries[COLL_CALLERS][COLL_PART_STAGES];
    unsigned collPartVisits[COLL_CALLERS][COLL_PART_STAGES];
    unsigned collTests[COLL_CALLERS][PORT_COLL_TESTS];
    // Timed ticks, by the stage they were taken from
    unsigned long long collTaken[PORT_UPDATE_STAGES];
    unsigned collTally[PORT_COLL_TALLIES];
#endif
#ifdef GTASA_3DS_COLL_AB
    // task-6.81: new code [0], old code [1]
    unsigned abFrames[2];
    unsigned long long abColl[2];
    unsigned long long abVis[2];
    unsigned long long abUpdate[2];
    unsigned abCalls[2];
    // task-6.88: world queries, with the collision parts
    unsigned long long abLines[2];
#ifdef GTASA_3DS_COLL_PARTS
    // task-6.89: walk, bound, select, model by half
    unsigned abPartCalls[2][COLL_CALLERS];
    unsigned abPartTimed[2][COLL_CALLERS];
    unsigned long long abPartTicks[2][COLL_CALLERS][4];
    unsigned abPartEntries[2][COLL_CALLERS][4];
    unsigned abPartVisits[2][COLL_CALLERS][4];
#endif
#endif
    // task-6.56: render time and entries per stage
    unsigned long long renderStage[PORT_RENDER_STAGES];
    unsigned renderCalls[PORT_RENDER_STAGES];
    unsigned renderSwitches;
    // task-6.69: Im2D time and draws by interrupted stage
    unsigned long long im2dIn[PORT_RENDER_STAGES];
    unsigned im2dInCalls[PORT_RENDER_STAGES];
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: entity lists by class, alpha list apart
    // - entities, vertices, model triangles
    // - task-6.70: nodes, draws, stages, changes above
    unsigned listEntities[PORT_ENTITY_CLASSES];
    unsigned long long listVertices[PORT_ENTITY_CLASSES];
    unsigned long long listTriangles[PORT_ENTITY_CLASSES];
    // Timed entities: whole, render span, nodes inside
    unsigned listTimed[PORT_ENTITY_CLASSES];
    unsigned long long listEntityTicks[PORT_ENTITY_CLASSES];
    unsigned long long listRenderTicks[PORT_ENTITY_CLASSES];
    unsigned long long listNodeTicks[PORT_ENTITY_CLASSES];
    unsigned listTimedEntityNodes[PORT_ENTITY_CLASSES];
    unsigned listTimedEntityDraws[PORT_ENTITY_CLASSES];
    // Timed PortEnterEntity calls
    unsigned enterTimed;
    unsigned long long enterTicks;
    // Far models' camera pairs, all timed
    unsigned cameraSpans;
    unsigned long long cameraTicks;
#endif
};

// task-6.35: one entity drawn this frame
struct Record {
    const void *entity;
    const void *lod;
    unsigned long long triangles;
    // A drawn detail model names it
    bool parent;
    // task-6.40: vehicle band once counted
    unsigned char band;
    // task-6.79: vehicle table entry + 1
    unsigned char vehicle;
};

// task-6.79: one vehicle drawn this frame
struct VehicleRecord {
    float metres;
    int model;
    const char *name;
    unsigned short atomics[PORT_VEHICLE_PARTS];
    unsigned short draws[PORT_VEHICLE_PARTS];
};

// task-6.31: place and memory for the log line
// - free memory minimums of one-second samples
struct Tour {
    float x, y, z;
    float originX, originY;
    bool placed;
    bool origin;
    float path;
    size_t heapMin;
    size_t linearMin;
};

// One main-loop iteration in progress
struct Sample {
    unsigned long long start;
    // Logging after the last frame, counted here
    unsigned long long carried;
    unsigned long long begun;
    bool began;
    bool open;
    // task-8.8: stage running, and since when
    int updateCurrent;
    unsigned long long updateSince;
    // task-6.56: the same for the render part
    int renderCurrent;
    unsigned long long renderSince;
    // task-6.130: stage interrupted by Im2D
    int renderBeforeIm2D;
    // Entity list running: lists or alpha
    int renderList;
    Totals totals;
};

Sample sample;
Totals screen;
Totals logged;
// task-7.13: since the last snap
Totals snapped;
// task-8.10: longest frame of the interval
Totals longest;
// task-6.72: render-list checksums folded over a window
// - a frame folds in only when its sum changed
// - [0] map entities, [1] the rest
struct ListFold {
    u32 sum[2];
    u32 last[2];
    unsigned runs[2];
};
ListFold loggedLists;
ListFold snappedLists;
// task-63: per-window and per-snap frame-time tail histograms
PortFrameTailHist loggedTail;
PortFrameTailHist snappedTail;
unsigned long long intervalStart;
unsigned intervals;
// Logging cost, charged to the next frame
unsigned long long pendingDiagnostics;
// task-6.29: all post-frame time, batch writes included
unsigned long long pendingCarried;
// Written by the stream reader thread
volatile unsigned streamReads;
volatile unsigned streamKiB;
volatile unsigned streamUs;
// Written by any thread that logs
volatile unsigned logLines;
volatile unsigned logUs;
volatile unsigned logMaxUs;
// task-6.49: session totals for the pools line
// - removals, reloads after a removal, dictionaries
// - in-view entities without model, 66 ms frames
// - one bit per resource removed and not reloaded
const unsigned REMOVED_BITS = 32768;
unsigned removedCount;
unsigned long long removedBytes;
unsigned reloadCount;
unsigned long long reloadBytes;
unsigned reloadTxdCount;
unsigned long long reloadTxdBytes;
unsigned long missingTotal;
unsigned slowTotal;
unsigned char removedBits[REMOVED_BITS / 8];
Tour tour;
// Tick reads by this module, and one read's cost
unsigned tickReads;
unsigned long long tickCost;
// task-6.113: perf log state, totals of the last read
// - its tick, and frames begun since
bool gpuPartsOn;
bool gpuPartsFailed;
u32 gpuPartLast[GPU_PARTS];
unsigned long long gpuPartRead;
unsigned gpuPartPending;
// task-6.33: one node in this many is timed
const unsigned NODE_SAMPLE = 16;
unsigned nodeCalls;
bool nodeTiming;
// task-6.70: the node's list class at its begin
int nodeClass;
// Untimed nodes timed whole: switch, this node's start
bool wholeEnabled;
unsigned long long wholeStart;
// Tick reads before the timed node began
unsigned nodeTickReads;
#ifdef GTASA_3DS_ENTITY_PARTS
// task-6.71: regular sample; others time an entity
bool nodeSampled;
// task-6.71: one list entity in this many is timed
// - its nodes and render span with it
const unsigned ENTITY_SAMPLE = 4;
unsigned entityCalls;
const void *spanEntity;
int spanClass;
unsigned long long spanStart;
unsigned spanReads;
// task-6.71: one PortEnterEntity call in this many
const unsigned ENTER_SAMPLE = 8;
unsigned enterCalls;
// Tick reads before each open span
unsigned spanBeginReads[PORT_SPANS];
#endif
// task-6.35: entities drawn this frame
// - slots hold record index + 1; 0 is empty
const int MAX_RECORDS = 1024;
const unsigned RECORD_SLOTS = 2048;
Record records[MAX_RECORDS];
int recordCount;
unsigned short recordSlots[RECORD_SLOTS];
// task-6.79: this frame's vehicles, and the last frame's
const int MAX_VEHICLES = 32;
VehicleRecord vehicles[MAX_VEHICLES];
int vehicleCount;
VehicleRecord lastVehicles[MAX_VEHICLES];
int lastVehicleCount;
int currentPart = PORT_VEHICLE_OTHER;
// Inside one visibility decision
bool visibilityTest;
#ifdef GTASA_3DS_VIS_PARTS
// task-6.52: render-list decision state
// - one decision in VIS_SAMPLE_EVERY has its parts timed
const unsigned VIS_SAMPLE_EVERY = 32;
bool visDecision;
bool visSampled;
unsigned visDecisions;
#endif
#ifdef GTASA_3DS_COLL_PARTS
// task-6.81: collision call nesting and the timed call
// - one call in COLL_SAMPLE_EVERY is timed, chosen at random
const unsigned COLL_SAMPLE_EVERY = 64;
// GetIsTouching: one visit in COLL_BOUND_EVERY timed in the walk
const unsigned COLL_BOUND_EVERY = 8;
int collDepth;
unsigned collRandom = 0x2545F491u;
unsigned collBoundVisits;
int collCaller;
int collOrigin;
unsigned long long collStart;
unsigned collStartSwitches;
// Part totals when the timed call began
unsigned long long collStartTicks[COLL_PART_STAGES];
unsigned collStartEntries[COLL_PART_STAGES];
unsigned collStartVisits[COLL_PART_STAGES];
unsigned collStartTests[PORT_COLL_TESTS];
unsigned collTests[PORT_COLL_TESTS];

bool IsCollStage(int stage)
{
    return stage >= PORT_UPDATE_COLL_FIRST;
}

// The query caller for the stage that calls it
int QueryCaller(int stage)
{
    switch (stage) {
    case PORT_UPDATE_POPULATION:
    case PORT_UPDATE_EVENTS:
    case PORT_UPDATE_ANIM:
    case PORT_UPDATE_CONTROL_PED:
    case PORT_UPDATE_AFTER_COLLISION:
        return PORT_UPDATE_COLL_QUERY_PED;
    case PORT_UPDATE_CARS:
    case PORT_UPDATE_CONTROL_VEHICLE:
        return PORT_UPDATE_COLL_QUERY_VEHICLE;
    case PORT_UPDATE_CAMERA:
        return PORT_UPDATE_COLL_QUERY_CAMERA;
    case PORT_UPDATE_AUDIO:
        return PORT_UPDATE_COLL_QUERY_AUDIO;
    default:
        return PORT_UPDATE_COLL_QUERY_OTHER;
    }
}

// xorshift32: true once in COLL_SAMPLE_EVERY on average
bool CollSample()
{
    collRandom ^= collRandom << 13;
    collRandom ^= collRandom >> 17;
    collRandom ^= collRandom << 5;
    return collRandom % COLL_SAMPLE_EVERY == 0;
}
#endif
PortEntityScope currentEntity = {NULL, PORT_ENTITY_REST, -1, 0};

// task-6.71: entity class outside the alpha list
// - alpha-list map models count as rest
// - task-6.70: as their render stage, alpha
int ListClass()
{
    // task-6.70: superseded, vehicles and characters too
    // if (sample.renderList == PORT_RENDER_ALPHA)
    //     return PORT_ENTITY_REST;
    int entityClass = currentEntity.entityClass;
    if (sample.renderList == PORT_RENDER_ALPHA &&
        (entityClass == PORT_ENTITY_DETAIL || entityClass == PORT_ENTITY_FAR))
        return PORT_ENTITY_REST;
    return entityClass;
}

unsigned long long Tick()
{
    // task-8.9: superseded, raced with other threads
    // tickReads++;
    // Main thread only: others run on their cores
    if (!threadGetCurrent())
        tickReads++;
    return svcGetSystemTick();
}

#if defined(GTASA_3DS_UPDATE_STAGES) || defined(GTASA_3DS_RENDER_STAGES)
// task-6.56: one switch for the update and render splits
// - charges the running stage, then makes stage current
// - one tick read
void SwitchStage(int &current, unsigned long long &since, unsigned long long *ticks, unsigned &switches, int stage)
{
    unsigned long long now = Tick();
    ticks[current] += now - since;
    switches++;
    current = stage;
    since = now;
}
#endif

// Cost of one svcGetSystemTick, measured once
void Calibrate()
{
    const unsigned calls = 64;
    unsigned long long start = svcGetSystemTick();
    for (unsigned i = 0; i < calls; i++)
        svcGetSystemTick();
    tickCost = (svcGetSystemTick() - start) / (calls + 1);
}

unsigned long long TicksToUs(unsigned long long ticks)
{
    return ticks * 1000000ULL / SYSCLOCK_ARM11;
}

void Add(Totals &into, const Totals &from)
{
    into.frames += from.frames;
    into.frame += from.frame;
    if (from.maxFrame > into.maxFrame)
        into.maxFrame = from.maxFrame;
    into.update += from.update;
    into.sync += from.sync;
    into.gpuWait += from.gpuWait;
    into.render += from.render;
    into.end += from.end;
    into.rest += from.rest;
    for (int i = 0; i < PORT_COSTS; i++)
        into.cost[i] += from.cost[i];
    into.gpuDrawUs += from.gpuDrawUs;
    into.gpuPartFrames += from.gpuPartFrames;
    for (int i = 0; i < GPU_PARTS; i++)
        into.gpuPartUs[i] += from.gpuPartUs[i];
    into.flushes += from.flushes;
    into.worldDraws += from.worldDraws;
    into.im2dDraws += from.im2dDraws;
    into.triangles += from.triangles;
    into.vertices += from.vertices;
    into.commandBytes += from.commandBytes;
    if (from.commandPeak > into.commandPeak)
        into.commandPeak = from.commandPeak;
    into.presents += from.presents;
    into.parts += from.parts;
    into.partLead += from.partLead;
    for (int i = 0; i < 3; i++)
        into.partTail[i] += from.partTail[i];
    into.skinned += from.skinned;
    into.skinVertices += from.skinVertices;
    into.streamReads += from.streamReads;
    into.streamKiB += from.streamKiB;
    into.streamUs += from.streamUs;
    into.logLines += from.logLines;
    into.logUs += from.logUs;
    if (from.logMaxUs > into.logMaxUs)
        into.logMaxUs = from.logMaxUs;
    into.self += from.self;
    into.nodes += from.nodes;
    into.timedNodes += from.timedNodes;
    into.timedDraws += from.timedDraws;
    for (int i = 0; i < PORT_STAGES; i++)
        into.stage[i] += from.stage[i];
    for (int k = 0; k < PORT_ENTITY_CLASSES; k++) {
        into.listNodes[k] += from.listNodes[k];
        into.listDraws[k] += from.listDraws[k];
        into.listTimedNodes[k] += from.listTimedNodes[k];
        into.listTimedDraws[k] += from.listTimedDraws[k];
        for (int i = 0; i < PORT_STAGES; i++)
            into.listStage[k][i] += from.listStage[k][i];
        for (int i = 0; i < PORT_CHANGES; i++)
            into.listChanges[k][i] += from.listChanges[k][i];
        into.listUniforms[k] += from.listUniforms[k];
        into.listWholeTicks[k] += from.listWholeTicks[k];
        into.listWholeNodes[k] += from.listWholeNodes[k];
    }
    into.vehicleSetup += from.vehicleSetup;
    for (int i = 0; i < PORT_CHANGES; i++)
        into.changes[i] += from.changes[i];
    into.uniforms += from.uniforms;
    for (int i = 0; i < VIS_COUNTS; i++)
        into.visibility[i] += from.visibility[i];
    for (int i = 0; i < PORT_ENTITY_CLASSES; i++) {
        into.classDraws[i] += from.classDraws[i];
        into.classTriangles[i] += from.classTriangles[i];
        into.classModelTriangles[i] += from.classModelTriangles[i];
#ifdef GTASA_3DS_ENTITY_PARTS
        // task-6.71: list figures by class
        into.listEntities[i] += from.listEntities[i];
        into.listVertices[i] += from.listVertices[i];
        into.listTriangles[i] += from.listTriangles[i];
        into.listTimed[i] += from.listTimed[i];
        into.listEntityTicks[i] += from.listEntityTicks[i];
        into.listRenderTicks[i] += from.listRenderTicks[i];
        into.listNodeTicks[i] += from.listNodeTicks[i];
        into.listTimedEntityNodes[i] += from.listTimedEntityNodes[i];
        into.listTimedEntityDraws[i] += from.listTimedEntityDraws[i];
#endif
    }
#ifdef GTASA_3DS_ENTITY_PARTS
    into.enterTimed += from.enterTimed;
    into.enterTicks += from.enterTicks;
    into.cameraSpans += from.cameraSpans;
    into.cameraTicks += from.cameraTicks;
#endif
    for (int i = 0; i < GTASA_3DS_VEHICLE_BANDS; i++) {
        into.bandVehicles[i] += from.bandVehicles[i];
        into.bandDraws[i] += from.bandDraws[i];
        into.bandTriangles[i] += from.bandTriangles[i];
        into.bandModelTriangles[i] += from.bandModelTriangles[i];
    }
    for (int i = 0; i < PORT_VEHICLE_PARTS; i++) {
        into.partAtomics[i] += from.partAtomics[i];
        into.partDraws[i] += from.partDraws[i];
    }
    for (int i = 0; i < PORT_RENDER_STAGES; i++) {
        into.restDraws[i] += from.restDraws[i];
        into.restTriangles[i] += from.restTriangles[i];
    }
    into.grassBatched += from.grassBatched;
    into.grassAlone += from.grassAlone;
    into.grassDraws += from.grassDraws;
    into.grassTransform += from.grassTransform;
    into.grassKept += from.grassKept;
    into.grassBuilt += from.grassBuilt;
    into.grassNear += from.grassNear;
    into.grassPages = from.grassPages > into.grassPages ? from.grassPages : into.grassPages;
    into.slowFrames += from.slowFrames;
    into.drawCommands += from.drawCommands;
    into.drawRegisters += from.drawRegisters;
    into.drawWords += from.drawWords;
    into.directDraws += from.directDraws;
    into.im2dTriangles += from.im2dTriangles;
    for (int i = 0; i < PORT_UPDATE_STAGES; i++) {
        into.updateStage[i] += from.updateStage[i];
        into.updateCalls[i] += from.updateCalls[i];
        into.visVisits[i] += from.visVisits[i];
        into.visNested[i] += from.visNested[i];
#ifdef GTASA_3DS_COLL_PARTS
        into.collTaken[i] += from.collTaken[i];
#endif
    }
#ifdef GTASA_3DS_COLL_PARTS
    for (int c = 0; c < COLL_CALLERS; c++) {
        into.collCalls[c] += from.collCalls[c];
        into.collTimed[c] += from.collTimed[c];
        into.collInclusive[c] += from.collInclusive[c];
        into.collSwitches[c] += from.collSwitches[c];
        for (int p = 0; p < COLL_PART_STAGES; p++) {
            into.collPartTicks[c][p] += from.collPartTicks[c][p];
            into.collPartEntries[c][p] += from.collPartEntries[c][p];
            into.collPartVisits[c][p] += from.collPartVisits[c][p];
        }
        for (int i = 0; i < PORT_COLL_TESTS; i++)
            into.collTests[c][i] += from.collTests[c][i];
    }
    for (int i = 0; i < PORT_COLL_TALLIES; i++)
        into.collTally[i] += from.collTally[i];
#endif
#ifdef GTASA_3DS_COLL_AB
    for (int i = 0; i < 2; i++) {
        into.abFrames[i] += from.abFrames[i];
        into.abColl[i] += from.abColl[i];
        into.abVis[i] += from.abVis[i];
        into.abUpdate[i] += from.abUpdate[i];
        into.abCalls[i] += from.abCalls[i];
        into.abLines[i] += from.abLines[i];
#ifdef GTASA_3DS_COLL_PARTS
        for (int c = 0; c < COLL_CALLERS; c++) {
            into.abPartCalls[i][c] += from.abPartCalls[i][c];
            into.abPartTimed[i][c] += from.abPartTimed[i][c];
            for (int k = 0; k < 4; k++) {
                into.abPartTicks[i][c][k] += from.abPartTicks[i][c][k];
                into.abPartEntries[i][c][k] += from.abPartEntries[i][c][k];
                into.abPartVisits[i][c][k] += from.abPartVisits[i][c][k];
            }
        }
#endif
    }
#endif
    for (int i = 0; i < PORT_UPDATE_COUNTS; i++)
        into.updateCounts[i] += from.updateCounts[i];
    // task-8.66: throws accumulate without frame division
    into.thrown += from.thrown;
    into.updateSwitches += from.updateSwitches;
    for (int i = 0; i < PORT_RENDER_STAGES; i++) {
        into.renderStage[i] += from.renderStage[i];
        into.renderCalls[i] += from.renderCalls[i];
        into.im2dIn[i] += from.im2dIn[i];
        into.im2dInCalls[i] += from.im2dInCalls[i];
    }
    into.renderSwitches += from.renderSwitches;
}

// task-6.35: record slot of entity, probing
unsigned RecordSlot(const void *entity)
{
    unsigned slot = (unsigned)(((size_t)entity >> 3) * 2654435761u) & (RECORD_SLOTS - 1);
    while (recordSlots[slot] && records[recordSlots[slot] - 1].entity != entity)
        slot = (slot + 1) & (RECORD_SLOTS - 1);
    return slot;
}

// Record index, or -1 when not drawn
int FindRecord(const void *entity)
{
    unsigned short index = recordSlots[RecordSlot(entity)];
    return index ? index - 1 : -1;
}

// Detail models drawn with their far model
// - then clears the frame's records
void CloseRecords(Totals &t)
{
    for (int i = 0; i < recordCount; i++) {
        int lod = records[i].lod ? FindRecord(records[i].lod) : -1;
        if (lod < 0)
            continue;
        t.visibility[VIS_PAIRS]++;
        records[lod].parent = true;
    }
    for (int i = 0; i < recordCount; i++)
        if (records[i].parent)
            t.visibility[VIS_PAIR_TRIANGLES] += records[i].triangles;
    recordCount = 0;
    memset(recordSlots, 0, sizeof(recordSlots));
    // task-6.79: the frame's vehicles kept for a snap
    memcpy(lastVehicles, vehicles, sizeof(VehicleRecord) * vehicleCount);
    lastVehicleCount = vehicleCount;
    vehicleCount = 0;
}

// Microseconds per frame
unsigned long PerFrameUs(const Totals &totals, unsigned long long ticks)
{
    return totals.frames ? (unsigned long)(TicksToUs(ticks) / totals.frames) : 0;
}

unsigned long PerFrame(const Totals &totals, unsigned long long count)
{
    return totals.frames ? (unsigned long)(count / totals.frames) : 0;
}

// task-6.32: presents per second, in tenths
unsigned long PresentRate10(const Totals &totals)
{
    unsigned long long us = TicksToUs(totals.frame);
    return us ? (unsigned long)(totals.presents * 10000000ULL / us) : 0;
}

// Milliseconds with one decimal
const char *Ms(char *buffer, unsigned long us)
{
    snprintf(buffer, 12, "%lu.%lu", us / 1000, us % 1000 / 100);
    return buffer;
}

// Milliseconds with two decimals
const char *Ms2(char *buffer, unsigned long us)
{
    snprintf(buffer, 12, "%lu.%02lu", us / 1000, us % 1000 / 10);
    return buffer;
}

// Last bottom-screen refresh, microseconds
unsigned long RefreshUs()
{
    return (unsigned long)TicksToUs(PortDiagScreenRefreshTicks());
}

// Nanoseconds per item; 0 without items
unsigned long NsPer(unsigned long long ticks, unsigned items)
{
    return items ? (unsigned long)(ticks * 1000000000ULL / SYSCLOCK_ARM11 / items) : 0;
}

unsigned long long StateChanges(const Totals &t)
{
    unsigned long long total = 0;
    // task-6.46: hand-overs reported apart
    for (int i = 0; i < PORT_CHANGES; i++)
        if (i != PORT_CHANGE_HANDOVER)
            total += t.changes[i];
    return total;
}

// Bottom-screen block, 40 columns
#if 0  // task-8.10: superseded by ReportFigures
void ShowScreen(const Totals &t)
{
    // One buffer per formatted value
    char v[18][12];
    char text[480];
    unsigned long commandAverage = t.presents ? (unsigned long)(t.commandBytes / t.presents) : 0;
    // Mode, blanket time, explicit time and count
    char flush[48];
    if (explicitFlush)
        snprintf(flush, sizeof(flush), "flush explicit %s x%lu", Ms2(v[12], PerFrameUs(t, t.cost[PORT_COST_FLUSH])),
                 PerFrame(t, t.flushes));
    else
        snprintf(flush, sizeof(flush), "flush blanket %s + %s x%lu", Ms2(v[16], PerFrameUs(t, t.cost[PORT_COST_BLANKET])),
                 Ms2(v[12], PerFrameUs(t, t.cost[PORT_COST_FLUSH])), PerFrame(t, t.flushes));
    snprintf(text, sizeof(text),
             "-- ms per frame, 1 s avg, self %s --\n"
             "avg %s  max %s  %u frames\n"
             "update %s  render %s  end %s\n"
             "vsync %s  gpu wait %s  rest %s\n"
             "skin %s  tex %s  gpu draw %s\n"
             "screen %s  refresh %s  log %s\n"
             "%s\n"
             "draws %lu + %lu 2D  prims %lu\n"
             "verts %lu  gx %lu KiB  peak %lu\n"
             "skinned %lu chars  %lu verts\n"
             "stream %u reads %lu KiB %s ms\n"
             "states %lu  uniforms %lu  nodes %lu\n",
             Ms2(v[14], PerFrameUs(t, t.self)), Ms(v[0], PerFrameUs(t, t.frame)), Ms(v[1], (unsigned long)TicksToUs(t.maxFrame)), t.frames,
             Ms(v[2], PerFrameUs(t, t.update)), Ms(v[3], PerFrameUs(t, t.render)), Ms(v[4], PerFrameUs(t, t.end)),
             Ms(v[5], PerFrameUs(t, t.sync)), Ms(v[6], PerFrameUs(t, t.gpuWait)), Ms(v[7], PerFrameUs(t, t.rest)),
             Ms(v[8], PerFrameUs(t, t.cost[PORT_COST_SKIN])), Ms(v[9], PerFrameUs(t, t.cost[PORT_COST_TEXTURE])),
             Ms(v[11], t.frames ? (unsigned long)(t.gpuDrawUs / t.frames) : 0),
             Ms(v[10], PerFrameUs(t, t.cost[PORT_COST_DIAGNOSTICS])), Ms(v[17], RefreshUs()),
             Ms(v[15], t.frames ? (unsigned long)(t.logUs / t.frames) : 0), flush, PerFrame(t, t.worldDraws),
             PerFrame(t, t.im2dDraws), PerFrame(t, t.triangles), PerFrame(t, t.vertices), commandAverage / 1024,
             (unsigned long)(t.commandPeak / 1024), PerFrame(t, t.skinned), PerFrame(t, t.skinVertices),
             t.streamReads, (unsigned long)t.streamKiB, Ms(v[13], (unsigned long)t.streamUs),
             PerFrame(t, StateChanges(t)), PerFrame(t, t.uniforms), PerFrame(t, t.nodes));
    PortDiagScreenCounters(text);
}
#endif

// task-6.46: defined below
unsigned long long ModelTriangles(const Totals &t);

// task-8.10: figures for the lower screen pages
// - longest frame parts first, its length last
void ReportFigures(const Totals &t)
{
    long long frameUs = (long long)PerFrameUs(t, t.frame);
    long long intervalUs = (long long)TicksToUs(t.frame);
    unsigned long long waits = t.sync + t.gpuWait;
    PortDiagScreenFigure(PORT_FIGURE_MAIN, PerFrameUs(t, t.frame > waits ? t.frame - waits : 0), frameUs);
    PortDiagScreenFigure(PORT_FIGURE_GPU, t.frames ? (long long)(t.gpuDrawUs / t.frames) : 0, frameUs);
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    long long heap = envGetHeapSize(), linear = __ctru_linear_heap_size;
    PortDiagScreenFigure(PORT_FIGURE_HEAP, heap > (long long)usage.freeHeap ? heap - usage.freeHeap : 0, heap);
    PortDiagScreenFigure(PORT_FIGURE_LINEAR, linear > (long long)usage.freeLinear ? linear - usage.freeLinear : 0,
                         linear);
    PortDiagScreenFigure(PORT_FIGURE_VRAM, (long long)(VRAM_BYTES - usage.freeVram), VRAM_BYTES);
    PortDiagScreenFigure(PORT_FIGURE_TEXTURE_POOL, usage.textureUsed, usage.textureBudget);
    PortDiagScreenFigure(PORT_FIGURE_MODEL_POOL, usage.streamingResident, usage.streamingBudget);
    PortDiagScreenFigure(PORT_FIGURE_COMMANDS, t.presents ? (long long)(t.commandBytes / t.presents) : 0,
                         GX_BUFFER_BYTES);
    PortDiagScreenFigure(PORT_FIGURE_FRAME, frameUs, 0);
    PortDiagScreenFigure(PORT_FIGURE_GAME, PerFrameUs(t, t.update), 0);
    PortDiagScreenFigure(PORT_FIGURE_DRAW, PerFrameUs(t, t.render), 0);
    PortDiagScreenFigure(PORT_FIGURE_GPU_WAIT, PerFrameUs(t, t.gpuWait), 0);
    PortDiagScreenFigure(PORT_FIGURE_VSYNC, PerFrameUs(t, t.sync), 0);
    PortDiagScreenFigure(PORT_FIGURE_OTHER, PerFrameUs(t, t.end + t.rest), 0);
    PortDiagScreenFigure(PORT_FIGURE_DRAWS, PerFrame(t, t.worldDraws), 0);
    PortDiagScreenFigure(PORT_FIGURE_DRAWS_2D, PerFrame(t, t.im2dDraws), 0);
    // task-8.10: model triangles, as the log's tris
    // PortDiagScreenFigure(PORT_FIGURE_TRIANGLES, PerFrame(t, t.triangles), 0);
    PortDiagScreenFigure(PORT_FIGURE_TRIANGLES, PerFrame(t, ModelTriangles(t)), 0);
    PortDiagScreenFigure(PORT_FIGURE_SKINNED, PerFrame(t, t.skinned), 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_GAME, (long long)TicksToUs(longest.update), 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_DRAW, (long long)TicksToUs(longest.render), 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_GPU_WAIT, (long long)TicksToUs(longest.gpuWait), 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_VSYNC, (long long)TicksToUs(longest.sync), 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_OTHER, (long long)TicksToUs(longest.end + longest.rest), 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_FRAME, (long long)TicksToUs(longest.frame), 0);
    PortDiagScreenFigure(PORT_FIGURE_SD_KIB, t.streamKiB, intervalUs);
    PortDiagScreenFigure(PORT_FIGURE_SD_READS, t.streamReads, intervalUs);
    PortDiagScreenFigure(PORT_FIGURE_SD_BUSY, t.streamUs, intervalUs);
    PortDiagScreenFigure(PORT_FIGURE_SUBSTITUTED, usage.degradedTextures, usage.degradedBytes / 1024);
    PortDiagScreenFigure(PORT_FIGURE_REFUSED, usage.failedAllocations, 0);
    PortDiagScreenFigure(PORT_FIGURE_LOG, t.logUs, intervalUs);
    PortDiagScreenFigure(PORT_FIGURE_SCREEN, PerFrameUs(t, t.cost[PORT_COST_DIAGNOSTICS]), frameUs);
    PortDiagScreenText(PORT_TEXT_FLUSH, explicitFlush ? "explicit, buffers only" : "blanket, whole linear heap");
    // task-6.33 counts, per frame
    char stages[48];
    snprintf(stages, sizeof(stages), "%lu states, %lu unif, %lu nodes", PerFrame(t, StateChanges(t)),
             PerFrame(t, t.uniforms), PerFrame(t, t.nodes));
    PortDiagScreenText(PORT_TEXT_DRAW_STAGES, stages);
}

// task-6.46: tenths per timed draw
unsigned long TenthsPerDraw(const Totals &t, unsigned long long value)
{
    return t.timedDraws ? (unsigned long)(value * 10 / t.timedDraws) : 0;
}

// task-6.46: model triangles of all draws
// - atomics: their geometry's triangles
// - Im3D, sectors, Im2D: primitives
unsigned long long ModelTriangles(const Totals &t)
{
    unsigned long long total = t.im2dTriangles;
    for (int i = 0; i < PORT_ENTITY_CLASSES; i++)
        total += t.classModelTriangles[i];
    return total;
}

// task-6.33: draw stage costs and state changes
// - node, lights, matrix, other: ns per timed node
// - lookup to submit: ns per timed draw
// - changes and uniforms: per frame
void WriteDrawCost(const Totals &t)
{
    const unsigned long long *s = t.stage;
    // task-6.70: superseded, unif held the pass
    // unsigned long long inner = s[PORT_STAGE_LIGHTS] + s[PORT_STAGE_MATRIX] + s[PORT_STAGE_LOOKUP] +
    //                            s[PORT_STAGE_STATE] + s[PORT_STAGE_UNIFORMS] + s[PORT_STAGE_SUBMIT];
    unsigned long long uniforms = s[PORT_STAGE_UNIFORMS] + s[PORT_STAGE_PASS];
    unsigned long long inner = s[PORT_STAGE_LIGHTS] + s[PORT_STAGE_MATRIX] + s[PORT_STAGE_LOOKUP] +
                               s[PORT_STAGE_STATE] + uniforms + s[PORT_STAGE_SUBMIT];
    unsigned long long other = s[PORT_STAGE_NODE] > inner ? s[PORT_STAGE_NODE] - inner : 0;
    const unsigned long long *c = t.changes;
    // task-6.46: superseded, room for commands and path
    // char detail[340];
    char detail[480];
    unsigned long cmds = TenthsPerDraw(t, t.drawCommands);
    unsigned long regs = TenthsPerDraw(t, t.drawRegisters);
    unsigned long words = TenthsPerDraw(t, t.drawWords);
    snprintf(detail, sizeof(detail),
             "nodes=%lu timed=%u/%u node=%lu lights=%lu matrix=%lu other=%lu lookup=%lu state=%lu unif=%lu "
             "submit=%lu changes=%lu tex=%lu comb=%lu cull=%lu blend=%lu alpha=%lu depth=%lu sten=%lu buf=%lu "
             "prog=%lu uniforms=%lu cmds=%lu.%lu regs=%lu.%lu words=%lu.%lu direct=%lu hand=%lu",
             PerFrame(t, t.nodes), t.timedNodes, t.timedDraws, NsPer(s[PORT_STAGE_NODE], t.timedNodes),
             NsPer(s[PORT_STAGE_LIGHTS], t.timedNodes), NsPer(s[PORT_STAGE_MATRIX], t.timedNodes),
             NsPer(other, t.timedNodes), NsPer(s[PORT_STAGE_LOOKUP], t.timedDraws),
             NsPer(s[PORT_STAGE_STATE], t.timedDraws), NsPer(uniforms, t.timedDraws),
             NsPer(s[PORT_STAGE_SUBMIT], t.timedDraws), PerFrame(t, StateChanges(t)),
             PerFrame(t, c[PORT_CHANGE_TEXTURE]), PerFrame(t, c[PORT_CHANGE_COMBINER]),
             PerFrame(t, c[PORT_CHANGE_CULL]), PerFrame(t, c[PORT_CHANGE_BLEND]), PerFrame(t, c[PORT_CHANGE_ALPHA]),
             PerFrame(t, c[PORT_CHANGE_DEPTH]), PerFrame(t, c[PORT_CHANGE_STENCIL]),
             PerFrame(t, c[PORT_CHANGE_BUFFER]), PerFrame(t, c[PORT_CHANGE_PROGRAM]), PerFrame(t, t.uniforms),
             cmds / 10, cmds % 10, regs / 10, regs % 10, words / 10, words % 10, PerFrame(t, t.directDraws),
             PerFrame(t, c[PORT_CHANGE_HANDOVER]));
    PortDiagReport("draw cost", detail);
}

// task-6.70: draw cost of one entity class
// - the draw cost fields, its nodes only
// - stage: its render stage, us per frame
// - inNodes: its nodes at the sampled cost; out: the rest
// - whole: untimed nodes, ns each; then inNodes from it
// - setup: vehicles' lighting and materials, part of out
// - written with snaps; task-6.71: every line, entity parts
void WriteClassCost(const Totals &t, const char *label)
{
    static const int classes[] = {PORT_ENTITY_DETAIL, PORT_ENTITY_FAR, PORT_ENTITY_VEHICLE, PORT_ENTITY_CHARACTER};
    static const char *const names[] = {"detail", "far", "veh", "char"};
    static const int stages[] = {PORT_RENDER_DETAIL, PORT_RENDER_FAR, PORT_RENDER_VEHICLES, PORT_RENDER_CHARACTERS};
    for (int k = 0; k < 4; k++) {
        int entityClass = classes[k];
        const unsigned long long *s = t.listStage[entityClass];
        const unsigned long long *c = t.listChanges[entityClass];
        unsigned nodes = t.listTimedNodes[entityClass];
        unsigned draws = t.listTimedDraws[entityClass];
        unsigned long long inner = s[PORT_STAGE_LIGHTS] + s[PORT_STAGE_MATRIX] + s[PORT_STAGE_LOOKUP] +
                                   s[PORT_STAGE_STATE] + s[PORT_STAGE_UNIFORMS] + s[PORT_STAGE_PASS] +
                                   s[PORT_STAGE_SUBMIT];
        unsigned long long other = s[PORT_STAGE_NODE] > inner ? s[PORT_STAGE_NODE] - inner : 0;
        unsigned long long inNodes = nodes ? s[PORT_STAGE_NODE] * t.listNodes[entityClass] / nodes : 0;
        // Untimed nodes timed whole, when switched on
        unsigned whole = t.listWholeNodes[entityClass];
        if (whole)
            inNodes = t.listWholeTicks[entityClass] * t.listNodes[entityClass] / whole;
        unsigned long long stage = t.renderStage[stages[k]];
        // Character nodes hold their skinning
        if (entityClass == PORT_ENTITY_CHARACTER)
            stage += t.renderStage[PORT_RENDER_SKIN];
        unsigned long long changes = 0;
        for (int i = 0; i < PORT_CHANGES; i++)
            if (i != PORT_CHANGE_HANDOVER)
                changes += c[i];
        char detail[400];
        int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
        snprintf(detail + used, sizeof(detail) - used,
                 "n=%u nodes=%lu draws=%lu timed=%u/%u node=%lu lights=%lu matrix=%lu other=%lu lookup=%lu state=%lu "
                 "unif=%lu pass=%lu submit=%lu changes=%lu tex=%lu comb=%lu buf=%lu uniforms=%lu stage=%lu "
                 "whole=%lu inNodes=%lu out=%lu setup=%lu",
                 t.frames, PerFrame(t, t.listNodes[entityClass]), PerFrame(t, t.listDraws[entityClass]), nodes,
                 draws, NsPer(s[PORT_STAGE_NODE], nodes), NsPer(s[PORT_STAGE_LIGHTS], nodes),
                 NsPer(s[PORT_STAGE_MATRIX], nodes), NsPer(other, nodes), NsPer(s[PORT_STAGE_LOOKUP], draws),
                 NsPer(s[PORT_STAGE_STATE], draws), NsPer(s[PORT_STAGE_UNIFORMS], draws),
                 NsPer(s[PORT_STAGE_PASS], draws), NsPer(s[PORT_STAGE_SUBMIT], draws),
                 PerFrame(t, changes), PerFrame(t, c[PORT_CHANGE_TEXTURE]), PerFrame(t, c[PORT_CHANGE_COMBINER]),
                 PerFrame(t, c[PORT_CHANGE_BUFFER]), PerFrame(t, t.listUniforms[entityClass]), PerFrameUs(t, stage),
                 NsPer(t.listWholeTicks[entityClass], whole), PerFrameUs(t, inNodes),
                 PerFrameUs(t, stage > inNodes ? stage - inNodes : 0),
                 PerFrameUs(t, entityClass == PORT_ENTITY_VEHICLE ? t.vehicleSetup : 0));
        char tag[32];
        snprintf(tag, sizeof(tag), label ? "draw cost %s snap" : "draw cost %s", names[k]);
        PortDiagReport(tag, detail);
    }
}

#ifdef GTASA_3DS_ENTITY_PARTS
// task-6.71: tenths of a count per item
unsigned long TenthsPer(unsigned long long count, unsigned long long items)
{
    return items ? (unsigned long)(count * 10 / items) : 0;
}

// task-6.71: detail and far map models of the lists
// - per frame: entities, nodes, draws
// - per draw: model triangles, vertices (tenths)
// - ns per timed entity: whole, render, its nodes
// - task-6.70: node and draw stages on the class lines
void WriteDrawClass(const Totals &t, const char *label)
{
    char detail[640];
    size_t used = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "enter=%lu camera=%lu/%lu",
                     NsPer(t.enterTicks, t.enterTimed), PerFrameUs(t, t.cameraTicks), PerFrame(t, t.cameraSpans));
    static const int classes[2] = {PORT_ENTITY_DETAIL, PORT_ENTITY_FAR};
    static const char *const names[2] = {"detail", "far"};
    for (int k = 0; k < 2 && used < sizeof(detail); k++) {
        int c = classes[k];
        // task-6.70: superseded, stages on the class lines
        // const unsigned long long *s = t.listStage[c];
        // unsigned long long draw = s[PORT_STAGE_LOOKUP] + s[PORT_STAGE_STATE] + s[PORT_STAGE_UNIFORMS] +
        //                           s[PORT_STAGE_SUBMIT];
        // unsigned long long inner = s[PORT_STAGE_LIGHTS] + s[PORT_STAGE_MATRIX] + draw;
        // unsigned long long other = s[PORT_STAGE_NODE] > inner ? s[PORT_STAGE_NODE] - inner : 0;
        unsigned long tris = TenthsPer(t.listTriangles[c], t.listDraws[c]);
        unsigned long verts = TenthsPer(t.listVertices[c], t.listDraws[c]);
        unsigned long dpe = TenthsPer(t.listTimedEntityDraws[c], t.listTimed[c]);
        unsigned long npe = TenthsPer(t.listTimedEntityNodes[c], t.listTimed[c]);
        // task-6.70: superseded, stages on the class lines
        // used += snprintf(detail + used, sizeof(detail) - used,
        //                  " %s=%lu/%lu/%lu tris=%lu.%lu verts=%lu.%lu ent=%lu render=%lu nodes=%lu npe=%lu.%lu "
        //                  "dpe=%lu.%lu node=%lu lights=%lu matrix=%lu nother=%lu lookup=%lu state=%lu unif=%lu "
        //                  "submit=%lu tex=%lu chg=%lu timed=%u/%u",
        //                  names[k], PerFrame(t, t.listEntities[c]), PerFrame(t, t.listNodes[c]),
        //                  PerFrame(t, t.listDraws[c]), tris / 10, tris % 10, verts / 10, verts % 10,
        //                  NsPer(t.listEntityTicks[c], t.listTimed[c]), NsPer(t.listRenderTicks[c], t.listTimed[c]),
        //                  NsPer(t.listNodeTicks[c], t.listTimed[c]), npe / 10, npe % 10, dpe / 10, dpe % 10,
        //                  NsPer(s[PORT_STAGE_NODE], t.listTimedNodes[c]),
        //                  NsPer(s[PORT_STAGE_LIGHTS], t.listTimedNodes[c]),
        //                  NsPer(s[PORT_STAGE_MATRIX], t.listTimedNodes[c]), NsPer(other, t.listTimedNodes[c]),
        //                  NsPer(s[PORT_STAGE_LOOKUP], t.listTimedDraws[c]),
        //                  NsPer(s[PORT_STAGE_STATE], t.listTimedDraws[c]),
        //                  NsPer(s[PORT_STAGE_UNIFORMS], t.listTimedDraws[c]),
        //                  NsPer(s[PORT_STAGE_SUBMIT], t.listTimedDraws[c]), PerFrame(t, t.listTextures[c]),
        //                  PerFrame(t, t.listChanges[c]), t.listTimed[c], t.listTimedNodes[c]);
        used += snprintf(detail + used, sizeof(detail) - used,
                         " %s=%lu/%lu/%lu tris=%lu.%lu verts=%lu.%lu ent=%lu render=%lu nodes=%lu npe=%lu.%lu "
                         "dpe=%lu.%lu timed=%u",
                         names[k], PerFrame(t, t.listEntities[c]), PerFrame(t, t.listNodes[c]),
                         PerFrame(t, t.listDraws[c]), tris / 10, tris % 10, verts / 10, verts % 10,
                         NsPer(t.listEntityTicks[c], t.listTimed[c]), NsPer(t.listRenderTicks[c], t.listTimed[c]),
                         NsPer(t.listNodeTicks[c], t.listTimed[c]), npe / 10, npe % 10, dpe / 10, dpe % 10,
                         t.listTimed[c]);
    }
    PortDiagReport(label ? "draw class snap" : "draw class", detail);
}
#endif

// task-6.56: log names of the render stages, in enum order
const char *const RENDER_STAGE_NAMES[PORT_RENDER_STAGES] = {
    "other",   "sky",   "lists",   "detail", "far",     "veh",    "char",    "skin",    "alpha",  "water",
    "shadows", "grass", "coronas", "fx",     "effects", "post",   "hud",     "radar",   "text",   "end",
    "im2d",    "cross", "info",    "wanted", "vehName", "timers", "script",  "help",    "big",    "msgs",
    "afterFade"};

// task-6.35: visibility and draw classes, per frame
// - classes as draws/primitives/model triangles
// - primitives count strip degenerates
// task-7.13: a label makes it a snap line
void WriteVisibility(const Totals &t, const char *label = NULL)
{
    const unsigned long long *v = t.visibility;
    const unsigned long long *d = t.classDraws;
    const unsigned long long *n = t.classTriangles;
    const unsigned long long *m = t.classModelTriangles;
    // task-7.13: superseded, room for the label
    // char detail[360];
    char detail[384];
    size_t start = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    snprintf(detail + start, sizeof(detail) - start,
             "considered=%lu tested=%lu offscreen=%lu occluded=%lu occluders=%lu smallCut=%lu submitted=%lu small=%lu "
             "repeats=%lu pairs=%lu pairTris=%lu culled=%lu/%lu detail=%lu/%lu/%lu far=%lu/%lu/%lu "
             "vehicle=%lu/%lu/%lu char=%lu/%lu/%lu rest=%lu/%lu",
             PerFrame(t, v[VIS_CONSIDERED]), PerFrame(t, v[VIS_TESTED]), PerFrame(t, v[VIS_OFFSCREEN]),
             PerFrame(t, v[VIS_OCCLUDED]), PerFrame(t, v[VIS_OCCLUDERS]), PerFrame(t, v[VIS_SMALL_CUT]),
             PerFrame(t, v[VIS_SUBMITTED]),
             PerFrame(t, v[VIS_SMALL]), PerFrame(t, v[VIS_REPEATS]), PerFrame(t, v[VIS_PAIRS]),
             PerFrame(t, v[VIS_PAIR_TRIANGLES]), PerFrame(t, v[VIS_CULLED]), PerFrame(t, t.worldDraws),
             PerFrame(t, d[PORT_ENTITY_DETAIL]), PerFrame(t, n[PORT_ENTITY_DETAIL]), PerFrame(t, m[PORT_ENTITY_DETAIL]),
             PerFrame(t, d[PORT_ENTITY_FAR]), PerFrame(t, n[PORT_ENTITY_FAR]), PerFrame(t, m[PORT_ENTITY_FAR]),
             PerFrame(t, d[PORT_ENTITY_VEHICLE]), PerFrame(t, n[PORT_ENTITY_VEHICLE]),
             PerFrame(t, m[PORT_ENTITY_VEHICLE]), PerFrame(t, d[PORT_ENTITY_CHARACTER]),
             PerFrame(t, n[PORT_ENTITY_CHARACTER]), PerFrame(t, m[PORT_ENTITY_CHARACTER]),
             PerFrame(t, d[PORT_ENTITY_REST]), PerFrame(t, n[PORT_ENTITY_REST]));
    // task-6.72: render-list checksums of the window
    const ListFold &lists = label ? snappedLists : loggedLists;
    size_t end = strlen(detail);
    snprintf(detail + end, sizeof(detail) - end, " listSum=%08lx/%08lx listRuns=%u/%u", (unsigned long)lists.sum[0],
             (unsigned long)lists.sum[1], lists.runs[0], lists.runs[1]);
    PortDiagReport(label ? "visibility snap" : "visibility", detail);

    // task-6.53: rest class by render stage, draws/primitives
    // - stages with draws, and grass always
    // - their time is in the render line
    char rest[512];
    size_t used = label ? (size_t)snprintf(rest, sizeof(rest), "label=%s", label) : 0;
    for (int i = 0; i < PORT_RENDER_STAGES && used < sizeof(rest); i++)
        if (t.restDraws[i] || i == PORT_RENDER_GRASS)
            used += snprintf(rest + used, sizeof(rest) - used, "%s%s=%lu/%lu", used ? " " : "", RENDER_STAGE_NAMES[i],
                             PerFrame(t, t.restDraws[i]), PerFrame(t, t.restTriangles[i]));
    // Grass: plants batched/alone, batch draws, batch microseconds
    if (used < sizeof(rest))
        snprintf(rest + used, sizeof(rest) - used, " plants=%lu/%lu batches=%lu transform=%lu submit=%lu",
                 PerFrame(t, t.grassBatched), PerFrame(t, t.grassAlone), PerFrame(t, t.grassDraws),
                 PerFrameUs(t, t.grassTransform), PerFrameUs(t, t.cost[PORT_COST_GRASS]));
    // task-6.78: kept plants drawn/built/near cut, pages at most
    used = strlen(rest);
    if (used < sizeof(rest) && (t.grassKept || t.grassBuilt || t.grassPages))
        snprintf(rest + used, sizeof(rest) - used, " kept=%lu/%lu/%u pages=%u", PerFrame(t, t.grassKept),
                 PerFrame(t, t.grassBuilt), t.grassNear, t.grassPages);
    PortDiagReport(label ? "visibility rest snap" : "visibility rest", rest);

    // task-6.119: particle count and screen fill
    PortFxFillTotals fx;
    // task-6.119: superseded, one window
    // PortFxFillWindow(&fx);
    PortFxFillWindow(&fx, label != NULL);
    // task-6.119: superseded
    // float frames = t.frames ? (float)t.frames : 1.0f;
    float frames = fx.frames ? (float)fx.frames : 1.0f;
    char fill[320];
    size_t fillStart = label ? (size_t)snprintf(fill, sizeof(fill), "label=%s ", label) : 0;
    snprintf(fill + fillStart, sizeof(fill) - fillStart,
             "frames=%u particles=%.2f screens=%.2f largest=%.2f drawn=%.2f screens_drawn=%.2f "
             "small=%.2f/%.2f mid=%.2f/%.2f large=%.2f/%.2f huge=%.2f/%.2f",
             fx.frames, fx.particles / frames, fx.screens / frames, fx.largest, fx.drawnParticles / frames,
             fx.drawnScreens / frames, fx.sizeParticles[0] / frames, fx.sizeScreens[0] / frames,
             fx.sizeParticles[1] / frames, fx.sizeScreens[1] / frames, fx.sizeParticles[2] / frames,
             fx.sizeScreens[2] / frames, fx.sizeParticles[3] / frames, fx.sizeScreens[3] / frames);
    PortDiagReport(label ? "counters fx fill snap" : "counters fx fill", fill);

    // task-6.130: blended immediate draws by class
    PortFxClassTotals classes;
    PortFxClassWindow(&classes, label != NULL);
    float classFrames = classes.frames ? (float)classes.frames : 1.0f;
    char classFill[800];
    size_t classUsed = label ? (size_t)snprintf(classFill, sizeof(classFill), "label=%s meter=%d", label,
                                                PortFxMeterOn() ? 1 : 0)
                             : (size_t)snprintf(classFill, sizeof(classFill), "meter=%d", PortFxMeterOn() ? 1 : 0);
    for (int i = 0; i < PORT_FX_CLASSES && classUsed < sizeof(classFill); i++) {
        const PortFxClassTotal &total = classes.classes[i];
        classUsed += (size_t)snprintf(classFill + classUsed, sizeof(classFill) - classUsed,
                                     " %s=%.2f/%.2f/%.2f/%.2f", PORT_FX_CLASS_NAMES[i], total.draws / classFrames,
                                     total.triangles / classFrames, total.screens / classFrames, total.dropped / classFrames);
    }
    PortDiagReport(label ? "counters fx class snap" : "counters fx class", classFill);
}

// task-6.79: vehicle atomics/draws by part, per frame
// - a snap adds the last frame's nearest vehicles
const char *const VEHICLE_PART_NAMES[PORT_VEHICLE_PARTS] = {"other", "body", "alpha", "low", "wheel", "crew"};
const int SNAP_VEHICLES = 8;

void WriteVehicleParts(const Totals &t, const char *label)
{
    char detail[512];
    size_t used = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    for (int i = 1; i <= PORT_VEHICLE_PARTS && used < sizeof(detail); i++) {
        int part = i % PORT_VEHICLE_PARTS;
        used += snprintf(detail + used, sizeof(detail) - used, "%s%s=%lu/%lu", i > 1 ? " " : "",
                         VEHICLE_PART_NAMES[part], PerFrame(t, t.partAtomics[part]), PerFrame(t, t.partDraws[part]));
    }
    PortDiagReport(label ? "vehicle parts snap" : "vehicle parts", detail);
    if (!label)
        return;
    // Nearest first: name@metres, then part atomics/draws
    bool listed[MAX_VEHICLES] = {};
    used = (size_t)snprintf(detail, sizeof(detail), "label=%s n=%d", label, lastVehicleCount);
    for (int n = 0; n < SNAP_VEHICLES && n < lastVehicleCount && used < sizeof(detail); n++) {
        int nearest = -1;
        for (int i = 0; i < lastVehicleCount; i++)
            if (!listed[i] && (nearest < 0 || lastVehicles[i].metres < lastVehicles[nearest].metres))
                nearest = i;
        listed[nearest] = true;
        const VehicleRecord &v = lastVehicles[nearest];
        used += snprintf(detail + used, sizeof(detail) - used, " %d/%.8s@%.0f", v.model, v.name ? v.name : "-",
                         v.metres);
        char separator = ':';
        for (int i = 1; i <= PORT_VEHICLE_PARTS && used < sizeof(detail); i++) {
            int part = i % PORT_VEHICLE_PARTS;
            if (!v.draws[part] && !v.atomics[part])
                continue;
            used += snprintf(detail + used, sizeof(detail) - used, "%c%c%u/%u", separator, VEHICLE_PART_NAMES[part][0],
                             v.atomics[part], v.draws[part]);
            separator = ',';
        }
    }
    PortDiagReport("vehicles snap", detail);
}

// task-6.40: per band, per frame
// - vehicles in tenths, then draws/primitives/model triangles
void WriteVehicleBands(const Totals &t, const char *label = NULL)
{
    static const char *const names[GTASA_3DS_VEHICLE_BANDS] = {"b0", "b20", "b53", "b99", "b212"};
    char detail[320];
    size_t used = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    for (int i = 0; i < GTASA_3DS_VEHICLE_BANDS && used < sizeof(detail); i++) {
        unsigned long tenths = PerFrame(t, t.bandVehicles[i] * 10);
        used += snprintf(detail + used, sizeof(detail) - used, "%s%s=%lu.%lu/%lu/%lu/%lu", i ? " " : "", names[i],
                         tenths / 10, tenths % 10, PerFrame(t, t.bandDraws[i]), PerFrame(t, t.bandTriangles[i]),
                         PerFrame(t, t.bandModelTriangles[i]));
    }
    PortDiagReport(label ? "vehicle bands snap" : "vehicle bands", detail);
    WriteVehicleParts(t, label);
}

// One log line; times in microseconds per frame
// task-7.13: a label makes it a snap line
// task-63: superseded, without frame tail histogram
// void WriteLog(const Totals &t, const char *label = NULL)
void WriteLog(const Totals &t, const PortFrameTailHist *tail = NULL, const char *label = NULL)
{
    // task-8.6: superseded, room for the blanket figure
    // char detail[300];
    // task-6.32: superseded, room for the present rate
    // char detail[340];
    // task-6.31: superseded, room for place and memory
    // char detail[360];
    // task-7.13: superseded, room for the label
    // char detail[480];
    // task-63: superseded, room for frame tail fields
    // char detail[512];
    char detail[640];
    unsigned long rate = PresentRate10(t);
    size_t start = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    snprintf(detail + start, sizeof(detail) - start,
             "n=%u frame=%lu/%lu fps=%lu.%lu update=%lu render=%lu end=%lu vsync=%lu gpuWait=%lu rest=%lu skin=%lu "
             "tex=%lu screen=%lu flush=%lux%lu blanket=%ld gpu=%lu draws=%lu/%lu prims=%lu tris=%lu verts=%lu gx=%lu/%lu "
             "skinned=%lu/%lu stream=%u/%luKiB/%luus log=%u/%luus/%luus refresh=%lu self=%lu",
             t.frames, PerFrameUs(t, t.frame), (unsigned long)TicksToUs(t.maxFrame), rate / 10, rate % 10,
             PerFrameUs(t, t.update),
             PerFrameUs(t, t.render), PerFrameUs(t, t.end), PerFrameUs(t, t.sync), PerFrameUs(t, t.gpuWait),
             PerFrameUs(t, t.rest), PerFrameUs(t, t.cost[PORT_COST_SKIN]), PerFrameUs(t, t.cost[PORT_COST_TEXTURE]),
             PerFrameUs(t, t.cost[PORT_COST_DIAGNOSTICS]), PerFrameUs(t, t.cost[PORT_COST_FLUSH]),
             PerFrame(t, t.flushes), explicitFlush ? -1L : (long)PerFrameUs(t, t.cost[PORT_COST_BLANKET]),
             t.frames ? (unsigned long)(t.gpuDrawUs / t.frames) : 0, PerFrame(t, t.worldDraws),
             PerFrame(t, t.im2dDraws), PerFrame(t, t.triangles), PerFrame(t, ModelTriangles(t)), PerFrame(t, t.vertices),
             t.presents ? (unsigned long)(t.commandBytes / t.presents) : 0, (unsigned long)t.commandPeak,
             PerFrame(t, t.skinned), PerFrame(t, t.skinVertices), t.streamReads, (unsigned long)t.streamKiB,
             (unsigned long)t.streamUs, t.logLines, (unsigned long)t.logUs,
             (unsigned long)t.logMaxUs, RefreshUs(), PerFrameUs(t, t.self));
    // task-6.31: place and free memory, appended
    // - the pools line carries texture and streaming
    size_t used = strlen(detail);
    float dx = tour.x - tour.originX, dy = tour.y - tour.originY;
    snprintf(detail + used, sizeof(detail) - used,
             " slow=%u pos=%.0f,%.0f,%.0f dist=%.0f path=%.0f heapMin=%lu linMin=%lu", t.slowFrames, tour.x, tour.y,
             tour.z, tour.origin ? sqrtf(dx * dx + dy * dy) : 0.0f, tour.path, (unsigned long)(tour.heapMin / 1024),
             (unsigned long)(tour.linearMin / 1024));
    // task-6.99: parts per frame in hundredths, lead
    used = strlen(detail);
    unsigned long parts100 = PerFrame(t, t.parts * 100ULL);
    snprintf(detail + used, sizeof(detail) - used, " parts=%lu.%02lu lead=%lu", parts100 / 100, parts100 % 100,
             PerFrameUs(t, t.partLead));
    // task-6.106: of those, per tail point and frame
    for (int i = 0; i < 3; i++) {
        used = strlen(detail);
        unsigned long tail100 = PerFrame(t, t.partTail[i] * 100ULL);
        snprintf(detail + used, sizeof(detail) - used, "%s%lu.%02lu", i ? "/" : " tail=", tail100 / 100,
                 tail100 % 100);
    }
    // task-6.113: fill0/fill1/list/transfer, us per counted frame
    used = strlen(detail);
    if (t.gpuPartFrames)
        snprintf(detail + used, sizeof(detail) - used, " gpuparts=%lu/%lu/%lu/%lu",
                 (unsigned long)(t.gpuPartUs[GPU_FILL0] / t.gpuPartFrames),
                 (unsigned long)(t.gpuPartUs[GPU_FILL1] / t.gpuPartFrames),
                 (unsigned long)(t.gpuPartUs[GPU_LIST] / t.gpuPartFrames),
                 (unsigned long)(t.gpuPartUs[GPU_XFER] / t.gpuPartFrames));
    else
        snprintf(detail + used, sizeof(detail) - used, " gpuparts=-");
    // task-63: frame-time percentiles and 30 Hz overrun counts
    if (tail) {
        used = strlen(detail);
        unsigned long long maxFrameUs = TicksToUs(t.maxFrame);
        uint32_t maxUs = maxFrameUs > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)maxFrameUs;
        snprintf(detail + used, sizeof(detail) - used, " pct=%lu/%lu/%lu o33=%lu/%lu",
                 (unsigned long)PortFrameTailPercentileUs(tail, 50, maxUs),
                 (unsigned long)PortFrameTailPercentileUs(tail, 90, maxUs),
                 (unsigned long)PortFrameTailPercentileUs(tail, 99, maxUs), (unsigned long)tail->over33,
                 (unsigned long)tail->miss30);
    }
    tour.heapMin = 0;
    tour.linearMin = 0;
    // task-6.29: periodic, batched
    PortDiagReport(label ? "counters snap" : "counters", detail);
    WriteDrawCost(t);
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: map model cost by class
    // - task-6.70: class lines every time
    WriteClassCost(t, label);
    WriteDrawClass(t, label);
#else
    // task-6.70: then by entity class, snaps only
    if (label)
        WriteClassCost(t, label);
#endif
    WriteVisibility(t, label);
    WriteVehicleBands(t, label);

    // task-6.28: both pools and substitutions, KiB
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    // task-6.49: session totals appended, KiB
    snprintf(detail, sizeof(detail),
             "texture=%lu/%lu queued=%lu streaming=%lu/%lu substituted=%u removed=%u/%lu reloaded=%u/%lu "
             "reloadedTxd=%u/%lu missing=%lu slow66=%u",
             (unsigned long)(usage.textureUsed / 1024), (unsigned long)(usage.textureBudget / 1024),
             (unsigned long)(usage.textureQueued / 1024), (unsigned long)(usage.streamingResident / 1024),
             (unsigned long)(usage.streamingBudget / 1024), usage.degradedTextures, removedCount,
             (unsigned long)(removedBytes / 1024), reloadCount, (unsigned long)(reloadBytes / 1024), reloadTxdCount,
             (unsigned long)(reloadTxdBytes / 1024), missingTotal, slowTotal);
    PortDiagReport("counters pools", detail);
    // task-6.62: the same figures tagged for a snap
    if (label) {
        char tagged[512];
        snprintf(tagged, sizeof(tagged), "label=%s %s", label, detail);
        PortDiagReport("counters pools snap", tagged);
    }
}

// task-6.34: streaming block, defined below
void StreamFrameStart();
void StreamFrameEnd(const Totals &t);
void WriteStreamLog();
// task-8.10: streaming figures, then a fresh second
void ReportStream(long long intervalUs);

// task-6.31: one free-memory sample per interval
void SampleMemory()
{
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    if (!tour.heapMin || usage.freeHeap < tour.heapMin)
        tour.heapMin = usage.freeHeap;
    if (!tour.linearMin || usage.freeLinear < tour.linearMin)
        tour.linearMin = usage.freeLinear;
}

#ifdef GTASA_3DS_UPDATE_STAGES
// task-8.8: stage groups on the bottom screen, three rows of six
// - milliseconds per frame; one decimal below 10, whole above
// - a group sums the stages named in its mask
struct StageGroup {
    const char *label;
    // task-6.52: superseded, 32 stages at most
    // unsigned mask;
    unsigned long long mask;
    // task-8.10: its lower screen figure
    PortScreenFigure figure;
};

// task-6.52: superseded, 32 stages at most
// #define STAGE_BIT(stage) (1u << (stage))
#define STAGE_BIT(stage) (1ull << (stage))
// task-6.92: every stage needs a mask bit
// task-6.88: superseded, masks hold the stages before collision
// - collision stages give their ticks back, no group
#ifdef GTASA_3DS_COLL_PARTS
#define STAGE_MASKED PORT_UPDATE_COLL_FIRST
#else
#define STAGE_MASKED PORT_UPDATE_STAGES
#endif
// typedef char StageBitsFit[PORT_UPDATE_STAGES <= 64 ? 1 : -1];
// task-6.95: superseded, stages past 64 take a parent's
// typedef char StageBitsFit[STAGE_MASKED <= 64 ? 1 : -1];
typedef char StageBitsFit[PORT_UPDATE_EXTRA_FIRST <= 64 ? 1 : -1];
// task-6.95: the group of each stage past the bits
const int EXTRA_PARENT[] = {PORT_UPDATE_SOUND_PARAMETERS, PORT_UPDATE_SOUND_PARAMETERS, PORT_UPDATE_SOUND_PRIORITY,
                            PORT_UPDATE_SOUND_HW_SERVICE, PORT_UPDATE_SOUND_HW_SERVICE, PORT_UPDATE_SOUND_HW_SERVICE,
                            PORT_UPDATE_SOUND_PRIORITY,   PORT_UPDATE_SOUND_PRIORITY,   PORT_UPDATE_SOUND_HW_SERVICE,
                            PORT_UPDATE_SOUND_HW_SERVICE,
                            // task-6.104: shadow parts in the real-time shadow
                            PORT_UPDATE_SHADOW_REAL, PORT_UPDATE_SHADOW_REAL, PORT_UPDATE_SHADOW_REAL,
                            PORT_UPDATE_SHADOW_REAL, PORT_UPDATE_SHADOW_REAL};
// task-6.104: superseded, the sound parts ended them
// typedef char ExtraParentsFit[sizeof(EXTRA_PARENT) / sizeof(EXTRA_PARENT[0]) ==
//                                      PORT_UPDATE_SOUND_END - PORT_UPDATE_EXTRA_FIRST
//                                  ? 1
//                                  : -1];
// // task-6.95: masked stages end with the sound parts
// typedef char MaskedEndFit[STAGE_MASKED == PORT_UPDATE_SOUND_END ? 1 : -1];
typedef char ExtraParentsFit[sizeof(EXTRA_PARENT) / sizeof(EXTRA_PARENT[0]) ==
                                     PORT_UPDATE_EXTRA_END - PORT_UPDATE_EXTRA_FIRST
                                 ? 1
                                 : -1];
// task-6.104: masked stages end with the shadow parts
typedef char MaskedEndFit[STAGE_MASKED == PORT_UPDATE_EXTRA_END ? 1 : -1];
// task-6.95: a masked stage's group bit
int StageBit(int stage)
{
    return stage < PORT_UPDATE_EXTRA_FIRST ? stage : EXTRA_PARENT[stage - PORT_UPDATE_EXTRA_FIRST];
}
// task-6.52: the vis stage and its parts
#define VIS_STAGE_BITS                                                                                                 \
    (STAGE_BIT(PORT_UPDATE_VISIBLE) | STAGE_BIT(PORT_UPDATE_VIS_PREP) | STAGE_BIT(PORT_UPDATE_VIS_OCCLUDERS) |        \
     STAGE_BIT(PORT_UPDATE_VIS_SECTORS) | STAGE_BIT(PORT_UPDATE_VIS_LOD_SECTORS) | STAGE_BIT(PORT_UPDATE_VIS_DECIDE) |  \
     STAGE_BIT(PORT_UPDATE_VIS_SCREEN) | STAGE_BIT(PORT_UPDATE_VIS_OCCLUDED) | STAGE_BIT(PORT_UPDATE_VIS_ADD) |         \
     STAGE_BIT(PORT_UPDATE_VIS_REQUEST) | STAGE_BIT(PORT_UPDATE_VIS_CREATE) | STAGE_BIT(PORT_UPDATE_VIS_LOD) |          \
     STAGE_BIT(PORT_UPDATE_VIS_EMPTY) | STAGE_BIT(PORT_UPDATE_VIS_OCC_AREA) | STAGE_BIT(PORT_UPDATE_VIS_OCC_CORNERS))

const StageGroup STAGE_GROUPS[] = {
    {"st", STAGE_BIT(PORT_UPDATE_STREAM), PORT_FIGURE_UPDATE_STREAM},
    {"sc", STAGE_BIT(PORT_UPDATE_SCRIPT), PORT_FIGURE_UPDATE_SCRIPT},
    {"pc", STAGE_BIT(PORT_UPDATE_POPULATION) | STAGE_BIT(PORT_UPDATE_CARS), PORT_FIGURE_UPDATE_POPULATION},
    // task-6.92: superseded, without the update parts
    // {"pd", STAGE_BIT(PORT_UPDATE_EVENTS) | STAGE_BIT(PORT_UPDATE_CONTROL_PED) | STAGE_BIT(PORT_UPDATE_AFTER_COLLISION), PORT_FIGURE_UPDATE_PEDS},
    // {"vh", STAGE_BIT(PORT_UPDATE_CONTROL_VEHICLE), PORT_FIGURE_UPDATE_VEHICLES},
    {"pd", STAGE_BIT(PORT_UPDATE_EVENTS) | STAGE_BIT(PORT_UPDATE_CONTROL_PED) | STAGE_BIT(PORT_UPDATE_AFTER_COLLISION) |
               STAGE_BIT(PORT_UPDATE_PED_AI) | STAGE_BIT(PORT_UPDATE_PED_SCAN) | STAGE_BIT(PORT_UPDATE_PED_PHYSICS),
     PORT_FIGURE_UPDATE_PEDS},
    {"vh", STAGE_BIT(PORT_UPDATE_CONTROL_VEHICLE) | STAGE_BIT(PORT_UPDATE_VEH_AI) | STAGE_BIT(PORT_UPDATE_VEH_PHYSICS),
     PORT_FIGURE_UPDATE_VEHICLES},
    {"an", STAGE_BIT(PORT_UPDATE_ANIM), PORT_FIGURE_UPDATE_ANIM},
    {"wd", STAGE_BIT(PORT_UPDATE_CONTROL_OBJECT) | STAGE_BIT(PORT_UPDATE_OBJECT_LOGIC) | STAGE_BIT(PORT_UPDATE_WORLD), PORT_FIGURE_UPDATE_WORLD},
    {"cl", STAGE_BIT(PORT_UPDATE_COLLISION) | STAGE_BIT(PORT_UPDATE_SHIFT), PORT_FIGURE_UPDATE_COLLISION},
    {"cm", STAGE_BIT(PORT_UPDATE_CAMERA), PORT_FIGURE_UPDATE_CAMERA},
    {"fx", STAGE_BIT(PORT_UPDATE_PARTICLES) | STAGE_BIT(PORT_UPDATE_EFFECTS) | STAGE_BIT(PORT_UPDATE_WATER), PORT_FIGURE_UPDATE_EFFECTS},
    {"pl", STAGE_BIT(PORT_UPDATE_PLANTS), PORT_FIGURE_UPDATE_PLANTS},
    // task-6.92: superseded, without the update parts
    // {"sh", STAGE_BIT(PORT_UPDATE_SHADOWS), PORT_FIGURE_UPDATE_SHADOWS},
    // {"au", STAGE_BIT(PORT_UPDATE_AUDIO), PORT_FIGURE_UPDATE_AUDIO},
    {"sh", STAGE_BIT(PORT_UPDATE_SHADOWS) | STAGE_BIT(PORT_UPDATE_SHADOW_PERMANENT) | STAGE_BIT(PORT_UPDATE_SHADOW_STENCIL) |
               STAGE_BIT(PORT_UPDATE_SHADOW_REAL),
     PORT_FIGURE_UPDATE_SHADOWS},
    // task-6.95: superseded, without the sound manager parts
    // {"au", STAGE_BIT(PORT_UPDATE_AUDIO) | STAGE_BIT(PORT_UPDATE_AUDIO_ENTITY) | STAGE_BIT(PORT_UPDATE_AUDIO_TRACKS) |
    //            STAGE_BIT(PORT_UPDATE_AUDIO_SOUNDS),
    //  PORT_FIGURE_UPDATE_AUDIO},
    {"au", STAGE_BIT(PORT_UPDATE_AUDIO) | STAGE_BIT(PORT_UPDATE_AUDIO_ENTITY) | STAGE_BIT(PORT_UPDATE_AUDIO_TRACKS) |
               STAGE_BIT(PORT_UPDATE_AUDIO_SOUNDS) | STAGE_BIT(PORT_UPDATE_SOUND_HW_READ) |
               STAGE_BIT(PORT_UPDATE_SOUND_PARAMETERS) | STAGE_BIT(PORT_UPDATE_SOUND_VOLUME) |
               STAGE_BIT(PORT_UPDATE_SOUND_PRIORITY) | STAGE_BIT(PORT_UPDATE_SOUND_CHANNELS) |
               STAGE_BIT(PORT_UPDATE_SOUND_HW_SERVICE),
     PORT_FIGURE_UPDATE_AUDIO},
    // task-6.52: superseded, before the vis parts
    // {"vs", STAGE_BIT(PORT_UPDATE_VISIBLE), PORT_FIGURE_UPDATE_VISIBLE},
    {"vs", VIS_STAGE_BITS, PORT_FIGURE_UPDATE_VISIBLE},
    // task-6.92: superseded, without the update parts
    // {"pr", STAGE_BIT(PORT_UPDATE_PRERENDER), PORT_FIGURE_UPDATE_PRERENDER},
    // {"ot", STAGE_BIT(PORT_UPDATE_OTHER), PORT_FIGURE_UPDATE_OTHER}};
    {"pr", STAGE_BIT(PORT_UPDATE_PRERENDER) | STAGE_BIT(PORT_UPDATE_PRE_PED) | STAGE_BIT(PORT_UPDATE_PRE_VEHICLE) |
               STAGE_BIT(PORT_UPDATE_PRE_AFTER),
     PORT_FIGURE_UPDATE_PRERENDER},
    // Paths nest in several stages; other holds them
    {"ot", STAGE_BIT(PORT_UPDATE_OTHER) | STAGE_BIT(PORT_UPDATE_PATHS) | STAGE_BIT(PORT_UPDATE_GAME_MISC) |
               STAGE_BIT(PORT_UPDATE_ZONES) | STAGE_BIT(PORT_UPDATE_REPLAY) | STAGE_BIT(PORT_UPDATE_PICKUPS) |
               STAGE_BIT(PORT_UPDATE_OBJECT_MANAGERS),
     PORT_FIGURE_UPDATE_OTHER}};
const int STAGE_GROUP_COUNT = sizeof(STAGE_GROUPS) / sizeof(STAGE_GROUPS[0]);

#if 0  // task-8.10: superseded by ReportUpdate
const int STAGE_GROUP_COLUMNS = 6;

void ShowUpdate(const Totals &t)
{
    char text[160];
    size_t used = 0;
    for (int i = 0; i < STAGE_GROUP_COUNT && used < sizeof(text); i++) {
        unsigned long long ticks = 0;
        for (int stage = 0; stage < PORT_UPDATE_STAGES; stage++)
            if (STAGE_GROUPS[i].mask & STAGE_BIT(stage))
                ticks += t.updateStage[stage];
        unsigned long us = PerFrameUs(t, ticks);
        // Tenths of a millisecond, rounded; whole above ten
        unsigned long tenths = (us + 50) / 100;
        bool last = i == STAGE_GROUP_COUNT - 1;
        const char *separator = last ? "" : i % STAGE_GROUP_COLUMNS == STAGE_GROUP_COLUMNS - 1 ? "\n" : " ";
        if (tenths >= 100)
            used += snprintf(text + used, sizeof(text) - used, "%s%lu%s", STAGE_GROUPS[i].label, (tenths + 5) / 10,
                             separator);
        else
            used += snprintf(text + used, sizeof(text) - used, "%s%lu.%lu%s", STAGE_GROUPS[i].label, tenths / 10,
                             tenths % 10, separator);
    }
    PortDiagScreenUpdateSplit(text);
}
#endif

// task-6.81: a stage's ticks, its timed collision calls included
// - collision stages give 0: the stage they left has them
unsigned long long StageTicks(const Totals &t, int stage)
{
#ifdef GTASA_3DS_COLL_PARTS
    if (stage >= PORT_UPDATE_COLL_FIRST)
        return 0;
    return t.updateStage[stage] + t.collTaken[stage];
#else
    return t.updateStage[stage];
#endif
}

// task-8.10: groups, entities and collisions, per frame
// - a group's capacity is the update time
void ReportUpdate(const Totals &t)
{
    long long update = (long long)PerFrameUs(t, t.update);
    for (int i = 0; i < STAGE_GROUP_COUNT; i++) {
        unsigned long long ticks = 0;
        // task-6.88: superseded, collision stages have no bit
        // for (int stage = 0; stage < PORT_UPDATE_STAGES; stage++)
        // task-6.95: superseded, 64 stages at most
        // for (int stage = 0; stage < STAGE_MASKED; stage++)
        //     if (STAGE_GROUPS[i].mask & STAGE_BIT(stage))
        for (int stage = 0; stage < STAGE_MASKED; stage++)
            if (STAGE_GROUPS[i].mask & STAGE_BIT(StageBit(stage)))
                // task-6.81: superseded, before the collision parts
                // ticks += t.updateStage[stage];
                ticks += StageTicks(t, stage);
        PortDiagScreenFigure(STAGE_GROUPS[i].figure, PerFrameUs(t, ticks), update);
    }
    PortDiagScreenFigure(PORT_FIGURE_PEDS, PerFrame(t, t.updateCalls[PORT_UPDATE_CONTROL_PED]), 0);
    PortDiagScreenFigure(PORT_FIGURE_VEHICLES, PerFrame(t, t.updateCalls[PORT_UPDATE_CONTROL_VEHICLE]), 0);
    PortDiagScreenFigure(PORT_FIGURE_OBJECTS, PerFrame(t, t.updateCalls[PORT_UPDATE_CONTROL_OBJECT]), 0);
    PortDiagScreenFigure(PORT_FIGURE_COLLISIONS, PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_COLLISION_FIRST]), 0);
    PortDiagScreenFigure(PORT_FIGURE_COLLISION_REPEATS, PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_COLLISION_REPEAT]),
                         0);
    PortDiagScreenFigure(PORT_FIGURE_COLLISION_STUCK, PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_COLLISION_STUCK]), 0);
}

// task-8.8: log names of the stages, in enum order
const char *const STAGE_NAMES[PORT_UPDATE_STAGES] = {"other", "stream", "script", "pop",  "cars",  "events", "anim", "ctlPed",
                                              "ctlVeh", "ctlObj", "objLogic", "coll", "shift", "afterCol", "world",
                                              "cam",   "fx",     "fxMisc", "plants", "shadows", "water", "audio", "vis", "pre",
                                              "prep",  "occluders", "near", "far", "decide", "screen", "occluded", "add",
                                              "request", "create", "lod", "empty", "occArea", "occCorners",
                                              // task-6.92: the update parts
                                              "pedAi", "pedScan", "pedPhys", "vehAi", "vehPhys", "paths", "audEnt",
                                              "audTracks", "audSounds", "prePed", "preVeh", "preAfter", "shPerm",
                                              "shStencil", "shReal", "gameMisc", "zones", "replay", "pickups",
                                              "objMgrs",
                                              // task-6.95: inside the sound manager
                                              "sndHwRead", "sndParams", "sndVolume", "sndPriority", "sndChannels",
                                              "sndHw", "sndPos", "sndEntity", "sndInsert", "sndHwSync", "sndHwChan",
                                              "sndHwBank", "sndPlay", "sndStop", "sndHwCommit", "sndHwRescale",
                                              // task-6.104: inside the real-time shadow
                                              "shSync", "shDraw", "shResample", "shBlur", "shGradient"
#ifdef GTASA_3DS_COLL_PARTS
                                              , "collPed", "collVeh", "collObj", "collTest", "queryPed", "queryVeh",
                                              "queryCam", "queryAudio", "queryOther", "walk", "bound", "entity",
                                              "model", "select", "planes", "cull", "sphere", "box", "triangle", "line", "response",
                                              "relink", "lineTest", "linePrims", "store", "collEmpty"
#endif
};

// task-6.52: ticks one side of a switch pair costs
// - the empty part's ticks per entry; else one read
unsigned long long VisSwitchTicks(const Totals &t)
{
    unsigned calls = t.updateCalls[PORT_UPDATE_VIS_EMPTY];
    return calls ? t.updateStage[PORT_UPDATE_VIS_EMPTY] / calls : tickCost;
}

// task-6.52: a stage's ticks less its switch costs
// - one side per entry into it or a stage inside
unsigned long long VisTicks(const Totals &t, int stage)
{
    unsigned long long costs = (unsigned long long)(t.updateCalls[stage] + t.visNested[stage]) * VisSwitchTicks(t);
    return t.updateStage[stage] > costs ? t.updateStage[stage] - costs : 0;
}

// task-6.52: render-list parts, microseconds per frame
// - sampled parts scaled by visits over timed entries
// - near and far take the untimed decisions' share
// - visits per frame after each sampled part
// task-8.21: a label makes it a snap line
void WriteVisLog(const Totals &t, const char *label = NULL)
{
    // task-6.74: superseded, without the occlusion parts
    // static const int SAMPLED[] = {PORT_UPDATE_VIS_DECIDE, PORT_UPDATE_VIS_SCREEN, PORT_UPDATE_VIS_OCCLUDED,
    //                               PORT_UPDATE_VIS_ADD, PORT_UPDATE_VIS_REQUEST};
    static const int SAMPLED[] = {PORT_UPDATE_VIS_DECIDE,      PORT_UPDATE_VIS_SCREEN,  PORT_UPDATE_VIS_OCCLUDED,
                                  PORT_UPDATE_VIS_OCC_AREA,    PORT_UPDATE_VIS_OCC_CORNERS, PORT_UPDATE_VIS_ADD,
                                  PORT_UPDATE_VIS_REQUEST};
    const int sampledCount = sizeof(SAMPLED) / sizeof(SAMPLED[0]);
    unsigned long long estimate[sampledCount];
    unsigned long long untimed = 0;
    for (int i = 0; i < sampledCount; i++) {
        int stage = SAMPLED[i];
        unsigned long long timed = VisTicks(t, stage);
        unsigned calls = t.updateCalls[stage];
        estimate[i] = calls ? timed * t.visVisits[stage] / calls : 0;
        untimed += estimate[i] > timed ? estimate[i] - timed : 0;
    }
    unsigned long long nearDecisions = t.updateCounts[PORT_UPDATE_COUNT_VIS_DECISIONS];
    unsigned long long decisions = nearDecisions + t.updateCounts[PORT_UPDATE_COUNT_VIS_LOD_DECISIONS];
    unsigned long long nearShare = decisions ? untimed * nearDecisions / decisions : 0;
    unsigned long long nearTicks = VisTicks(t, PORT_UPDATE_VIS_SECTORS);
    unsigned long long farTicks = VisTicks(t, PORT_UPDATE_VIS_LOD_SECTORS);
    nearTicks = nearTicks > nearShare ? nearTicks - nearShare : 0;
    farTicks = farTicks > untimed - nearShare ? farTicks - (untimed - nearShare) : 0;
    // task-8.21: superseded, room for the label
    // char detail[400];
    // int used = snprintf(detail, sizeof(detail),
    char detail[440];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used,
                        "n=%u rest=%lu prep=%lu occluders=%lu near=%lu far=%lu lod=%lu create=%lu/%lu", t.frames,
                        PerFrameUs(t, VisTicks(t, PORT_UPDATE_VISIBLE)), PerFrameUs(t, VisTicks(t, PORT_UPDATE_VIS_PREP)),
                        PerFrameUs(t, VisTicks(t, PORT_UPDATE_VIS_OCCLUDERS)), PerFrameUs(t, nearTicks),
                        PerFrameUs(t, farTicks), PerFrameUs(t, VisTicks(t, PORT_UPDATE_VIS_LOD)),
                        PerFrameUs(t, VisTicks(t, PORT_UPDATE_VIS_CREATE)),
                        PerFrame(t, t.updateCalls[PORT_UPDATE_VIS_CREATE]));
    for (int i = 0; i < sampledCount && used > 0 && (size_t)used < sizeof(detail); i++)
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu", STAGE_NAMES[SAMPLED[i]],
                         PerFrameUs(t, estimate[i]), PerFrame(t, t.visVisits[SAMPLED[i]]));
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used,
                 // task-6.75: superseded, without the view counts
                 // " sectors=%lu/%lu nodes=%lu/%lu decisions=%lu/%lu lodList=%lu timed=%lu every=%u switch=%luns",
                 " sectors=%lu/%lu nodes=%lu/%lu decisions=%lu/%lu lodList=%lu timed=%lu every=%u switch=%luns "
                 "viewSame=%u viewReused=%u",
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_VIS_SECTORS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_VIS_LOD_SECTORS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_VIS_NODES]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_VIS_LOD_NODES]), PerFrame(t, nearDecisions),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_VIS_LOD_DECISIONS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_VIS_LOD_LIST]),
#ifdef GTASA_3DS_VIS_PARTS
                 PerFrame(t, t.updateCalls[PORT_UPDATE_VIS_DECIDE]), VIS_SAMPLE_EVERY,
#else
                 PerFrame(t, t.updateCalls[PORT_UPDATE_VIS_DECIDE]), 0u,
#endif
                 (unsigned long)(VisSwitchTicks(t) * 1000000000ULL / SYSCLOCK_ARM11),
                 t.updateCounts[PORT_UPDATE_COUNT_VIS_VIEW_SAME], t.updateCounts[PORT_UPDATE_COUNT_VIS_VIEW_REUSED]);
    PortDiagReport(label ? "counters vis snap" : "counters vis", detail);
}

#ifdef GTASA_3DS_COLL_PARTS
// task-6.81: ticks one side of a switch pair costs
// - the empty part's ticks per entry; else one read
unsigned long long CollSwitchTicks(const Totals &t)
{
    unsigned calls = t.updateCalls[PORT_UPDATE_COLL_EMPTY];
    return calls ? t.updateStage[PORT_UPDATE_COLL_EMPTY] / calls : tickCost;
}

// A stage's ticks less one side per entry into it or inside
unsigned long long CollTicks(const Totals &t, int stage)
{
    unsigned long long costs = (unsigned long long)(t.updateCalls[stage] + t.visNested[stage]) * CollSwitchTicks(t);
    return t.updateStage[stage] > costs ? t.updateStage[stage] - costs : 0;
}

unsigned long long Scale(unsigned long long value, unsigned long long all, unsigned long long timed)
{
    return timed ? value * all / timed : 0;
}

// A timed caller's inclusive ticks, less its switches
unsigned long long CallerTicks(const Totals &t, int c)
{
    unsigned long long costs = (unsigned long long)t.collSwitches[c] * CollSwitchTicks(t);
    return t.collInclusive[c] > costs ? t.collInclusive[c] - costs : 0;
}

// A part's ticks in a caller's timed calls, less its switches
unsigned long long PartTicks(const Totals &t, int c, int p)
{
    unsigned long long costs = (unsigned long long)t.collPartEntries[c][p] * CollSwitchTicks(t);
    return t.collPartTicks[c][p] > costs ? t.collPartTicks[c][p] - costs : 0;
}

// task-6.81: collision callers and parts, microseconds per frame
// - callers: timed inclusive time, scaled by calls over timed calls
// - parts: summed over callers, each scaled the same way
// - bound also by walk visits over timed visits; walk less that
// - store is timed at every call and not scaled
// - after each figure its calls or visits per frame
void WriteCollLog(const Totals &t, const char *label)
{
    const int walk = PORT_UPDATE_COLL_WALK - PORT_UPDATE_COLL_PARTS;
    const int bound = PORT_UPDATE_COLL_BOUND - PORT_UPDATE_COLL_PARTS;
    const int store = PORT_UPDATE_COLL_STORE - PORT_UPDATE_COLL_PARTS;
    unsigned long long caller[COLL_CALLERS];
    unsigned long long part[COLL_PART_STAGES] = {0};
    unsigned long long visits[COLL_PART_STAGES] = {0};
    unsigned long long tests[PORT_COLL_TESTS] = {0};
    unsigned long long passes = 0;
    unsigned long long timed = 0;
    // Callers' own code: passes, then queries and tests
    unsigned long long own[2] = {0, 0};
    // Per caller group: ped, vehicle, object and test, queries
    static unsigned long long group[4][COLL_PART_STAGES + 1];
    memset(group, 0, sizeof(group));
    for (int c = 0; c < COLL_CALLERS; c++) {
        unsigned calls = t.collCalls[c];
        unsigned callerTimed = t.collTimed[c];
        caller[c] = Scale(CallerTicks(t, c), calls, callerTimed);
        if (c + PORT_UPDATE_COLL_FIRST <= PORT_UPDATE_COLL_OBJECT)
            passes += caller[c];
        timed += callerTimed;
        // Bound visits not timed stay in the walk
        unsigned long long boundTimed = PartTicks(t, c, bound);
        unsigned long long boundAll = Scale(boundTimed, t.collPartVisits[c][bound], t.collPartEntries[c][bound]);
        unsigned long long inside = 0;
        for (int p = 0; p < COLL_PART_STAGES; p++) {
            unsigned long long ticks = PartTicks(t, c, p);
            if (p == bound)
                ticks = boundAll;
            else if (p == walk)
                ticks = ticks > boundAll - boundTimed ? ticks - (boundAll - boundTimed) : 0;
            part[p] += Scale(ticks, calls, callerTimed);
            visits[p] += Scale(t.collPartVisits[c][p], calls, callerTimed);
            if (p != store)
                inside += Scale(ticks, calls, callerTimed);
            group[c < 3 ? c : c == 3 ? 2 : 3][1 + p] += Scale(ticks, calls, callerTimed);
        }
        unsigned long long callerOwn = caller[c] > inside ? caller[c] - inside : 0;
        own[c + PORT_UPDATE_COLL_FIRST <= PORT_UPDATE_COLL_OBJECT ? 0 : 1] += callerOwn;
        group[c < 3 ? c : c == 3 ? 2 : 3][0] += callerOwn;
        for (int i = 0; i < PORT_COLL_TESTS; i++)
            tests[i] += Scale(t.collTests[c][i], calls, callerTimed);
    }
    part[store] = CollTicks(t, PORT_UPDATE_COLL_STORE);
    visits[store] = t.updateCalls[PORT_UPDATE_COLL_STORE];
    unsigned long long coll = StageTicks(t, PORT_UPDATE_COLLISION);
    char detail[480];
    // task-8.21: snap copies carry the label
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u coll=%lu passes=%lu rest=%lu", t.frames,
                     PerFrameUs(t, coll), PerFrameUs(t, passes), PerFrameUs(t, coll > passes ? coll - passes : 0));
    for (int c = 0; c < COLL_CALLERS && used > 0 && (size_t)used < sizeof(detail); c++)
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu", STAGE_NAMES[PORT_UPDATE_COLL_FIRST + c],
                         PerFrameUs(t, caller[c]), PerFrame(t, t.collCalls[c]));
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used, " own=%lu/%lu timed=%lu every=%u switch=%luns",
                 PerFrameUs(t, own[0]), PerFrameUs(t, own[1]), (unsigned long)timed, COLL_SAMPLE_EVERY, (unsigned long)(CollSwitchTicks(t) * 1000000000ULL / SYSCLOCK_ARM11));
    PortDiagReport(label ? "counters coll snap" : "counters coll", detail);

    used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u", t.frames);
    for (int p = 0; p < COLL_PART_STAGES - 1 && used > 0 && (size_t)used < sizeof(detail); p++)
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu", STAGE_NAMES[PORT_UPDATE_COLL_PARTS + p],
                         PerFrameUs(t, part[p]), PerFrame(t, visits[p]));
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used,
                 " tests=%lu/%lu/%lu/%lu culls=%lu sections=%lu moved=%lu nodes=%lu models=%lu/%lu computed=%lu/%lu"
                 " plane=%lu apart=%lu/%lu grid=%lu mismatch=%u",
                 PerFrame(t, tests[PORT_COLL_TEST_SPHERE]), PerFrame(t, tests[PORT_COLL_TEST_BOX]),
                 PerFrame(t, tests[PORT_COLL_TEST_TRIANGLE]), PerFrame(t, tests[PORT_COLL_TEST_LINE]),
                 PerFrame(t, tests[PORT_COLL_TEST_SELECT]), PerFrame(t, tests[PORT_COLL_TEST_SECTION]),
                 PerFrame(t, tests[PORT_COLL_TEST_TRANSFORM]), PerFrame(t, t.collTally[PORT_COLL_TALLY_NODES]),
                 PerFrame(t, t.collTally[PORT_COLL_TALLY_MODELS]), PerFrame(t, t.collTally[PORT_COLL_TALLY_MODELS_NEAR]),
                 PerFrame(t, t.collTally[PORT_COLL_TALLY_PLANE_MODELS]),
                 PerFrame(t, t.collTally[PORT_COLL_TALLY_PLANE_TRIANGLES]),
                 PerFrame(t, t.collTally[PORT_COLL_TALLY_NEAR_PLANE]), PerFrame(t, t.collTally[PORT_COLL_TALLY_APART]),
                 PerFrame(t, t.collTally[PORT_COLL_TALLY_APART_GUARD]), PerFrame(t, t.collTally[PORT_COLL_TALLY_GRID_APART]),
                 t.collTally[PORT_COLL_TALLY_MISMATCH]);
    PortDiagReport(label ? "counters coll parts snap" : "counters coll parts", detail);

    // Own code, then each part but the empty one, per group
    static const char *const GROUPS[4] = {"ped", "veh", "obj", "query"};
    used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u", t.frames);
    for (int g = 0; g < 4 && used > 0 && (size_t)used < sizeof(detail); g++) {
        used += snprintf(detail + used, sizeof(detail) - used, " %s=", GROUPS[g]);
        for (int p = 0; p < COLL_PART_STAGES && used > 0 && (size_t)used < sizeof(detail); p++)
            used += snprintf(detail + used, sizeof(detail) - used, p ? "/%lu" : "%lu", PerFrameUs(t, group[g][p]));
    }
    PortDiagReport(label ? "counters coll callers snap" : "counters coll callers", detail);
}
#endif

#ifdef GTASA_3DS_UPDATE_PARTS
// task-6.92: update parts line, microseconds per frame
// - each part less its switch costs, then entries in tenths
// - its stage around it holds no part's time
// - then scripts run, commands, particle systems
// - a net line: the stages less switch costs, vis aside
void WriteUpdatePartsLog(const Totals &t, const char *label = NULL)
{
    char detail[560];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u", t.frames);
    // task-6.95: superseded, the sound parts have a line
    // for (int i = PORT_UPDATE_PART_FIRST; i < PORT_UPDATE_STAGES && used > 0 && (size_t)used < sizeof(detail); i++) {
    for (int i = PORT_UPDATE_PART_FIRST; i < PORT_UPDATE_SOUND_FIRST && used > 0 && (size_t)used < sizeof(detail); i++) {
        // Entries in tenths: path searches are rare
        unsigned long tenths = PerFrame(t, (unsigned long long)t.updateCalls[i] * 10);
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu.%lu", STAGE_NAMES[i],
                         PerFrameUs(t, VisTicks(t, i)), tenths / 10, tenths % 10);
    }
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used, " switch=%luns scripts=%lu commands=%lu fxSystems=%lu",
                 (unsigned long)(VisSwitchTicks(t) * 1000000000ULL / SYSCLOCK_ARM11),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SCRIPTS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SCRIPT_COMMANDS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_FX_SYSTEMS]));
    PortDiagReport(label ? "counters update parts snap" : "counters update parts", detail);
    // task-6.95: sound manager parts, as the parts
    // - then sounds in use, audible, on a channel, channels
    // - then channel starts and stops; counts in tenths
    used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u", t.frames);
    for (int i = PORT_UPDATE_SOUND_FIRST; i < PORT_UPDATE_SOUND_END && used > 0 && (size_t)used < sizeof(detail); i++) {
        unsigned long tenths = PerFrame(t, (unsigned long long)t.updateCalls[i] * 10);
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu.%lu", STAGE_NAMES[i],
                         PerFrameUs(t, VisTicks(t, i)), tenths / 10, tenths % 10);
    }
    static const int SOUND_COUNTS[] = {PORT_UPDATE_COUNT_SOUNDS_IN_USE, PORT_UPDATE_COUNT_SOUNDS_AUDIBLE,
                                       PORT_UPDATE_COUNT_SOUNDS_PHYSICAL, PORT_UPDATE_COUNT_SOUND_CHANNELS,
                                       PORT_UPDATE_COUNT_SOUND_PLAYS, PORT_UPDATE_COUNT_SOUND_STOPS};
    static const char *const SOUND_SEPARATORS[] = {" sounds=", "/", "/", "/", " plays=", " stops="};
    for (int i = 0; i < 6; i++) {
        used = (int)strlen(detail);
        if ((size_t)used >= sizeof(detail))
            break;
        unsigned long tenths = PerFrame(t, (unsigned long long)t.updateCounts[SOUND_COUNTS[i]] * 10);
        snprintf(detail + used, sizeof(detail) - used, "%s%lu.%lu", SOUND_SEPARATORS[i], tenths / 10, tenths % 10);
    }
    PortDiagReport(label ? "counters update sound snap" : "counters update sound", detail);
    // task-6.104: real-time shadow parts, as the parts
    used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u", t.frames);
    for (int i = PORT_UPDATE_SHADOW_FIRST; i < PORT_UPDATE_EXTRA_END && used > 0 && (size_t)used < sizeof(detail); i++) {
        unsigned long tenths = PerFrame(t, (unsigned long long)t.updateCalls[i] * 10);
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu.%lu", STAGE_NAMES[i],
                         PerFrameUs(t, VisTicks(t, i)), tenths / 10, tenths % 10);
    }
    used = (int)strlen(detail);
    if ((size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used, " sync=%lu/%lu/%lu/%lu drawAfterBegin=%lu",
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SYNC_ROOTS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SYNC_FRAMES]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SYNC_LTMS]),
                 PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SYNC_OBJECTS]),
                 PerFrameUs(t, t.updateCounts[PORT_UPDATE_COUNT_SHADOW_DRAW_TICKS]));
    // Roots/frames/LTMs by kind
    static const char *const SYNC_KINDS[] = {"skin", "clump", "atomic", "none"};
    for (int kind = 0; kind < 4; kind++) {
        used = (int)strlen(detail);
        const unsigned *c = &t.updateCounts[PORT_UPDATE_COUNT_SYNC_KIND_FIRST + kind * 3];
        if ((size_t)used < sizeof(detail))
            snprintf(detail + used, sizeof(detail) - used, " %s=%lu/%lu/%lu", SYNC_KINDS[kind], PerFrame(t, c[0]),
                     PerFrame(t, c[1]), PerFrame(t, c[2]));
    }
    // task-6.109: ped roots taken before the sync
    used = (int)strlen(detail);
    if ((size_t)used < sizeof(detail)) {
        unsigned long tenths = PerFrame(t, (unsigned long long)t.updateCounts[PORT_UPDATE_COUNT_SYNC_PEDS] * 10);
        snprintf(detail + used, sizeof(detail) - used, " peds=%lu.%lu", tenths / 10, tenths % 10);
    }
    PortDiagReport(label ? "counters update shadow snap" : "counters update shadow", detail);
    // The stages less their switch costs, as the parts
    used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u", t.frames);
    for (int i = 0; i < PORT_UPDATE_VIS_FIRST && used > 0 && (size_t)used < sizeof(detail); i++)
        if (i != PORT_UPDATE_VISIBLE)
            used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu", STAGE_NAMES[i], PerFrameUs(t, VisTicks(t, i)));
    PortDiagReport(label ? "counters update net snap" : "counters update net", detail);
}
#endif

// task-8.8: second log line, microseconds per frame
// - sum is the named stages; other is the rest of update
// - ovh is the stage tick reads at the measured cost of one read
// task-8.21: a label makes snap lines of all three
#ifdef GTASA_3DS_COLL_AB
// task-6.81: per-frame means, new code then old
void WriteAbLog(const Totals &t, const char *label)
{
    unsigned long us[2][3];
    unsigned long calls[2];
    for (int i = 0; i < 2; i++) {
        unsigned frames = t.abFrames[i] ? t.abFrames[i] : 1;
        us[i][0] = (unsigned long)(TicksToUs(t.abColl[i]) / frames);
        us[i][1] = (unsigned long)(TicksToUs(t.abVis[i]) / frames);
        us[i][2] = (unsigned long)(TicksToUs(t.abUpdate[i]) / frames);
        calls[i] = (unsigned long)(t.abCalls[i] * 10 / frames);
    }
    char detail[360];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    snprintf(detail + used, sizeof(detail) - used,
             "n=%u/%u coll=%lu/%lu vis=%lu/%lu update=%lu/%lu calls=%lu.%lu/%lu.%lu", t.abFrames[0], t.abFrames[1],
             us[0][0], us[1][0], us[0][1], us[1][1], us[0][2], us[1][2], calls[0] / 10, calls[0] % 10, calls[1] / 10,
             calls[1] % 10);
#ifdef GTASA_3DS_COLL_PARTS
    // task-6.88: and the world queries
    // task-6.89: and walk, bound, select, model by half
    unsigned long long partUs[2][4] = {{0}};
    unsigned long long sw = CollSwitchTicks(t);
    for (int h = 0; h < 2; h++) {
        unsigned frames = t.abFrames[h] ? t.abFrames[h] : 1;
        unsigned long long partTicks[4] = {0};
        for (int c = 0; c < COLL_CALLERS; c++) {
            unsigned cCalls = t.abPartCalls[h][c];
            unsigned cTimed = t.abPartTimed[h][c];
            unsigned long long raw[4];
            for (int k = 0; k < 4; k++) {
                unsigned long long costs = (unsigned long long)t.abPartEntries[h][c][k] * sw;
                raw[k] = t.abPartTicks[h][c][k] > costs ? t.abPartTicks[h][c][k] - costs : 0;
            }
            unsigned long long boundTimed = raw[1];
            unsigned long long boundAll = Scale(boundTimed, t.abPartVisits[h][c][1], t.abPartEntries[h][c][1]);
            raw[1] = boundAll;
            raw[0] = raw[0] > boundAll - boundTimed ? raw[0] - (boundAll - boundTimed) : 0;
            for (int k = 0; k < 4; k++)
                partTicks[k] += Scale(raw[k], cCalls, cTimed);
        }
        for (int k = 0; k < 4; k++)
            partUs[h][k] = TicksToUs(partTicks[k]) / frames;
    }
    used = (int)strlen(detail);
    snprintf(detail + used, sizeof(detail) - used,
             " lines=%lu/%lu walk=%lu/%lu bound=%lu/%lu select=%lu/%lu model=%lu/%lu",
             (unsigned long)(TicksToUs(t.abLines[0]) / (t.abFrames[0] ? t.abFrames[0] : 1)),
             (unsigned long)(TicksToUs(t.abLines[1]) / (t.abFrames[1] ? t.abFrames[1] : 1)),
             (unsigned long)partUs[0][0], (unsigned long)partUs[1][0], (unsigned long)partUs[0][1],
             (unsigned long)partUs[1][1], (unsigned long)partUs[0][2], (unsigned long)partUs[1][2],
             (unsigned long)partUs[0][3], (unsigned long)partUs[1][3]);
#endif
    PortDiagReport(label ? "counters coll ab snap" : "counters coll ab", detail);
}
#endif

void WriteUpdateLog(const Totals &t, const char *label = NULL)
{
    unsigned long long named = 0;
    for (int i = PORT_UPDATE_OTHER + 1; i < PORT_UPDATE_STAGES; i++)
        // task-6.81: superseded, before the collision parts
        // named += t.updateStage[i];
        named += StageTicks(t, i);
    // task-8.21: superseded, room for the label
    // char detail[340];
    // int used = snprintf(detail, sizeof(detail), "n=%u update=%lu sum=%lu", t.frames, PerFrameUs(t, t.update),
    //                     PerFrameUs(t, named));
    char detail[380];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u update=%lu sum=%lu", t.frames, PerFrameUs(t, t.update),
                     PerFrameUs(t, named));
    // task-6.52: superseded, before the vis parts
    // for (int i = 0; i < PORT_UPDATE_STAGES && used > 0 && (size_t)used < sizeof(detail); i++)
    //     used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu", STAGE_NAMES[i], PerFrameUs(t, t.updateStage[i]));
    // vis sums its parts; they have their own line
    for (int i = 0; i < PORT_UPDATE_VIS_FIRST && used > 0 && (size_t)used < sizeof(detail); i++) {
        // task-6.81: superseded, before the collision parts
        // unsigned long long ticks = t.updateStage[i];
        // for (int part = PORT_UPDATE_VIS_FIRST; i == PORT_UPDATE_VISIBLE && part < PORT_UPDATE_STAGES; part++)
        //     ticks += t.updateStage[part];
        unsigned long long ticks = StageTicks(t, i);
        // task-6.92: superseded, update parts came after
        // for (int part = PORT_UPDATE_VIS_FIRST; i == PORT_UPDATE_VISIBLE && part < PORT_UPDATE_STAGES; part++)
        for (int part = PORT_UPDATE_VIS_FIRST; i == PORT_UPDATE_VISIBLE && part < PORT_UPDATE_PART_FIRST; part++)
            ticks += StageTicks(t, part);
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu", STAGE_NAMES[i], PerFrameUs(t, ticks));
    }
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used, " switches=%lu tick=%luns ovh=%lu", PerFrame(t, t.updateSwitches),
                 (unsigned long)(tickCost * 1000000000ULL / SYSCLOCK_ARM11),
                 PerFrameUs(t, t.updateSwitches * tickCost));
    PortDiagReport(label ? "counters update snap" : "counters update", detail);
    // Entries per frame: entities for the control stages
    // task-8.21: superseded, no label
    // snprintf(detail, sizeof(detail),
    size_t start = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    snprintf(detail + start, sizeof(detail) - start,
             "n=%u ctlPed=%lu ctlVeh=%lu ctlObj=%lu objLogic=%lu anim=%lu/%lu coll=%lu/%lu/%lu shift=%lu "
             "popCalls=%lu carCalls=%lu thrown=%u",
             t.frames, PerFrame(t, t.updateCalls[PORT_UPDATE_CONTROL_PED]),
             PerFrame(t, t.updateCalls[PORT_UPDATE_CONTROL_VEHICLE]), PerFrame(t, t.updateCalls[PORT_UPDATE_CONTROL_OBJECT]),
             PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_OBJECT_LOGIC]), PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_ANIM]),
             PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_ANIM_ACTIVE]), PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_COLLISION_FIRST]),
             PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_COLLISION_REPEAT]), PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_COLLISION_STUCK]),
             PerFrame(t, t.updateCounts[PORT_UPDATE_COUNT_SHIFT]), PerFrame(t, t.updateCalls[PORT_UPDATE_POPULATION]),
             PerFrame(t, t.updateCalls[PORT_UPDATE_CARS]), t.thrown);
    PortDiagReport(label ? "counters update counts snap" : "counters update counts", detail);
    WriteVisLog(t, label);
#ifdef GTASA_3DS_COLL_PARTS
    WriteCollLog(t, label);
    // task-6.88: world queries by caller
    PortCollLinesWrite(t.frames, label);
#endif
#ifdef GTASA_3DS_COLL_AB
    WriteAbLog(t, label);
#endif
#ifdef GTASA_3DS_UPDATE_PARTS
    WriteUpdatePartsLog(t, label);
#endif
}
#endif

#ifdef GTASA_3DS_RENDER_STAGES
// task-6.56: render line, microseconds per frame
// - sum: the named stages; other: the rest
// - ents: entities per frame by class; skins: skinned atomics
// - a label makes it a snap line
void WriteRenderLog(const Totals &t, const char *label = NULL)
{
    unsigned long long named = 0;
    for (int i = PORT_RENDER_OTHER + 1; i < PORT_RENDER_STAGES; i++)
        named += t.renderStage[i];
    char detail[420];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u render=%lu sum=%lu", t.frames,
                     PerFrameUs(t, t.render), PerFrameUs(t, named));
    // task-6.69: 2D stages on their own line
    // for (int i = 0; i < PORT_RENDER_STAGES && used > 0 && (size_t)used < sizeof(detail); i++)
    for (int i = 0; i <= PORT_RENDER_END && used > 0 && (size_t)used < sizeof(detail); i++)
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu", RENDER_STAGE_NAMES[i],
                         PerFrameUs(t, t.renderStage[i]));
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used,
                 " switches=%lu tick=%luns ovh=%lu ents=%lu/%lu/%lu/%lu skins=%lu", PerFrame(t, t.renderSwitches),
                 (unsigned long)(tickCost * 1000000000ULL / SYSCLOCK_ARM11), PerFrameUs(t, t.renderSwitches * tickCost),
                 PerFrame(t, t.renderCalls[PORT_RENDER_DETAIL]),
                 PerFrame(t, t.renderCalls[PORT_RENDER_FAR]), PerFrame(t, t.renderCalls[PORT_RENDER_VEHICLES]),
                 PerFrame(t, t.renderCalls[PORT_RENDER_CHARACTERS]), PerFrame(t, t.renderCalls[PORT_RENDER_SKIN]));
    PortDiagReport(label ? "counters render snap" : "counters render", detail);
    // task-6.69: 2D stages, us per frame
    // - exclusive like the rest; in sum above
    // - draws, tris: Im2D submissions and triangles per frame
    // - @stage=us/draws: Im2D time inside that stage
    used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u draws=%lu tris=%lu", t.frames,
                     PerFrame(t, t.renderCalls[PORT_RENDER_IM2D]), PerFrame(t, t.im2dTriangles));
    for (int i = PORT_RENDER_END + 1; i < PORT_RENDER_STAGES && used > 0 && (size_t)used < sizeof(detail); i++)
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu", RENDER_STAGE_NAMES[i],
                         PerFrameUs(t, t.renderStage[i]));
    for (int i = 0; i < PORT_RENDER_STAGES && used > 0 && (size_t)used < sizeof(detail); i++)
        if (t.im2dInCalls[i])
            used += snprintf(detail + used, sizeof(detail) - used, " @%s=%lu/%lu", RENDER_STAGE_NAMES[i],
                             PerFrameUs(t, t.im2dIn[i]), PerFrame(t, t.im2dInCalls[i]));
    PortDiagReport(label ? "counters render 2d snap" : "counters render 2d", detail);
}
#endif

// task-6.113: the GSP's log, false on a failure
// - an emulator without the call reads zeros
// - a failure stops the reads for the session
bool ReadPerfLog(GSPGPU_PerfLog *log, Result result)
{
    if (R_SUCCEEDED(result)) {
        // An unimplemented call leaves these words
        memset(getThreadCommandBuffer() + 2, 0, sizeof(*log));
        result = GSPGPU_GetPerfLog(log);
    }
    if (R_SUCCEEDED(result))
        return true;
    gpuPartsFailed = true;
    char detail[64];
    snprintf(detail, sizeof(detail), "gpu parts: perf log failed 0x%08lx", (unsigned long)(u32)result);
    PortDiagEvent("counters", detail);
    return false;
}

// task-6.113: on at the first frame begin, then counted
// - after C3D_FrameBegin's wait the GPU is idle
// - the log is cleared to zero when turned on
void GpuPartsFrame()
{
    if (gpuPartsOn) {
        gpuPartPending++;
        return;
    }
    gpuPartsOn = true;
    GSPGPU_PerfLog log;
    if (!ReadPerfLog(&log, GSPGPU_SetPerfLogMode(true)))
        return;
    for (int i = 0; i < GPU_PARTS; i++)
        gpuPartLast[i] = log.entries[GPU_PART_EVENTS[i]].totalDurationUs;
    gpuPartRead = svcGetSystemTick();
}

// task-6.113: GPU operation times since the last read
// - read as windows close: one request a second
// - a reset log or no command list: not counted
// - an operation running now counts at the next read
void TakeGpuParts(Totals &into)
{
    if (!gpuPartsOn || gpuPartsFailed)
        return;
    GSPGPU_PerfLog log;
    if (!ReadPerfLog(&log, 0))
        return;
    unsigned long long now = svcGetSystemTick();
    unsigned long long limit = TicksToUs(now - gpuPartRead) + GPU_PART_SLACK_US;
    u32 delta[GPU_PARTS];
    bool valid = true;
    for (int i = 0; i < GPU_PARTS; i++) {
        u32 total = log.entries[GPU_PART_EVENTS[i]].totalDurationUs;
        delta[i] = total - gpuPartLast[i];
        gpuPartLast[i] = total;
        valid = valid && delta[i] <= limit;
    }
    gpuPartRead = now;
    if (valid && delta[GPU_LIST]) {
        into.gpuPartFrames = gpuPartPending;
        for (int i = 0; i < GPU_PARTS; i++)
            into.gpuPartUs[i] = delta[i];
    }
    gpuPartPending = 0;
}

// task-7.13: snap line, then restart the snap
void Snap(const char *label)
{
    Totals stream;
    memset(&stream, 0, sizeof(stream));
    stream.streamReads = __sync_lock_test_and_set(&streamReads, 0);
    stream.streamKiB = __sync_lock_test_and_set(&streamKiB, 0);
    stream.streamUs = __sync_lock_test_and_set(&streamUs, 0);
    stream.logLines = __sync_lock_test_and_set(&logLines, 0);
    stream.logUs = __sync_lock_test_and_set(&logUs, 0);
    TakeGpuParts(stream);
    Add(screen, stream);
    Add(logged, stream);
    Add(snapped, stream);
    if (strcmp(label, "-") != 0) {
        SampleMemory();
        // task-63: superseded, without tail histogram
        // WriteLog(snapped, label);
        WriteLog(snapped, &snappedTail, label);
#ifdef GTASA_3DS_UPDATE_STAGES
        // task-6.52: stage lines for the snap too
        // task-8.21: superseded, unlabelled
        // WriteUpdateLog(snapped);
        WriteUpdateLog(snapped, label);
#endif
#ifdef GTASA_3DS_RENDER_STAGES
        WriteRenderLog(snapped, label);
#endif
    }
    // task-6.119: the fill's snap window restarts
    if (strcmp(label, "-") == 0) {
        PortFxFillWindow(NULL, true);
        // task-6.130: restart the class snap too
        PortFxClassWindow(NULL, true);
    }
    memset(&snapped, 0, sizeof(snapped));
    memset(&snappedLists, 0, sizeof(snappedLists));
    PortFrameTailReset(&snappedTail);
#ifdef GTASA_3DS_COLL_PARTS
    PortCollLinesSnap();
#endif
}

// Close the interval: screen each, log every fifth
void EndInterval(unsigned long long now)
{
    Totals stream;
    memset(&stream, 0, sizeof(stream));
    stream.streamReads = __sync_lock_test_and_set(&streamReads, 0);
    stream.streamKiB = __sync_lock_test_and_set(&streamKiB, 0);
    stream.streamUs = __sync_lock_test_and_set(&streamUs, 0);
    stream.logLines = __sync_lock_test_and_set(&logLines, 0);
    stream.logUs = __sync_lock_test_and_set(&logUs, 0);
    stream.logMaxUs = __sync_lock_test_and_set(&logMaxUs, 0);
    TakeGpuParts(stream);
    Add(screen, stream);
    Add(logged, stream);
    Add(snapped, stream);
    SampleMemory();
    // task-8.10: superseded text block
    // ShowScreen(screen);
    ReportFigures(screen);
    memset(&longest, 0, sizeof(longest));
    // task-8.10: superseded by ReportUpdate
    // #ifdef GTASA_3DS_UPDATE_STAGES
    //     ShowUpdate(screen);
    // #endif
#ifdef GTASA_3DS_UPDATE_STAGES
    ReportUpdate(screen);
#endif
    // task-8.10: streaming figures of the second
    ReportStream((long long)TicksToUs(screen.frame));
    // task-8.9: per-thread busy times, own block
    PortThreadsInterval(now - intervalStart, (intervals + 1) % LOG_INTERVALS == 0);
    memset(&screen, 0, sizeof(screen));
    intervalStart = now;
    if (++intervals % LOG_INTERVALS)
        return;
    // task-63: superseded, without tail histogram
    // WriteLog(logged);
    WriteLog(logged, &loggedTail);
#ifdef GTASA_3DS_UPDATE_STAGES
    WriteUpdateLog(logged);
#endif
#ifdef GTASA_3DS_RENDER_STAGES
    WriteRenderLog(logged);
#endif
    memset(&logged, 0, sizeof(logged));
    memset(&loggedLists, 0, sizeof(loggedLists));
    PortFrameTailReset(&loggedTail);
    // task-6.34: streaming lines with the counters
    WriteStreamLog();
    // task-7.6: bounded audio mixer and stream counters
    PortAudioStatsReport();
}

}  // namespace

void PortGpuFlush(const void *data, size_t bytes)
{
    if (!data || !bytes)
        return;
    unsigned long long start = Tick();
    GSPGPU_FlushDataCache(data, bytes);
    sample.totals.cost[PORT_COST_FLUSH] += Tick() - start;
    sample.totals.flushes++;
}

void PortGpuFrameFlush()
{
    if (explicitFlush)
        return;
    unsigned long long start = Tick();
    FlushLinearHeap();
    sample.totals.cost[PORT_COST_BLANKET] += Tick() - start;
}

unsigned long long PortCountersNow()
{
    return Tick();
}

void PortCountersAdd(PortCost cost, unsigned long long start)
{
    sample.totals.cost[cost] += Tick() - start;
}

void PortCountersFrameStart()
{
    if (!tickCost)
        Calibrate();
    memset(&sample, 0, sizeof(sample));
#ifdef GTASA_3DS_COLL_AB
    // task-6.81: old and new code take turns
    // task-6.88: superseded, halves by a pseudo-random bit
    // - work every second or fourth frame splits evenly
    // portCollAbOff = !portCollAbOff;
    static unsigned abBits = 0xace1u;
    abBits = (abBits >> 1) ^ (-(abBits & 1u) & 0xb400u);
    portCollAbOff = (abBits & 1u) != 0;
#endif
#ifdef GTASA_3DS_COLL_PARTS
    // task-6.81: tallies count from the frame start
    memset(portCollTally, 0, sizeof(portCollTally));
#endif
    sample.totals.cost[PORT_COST_DIAGNOSTICS] = pendingDiagnostics;
    sample.totals.self = pendingDiagnostics;
    // task-6.29: superseded, carried only the counters' share
    // sample.carried = pendingDiagnostics;
    sample.carried = pendingCarried;
    pendingDiagnostics = 0;
    pendingCarried = 0;
    // task-6.34: streaming work of this frame
    StreamFrameStart();
    // Frame time includes it; rest absorbs it
    sample.start = Tick() - sample.carried;
    // task-8.8: stages count from the end of the carried time
    sample.updateCurrent = PORT_UPDATE_OTHER;
    sample.updateSince = sample.start + sample.carried;
    if (!intervalStart)
        intervalStart = sample.start;
}

void PortCountersFrameBegin(unsigned long long start, unsigned long long synced, unsigned long long begun,
                            float gpuDrawMs)
{
    if (!sample.began) {
        sample.totals.update = start - sample.start - sample.carried;
        // task-8.8: close the running stage
        sample.totals.updateStage[sample.updateCurrent] += start - sample.updateSince;
    }
    sample.began = true;
    sample.open = true;
    sample.begun = begun;
    // task-6.56: render stages count from here
    sample.renderCurrent = PORT_RENDER_OTHER;
    sample.renderBeforeIm2D = PORT_RENDER_OTHER;
    sample.renderSince = begun;
    sample.totals.sync += synced - start;
    sample.totals.gpuWait += begun - synced;
    // task-6.91: pacing and GPU waits per start-up stage
    PortStartupWaited(PORT_STARTUP_WAIT_PRESENT, begun - start);
    if (gpuDrawMs > 0.0f)
        sample.totals.gpuDrawUs += (unsigned long long)(gpuDrawMs * 1000.0f);
    // task-6.113: frames for the GSP's operation times
    GpuPartsFrame();
}

void PortCountersFramePresent(unsigned long long ending, unsigned long long ended, size_t commandBytes,
                              unsigned long long latchWait)
{
    if (sample.open) {
        sample.totals.render += ending - sample.begun;
        // task-6.56: close the running stage
        sample.totals.renderStage[sample.renderCurrent] += ending - sample.renderSince;
    }
    sample.open = false;
    // task-6.32: superseded, before the present wait
    // sample.totals.end += ended - ending;
    sample.totals.end += ended - ending - latchWait;
    sample.totals.sync += latchWait;
    PortStartupWaited(PORT_STARTUP_WAIT_LATCH, latchWait);
    sample.totals.commandBytes += commandBytes;
    if (commandBytes > sample.totals.commandPeak)
        sample.totals.commandPeak = commandBytes;
    sample.totals.presents++;
}

void PortCountersParts(unsigned parts, unsigned long long lead)
{
    sample.totals.parts += parts;
    sample.totals.partLead += lead;
}

void PortCountersPartTail(unsigned points)
{
    for (int i = 0; i < 3; i++)
        sample.totals.partTail[i] += (points >> i) & 1;
}

void PortCountersDraw(int primitive, unsigned indices, unsigned vertices, bool im2d)
{
    if (im2d)
        sample.totals.im2dDraws++;
    else
        sample.totals.worldDraws++;
    // task-6.35: superseded, triangles added directly
    // if (primitive == GPU_TRIANGLES)
    //     sample.totals.triangles += indices / 3;
    // else if (indices >= 3)
    //     sample.totals.triangles += indices - 2;
    unsigned triangles = primitive == GPU_TRIANGLES ? indices / 3 : indices >= 3 ? indices - 2 : 0;
    sample.totals.triangles += triangles;
    sample.totals.vertices += vertices;
    // task-6.35: world draws by entity class
    // task-6.46: superseded, Im2D primitives as triangles
    // if (im2d)
    //     return;
    if (im2d) {
        sample.totals.im2dTriangles += triangles;
        return;
    }
    sample.totals.classDraws[currentEntity.entityClass]++;
    sample.totals.classTriangles[currentEntity.entityClass] += triangles;
    if (currentEntity.band) {
        sample.totals.bandDraws[currentEntity.band - 1]++;
        sample.totals.bandTriangles[currentEntity.band - 1] += triangles;
        sample.totals.partDraws[currentPart]++;
    }
    if (currentEntity.vehicle)
        vehicles[currentEntity.vehicle - 1].draws[currentPart]++;
    if (currentEntity.record >= 0)
        records[currentEntity.record].triangles += triangles;
    // task-6.53: rest class by the render stage running
    if (currentEntity.entityClass == PORT_ENTITY_REST) {
        sample.totals.restDraws[sample.renderCurrent]++;
        sample.totals.restTriangles[sample.renderCurrent] += triangles;
    }
    // task-6.71: list draws by class
    int listClass = ListClass();
    sample.totals.listDraws[listClass]++;
#ifdef GTASA_3DS_ENTITY_PARTS
    sample.totals.listVertices[listClass] += vertices;
    if (spanEntity)
        sample.totals.listTimedEntityDraws[spanClass]++;
#endif
}

bool PortCountersNodeBegin()
{
    sample.totals.nodes++;
    // task-6.70: nodes and timed nodes by class
    nodeClass = ListClass();
    sample.totals.listNodes[nodeClass]++;
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: a timed entity times all its nodes
    nodeSampled = ++nodeCalls % NODE_SAMPLE == 0;
    nodeTiming = nodeSampled || spanEntity;
    if (nodeSampled)
        sample.totals.timedNodes++;
    if (nodeTiming) {
        sample.totals.listTimedNodes[nodeClass]++;
        nodeTickReads = tickReads;
    }
#else
    nodeTiming = ++nodeCalls % NODE_SAMPLE == 0;
    if (nodeTiming) {
        sample.totals.timedNodes++;
        sample.totals.listTimedNodes[nodeClass]++;
        nodeTickReads = tickReads;
    }
#endif
    // task-6.70: sampled nodes carry inner timing
    wholeStart = wholeEnabled && !nodeTiming ? Tick() : 0;
    return nodeTiming;
}

// Inner tick reads leave the node total
void PortCountersNodeEnd(unsigned long long start)
{
    if (wholeStart) {
        unsigned long long ticks = Tick() - wholeStart;
        sample.totals.listWholeTicks[nodeClass] += ticks > tickCost ? ticks - tickCost : 0;
        sample.totals.listWholeNodes[nodeClass]++;
        wholeStart = 0;
    }
    if (!nodeTiming)
        return;
    unsigned long long ticks = Tick() - start;
    // Start and end reads count as one
    unsigned long long reads = (unsigned long long)(tickReads - nodeTickReads - 1) * tickCost;
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: global figures, regular sample only
    unsigned long long net = ticks > reads ? ticks - reads : 0;
    if (nodeSampled)
        sample.totals.stage[PORT_STAGE_NODE] += net;
    sample.totals.listStage[nodeClass][PORT_STAGE_NODE] += net;
    if (spanEntity) {
        sample.totals.listNodeTicks[spanClass] += net;
        sample.totals.listTimedEntityNodes[spanClass]++;
    }
    nodeSampled = false;
#else
    sample.totals.stage[PORT_STAGE_NODE] += ticks > reads ? ticks - reads : 0;
    sample.totals.listStage[nodeClass][PORT_STAGE_NODE] += ticks > reads ? ticks - reads : 0;
#endif
    nodeTiming = false;
}

bool PortCountersTiming()
{
    return nodeTiming;
}

void PortCountersSetWholeNodes(bool enabled)
{
    wholeEnabled = enabled;
}

// One tick read per stage leaves it
unsigned long long PortCountersStage(PortDrawStage stage, unsigned long long start)
{
    unsigned long long now = Tick();
    unsigned long long ticks = now - start;
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: global figures, regular sample only
    unsigned long long net = ticks > tickCost ? ticks - tickCost : 0;
    if (nodeSampled) {
        sample.totals.stage[stage] += net;
        if (stage == PORT_STAGE_SUBMIT)
            sample.totals.timedDraws++;
    }
    sample.totals.listStage[nodeClass][stage] += net;
    if (stage == PORT_STAGE_SUBMIT)
        sample.totals.listTimedDraws[nodeClass]++;
#else
    sample.totals.stage[stage] += ticks > tickCost ? ticks - tickCost : 0;
    sample.totals.listStage[nodeClass][stage] += ticks > tickCost ? ticks - tickCost : 0;
    if (stage == PORT_STAGE_SUBMIT) {
        sample.totals.timedDraws++;
        sample.totals.listTimedDraws[nodeClass]++;
    }
#endif
    return now;
}

void PortCountersChange(PortStateChange change)
{
    // task-6.70: by kind; task-6.71: by list class
    sample.totals.listChanges[ListClass()][change]++;
}

void PortCountersUniforms(unsigned registers)
{
    sample.totals.uniforms += registers;
    sample.totals.listUniforms[ListClass()] += registers;
}

// task-6.46: walk the draw's command headers
// - word 1 of each: count-1 in bits 20-27
// - odd extra parameter counts pad one word
void PortCountersDrawCommands(const uint32_t *commands, unsigned words)
{
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: entity-timed draws stay out
    if (!nodeSampled)
        return;
#endif
    unsigned position = 0;
    while (position + 1 < words) {
        unsigned extra = (commands[position + 1] >> 20) & 0xff;
        sample.totals.drawCommands++;
        sample.totals.drawRegisters += extra + 1;
        position += 2 + extra + (extra & 1);
    }
    sample.totals.drawWords += words;
}

void PortCountersDirectDraw()
{
    sample.totals.directDraws++;
}

bool PortVisibilityCounting()
{
    return true;
}

void PortVisibilityTest(bool begin)
{
    visibilityTest = begin;
    if (begin)
        sample.totals.visibility[VIS_CONSIDERED]++;
}

void PortVisibilityOnScreen(bool onScreen)
{
    if (!visibilityTest)
        return;
    sample.totals.visibility[VIS_TESTED]++;
    if (!onScreen)
        sample.totals.visibility[VIS_OFFSCREEN]++;
}

bool PortVisibilityOccluded()
{
    if (visibilityTest)
        sample.totals.visibility[VIS_OCCLUDED]++;
    return true;
}

void PortVisibilityOccluders(int active)
{
    sample.totals.visibility[VIS_OCCLUDERS] += (unsigned)active;
}

void PortVisibilitySmallCut()
{
    sample.totals.visibility[VIS_SMALL_CUT]++;
}

#ifdef GTASA_3DS_RENDER_STAGES
// task-6.56: an entity list or one of its class stages
static bool RenderListStage(int stage)
{
    return stage == PORT_RENDER_LISTS || stage == PORT_RENDER_ALPHA || stage == PORT_RENDER_DETAIL ||
           stage == PORT_RENDER_FAR || stage == PORT_RENDER_VEHICLES || stage == PORT_RENDER_CHARACTERS;
}

// task-6.56: stage of an entity class in the running list
static int RenderClassStage(int entityClass)
{
    static const int stages[PORT_ENTITY_CLASSES] = {PORT_RENDER_OTHER, PORT_RENDER_DETAIL, PORT_RENDER_FAR,
                                                    PORT_RENDER_VEHICLES, PORT_RENDER_CHARACTERS};
    int stage = stages[entityClass];
    // Alpha list: buildings stay alpha
    if (sample.renderList == PORT_RENDER_ALPHA && (stage == PORT_RENDER_DETAIL || stage == PORT_RENDER_FAR))
        stage = PORT_RENDER_ALPHA;
    return stage;
}

// task-6.56: entity lists switch stage on a class change
// - only in the lists' stages; elsewhere entities stay put
// - main list: no switch back; loop goes to last class
static void RenderEntityClass(int entityClass)
{
    int current = sample.renderCurrent;
    if (!sample.open || entityClass == PORT_ENTITY_REST || !RenderListStage(current))
        return;
    int stage = RenderClassStage(entityClass);
    // Entities per frame and class
    sample.totals.renderCalls[stage]++;
    if (stage != current)
        SwitchStage(sample.renderCurrent, sample.renderSince, sample.totals.renderStage,
                    sample.totals.renderSwitches, stage);
}

// task-6.56: switch back after nested or alpha-list entities
// - a driver returns to its vehicle's stage
// - an alpha-list entity returns to alpha
static void RenderEntityLeave(const PortEntityScope &outer)
{
    int current = sample.renderCurrent;
    if (!sample.open || !RenderListStage(current))
        return;
    int stage;
    if (outer.entity && outer.entityClass != PORT_ENTITY_REST)
        stage = RenderClassStage(outer.entityClass);
    else if (!outer.entity && sample.renderList == PORT_RENDER_ALPHA)
        stage = PORT_RENDER_ALPHA;
    else
        return;
    if (stage != current)
        SwitchStage(sample.renderCurrent, sample.renderSince, sample.totals.renderStage,
                    sample.totals.renderSwitches, stage);
}
#endif

// Nested calls for one entity keep one record
PortEntityScope PortVisibilityEnter(const void *entity, const void *lod, PortEntityClass entityClass, float pixels)
{
    PortEntityScope outer = currentEntity;
    if (entity == currentEntity.entity)
        return outer;
    unsigned slot = RecordSlot(entity);
    int record = recordSlots[slot] ? recordSlots[slot] - 1 : -1;
    if (record >= 0)
        sample.totals.visibility[VIS_REPEATS]++;
    else if (recordCount < MAX_RECORDS) {
        record = recordCount++;
        recordSlots[slot] = (unsigned short)(record + 1);
        Record &added = records[record];
        added.entity = entity;
        added.lod = lod;
        added.triangles = 0;
        added.parent = false;
        added.band = 0;
        added.vehicle = 0;
        sample.totals.visibility[VIS_SUBMITTED]++;
        if (pixels < GTASA_3DS_SMALL_PIXELS)
            sample.totals.visibility[VIS_SMALL]++;
    }
    currentEntity.entity = entity;
    currentEntity.entityClass = entityClass;
    currentEntity.record = record;
#ifdef GTASA_3DS_RENDER_STAGES
    RenderEntityClass(entityClass);
#endif
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: list map models, one in four timed
    int listClass = ListClass();
    if (listClass == PORT_ENTITY_DETAIL || listClass == PORT_ENTITY_FAR) {
        sample.totals.listEntities[listClass]++;
        if (!spanEntity && ++entityCalls % ENTITY_SAMPLE == 0) {
            spanEntity = entity;
            spanClass = listClass;
            spanReads = tickReads;
            spanStart = Tick();
        }
    }
#endif
    return outer;
}

void PortVisibilityLeave(PortEntityScope outer)
{
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: the timed entity ends, before switching
    if (spanEntity && currentEntity.entity == spanEntity && outer.entity != spanEntity) {
        unsigned long long ticks = Tick() - spanStart;
        unsigned long long reads = (unsigned long long)(tickReads - spanReads - 1) * tickCost;
        sample.totals.listEntityTicks[spanClass] += ticks > reads ? ticks - reads : 0;
        sample.totals.listTimed[spanClass]++;
        spanEntity = NULL;
    }
#endif
#ifdef GTASA_3DS_RENDER_STAGES
    if (outer.entity != currentEntity.entity)
        RenderEntityLeave(outer);
#endif
    currentEntity = outer;
}

#ifdef GTASA_3DS_ENTITY_PARTS
// task-6.71: enter spans sampled, render spans
// - in a timed entity; camera spans always
unsigned long long PortVisibilitySpanBegin(int span)
{
    if (span == PORT_SPAN_ENTER && ++enterCalls % ENTER_SAMPLE)
        return 0;
    if (span == PORT_SPAN_RENDER && !spanEntity)
        return 0;
    if (span < 0 || span >= PORT_SPANS)
        return 0;
    spanBeginReads[span] = tickReads;
    return Tick();
}

void PortVisibilitySpanEnd(int span, unsigned long long start)
{
    if (!start || span < 0 || span >= PORT_SPANS)
        return;
    unsigned long long ticks = Tick() - start;
    unsigned long long reads = (unsigned long long)(tickReads - spanBeginReads[span] - 1) * tickCost;
    unsigned long long net = ticks > reads ? ticks - reads : 0;
    if (span == PORT_SPAN_ENTER) {
        sample.totals.enterTicks += net;
        sample.totals.enterTimed++;
    } else if (span == PORT_SPAN_RENDER) {
        if (spanEntity)
            sample.totals.listRenderTicks[spanClass] += net;
    } else {
        sample.totals.cameraTicks += net;
        sample.totals.cameraSpans++;
    }
}
#endif

// task-6.71: the nested scope check
bool PortVisibilityEntered(const void *entity)
{
    return entity && entity == currentEntity.entity;
}

void PortVisibilityCull(bool culled)
{
    if (culled)
        sample.totals.visibility[VIS_CULLED]++;
}

void PortVisibilityModelTriangles(int triangles)
{
    if (triangles > 0)
        sample.totals.classModelTriangles[currentEntity.entityClass] += (unsigned)triangles;
#ifdef GTASA_3DS_ENTITY_PARTS
    // task-6.71: list model triangles by class
    if (triangles > 0)
        sample.totals.listTriangles[ListClass()] += (unsigned)triangles;
#endif
    if (triangles > 0 && currentEntity.band)
        sample.totals.bandModelTriangles[currentEntity.band - 1] += (unsigned)triangles;
    // task-6.79: one call per atomic drawn
    if (currentEntity.band)
        sample.totals.partAtomics[currentPart]++;
    if (currentEntity.vehicle)
        vehicles[currentEntity.vehicle - 1].atomics[currentPart]++;
}

// task-6.79: superseded, with model and name
// void PortVisibilityVehicleDistance(float metres)
void PortVisibilityVehicleDistance(float metres, int model, const char *name)
{
    static const float edges[GTASA_3DS_VEHICLE_BANDS - 1] = {20.0f, 53.0f, 99.0f, 212.0f};
    int band = 0;
    while (band < GTASA_3DS_VEHICLE_BANDS - 1 && metres >= edges[band])
        band++;
    currentEntity.band = band + 1;
    int record = currentEntity.record;
    // task-6.79: a vehicle drawn again keeps its entry
    if (record >= 0)
        currentEntity.vehicle = records[record].vehicle;
    if (record < 0 || records[record].band)
        return;
    records[record].band = (unsigned char)(band + 1);
    sample.totals.bandVehicles[band]++;
    if (vehicleCount >= MAX_VEHICLES)
        return;
    VehicleRecord &added = vehicles[vehicleCount++];
    memset(&added, 0, sizeof(added));
    added.metres = metres;
    added.model = model;
    added.name = name;
    records[record].vehicle = (unsigned char)vehicleCount;
    currentEntity.vehicle = vehicleCount;
}

int PortVisibilityVehiclePart(int part)
{
    int outer = currentPart;
    currentPart = part >= 0 && part < PORT_VEHICLE_PARTS ? part : PORT_VEHICLE_OTHER;
    return outer;
}

// task-6.72: fold a changed sum into a window
static void FoldList(ListFold &fold, const u32 *sums)
{
    for (int k = 0; k < 2; k++) {
        if (fold.runs[k] && sums[k] == fold.last[k])
            continue;
        u32 sum = (fold.sum[k] ^ sums[k]) * 0x9E3779B1u;
        fold.sum[k] = sum ^ (sum >> 15);
        fold.last[k] = sums[k];
        fold.runs[k]++;
    }
}

void PortVisibilityRenderList(unsigned long mapSum, unsigned long restSum)
{
    u32 sums[2] = {(u32)mapSum, (u32)restSum};
    FoldList(loggedLists, sums);
    FoldList(snappedLists, sums);
}

// task-6.70: render part of a frame only
unsigned long long PortVisibilityVehicleSetupBegin(bool vehicle)
{
    return vehicle && sample.open ? Tick() : 0;
}

void PortVisibilityVehicleSetupEnd(unsigned long long start)
{
    if (!start || !sample.open)
        return;
    unsigned long long ticks = Tick() - start;
    sample.totals.vehicleSetup += ticks > tickCost ? ticks - tickCost : 0;
}

void PortCountersSkin(unsigned vertices)
{
    sample.totals.skinned++;
    sample.totals.skinVertices += vertices;
}

// One tick read per timed transform leaves it
void PortCountersGrass(unsigned batched, unsigned alone, unsigned draws, unsigned long long ticks, unsigned timed,
                       unsigned transforms)
{
    sample.totals.grassBatched += batched;
    sample.totals.grassAlone += alone;
    sample.totals.grassDraws += draws;
    unsigned long long reads = (unsigned long long)timed * tickCost;
    if (timed && ticks > reads)
        sample.totals.grassTransform += (ticks - reads) * transforms / timed;
}

void PortCountersGrassKept(unsigned kept, unsigned built, unsigned nearCut, unsigned pages,
                           unsigned long long buildTicks)
{
    sample.totals.grassKept += kept;
    sample.totals.grassBuilt += built;
    sample.totals.grassNear += nearCut;
    if (pages > sample.totals.grassPages)
        sample.totals.grassPages = pages;
    // Builds are vertex transforms too
    sample.totals.grassTransform += buildTicks;
}

void PortCountersStream(size_t bytes, unsigned long long start)
{
    __sync_fetch_and_add(&streamReads, 1u);
    __sync_fetch_and_add(&streamKiB, (unsigned)(bytes / 1024));
    __sync_fetch_and_add(&streamUs, (unsigned)TicksToUs(svcGetSystemTick() - start));
}

void PortCountersLog(unsigned long long start)
{
    unsigned us = (unsigned)TicksToUs(svcGetSystemTick() - start);
    __sync_fetch_and_add(&logLines, 1u);
    __sync_fetch_and_add(&logUs, us);
    // Callers hold the diagnostics lock
    if (us > logMaxUs)
        logMaxUs = us;
}

// task-8.66: add one episode to this frame
void PortCountersThrown()
{
    sample.totals.thrown++;
}

void PortCountersPlace(float x, float y, float z)
{
    if (tour.placed) {
        float dx = x - tour.x, dy = y - tour.y;
        float step = sqrtf(dx * dx + dy * dy);
        if (step < MAX_FRAME_STEP)
            tour.path += step;
    }
    tour.x = x;
    tour.y = y;
    tour.z = z;
    tour.placed = true;
    if (!tour.origin)
        PortCountersOrigin();
}

void PortCountersSnap(const char *label)
{
    Snap(label);
}

// task-8.21: families follow the build flags
const char *PortCountersFamilies()
{
    // task-8.21: the counters line brings visibility, rest and bands
    // task-8.21: superseded, counters alone
    // return "counters=1"
    return "counters=1 visibility=1 visrest=1 bands=1"
#ifdef GTASA_3DS_UPDATE_STAGES
           " update=1"
#else
           " update=0"
#endif
#ifdef GTASA_3DS_RENDER_STAGES
           " render=1"
#else
           " render=0"
#endif
#ifdef GTASA_3DS_VIS_PARTS
           " visparts=1";
#else
           " visparts=0";
#endif
}

void PortCountersOrigin()
{
    tour.originX = tour.x;
    tour.originY = tour.y;
    tour.origin = tour.placed;
    tour.path = 0.0f;
}

#ifdef GTASA_3DS_UPDATE_STAGES
// task-8.8: ignored outside the update part of a frame
int PortUpdateEnter(int stage)
{
    if (!sample.start || sample.began)
        return -1;
    // task-6.56: superseded by SwitchStage
    // unsigned long long now = Tick();
    // int previous = sample.updateCurrent;
    // sample.totals.updateStage[previous] += now - sample.updateSince;
    // sample.totals.updateCalls[stage]++;
    // sample.totals.updateSwitches++;
    // sample.updateCurrent = stage;
    // sample.updateSince = now;
    int previous = sample.updateCurrent;
    sample.totals.updateCalls[stage]++;
    // task-6.52: entries inside, for the read correction
    sample.totals.visNested[previous]++;
    SwitchStage(sample.updateCurrent, sample.updateSince, sample.totals.updateStage, sample.totals.updateSwitches,
                stage);
    return previous;
}

// task-6.52: out of line, for the empty part's cost
__attribute__((noinline)) void PortUpdateLeave(int previous)
{
    if (previous < 0 || !sample.start || sample.began)
        return;
    // task-6.56: superseded by SwitchStage
    // unsigned long long now = Tick();
    // sample.totals.updateStage[sample.updateCurrent] += now - sample.updateSince;
    // sample.totals.updateSwitches++;
    // sample.updateCurrent = previous;
    // sample.updateSince = now;
    SwitchStage(sample.updateCurrent, sample.updateSince, sample.totals.updateStage, sample.totals.updateSwitches,
                previous);
}

void PortUpdateCount(int count)
{
    if (sample.start && !sample.began)
        sample.totals.updateCounts[count]++;
}

#ifdef GTASA_3DS_UPDATE_PARTS
void PortUpdateAdd(int count, unsigned amount)
{
    if (sample.start && !sample.began)
        sample.totals.updateCounts[count] += amount;
}

// task-6.104: the shadow draw starts the frame
bool PortUpdateFrameBegun()
{
    return sample.began;
}

// Its time after the frame begin, in render
void PortUpdateShadowDrawn(bool begunBefore)
{
    if (sample.start && sample.began && !begunBefore)
        sample.totals.updateCounts[PORT_UPDATE_COUNT_SHADOW_DRAW_TICKS] += (unsigned)(PortCountersNow() - sample.begun);
}
#endif

#ifdef GTASA_3DS_VIS_PARTS
// task-6.52: begin a decision, sampled one in VIS_SAMPLE_EVERY
void PortVisDecision(int tally)
{
    if (!sample.start || sample.began)
        return;
    sample.totals.updateCounts[tally]++;
    visDecision = true;
    visSampled = ++visDecisions % VIS_SAMPLE_EVERY == 0;
    // Calls kept out of line, as from the game
    if (visSampled)
        PortUpdateLeave(PortVisPartEnter(PORT_UPDATE_VIS_EMPTY, false));
}

void PortVisDecisionEnd()
{
    visDecision = false;
    visSampled = false;
}

// Counted inside decisions; entered when sampled or always
__attribute__((noinline)) int PortVisPartEnter(int stage, bool always)
{
    if (!visDecision || !sample.start || sample.began)
        return -1;
    sample.totals.visVisits[stage]++;
    if (!always && !visSampled)
        return -1;
    return PortUpdateEnter(stage);
}
#endif

#ifdef GTASA_3DS_COLL_AB
// task-6.81: odd frames run the old code
bool portCollAbOff;
#endif

#ifdef GTASA_3DS_COLL_PARTS
// task-6.81: read by the part scopes inline
bool portCollTimed;
unsigned portCollTally[PORT_COLL_TALLIES];

// Outermost calls in the update counted; one in COLL_SAMPLE_EVERY timed
int PortCollCallEnter(int caller)
{
    if (collDepth++ || !sample.start || sample.began)
        return -1;
    if (caller < 0)
        caller = QueryCaller(sample.updateCurrent);
    sample.totals.collCalls[caller - PORT_UPDATE_COLL_FIRST]++;
    if (!CollSample())
        return -1;
    sample.totals.collTimed[caller - PORT_UPDATE_COLL_FIRST]++;
    // The empty pair's ticks go back to the calling stage
    int origin = sample.updateCurrent;
    unsigned long long empty = sample.totals.updateStage[PORT_UPDATE_COLL_EMPTY];
    PortUpdateLeave(PortUpdateEnter(PORT_UPDATE_COLL_EMPTY));
    if (!IsCollStage(origin))
        sample.totals.collTaken[origin] += sample.totals.updateStage[PORT_UPDATE_COLL_EMPTY] - empty;
    collCaller = caller;
    collOrigin = origin;
    int previous = PortUpdateEnter(caller);
    collStart = sample.updateSince;
    collStartSwitches = sample.totals.updateSwitches;
    const Totals &t = sample.totals;
    for (int p = 0; p < COLL_PART_STAGES; p++) {
        int stage = PORT_UPDATE_COLL_PARTS + p;
        collStartTicks[p] = t.updateStage[stage];
        collStartEntries[p] = t.updateCalls[stage] + t.visNested[stage];
        collStartVisits[p] = t.visVisits[stage];
    }
    memcpy(collStartTests, collTests, sizeof(collTests));
    collBoundVisits = 0;
    portCollTimed = true;
    return previous;
}

void PortCollCallLeave(int previous)
{
    collDepth--;
    if (previous < 0)
        return;
    portCollTimed = false;
    PortUpdateLeave(previous);
    // Every tick since the entry is a collision stage's
    unsigned long long raw = sample.updateSince - collStart;
    Totals &t = sample.totals;
    int c = collCaller - PORT_UPDATE_COLL_FIRST;
    t.collInclusive[c] += raw;
    t.collSwitches[c] += t.updateSwitches - collStartSwitches;
    if (!IsCollStage(collOrigin))
        t.collTaken[collOrigin] += raw;
    // The parts of this call go to its caller
    for (int p = 0; p < COLL_PART_STAGES; p++) {
        int stage = PORT_UPDATE_COLL_PARTS + p;
        t.collPartTicks[c][p] += t.updateStage[stage] - collStartTicks[p];
        t.collPartEntries[c][p] += t.updateCalls[stage] + t.visNested[stage] - collStartEntries[p];
        t.collPartVisits[c][p] += t.visVisits[stage] - collStartVisits[p];
    }
    for (int i = 0; i < PORT_COLL_TESTS; i++)
        t.collTests[c][i] += collTests[i] - collStartTests[i];
}

// Inside a timed call; bound only from the walk, sampled
__attribute__((noinline)) int PortCollPartEnter(int stage)
{
    if (!sample.start || sample.began)
        return -1;
    if (stage == PORT_UPDATE_COLL_BOUND) {
        if (sample.updateCurrent != PORT_UPDATE_COLL_WALK)
            return -1;
        sample.totals.visVisits[stage]++;
        return ++collBoundVisits % COLL_BOUND_EVERY ? -1 : PortUpdateEnter(stage);
    }
    sample.totals.visVisits[stage]++;
    return PortUpdateEnter(stage);
}

int PortCollAlwaysEnter(int stage, unsigned long long *start)
{
    *start = 0;
    if (!sample.start || sample.began)
        return -1;
    int previous = PortUpdateEnter(stage);
    *start = sample.updateSince;
    return previous;
}

void PortCollAlwaysLeave(int previous, unsigned long long start)
{
    if (previous < 0 || !sample.start || sample.began)
        return;
    PortUpdateLeave(previous);
    if (!IsCollStage(previous))
        sample.totals.collTaken[previous] += sample.updateSince - start;
}

// Counted while a call is timed, given to it when it ends
void PortCollTests(int test, int count)
{
    collTests[test] += count;
}

// Counted always; the first few logged
void PortCollMismatch(const float *values, int count)
{
    static int logged;
    portCollTally[PORT_COLL_TALLY_MISMATCH]++;
    if (logged >= 8)
        return;
    logged++;
    char detail[400];
    int used = snprintf(detail, sizeof(detail), "n=%d", logged);
    for (int i = 0; i < count && used > 0 && (size_t)used < sizeof(detail); i++)
        used += snprintf(detail + used, sizeof(detail) - used, " %.9g", (double)values[i]);
    PortDiagReport("counters coll mismatch", detail);
}
#endif
#endif

#ifdef GTASA_3DS_RENDER_STAGES
// task-6.56: ignored outside the render part of a frame
int PortRenderStageEnter(int stage)
{
    if (!sample.open)
        return -1;
    int previous = sample.renderCurrent;
    sample.totals.renderCalls[stage]++;
    if (stage == PORT_RENDER_LISTS || stage == PORT_RENDER_ALPHA)
        sample.renderList = stage;
    // task-6.69: Im2D draws by interrupted stage
    if (stage == PORT_RENDER_IM2D) {
        sample.renderBeforeIm2D = previous;
        sample.totals.im2dInCalls[previous]++;
    }
    SwitchStage(sample.renderCurrent, sample.renderSince, sample.totals.renderStage, sample.totals.renderSwitches,
                stage);
    return previous;
}

void PortRenderStageLeave(int previous)
{
    if (previous < 0 || !sample.open)
        return;
    // task-6.69: charge Im2D time to the interrupted stage
    unsigned long long im2d = sample.totals.renderStage[PORT_RENDER_IM2D];
    SwitchStage(sample.renderCurrent, sample.renderSince, sample.totals.renderStage, sample.totals.renderSwitches,
                previous);
    sample.totals.im2dIn[previous] += sample.totals.renderStage[PORT_RENDER_IM2D] - im2d;
}

// task-6.130: Im2D keeps the interrupted class
int PortRenderStageCurrent()
{
    if (!sample.open)
        return -1;
    return sample.renderCurrent == PORT_RENDER_IM2D ? sample.renderBeforeIm2D : sample.renderCurrent;
}
#endif

void PortCountersFrameEnd()
{
    if (!sample.start)
        return;
    unsigned long long now = Tick();
    Totals &t = sample.totals;
#ifdef GTASA_3DS_COLL_PARTS
    // task-6.81: this frame's collision tallies
    memcpy(t.collTally, portCollTally, sizeof(t.collTally));
#endif
    // task-6.29: superseded; the block's drawing is in refresh
    // t.self += tickReads * tickCost + PortDiagScreenCountersTicks();
    t.self += tickReads * tickCost;
    tickReads = 0;
    t.frames = 1;
    t.frame = now - sample.start;
    t.maxFrame = t.frame;
    t.slowFrames = t.frame >= SLOW_FRAME_TICKS;
    if (!sample.began) {
        t.update = t.frame - sample.carried;
        // task-8.8: no camera begin; the stage runs to the end
        t.updateStage[sample.updateCurrent] += now - sample.updateSince;
        sample.began = true;
    }
#ifdef GTASA_3DS_COLL_AB
    // task-6.81: this frame by the code it ran
    int ab = portCollAbOff ? 1 : 0;
    t.abFrames[ab] = 1;
    t.abColl[ab] = StageTicks(t, PORT_UPDATE_COLLISION);
    for (int i = 0; i < STAGE_MASKED; i++)
        // task-6.95: superseded, sound parts pass bit 63
        // if (VIS_STAGE_BITS & STAGE_BIT(i))
        if (VIS_STAGE_BITS & STAGE_BIT(StageBit(i)))
            t.abVis[ab] += StageTicks(t, i);
    t.abUpdate[ab] = t.update;
    t.abCalls[ab] = t.updateCounts[PORT_UPDATE_COUNT_COLLISION_FIRST];
#ifdef GTASA_3DS_COLL_PARTS
    t.abLines[ab] = PortCollLinesFrameTake();
    // task-6.89: walk, bound, select, model by half
    static const int AB_PARTS[4] = {
        PORT_UPDATE_COLL_WALK - PORT_UPDATE_COLL_PARTS,
        PORT_UPDATE_COLL_BOUND - PORT_UPDATE_COLL_PARTS,
        PORT_UPDATE_COLL_SELECT - PORT_UPDATE_COLL_PARTS,
        PORT_UPDATE_COLL_MODEL - PORT_UPDATE_COLL_PARTS,
    };
    for (int c = 0; c < COLL_CALLERS; c++) {
        t.abPartCalls[ab][c] = t.collCalls[c];
        t.abPartTimed[ab][c] = t.collTimed[c];
        for (int k = 0; k < 4; k++) {
            int p = AB_PARTS[k];
            t.abPartTicks[ab][c][k] = t.collPartTicks[c][p];
            t.abPartEntries[ab][c][k] = t.collPartEntries[c][p];
            t.abPartVisits[ab][c][k] = t.collPartVisits[c][p];
        }
    }
#endif
#endif
    // task-6.35: pairs need the whole frame
    CloseRecords(t);
    unsigned long long named = t.update + t.sync + t.gpuWait + t.render + t.end;
    t.rest = t.frame > named ? t.frame - named : 0;
    if (t.frame > longest.frame)
        longest = t;
    // task-6.34: histogram and slow-frame breakdown
    StreamFrameEnd(t);
    // task-6.91: card and waits of slow start-up frames
    PortStartupFrame(t.frame);
    // task-63: record frame time into window and snap histograms
    {
        unsigned long long frameUs = TicksToUs(t.frame);
        uint32_t us = frameUs > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)frameUs;
        PortFrameTailRecord(&loggedTail, us);
        PortFrameTailRecord(&snappedTail, us);
    }
    Add(screen, t);
    Add(logged, t);
    Add(snapped, t);
    sample.start = 0;
    if (now - intervalStart < INTERVAL_TICKS)
        return;
    EndInterval(now);
    // Formatting and logging: next frame's cost
    // task-6.29: superseded; a batch write counts as log
    // pendingDiagnostics = svcGetSystemTick() - now;
    pendingCarried = svcGetSystemTick() - now;
    // EndInterval zeroed logUs: only this batch since
    unsigned long long batch = (unsigned long long)logUs * SYSCLOCK_ARM11 / 1000000ULL;
    pendingDiagnostics = pendingCarried > batch ? pendingCarried - batch : 0;
}

// task-6.34: streaming conversion and instancing
// - per frame: conversions, instancing, eviction, queue
// - per log interval: totals per resource kind
// - frames over 66 ms: one line each, capped
namespace {

const char *const STREAM_KIND_NAMES[PORT_STREAM_KINDS] = {"map", "clump", "ped", "vehicle", "txd", "col", "other"};
// Frame-time histogram: 2 ms buckets
const unsigned HISTOGRAM_BUCKETS = 200;
const unsigned long long BUCKET_US = 2000;
const unsigned long long SLOW_FRAME_US = 66000;
const unsigned SLOW_LINES = 16;
// Completion order lines per log interval
const unsigned ORDER_LINES = 12;
// Hint groups: in view, gameplay, ring
const int HINT_GAMEPLAY = PORT_STREAM_HINT_GAMEPLAY;
const int HINT_RING = PORT_STREAM_HINT_RING;
const int HINT_GROUPS = 3;
const char HINT_GROUP_NAMES[HINT_GROUPS] = {'v', 'g', 'r'};

struct StreamFrame {
    unsigned converted;
    unsigned long long convertTicks;
    unsigned long long maxConvert;
    int maxKind;
    unsigned instanced;
    unsigned long long instanceTicks;
    unsigned long long evictTicks;
    unsigned long long syncTicks;
    unsigned requested;
    unsigned oldestMs;
    unsigned missing;
    // task-6.50: budget given, at the floor
    unsigned budgetUs;
    bool budgetFloor;
};

struct StreamKindTotals {
    unsigned count;
    unsigned long long bytes;
    unsigned long long ticks;
    unsigned long long maxTicks;
    unsigned long long textureTicks;
    unsigned long long ageMs;
    unsigned maxAgeMs;
};

struct StreamTotals {
    StreamKindTotals kind[PORT_STREAM_KINDS];
    unsigned instanced;
    unsigned long long instanceTicks;
    unsigned long long maxInstance;
    unsigned long long instanceVertices;
    unsigned long long evictTicks;
    unsigned convertFrames;
    unsigned long long maxFrameConvert;
    unsigned maxFrameConverted;
    unsigned maxRequested;
    unsigned maxOldestMs;
    unsigned frames;
    unsigned histogram[HISTOGRAM_BUCKETS + 1];
    unsigned slowFrames;
    unsigned slowLines;
    // Models per hint group: count, age sum, age max
    unsigned groupCount[HINT_GROUPS];
    unsigned long long groupAgeMs[HINT_GROUPS];
    unsigned groupMaxAgeMs[HINT_GROUPS];
    unsigned orderLines;
    // In-view entities drawn without their model
    unsigned long long missing;
    unsigned missingFrames;
    unsigned maxMissing;
    unsigned long long maxFrameInstance;
    // Read picks: total, worse group, farther, metres
    unsigned picks;
    unsigned pickCross;
    unsigned pickFar;
    unsigned long long pickFarMetres;
    // Frames by conversion ms: 3, 8, 20, more
    unsigned convRanges[4];
    // task-6.50: paced starts, late, late by conversion
    unsigned slotFrames;
    unsigned slotLate;
    unsigned slotByConvert;
    // Of those: past the budget, at the floor
    unsigned slotOver;
    unsigned slotFloor;
};

StreamFrame streamFrame;
StreamTotals streamTotals;

// task-8.10: the lower screen's second
struct StreamScreen {
    unsigned frames;
    unsigned converted;
    unsigned long long convertTicks;
    unsigned late;
    unsigned maxRequested;
    unsigned maxOldestMs;
    unsigned long long maxSyncTicks;
};
StreamScreen streamScreen;
// Completion order, flushed as report lines
char orderText[240];
size_t orderLength;
unsigned long long convertStart;
unsigned long long convertTexture;
unsigned long long evictStart;

void StreamFrameStart()
{
    memset(&streamFrame, 0, sizeof(streamFrame));
}

// Frame time at a histogram share, microseconds
unsigned long Percentile(const StreamTotals &s, unsigned percent)
{
    unsigned target = (s.frames * percent + 99) / 100;
    unsigned seen = 0;
    for (unsigned i = 0; i <= HISTOGRAM_BUCKETS; i++) {
        seen += s.histogram[i];
        if (seen >= target && target)
            return (unsigned long)((i + 1) * BUCKET_US);
    }
    return 0;
}

// task-6.91: the frame's two largest update stages
// - " top=name:ms,name:ms", or empty without the stages
void TopStages(const Totals &t, char *text, size_t size)
{
    text[0] = '\0';
#ifdef GTASA_3DS_UPDATE_STAGES
    int first = 0;
    int second = 1;
    for (int stage = 1; stage < PORT_UPDATE_STAGES; stage++) {
        if (t.updateStage[stage] > t.updateStage[first]) {
            second = first;
            first = stage;
        } else if (stage != first && (second == first || t.updateStage[stage] > t.updateStage[second]))
            second = stage;
    }
    char v[2][12];
    snprintf(text, size, " top=%s:%s,%s:%s", STAGE_NAMES[first],
             Ms(v[0], (unsigned long)TicksToUs(t.updateStage[first])), STAGE_NAMES[second],
             Ms(v[1], (unsigned long)TicksToUs(t.updateStage[second])));
#else
    (void)t;
    (void)size;
#endif
}

void StreamFrameEnd(const Totals &t)
{
    StreamTotals &s = streamTotals;
    unsigned long long us = TicksToUs(t.frame);
    unsigned bucket = (unsigned)(us / BUCKET_US);
    s.histogram[bucket < HISTOGRAM_BUCKETS ? bucket : HISTOGRAM_BUCKETS]++;
    s.frames++;
    const StreamFrame &f = streamFrame;
    if (f.converted) {
        s.convertFrames++;
        unsigned long long convUs = TicksToUs(f.convertTicks);
        s.convRanges[convUs <= 3000 ? 0 : convUs <= 8000 ? 1 : convUs <= 20000 ? 2 : 3]++;
        if (f.convertTicks > s.maxFrameConvert)
            s.maxFrameConvert = f.convertTicks;
        if (f.converted > s.maxFrameConverted)
            s.maxFrameConverted = f.converted;
    }
    if (f.requested > s.maxRequested)
        s.maxRequested = f.requested;
    if (f.oldestMs > s.maxOldestMs)
        s.maxOldestMs = f.oldestMs;
    if (f.missing) {
        s.missing += f.missing;
        s.missingFrames++;
        if (f.missing > s.maxMissing)
            s.maxMissing = f.missing;
    }
    if (f.instanceTicks > s.maxFrameInstance)
        s.maxFrameInstance = f.instanceTicks;
    // task-8.10: the lower screen's second
    StreamScreen &q = streamScreen;
    q.frames++;
    q.converted += f.converted;
    q.convertTicks += f.convertTicks;
    if (f.requested > q.maxRequested)
        q.maxRequested = f.requested;
    if (f.oldestMs > q.maxOldestMs)
        q.maxOldestMs = f.oldestMs;
    if (f.syncTicks > q.maxSyncTicks)
        q.maxSyncTicks = f.syncTicks;
    if (us < SLOW_FRAME_US)
        return;
    s.slowFrames++;
    slowTotal++;
    if (s.slowLines >= SLOW_LINES)
        return;
    s.slowLines++;
    char v[10][12];
    // task-6.91: superseded, no room for the top stages
    // char detail[240];
    char detail[300];
    char top[64];
    TopStages(t, top, sizeof(top));
    snprintf(detail, sizeof(detail),
             "frame=%s update=%s render=%s end=%s convert=%ux%s max=%s/%s inst=%ux%s evict=%s sync=%s tex=%s "
             "req=%u oldest=%u%s",
             Ms(v[0], (unsigned long)us), Ms(v[1], (unsigned long)TicksToUs(t.update)),
             Ms(v[2], (unsigned long)TicksToUs(t.render)), Ms(v[3], (unsigned long)TicksToUs(t.end)), f.converted,
             Ms(v[4], (unsigned long)TicksToUs(f.convertTicks)), Ms(v[5], (unsigned long)TicksToUs(f.maxConvert)),
             f.converted ? STREAM_KIND_NAMES[f.maxKind] : "-", f.instanced,
             Ms(v[6], (unsigned long)TicksToUs(f.instanceTicks)), Ms(v[7], (unsigned long)TicksToUs(f.evictTicks)),
             Ms(v[8], (unsigned long)TicksToUs(f.syncTicks)),
             Ms(v[9], (unsigned long)TicksToUs(t.cost[PORT_COST_TEXTURE])), f.requested, f.oldestMs, top);
    PortDiagReport("stream slow", detail);
}

void WriteStreamLog()
{
    StreamTotals &s = streamTotals;
    char detail[300];
    for (int k = 0; k < PORT_STREAM_KINDS; k++) {
        const StreamKindTotals &kt = s.kind[k];
        if (!kt.count)
            continue;
        snprintf(detail, sizeof(detail), "kind=%s n=%u KiB=%lu us=%lu max=%lu tex=%lu age=%lu/%u",
                 STREAM_KIND_NAMES[k], kt.count, (unsigned long)(kt.bytes / 1024),
                 (unsigned long)TicksToUs(kt.ticks), (unsigned long)TicksToUs(kt.maxTicks),
                 (unsigned long)TicksToUs(kt.textureTicks), (unsigned long)(kt.ageMs / kt.count), kt.maxAgeMs);
        PortDiagReport("stream kind", detail);
    }
    // Frame shares: <=34, <=50, <=66, <=100, <=200, more
    unsigned ranges[6] = {0, 0, 0, 0, 0, 0};
    for (unsigned i = 0; i <= HISTOGRAM_BUCKETS; i++) {
        unsigned long long upper = (i + 1) * BUCKET_US;
        int r = upper <= 34000 ? 0 : upper <= 50000 ? 1 : upper <= 66000 ? 2 : upper <= 100000 ? 3 : upper <= 200000 ? 4 : 5;
        ranges[r] += s.histogram[i];
    }
    snprintf(detail, sizeof(detail),
             "frames=%u p50=%lu p95=%lu p99=%lu ranges=%u/%u/%u/%u/%u/%u slow=%u convFrames=%u maxConv=%lu/%u "
             "inst=%u/%luus/max%lu/%luv evict=%lu reqMax=%u oldestMax=%u",
             s.frames, Percentile(s, 50), Percentile(s, 95), Percentile(s, 99), ranges[0], ranges[1], ranges[2],
             ranges[3], ranges[4], ranges[5], s.slowFrames, s.convertFrames, (unsigned long)TicksToUs(s.maxFrameConvert),
             s.maxFrameConverted, s.instanced, (unsigned long)TicksToUs(s.instanceTicks),
             (unsigned long)TicksToUs(s.maxInstance), (unsigned long)s.instanceVertices,
             (unsigned long)TicksToUs(s.evictTicks), s.maxRequested, s.maxOldestMs);
    PortDiagReport("stream frames", detail);
    snprintf(detail, sizeof(detail), "view=%u/%lu/%u game=%u/%lu/%u ring=%u/%lu/%u missing=%lu/%u/%u instFrame=%lu "
             "picks=%u cross=%u far=%u/%lum conv=%u/%u/%u/%u slots=%u/%u/%u/%u/%u",
             s.groupCount[0],
             s.groupCount[0] ? (unsigned long)(s.groupAgeMs[0] / s.groupCount[0]) : 0, s.groupMaxAgeMs[0],
             s.groupCount[1], s.groupCount[1] ? (unsigned long)(s.groupAgeMs[1] / s.groupCount[1]) : 0,
             s.groupMaxAgeMs[1], s.groupCount[2],
             s.groupCount[2] ? (unsigned long)(s.groupAgeMs[2] / s.groupCount[2]) : 0, s.groupMaxAgeMs[2],
             (unsigned long)s.missing, s.missingFrames, s.maxMissing, (unsigned long)TicksToUs(s.maxFrameInstance),
             s.picks, s.pickCross, s.pickFar, s.pickFar ? (unsigned long)(s.pickFarMetres / s.pickFar) : 0,
             s.convRanges[0], s.convRanges[1], s.convRanges[2], s.convRanges[3], s.slotFrames, s.slotLate,
             s.slotByConvert, s.slotOver, s.slotFloor);
    PortDiagReport("stream groups", detail);
    memset(&streamTotals, 0, sizeof(streamTotals));
}

void ReportStream(long long intervalUs)
{
    StreamScreen &q = streamScreen;
    PortDiagScreenFigure(PORT_FIGURE_CONVERSIONS, q.converted, intervalUs);
    PortDiagScreenFigure(PORT_FIGURE_CONVERT_TIME, q.frames ? (long long)(TicksToUs(q.convertTicks) / q.frames) : 0, 0);
    PortDiagScreenFigure(PORT_FIGURE_CONVERT_LATE, q.late, q.frames);
    PortDiagScreenFigure(PORT_FIGURE_QUEUE, q.maxRequested, 0);
    PortDiagScreenFigure(PORT_FIGURE_OLDEST, q.maxOldestMs, 0);
    PortDiagScreenFigure(PORT_FIGURE_STALL, (long long)TicksToUs(q.maxSyncTicks), 0);
    memset(&q, 0, sizeof(q));
}

int HintGroup(int hint)
{
    return hint < HINT_GAMEPLAY ? 0 : hint < HINT_RING ? 1 : 2;
}

// Index, group, metres, age ms per completion
void NoteOrder(int index, int hint, unsigned ageMs)
{
    StreamTotals &s = streamTotals;
    int group = HintGroup(hint);
    s.groupCount[group]++;
    s.groupAgeMs[group] += ageMs;
    if (ageMs > s.groupMaxAgeMs[group])
        s.groupMaxAgeMs[group] = ageMs;
    if (s.orderLines >= ORDER_LINES)
        return;
    unsigned metres = group == 0 ? (unsigned)hint : group == 2 ? (unsigned)(hint - HINT_RING) : 0;
    int written = snprintf(orderText + orderLength, sizeof(orderText) - orderLength, " %d:%c%u:%u", index,
                           HINT_GROUP_NAMES[group], metres, ageMs);
    if (written > 0 && orderLength + written < sizeof(orderText))
        orderLength += written;
    if (orderLength < sizeof(orderText) - 24)
        return;
    PortDiagReport("stream order", orderText);
    s.orderLines++;
    orderLength = 0;
    orderText[0] = '\0';
}

}  // namespace

void PortStreamConvertBegin()
{
    convertStart = Tick();
    convertTexture = sample.totals.cost[PORT_COST_TEXTURE];
}

void PortStreamConvertEnd(int index, int kind, unsigned int bytes, unsigned int ageMs, int hint)
{
    unsigned long long ticks = Tick() - convertStart;
    if (kind < 0 || kind >= PORT_STREAM_KINDS)
        kind = PORT_STREAM_OTHER;
    StreamFrame &f = streamFrame;
    f.converted++;
    f.convertTicks += ticks;
    if (ticks > f.maxConvert) {
        f.maxConvert = ticks;
        f.maxKind = kind;
    }
    StreamKindTotals &kt = streamTotals.kind[kind];
    kt.count++;
    kt.bytes += bytes;
    kt.ticks += ticks;
    if (ticks > kt.maxTicks)
        kt.maxTicks = ticks;
    kt.textureTicks += sample.totals.cost[PORT_COST_TEXTURE] - convertTexture;
    kt.ageMs += ageMs;
    if (ageMs > kt.maxAgeMs)
        kt.maxAgeMs = ageMs;
    // Finished models only; parts report no bytes
    if (bytes && kind <= PORT_STREAM_VEHICLE)
        NoteOrder(index, hint, ageMs);
    // task-6.49: a finished resource removed before
    unsigned char bit = (unsigned char)(1u << (index % 8));
    if (bytes && index >= 0 && (unsigned)index < REMOVED_BITS && (removedBits[index / 8] & bit)) {
        removedBits[index / 8] &= (unsigned char)~bit;
        reloadCount++;
        reloadBytes += bytes;
        if (kind == PORT_STREAM_TXD) {
            reloadTxdCount++;
            reloadTxdBytes += bytes;
        }
    }
}

void PortStreamEvictBegin()
{
    evictStart = Tick();
}

void PortStreamEvictEnd()
{
    unsigned long long ticks = Tick() - evictStart;
    streamFrame.evictTicks += ticks;
    streamTotals.evictTicks += ticks;
}

void PortStreamQueue(unsigned int requested, unsigned int oldestMs)
{
    streamFrame.requested = requested;
    streamFrame.oldestMs = oldestMs;
}

void PortStreamSyncLoad(unsigned int ms, unsigned int requests, const void *caller)
{
    streamFrame.syncTicks += (unsigned long long)ms * SYSCLOCK_ARM11 / 1000;
    if (ms < 50)
        return;
    char detail[96];
    snprintf(detail, sizeof(detail), "ms=%u requests=%u caller=%p", ms, requests, caller);
    PortDiagEvent("stream sync load", detail);
}

void PortStreamPick(int hint, int bestHint)
{
    StreamTotals &s = streamTotals;
    s.picks++;
    if (HintGroup(hint) > HintGroup(bestHint))
        s.pickCross++;
    else if (hint > bestHint) {
        s.pickFar++;
        s.pickFarMetres += (unsigned)(hint - bestHint);
    }
}

void PortStreamMissingInView()
{
    streamFrame.missing++;
    missingTotal++;
}

void PortStreamRemoved(int index, unsigned int bytes)
{
    removedCount++;
    removedBytes += bytes;
    if (index >= 0 && (unsigned)index < REMOVED_BITS)
        removedBits[index / 8] |= (unsigned char)(1u << (index % 8));
}

void PortStreamLoadScene(unsigned int ms, const void *caller)
{
    char detail[64];
    snprintf(detail, sizeof(detail), "ms=%u caller=%p", ms, caller);
    PortDiagEvent("stream load scene", detail);
}

// task-6.50: late by less than this frame's streaming work
// - without the conversion it would have started on time
void PortCountersSlot(bool late, unsigned long long lateTicks)
{
    StreamTotals &s = streamTotals;
    s.slotFrames++;
    if (!late)
        return;
    s.slotLate++;
    unsigned long long work = streamFrame.convertTicks + streamFrame.evictTicks;
    if (!work || lateTicks > work)
        return;
    s.slotByConvert++;
    streamScreen.late++;
    // The first resource always converts
    if (TicksToUs(work) > streamFrame.budgetUs)
        s.slotOver++;
    else if (streamFrame.budgetFloor)
        s.slotFloor++;
}

void PortStreamBudget(unsigned int budgetUs, bool floor)
{
    streamFrame.budgetUs = budgetUs;
    streamFrame.budgetFloor = floor;
}

void PortCountersInstance(unsigned long long start, unsigned vertices)
{
    unsigned long long ticks = Tick() - start;
    streamFrame.instanced++;
    streamFrame.instanceTicks += ticks;
    StreamTotals &s = streamTotals;
    s.instanced++;
    s.instanceTicks += ticks;
    if (ticks > s.maxInstance)
        s.maxInstance = ticks;
    s.instanceVertices += vertices;
}

#endif
