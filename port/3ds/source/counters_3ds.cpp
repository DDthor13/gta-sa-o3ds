#include "counters_3ds.h"

#include <3ds.h>
#include <citro3d.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"
#include "threads_3ds.h"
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

// Sums over frames; times in ticks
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
    unsigned flushes;
    unsigned worldDraws;
    unsigned im2dDraws;
    unsigned long long triangles;
    unsigned long long vertices;
    unsigned long long commandBytes;
    unsigned long long commandPeak;
    unsigned presents;
    unsigned skinned;
    unsigned long long skinVertices;
    unsigned streamReads;
    unsigned long long streamKiB;
    unsigned long long streamUs;
    unsigned logLines;
    unsigned long long logUs;
    // Counter overhead: tick reads, block print, log
    unsigned long long self;
    // task-6.33: node calls, sampled stage ticks
    unsigned nodes;
    unsigned timedNodes;
    unsigned timedDraws;
    unsigned long long stage[PORT_STAGES];
    unsigned long long changes[PORT_CHANGES];
    unsigned long long uniforms;
    // task-6.35: visibility and draw classes
    unsigned long long visibility[VIS_COUNTS];
    unsigned long long classDraws[PORT_ENTITY_CLASSES];
    unsigned long long classTriangles[PORT_ENTITY_CLASSES];
    // Model triangles; strips above add degenerates
    unsigned long long classModelTriangles[PORT_ENTITY_CLASSES];
    // task-6.31: frames of half a second or more
    unsigned slowFrames;
};

// task-6.35: one entity drawn this frame
struct Record {
    const void *entity;
    const void *lod;
    unsigned long long triangles;
    // A drawn detail model names it
    bool parent;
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
    Totals totals;
};

Sample sample;
Totals screen;
Totals logged;
// task-7.13: since the last snap
Totals snapped;
// task-8.10: longest frame of the interval
Totals longest;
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
Tour tour;
// Tick reads by this module, and one read's cost
unsigned tickReads;
unsigned long long tickCost;
// task-6.33: one node in this many is timed
const unsigned NODE_SAMPLE = 16;
unsigned nodeCalls;
bool nodeTiming;
// Tick reads before the timed node began
unsigned nodeTickReads;
// task-6.35: entities drawn this frame
// - slots hold record index + 1; 0 is empty
const int MAX_RECORDS = 1024;
const unsigned RECORD_SLOTS = 2048;
Record records[MAX_RECORDS];
int recordCount;
unsigned short recordSlots[RECORD_SLOTS];
// Inside one visibility decision
bool visibilityTest;
PortEntityScope currentEntity = {NULL, PORT_ENTITY_REST, -1};

unsigned long long Tick()
{
    // task-8.9: superseded, raced with other threads
    // tickReads++;
    // Main thread only: others run on their cores
    if (!threadGetCurrent())
        tickReads++;
    return svcGetSystemTick();
}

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
    into.flushes += from.flushes;
    into.worldDraws += from.worldDraws;
    into.im2dDraws += from.im2dDraws;
    into.triangles += from.triangles;
    into.vertices += from.vertices;
    into.commandBytes += from.commandBytes;
    if (from.commandPeak > into.commandPeak)
        into.commandPeak = from.commandPeak;
    into.presents += from.presents;
    into.skinned += from.skinned;
    into.skinVertices += from.skinVertices;
    into.streamReads += from.streamReads;
    into.streamKiB += from.streamKiB;
    into.streamUs += from.streamUs;
    into.logLines += from.logLines;
    into.logUs += from.logUs;
    into.self += from.self;
    into.nodes += from.nodes;
    into.timedNodes += from.timedNodes;
    into.timedDraws += from.timedDraws;
    for (int i = 0; i < PORT_STAGES; i++)
        into.stage[i] += from.stage[i];
    for (int i = 0; i < PORT_CHANGES; i++)
        into.changes[i] += from.changes[i];
    into.uniforms += from.uniforms;
    for (int i = 0; i < VIS_COUNTS; i++)
        into.visibility[i] += from.visibility[i];
    for (int i = 0; i < PORT_ENTITY_CLASSES; i++) {
        into.classDraws[i] += from.classDraws[i];
        into.classTriangles[i] += from.classTriangles[i];
        into.classModelTriangles[i] += from.classModelTriangles[i];
    }
    into.slowFrames += from.slowFrames;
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
    for (int i = 0; i < PORT_CHANGES; i++)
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
             "draws %lu + %lu 2D  tris %lu\n"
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
    PortDiagScreenFigure(PORT_FIGURE_TRIANGLES, PerFrame(t, t.triangles), 0);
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

// task-6.33: draw stage costs and state changes
// - node, lights, matrix, other: ns per timed node
// - lookup to submit: ns per timed draw
// - changes and uniforms: per frame
void WriteDrawCost(const Totals &t)
{
    const unsigned long long *s = t.stage;
    unsigned long long inner = s[PORT_STAGE_LIGHTS] + s[PORT_STAGE_MATRIX] + s[PORT_STAGE_LOOKUP] +
                               s[PORT_STAGE_STATE] + s[PORT_STAGE_UNIFORMS] + s[PORT_STAGE_SUBMIT];
    unsigned long long other = s[PORT_STAGE_NODE] > inner ? s[PORT_STAGE_NODE] - inner : 0;
    const unsigned long long *c = t.changes;
    char detail[340];
    snprintf(detail, sizeof(detail),
             "nodes=%lu timed=%u/%u node=%lu lights=%lu matrix=%lu other=%lu lookup=%lu state=%lu unif=%lu "
             "submit=%lu changes=%lu tex=%lu comb=%lu cull=%lu blend=%lu alpha=%lu depth=%lu sten=%lu buf=%lu "
             "prog=%lu uniforms=%lu",
             PerFrame(t, t.nodes), t.timedNodes, t.timedDraws, NsPer(s[PORT_STAGE_NODE], t.timedNodes),
             NsPer(s[PORT_STAGE_LIGHTS], t.timedNodes), NsPer(s[PORT_STAGE_MATRIX], t.timedNodes),
             NsPer(other, t.timedNodes), NsPer(s[PORT_STAGE_LOOKUP], t.timedDraws),
             NsPer(s[PORT_STAGE_STATE], t.timedDraws), NsPer(s[PORT_STAGE_UNIFORMS], t.timedDraws),
             NsPer(s[PORT_STAGE_SUBMIT], t.timedDraws), PerFrame(t, StateChanges(t)),
             PerFrame(t, c[PORT_CHANGE_TEXTURE]), PerFrame(t, c[PORT_CHANGE_COMBINER]),
             PerFrame(t, c[PORT_CHANGE_CULL]), PerFrame(t, c[PORT_CHANGE_BLEND]), PerFrame(t, c[PORT_CHANGE_ALPHA]),
             PerFrame(t, c[PORT_CHANGE_DEPTH]), PerFrame(t, c[PORT_CHANGE_STENCIL]),
             PerFrame(t, c[PORT_CHANGE_BUFFER]), PerFrame(t, c[PORT_CHANGE_PROGRAM]), PerFrame(t, t.uniforms));
    PortDiagReport("draw cost", detail);
}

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
    PortDiagReport(label ? "visibility snap" : "visibility", detail);
}

// One log line; times in microseconds per frame
// task-7.13: a label makes it a snap line
void WriteLog(const Totals &t, const char *label = NULL)
{
    // task-8.6: superseded, room for the blanket figure
    // char detail[300];
    // task-6.32: superseded, room for the present rate
    // char detail[340];
    // task-6.31: superseded, room for place and memory
    // char detail[360];
    // task-7.13: superseded, room for the label
    // char detail[480];
    char detail[512];
    unsigned long rate = PresentRate10(t);
    size_t start = label ? (size_t)snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    snprintf(detail + start, sizeof(detail) - start,
             "n=%u frame=%lu/%lu fps=%lu.%lu update=%lu render=%lu end=%lu vsync=%lu gpuWait=%lu rest=%lu skin=%lu "
             "tex=%lu screen=%lu flush=%lux%lu blanket=%ld gpu=%lu draws=%lu/%lu tris=%lu verts=%lu gx=%lu/%lu "
             "skinned=%lu/%lu stream=%u/%luKiB/%luus log=%u/%luus refresh=%lu self=%lu",
             t.frames, PerFrameUs(t, t.frame), (unsigned long)TicksToUs(t.maxFrame), rate / 10, rate % 10,
             PerFrameUs(t, t.update),
             PerFrameUs(t, t.render), PerFrameUs(t, t.end), PerFrameUs(t, t.sync), PerFrameUs(t, t.gpuWait),
             PerFrameUs(t, t.rest), PerFrameUs(t, t.cost[PORT_COST_SKIN]), PerFrameUs(t, t.cost[PORT_COST_TEXTURE]),
             PerFrameUs(t, t.cost[PORT_COST_DIAGNOSTICS]), PerFrameUs(t, t.cost[PORT_COST_FLUSH]),
             PerFrame(t, t.flushes), explicitFlush ? -1L : (long)PerFrameUs(t, t.cost[PORT_COST_BLANKET]),
             t.frames ? (unsigned long)(t.gpuDrawUs / t.frames) : 0, PerFrame(t, t.worldDraws),
             PerFrame(t, t.im2dDraws), PerFrame(t, t.triangles), PerFrame(t, t.vertices),
             t.presents ? (unsigned long)(t.commandBytes / t.presents) : 0, (unsigned long)t.commandPeak,
             PerFrame(t, t.skinned), PerFrame(t, t.skinVertices), t.streamReads, (unsigned long)t.streamKiB,
             (unsigned long)t.streamUs, t.logLines, (unsigned long)t.logUs, RefreshUs(), PerFrameUs(t, t.self));
    // task-6.31: place and free memory, appended
    // - the pools line carries texture and streaming
    size_t used = strlen(detail);
    float dx = tour.x - tour.originX, dy = tour.y - tour.originY;
    snprintf(detail + used, sizeof(detail) - used,
             " slow=%u pos=%.0f,%.0f,%.0f dist=%.0f path=%.0f heapMin=%lu linMin=%lu", t.slowFrames, tour.x, tour.y,
             tour.z, tour.origin ? sqrtf(dx * dx + dy * dy) : 0.0f, tour.path, (unsigned long)(tour.heapMin / 1024),
             (unsigned long)(tour.linearMin / 1024));
    tour.heapMin = 0;
    tour.linearMin = 0;
    // task-6.29: periodic, batched
    PortDiagReport(label ? "counters snap" : "counters", detail);
    WriteDrawCost(t);
    WriteVisibility(t, label);

    // task-6.28: both pools and substitutions, KiB
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    snprintf(detail, sizeof(detail), "texture=%lu/%lu queued=%lu streaming=%lu/%lu substituted=%u",
             (unsigned long)(usage.textureUsed / 1024), (unsigned long)(usage.textureBudget / 1024),
             (unsigned long)(usage.textureQueued / 1024), (unsigned long)(usage.streamingResident / 1024),
             (unsigned long)(usage.streamingBudget / 1024), usage.degradedTextures);
    PortDiagReport("counters pools", detail);
}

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
    Add(screen, stream);
    Add(logged, stream);
    Add(snapped, stream);
    if (strcmp(label, "-") != 0) {
        SampleMemory();
        WriteLog(snapped, label);
    }
    memset(&snapped, 0, sizeof(snapped));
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
    Add(screen, stream);
    Add(logged, stream);
    Add(snapped, stream);
    SampleMemory();
    // task-8.10: superseded text block
    // ShowScreen(screen);
    ReportFigures(screen);
    memset(&longest, 0, sizeof(longest));
    // task-8.9: per-thread busy times, own block
    PortThreadsInterval(now - intervalStart, (intervals + 1) % LOG_INTERVALS == 0);
    memset(&screen, 0, sizeof(screen));
    intervalStart = now;
    if (++intervals % LOG_INTERVALS)
        return;
    WriteLog(logged);
    memset(&logged, 0, sizeof(logged));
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
    sample.totals.cost[PORT_COST_DIAGNOSTICS] = pendingDiagnostics;
    sample.totals.self = pendingDiagnostics;
    // task-6.29: superseded, carried only the counters' share
    // sample.carried = pendingDiagnostics;
    sample.carried = pendingCarried;
    pendingDiagnostics = 0;
    pendingCarried = 0;
    // Frame time includes it; rest absorbs it
    sample.start = Tick() - sample.carried;
    if (!intervalStart)
        intervalStart = sample.start;
}

void PortCountersFrameBegin(unsigned long long start, unsigned long long synced, unsigned long long begun,
                            float gpuDrawMs)
{
    if (!sample.began)
        sample.totals.update = start - sample.start - sample.carried;
    sample.began = true;
    sample.open = true;
    sample.begun = begun;
    sample.totals.sync += synced - start;
    sample.totals.gpuWait += begun - synced;
    if (gpuDrawMs > 0.0f)
        sample.totals.gpuDrawUs += (unsigned long long)(gpuDrawMs * 1000.0f);
}

void PortCountersFramePresent(unsigned long long ending, unsigned long long ended, size_t commandBytes,
                              unsigned long long latchWait)
{
    if (sample.open)
        sample.totals.render += ending - sample.begun;
    sample.open = false;
    // task-6.32: superseded, before the present wait
    // sample.totals.end += ended - ending;
    sample.totals.end += ended - ending - latchWait;
    sample.totals.sync += latchWait;
    sample.totals.commandBytes += commandBytes;
    if (commandBytes > sample.totals.commandPeak)
        sample.totals.commandPeak = commandBytes;
    sample.totals.presents++;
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
    if (im2d)
        return;
    sample.totals.classDraws[currentEntity.entityClass]++;
    sample.totals.classTriangles[currentEntity.entityClass] += triangles;
    if (currentEntity.record >= 0)
        records[currentEntity.record].triangles += triangles;
}

bool PortCountersNodeBegin()
{
    sample.totals.nodes++;
    nodeTiming = ++nodeCalls % NODE_SAMPLE == 0;
    if (nodeTiming) {
        sample.totals.timedNodes++;
        nodeTickReads = tickReads;
    }
    return nodeTiming;
}

// Inner tick reads leave the node total
void PortCountersNodeEnd(unsigned long long start)
{
    if (!nodeTiming)
        return;
    unsigned long long ticks = Tick() - start;
    // Start and end reads count as one
    unsigned long long reads = (unsigned long long)(tickReads - nodeTickReads - 1) * tickCost;
    sample.totals.stage[PORT_STAGE_NODE] += ticks > reads ? ticks - reads : 0;
    nodeTiming = false;
}

bool PortCountersTiming()
{
    return nodeTiming;
}

// One tick read per stage leaves it
unsigned long long PortCountersStage(PortDrawStage stage, unsigned long long start)
{
    unsigned long long now = Tick();
    unsigned long long ticks = now - start;
    sample.totals.stage[stage] += ticks > tickCost ? ticks - tickCost : 0;
    if (stage == PORT_STAGE_SUBMIT)
        sample.totals.timedDraws++;
    return now;
}

void PortCountersChange(PortStateChange change)
{
    sample.totals.changes[change]++;
}

void PortCountersUniforms(unsigned registers)
{
    sample.totals.uniforms += registers;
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
        sample.totals.visibility[VIS_SUBMITTED]++;
        if (pixels < GTASA_3DS_SMALL_PIXELS)
            sample.totals.visibility[VIS_SMALL]++;
    }
    currentEntity.entity = entity;
    currentEntity.entityClass = entityClass;
    currentEntity.record = record;
    return outer;
}

void PortVisibilityLeave(PortEntityScope outer)
{
    currentEntity = outer;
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
}

void PortCountersSkin(unsigned vertices)
{
    sample.totals.skinned++;
    sample.totals.skinVertices += vertices;
}

void PortCountersStream(size_t bytes, unsigned long long start)
{
    __sync_fetch_and_add(&streamReads, 1u);
    __sync_fetch_and_add(&streamKiB, (unsigned)(bytes / 1024));
    __sync_fetch_and_add(&streamUs, (unsigned)TicksToUs(svcGetSystemTick() - start));
}

void PortCountersLog(unsigned long long start)
{
    __sync_fetch_and_add(&logLines, 1u);
    __sync_fetch_and_add(&logUs, (unsigned)TicksToUs(svcGetSystemTick() - start));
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

void PortCountersOrigin()
{
    tour.originX = tour.x;
    tour.originY = tour.y;
    tour.origin = tour.placed;
    tour.path = 0.0f;
}

void PortCountersFrameEnd()
{
    if (!sample.start)
        return;
    unsigned long long now = Tick();
    Totals &t = sample.totals;
    // task-6.29: superseded; the block's drawing is in refresh
    // t.self += tickReads * tickCost + PortDiagScreenCountersTicks();
    t.self += tickReads * tickCost;
    tickReads = 0;
    t.frames = 1;
    t.frame = now - sample.start;
    t.maxFrame = t.frame;
    t.slowFrames = t.frame >= SLOW_FRAME_TICKS;
    if (!sample.began)
        t.update = t.frame - sample.carried;
    // task-6.35: pairs need the whole frame
    CloseRecords(t);
    unsigned long long named = t.update + t.sync + t.gpuWait + t.render + t.end;
    t.rest = t.frame > named ? t.frame - named : 0;
    if (t.frame > longest.frame)
        longest = t;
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

#endif
