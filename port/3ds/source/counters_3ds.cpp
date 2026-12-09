#include "counters_3ds.h"

#include <3ds.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"
#include "update_stage_3ds.h"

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
    // task-6.31: frames of half a second or more
    unsigned slowFrames;
    // task-8.8: update time and entries per stage, and counts
    // - a switch is one tick read
    unsigned long long stage[PORT_STAGES];
    unsigned stageCalls[PORT_STAGES];
    unsigned stageCount[PORT_COUNTS];
    unsigned stageSwitches;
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
    int stageCurrent;
    unsigned long long stageSince;
    Totals totals;
};

Sample sample;
Totals screen;
Totals logged;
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

unsigned long long Tick()
{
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
    into.slowFrames += from.slowFrames;
    for (int i = 0; i < PORT_STAGES; i++) {
        into.stage[i] += from.stage[i];
        into.stageCalls[i] += from.stageCalls[i];
    }
    for (int i = 0; i < PORT_COUNTS; i++)
        into.stageCount[i] += from.stageCount[i];
    into.stageSwitches += from.stageSwitches;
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

// Bottom-screen block, 40 columns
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
             "stream %u reads %lu KiB %s ms\n",
             Ms2(v[14], PerFrameUs(t, t.self)), Ms(v[0], PerFrameUs(t, t.frame)), Ms(v[1], (unsigned long)TicksToUs(t.maxFrame)), t.frames,
             Ms(v[2], PerFrameUs(t, t.update)), Ms(v[3], PerFrameUs(t, t.render)), Ms(v[4], PerFrameUs(t, t.end)),
             Ms(v[5], PerFrameUs(t, t.sync)), Ms(v[6], PerFrameUs(t, t.gpuWait)), Ms(v[7], PerFrameUs(t, t.rest)),
             Ms(v[8], PerFrameUs(t, t.cost[PORT_COST_SKIN])), Ms(v[9], PerFrameUs(t, t.cost[PORT_COST_TEXTURE])),
             Ms(v[11], t.frames ? (unsigned long)(t.gpuDrawUs / t.frames) : 0),
             Ms(v[10], PerFrameUs(t, t.cost[PORT_COST_DIAGNOSTICS])), Ms(v[17], RefreshUs()),
             Ms(v[15], t.frames ? (unsigned long)(t.logUs / t.frames) : 0), flush, PerFrame(t, t.worldDraws),
             PerFrame(t, t.im2dDraws), PerFrame(t, t.triangles), PerFrame(t, t.vertices), commandAverage / 1024,
             (unsigned long)(t.commandPeak / 1024), PerFrame(t, t.skinned), PerFrame(t, t.skinVertices),
             t.streamReads, (unsigned long)t.streamKiB, Ms(v[13], (unsigned long)t.streamUs));
    PortDiagScreenCounters(text);
}

// One log line; times in microseconds per frame
void WriteLog(const Totals &t)
{
    // task-8.6: superseded, room for the blanket figure
    // char detail[300];
    // task-6.31: superseded, room for place and memory
    // char detail[340];
    char detail[480];
    snprintf(detail, sizeof(detail),
             "n=%u frame=%lu/%lu update=%lu render=%lu end=%lu vsync=%lu gpuWait=%lu rest=%lu skin=%lu tex=%lu "
             "screen=%lu flush=%lux%lu blanket=%ld gpu=%lu draws=%lu/%lu tris=%lu verts=%lu gx=%lu/%lu skinned=%lu/%lu "
             "stream=%u/%luKiB/%luus log=%u/%luus refresh=%lu self=%lu",
             t.frames, PerFrameUs(t, t.frame), (unsigned long)TicksToUs(t.maxFrame), PerFrameUs(t, t.update),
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
    PortDiagReport("counters", detail);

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

#ifdef GTASA_3DS_UPDATE_STAGES
// task-8.8: stage groups on the bottom screen, three rows of six
// - milliseconds per frame; one decimal below 10, whole above
// - a group sums the stages named in its mask
struct StageGroup {
    const char *label;
    unsigned mask;
};

#define STAGE_BIT(stage) (1u << (stage))

const StageGroup STAGE_GROUPS[] = {
    {"st", STAGE_BIT(PORT_STAGE_STREAM)},
    {"sc", STAGE_BIT(PORT_STAGE_SCRIPT)},
    {"pc", STAGE_BIT(PORT_STAGE_POPULATION) | STAGE_BIT(PORT_STAGE_CARS)},
    {"pd", STAGE_BIT(PORT_STAGE_EVENTS) | STAGE_BIT(PORT_STAGE_CONTROL_PED) | STAGE_BIT(PORT_STAGE_AFTER_COLLISION)},
    {"vh", STAGE_BIT(PORT_STAGE_CONTROL_VEHICLE)},
    {"an", STAGE_BIT(PORT_STAGE_ANIM)},
    {"wd", STAGE_BIT(PORT_STAGE_CONTROL_OBJECT) | STAGE_BIT(PORT_STAGE_OBJECT_LOGIC) | STAGE_BIT(PORT_STAGE_WORLD)},
    {"cl", STAGE_BIT(PORT_STAGE_COLLISION) | STAGE_BIT(PORT_STAGE_SHIFT)},
    {"cm", STAGE_BIT(PORT_STAGE_CAMERA)},
    {"fx", STAGE_BIT(PORT_STAGE_PARTICLES) | STAGE_BIT(PORT_STAGE_EFFECTS) | STAGE_BIT(PORT_STAGE_WATER)},
    {"pl", STAGE_BIT(PORT_STAGE_PLANTS)},
    {"sh", STAGE_BIT(PORT_STAGE_SHADOWS)},
    {"au", STAGE_BIT(PORT_STAGE_AUDIO)},
    {"vs", STAGE_BIT(PORT_STAGE_VISIBLE)},
    {"pr", STAGE_BIT(PORT_STAGE_PRERENDER)},
    {"ot", STAGE_BIT(PORT_STAGE_OTHER)}};
const int STAGE_GROUP_COUNT = sizeof(STAGE_GROUPS) / sizeof(STAGE_GROUPS[0]);
const int STAGE_GROUP_COLUMNS = 6;

void ShowUpdate(const Totals &t)
{
    char text[160];
    size_t used = 0;
    for (int i = 0; i < STAGE_GROUP_COUNT && used < sizeof(text); i++) {
        unsigned long long ticks = 0;
        for (int stage = 0; stage < PORT_STAGES; stage++)
            if (STAGE_GROUPS[i].mask & STAGE_BIT(stage))
                ticks += t.stage[stage];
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

// task-8.8: log names of the stages, in enum order
const char *const STAGE_NAMES[PORT_STAGES] = {"other", "stream", "script", "pop",  "cars",  "events", "anim", "ctlPed",
                                              "ctlVeh", "ctlObj", "objLogic", "coll", "shift", "afterCol", "world",
                                              "cam",   "fx",     "fxMisc", "plants", "shadows", "water", "audio", "vis", "pre"};

// task-8.8: second log line, microseconds per frame
// - sum is the named stages; other is the rest of update
// - ovh is the stage tick reads at the measured cost of one read
void WriteUpdateLog(const Totals &t)
{
    unsigned long long named = 0;
    for (int i = PORT_STAGE_OTHER + 1; i < PORT_STAGES; i++)
        named += t.stage[i];
    char detail[340];
    int used = snprintf(detail, sizeof(detail), "n=%u update=%lu sum=%lu", t.frames, PerFrameUs(t, t.update),
                        PerFrameUs(t, named));
    for (int i = 0; i < PORT_STAGES && used > 0 && (size_t)used < sizeof(detail); i++)
        used += snprintf(detail + used, sizeof(detail) - used, " %s=%lu", STAGE_NAMES[i], PerFrameUs(t, t.stage[i]));
    if (used > 0 && (size_t)used < sizeof(detail))
        snprintf(detail + used, sizeof(detail) - used, " switches=%lu tick=%luns ovh=%lu", PerFrame(t, t.stageSwitches),
                 (unsigned long)(tickCost * 1000000000ULL / SYSCLOCK_ARM11),
                 PerFrameUs(t, t.stageSwitches * tickCost));
    PortDiagReport("counters update", detail);
    // Entries per frame: entities for the control stages
    snprintf(detail, sizeof(detail),
             "n=%u ctlPed=%lu ctlVeh=%lu ctlObj=%lu objLogic=%lu anim=%lu/%lu coll=%lu/%lu/%lu shift=%lu "
             "popCalls=%lu carCalls=%lu",
             t.frames, PerFrame(t, t.stageCalls[PORT_STAGE_CONTROL_PED]),
             PerFrame(t, t.stageCalls[PORT_STAGE_CONTROL_VEHICLE]), PerFrame(t, t.stageCalls[PORT_STAGE_CONTROL_OBJECT]),
             PerFrame(t, t.stageCount[PORT_COUNT_OBJECT_LOGIC]), PerFrame(t, t.stageCount[PORT_COUNT_ANIM]),
             PerFrame(t, t.stageCount[PORT_COUNT_ANIM_ACTIVE]), PerFrame(t, t.stageCount[PORT_COUNT_COLLISION_FIRST]),
             PerFrame(t, t.stageCount[PORT_COUNT_COLLISION_REPEAT]), PerFrame(t, t.stageCount[PORT_COUNT_COLLISION_STUCK]),
             PerFrame(t, t.stageCount[PORT_COUNT_SHIFT]), PerFrame(t, t.stageCalls[PORT_STAGE_POPULATION]),
             PerFrame(t, t.stageCalls[PORT_STAGE_CARS]));
    PortDiagReport("counters update counts", detail);
}
#endif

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
    SampleMemory();
    ShowScreen(screen);
#ifdef GTASA_3DS_UPDATE_STAGES
    ShowUpdate(screen);
#endif
    memset(&screen, 0, sizeof(screen));
    intervalStart = now;
    if (++intervals % LOG_INTERVALS)
        return;
    WriteLog(logged);
#ifdef GTASA_3DS_UPDATE_STAGES
    WriteUpdateLog(logged);
#endif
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
    // task-8.8: stages count from the end of the carried time
    sample.stageCurrent = PORT_STAGE_OTHER;
    sample.stageSince = sample.start + sample.carried;
    if (!intervalStart)
        intervalStart = sample.start;
}

void PortCountersFrameBegin(unsigned long long start, unsigned long long synced, unsigned long long begun,
                            float gpuDrawMs)
{
    if (!sample.began) {
        sample.totals.update = start - sample.start - sample.carried;
        // task-8.8: close the running stage
        sample.totals.stage[sample.stageCurrent] += start - sample.stageSince;
    }
    sample.began = true;
    sample.open = true;
    sample.begun = begun;
    sample.totals.sync += synced - start;
    sample.totals.gpuWait += begun - synced;
    if (gpuDrawMs > 0.0f)
        sample.totals.gpuDrawUs += (unsigned long long)(gpuDrawMs * 1000.0f);
}

void PortCountersFramePresent(unsigned long long ending, unsigned long long ended, size_t commandBytes)
{
    if (sample.open)
        sample.totals.render += ending - sample.begun;
    sample.open = false;
    sample.totals.end += ended - ending;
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
    if (primitive == GPU_TRIANGLES)
        sample.totals.triangles += indices / 3;
    else if (indices >= 3)
        sample.totals.triangles += indices - 2;
    sample.totals.vertices += vertices;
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

void PortCountersOrigin()
{
    tour.originX = tour.x;
    tour.originY = tour.y;
    tour.origin = tour.placed;
    tour.path = 0.0f;
}

#ifdef GTASA_3DS_UPDATE_STAGES
// task-8.8: ignored outside the update part of a frame
int PortStageEnter(int stage)
{
    if (!sample.start || sample.began)
        return -1;
    unsigned long long now = Tick();
    int previous = sample.stageCurrent;
    sample.totals.stage[previous] += now - sample.stageSince;
    sample.totals.stageCalls[stage]++;
    sample.totals.stageSwitches++;
    sample.stageCurrent = stage;
    sample.stageSince = now;
    return previous;
}

void PortStageLeave(int previous)
{
    if (previous < 0 || !sample.start || sample.began)
        return;
    unsigned long long now = Tick();
    sample.totals.stage[sample.stageCurrent] += now - sample.stageSince;
    sample.totals.stageSwitches++;
    sample.stageCurrent = previous;
    sample.stageSince = now;
}

void PortStageCount(int count)
{
    if (sample.start && !sample.began)
        sample.totals.stageCount[count]++;
}
#endif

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
    if (!sample.began) {
        t.update = t.frame - sample.carried;
        // task-8.8: no camera begin; the stage runs to the end
        t.stage[sample.stageCurrent] += now - sample.stageSince;
        sample.began = true;
    }
    unsigned long long named = t.update + t.sync + t.gpuWait + t.render + t.end;
    t.rest = t.frame > named ? t.frame - named : 0;
    Add(screen, t);
    Add(logged, t);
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
