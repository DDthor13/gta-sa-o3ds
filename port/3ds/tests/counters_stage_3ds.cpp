// Host unit tests verifying update stage splits sum to update time
#include "counters_3ds.h"
#include "update_stage_3ds.h"
// Verify render stage splits sum to total frame render time
#include "render_stage_3ds.h"
#include "stream_counters_3ds.h"
#include "visibility_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "frame_split_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"

namespace {

int failures;
// System tick, set by the test
u64 tick;
char updateReport[512];
char otherReport[512];
long long figureValue[PORT_FIGURES];
long long figureCapacity[PORT_FIGURES];
char countsReport[512];
// Buffer capturing snapped airborne episode counts report
char countsSnapReport[512];
int updateReports;
char renderReport[512];
int renderReports;
// Buffer capturing the frame stage line of the render report
char frameReport[512];
// Buffers capturing collision summary and breakdown reports
char collReport[512];
char collPartsReport[512];
// Buffers for counters summary and snap lines with GSP metrics
char countersReport[640];
char snapReport[640];
// Buffer capturing per-class particle fill report line
char fxClassReport[640];
char eventReport[128];
GSPGPU_PerfLog perfLog;
int perfLogModeCalls;
int perfLogReads;
Result perfLogResult;
// An emulator: success, the stale words copied
bool perfLogUnimplemented;
u32 commandBuffer[64];

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// One millisecond in ticks, rounded up so a conversion is exact
const u64 MS = SYSCLOCK_ARM11 / 1000 + 1;

bool Has(const char *text)
{
    return strstr(updateReport, text) != NULL;
}

// A frame just over one second, whose update is 7 ms with a camera begin
// - stream 2 + 2 around script 1; 2 outside every stage
// - the carried time is zero, so the frame starts at base
const u64 FRAME_MS = 1001;
void Frame(u64 base, bool begin)
{
    tick = base;
    PortCountersFrameStart();
    int zones = PortUpdateEnter(PORT_UPDATE_ZONES);
    tick = base + 1 * MS;
    PortUpdateLeave(zones);
    int stream = PortUpdateEnter(PORT_UPDATE_STREAM);
    tick = base + 3 * MS;
    int script = PortUpdateEnter(PORT_UPDATE_SCRIPT);
    tick = base + 4 * MS;
    PortUpdateLeave(script);
    tick = base + 6 * MS;
    PortUpdateLeave(stream);
    // An entry of no length, and counts
    PortUpdateLeave(PortUpdateEnter(PORT_UPDATE_CONTROL_PED));
    for (int i = 0; i < 3; i++)
        PortUpdateCount(PORT_UPDATE_COUNT_ANIM);
    PortUpdateCount(PORT_UPDATE_COUNT_ANIM_ACTIVE);
    // Record one airborne episode per frame update
    PortCountersThrown();
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_SCRIPTS, 2);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_SCRIPT_COMMANDS, 15);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_PRE_PEDS, 4);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_PRE_VEHICLES, 3);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_PRE_OTHER, 12);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_FX_SYSTEMS, 7);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_FIRES, 1);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_SKIDS, 3);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_CORONAS, 5);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_SECTORS, 8);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_LOD_SECTORS, 2);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_NODES, 40);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_LOD_NODES, 10);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_VIS_ADDED, 25);
    // Exercise camera query gating without advancing collision PRNG before CollFrame
    int cam = PortUpdateEnter(PORT_UPDATE_CAMERA);
    {
        PortCamQueryScope outer;
        {
            PortCamQueryScope nested;
        }
    }
    {
        PortCamQueryScope second;
    }
    PortUpdateLeave(cam);
    {
        PortCamQueryScope outside;
    }
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_WORLD_ENTITIES, 9);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_PED_CREATED);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_PED_CREATED);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_PED_REMOVED);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_VEH_CREATED);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_VEH_REMOVED);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_VEH_REMOVED);
    PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_VEH_REMOVED);
    PortStreamRemoved(1, 256);
    PortStreamConvertBegin();
    PortStreamConvertEnd(2, PORT_STREAM_MAP, 0, 5, 10);
    PortStreamConvertBegin();
    PortStreamConvertEnd(3, PORT_STREAM_MAP, 512, 5, 10);
    PortStreamConvertBegin();
    PortStreamConvertEnd(4, PORT_STREAM_TXD, 1024, 5, 10);
    tick = base + 7 * MS;
    if (begin) {
        PortCountersFrameBegin(tick, tick, tick, 0.0f);
        // After the camera begin, stages and counts are ignored
        CHECK(PortUpdateEnter(PORT_UPDATE_AUDIO) == -1);
        PORT_UPDATE_ADD(PORT_UPDATE_COUNT_WORLD_ENTITIES, 99);
        PortStreamRemoved(5, 128);
        PortStreamConvertBegin();
        PortStreamConvertEnd(6, PORT_STREAM_MAP, 256, 5, 10);
    }
    tick = base + FRAME_MS * MS;
    PortCountersFrameEnd();
}

#ifdef GTASA_3DS_COLL_PARTS
// Simulate one frame of collision queries over 7 ms update:
// - ctlPed: 640 queries of 500 ticks, 300 in a line test
// - each query holds a nested query, not counted
// - coll: 64 ProcessCollision calls of 1000 ticks, one CheckCollision each
// - stream: one store call of 2000 ticks
const int QUERIES = 640;
const int COLLISIONS = 64;
void CollFrame(u64 base)
{
    tick = base;
    PortCountersFrameStart();
    tick = base + 1 * MS;
    int ped = PortUpdateEnter(PORT_UPDATE_CONTROL_PED);
    for (int i = 0; i < QUERIES; i++) {
        PortCollCallScope call(-1);
        tick += 100;
        {
            PortCollCallScope nested(-1);
            PortCollPartScope part(PORT_UPDATE_COLL_LINE_TEST);
            tick += 300;
        }
        tick += 100;
    }
    PortUpdateLeave(ped);
    tick = base + 3 * MS;
    int coll = PortUpdateEnter(PORT_UPDATE_COLLISION);
    for (int i = 0; i < COLLISIONS; i++) {
        PortCollCallScope call(PORT_UPDATE_COLL_PED);
        tick += 200;
        PortCollCallScope check(PORT_UPDATE_COLL_TEST);
        PortCollPartScope walk(PORT_UPDATE_COLL_WALK);
        tick += 800;
    }
    PortUpdateLeave(coll);
    tick = base + 5 * MS;
    int stream = PortUpdateEnter(PORT_UPDATE_STREAM);
    {
        PortCollAlwaysScope store(PORT_UPDATE_COLL_STORE);
        tick += 2000;
    }
    PortUpdateLeave(stream);
    tick = base + 7 * MS;
    PortCountersFrameBegin(tick, tick, tick, 0.0f);
    tick = base + FRAME_MS * MS;
    PortCountersFrameEnd();
}

// A field's first number in a report, or -1
long Field(const char *report, const char *name)
{
    const char *at = strstr(report, name);
    return at ? atol(at + strlen(name)) : -1;
}
#endif

// Simulate one frame rendering from 1 to 20 ms:
// - sky 2, lists 1, detail 2
// - characters 3, skin 2 nested in them
// - alpha 2, an alpha-list vehicle 2, its driver 1
// - other 4: between the stages and to the present
void RenderFrame(u64 base)
{
    static int entities[3];
    static int vehicle;
    tick = base;
    PortCountersFrameStart();
    tick = base + 1 * MS;
    PortCountersFrameBegin(tick, tick, tick, 0.0f);
    tick = base + 2 * MS;
    int sky = PortRenderStageEnter(PORT_RENDER_SKY);
    tick = base + 4 * MS;
    PortRenderStageLeave(sky);
    tick = base + 5 * MS;
    int lists = PortRenderStageEnter(PORT_RENDER_LISTS);
    tick = base + 6 * MS;
    PortEntityScope outer = PortVisibilityEnter(&entities[0], NULL, PORT_ENTITY_DETAIL, 10.0f);
    tick = base + 8 * MS;
    PortVisibilityLeave(outer);
    outer = PortVisibilityEnter(&entities[1], NULL, PORT_ENTITY_CHARACTER, 10.0f);
    tick = base + 9 * MS;
    int skin = PortRenderStageEnter(PORT_RENDER_SKIN);
    tick = base + 11 * MS;
    PortRenderStageLeave(skin);
    PortVisibilityLeave(outer);
    // Same class: counted, no switch
    tick = base + 12 * MS;
    PortVisibilityLeave(PortVisibilityEnter(&entities[2], NULL, PORT_ENTITY_CHARACTER, 10.0f));
    tick = base + 13 * MS;
    PortRenderStageLeave(lists);
    tick = base + 14 * MS;
    int alpha = PortRenderStageEnter(PORT_RENDER_ALPHA);
    // In the alpha list buildings stay alpha
    PortVisibilityLeave(PortVisibilityEnter(&entities[0], NULL, PORT_ENTITY_DETAIL, 10.0f));
    tick = base + 15 * MS;
    // and vehicles switch
    outer = PortVisibilityEnter(&vehicle, NULL, PORT_ENTITY_VEHICLE, 10.0f);
    tick = base + 16 * MS;
    // A driver returns to its vehicle
    PortEntityScope driver = PortVisibilityEnter(&entities[1], NULL, PORT_ENTITY_CHARACTER, 10.0f);
    tick = base + 17 * MS;
    PortVisibilityLeave(driver);
    tick = base + 18 * MS;
    // The vehicle returns to alpha
    PortVisibilityLeave(outer);
    tick = base + 19 * MS;
    PortRenderStageLeave(alpha);
    // Outside the lists an entity keeps the stage
    int hud = PortRenderStageEnter(PORT_RENDER_HUD);
    PortVisibilityLeave(PortVisibilityEnter(&vehicle, NULL, PORT_ENTITY_VEHICLE, 10.0f));
    PortRenderStageLeave(hud);
    tick = base + 20 * MS;
    PortCountersFramePresent(tick, tick, 0, 0);
    // After the present, stages are ignored
    CHECK(PortRenderStageEnter(PORT_RENDER_HUD) == -1);
    tick = base + FRAME_MS * MS;
    PortCountersFrameEnd();
}

// Simulate one frame that opens inside the shadow base stage, 1 to 15 ms:
// - begin 2 with a 1 ms queue wait, texture promotion 3 nested in it
// - shadows 2, setup 2 around sky 1, bottom 2
// - other 2: after the base ends and to the present
void BaseFrame(u64 base)
{
    tick = base;
    PortCountersFrameStart();
    // Before the frame opens the base only names its first stage
    PortRenderStageBase(PORT_RENDER_RT_SHADOWS);
    CHECK(PortRenderStageCurrent() == -1);
    tick = base + 1 * MS;
    PortCountersFrameBegin(tick, tick, tick, 0.0f);
    CHECK(PortRenderStageCurrent() == PORT_RENDER_RT_SHADOWS);
    int begin = PortRenderStageEnter(PORT_RENDER_FRAME_BEGIN);
    tick = base + 2 * MS;
    int promote = PortRenderStageEnter(PORT_RENDER_VRAM_TEXTURES);
    PortCountersRasterWalk(300);
    PortCountersRasterWalk(500);
    PortCountersVramPromote(16, 1, 2);
    tick = base + 5 * MS;
    PortRenderStageLeave(promote);
    u64 waitStart = tick;
    tick = base + 6 * MS;
    PortCountersRenderWait(waitStart);
    PortRenderStageLeave(begin);
    // A stage scope returns to the base stage
    CHECK(PortRenderStageCurrent() == PORT_RENDER_RT_SHADOWS);
    tick = base + 8 * MS;
    PortRenderStageBase(PORT_RENDER_SETUP);
    tick = base + 9 * MS;
    int sky = PortRenderStageEnter(PORT_RENDER_SKY);
    tick = base + 10 * MS;
    PortRenderStageLeave(sky);
    CHECK(PortRenderStageCurrent() == PORT_RENDER_SETUP);
    tick = base + 11 * MS;
    PortRenderStageBase(PORT_RENDER_OTHER);
    tick = base + 12 * MS;
    int bottom = PortRenderStageEnter(PORT_RENDER_BOTTOM);
    PortCountersBottomDrawn();
    tick = base + 14 * MS;
    PortRenderStageLeave(bottom);
    tick = base + 15 * MS;
    PortCountersFramePresent(tick, tick, 0, 0);
    // A wait after the present belongs to no stage
    PortCountersRenderWait(tick - MS);
    tick = base + FRAME_MS * MS;
    PortCountersFrameEnd();
}

// Simulate one frame presented at 20 ms whose graphics queue runs 4 ms longer:
// - the first command part is sent at 9 ms, or nothing before the present
// - the present waits 1 ms for the latch, from 18 ms
void IdleFrame(u64 base, bool part)
{
    tick = base;
    PortCountersFrameStart();
    tick = base + 1 * MS;
    PortCountersFrameBegin(tick, tick, tick, 4.0f);
    PortCountersParts(part ? 1 : 0, part ? 10 * MS : 0);
    tick = base + 20 * MS;
    PortCountersFramePresent(base + 18 * MS, tick, 0, 1 * MS);
    tick = base + FRAME_MS * MS;
    PortCountersFrameEnd();
}

// Advance simulated GSP performance counters over multiple frames:
// - fill0, fill1, list, transfer us each frame
void GpuFrames(u64 base, int frames, u32 fill0, u32 fill1, u32 list, u32 xfer)
{
    for (int i = 0; i < frames; i++) {
        perfLog.entries[GSPGPU_EVENT_PSC0].totalDurationUs += fill0;
        perfLog.entries[GSPGPU_EVENT_PSC1].totalDurationUs += fill1;
        perfLog.entries[GSPGPU_EVENT_P3D].totalDurationUs += list;
        perfLog.entries[GSPGPU_EVENT_PPF].totalDurationUs += xfer;
        // Stale words that would pass as a log
        for (int w = 0; w < 64; w++)
            commandBuffer[w] += 1000;
        Frame(base + (u64)i * FRAME_MS * MS, true);
    }
}

bool CountersHas(const char *text)
{
    return strstr(countersReport, text) != NULL;
}

}  // namespace

extern "C" {
u32 __ctru_linear_heap;
u32 __ctru_linear_heap_size;
u64 svcGetSystemTick() { return tick; }
// Main thread: no libctru thread object
Thread threadGetCurrent() { return NULL; }
Result GSPGPU_FlushDataCache(const void *, u32) { return 0; }
// Stub GSP performance log mode and counter queries for tests
Result GSPGPU_SetPerfLogMode(bool enabled)
{
    perfLogModeCalls++;
    if (enabled)
        memset(&perfLog, 0, sizeof(perfLog));
    return perfLogResult;
}
Result GSPGPU_GetPerfLog(GSPGPU_PerfLog *outPerfLog)
{
    perfLogReads++;
    if (R_FAILED(perfLogResult))
        return perfLogResult;
    // As libctru: the reply words after the result
    memcpy(outPerfLog, perfLogUnimplemented ? (const void *)(commandBuffer + 2) : (const void *)&perfLog,
           sizeof(*outPerfLog));
    return 0;
}
u32 *getThreadCommandBuffer() { return commandBuffer; }
u32 envGetHeapSize() { return 0; }
}

// No pools here to own a synced hierarchy
void PortFrameSplitWalkPools() {}

void PortDiagReport(const char *event, const char *detail)
{
    if (strcmp(event, "counters update") == 0) {
        snprintf(updateReport, sizeof(updateReport), "%s", detail);
        updateReports++;
    } else if (strcmp(event, "counters update counts") == 0)
        snprintf(countsReport, sizeof(countsReport), "%s", detail);
    else if (strcmp(event, "counters other") == 0)
        snprintf(otherReport, sizeof(otherReport), "%s", detail);
    // Capture snapped update counts report line for assertions
    else if (strcmp(event, "counters update counts snap") == 0)
        snprintf(countsSnapReport, sizeof(countsSnapReport), "%s", detail);
    else if (strcmp(event, "counters coll") == 0)
        snprintf(collReport, sizeof(collReport), "%s", detail);
    else if (strcmp(event, "counters coll parts") == 0)
        snprintf(collPartsReport, sizeof(collPartsReport), "%s", detail);
    else if (strcmp(event, "counters") == 0)
        snprintf(countersReport, sizeof(countersReport), "%s", detail);
    else if (strcmp(event, "counters snap") == 0)
        snprintf(snapReport, sizeof(snapReport), "%s", detail);
    // Capture per-class particle fill report line for assertions
    else if (strcmp(event, "counters fx class") == 0)
        snprintf(fxClassReport, sizeof(fxClassReport), "%s", detail);
    else if (strcmp(event, "counters render") == 0) {
        snprintf(renderReport, sizeof(renderReport), "%s", detail);
        renderReports++;
    } else if (strcmp(event, "counters render frame") == 0)
        snprintf(frameReport, sizeof(frameReport), "%s", detail);
}

void PortMemoryGetUsage(PortMemoryUsage *usage)
{
    memset(usage, 0, sizeof(*usage));
}

void PortDiagScreenCounters(const char *) {}
void PortThreadsInterval(unsigned long long, bool) {}
// Capture GPU parts diagnostic events for counters tests
void PortDiagEvent(const char *event, const char *detail)
{
    if (strncmp(detail, "gpu parts", 9) == 0)
        snprintf(eventReport, sizeof(eventReport), "%s: %s", event, detail);
}
extern "C" u64 osGetTime()
{
    return 0;
}
unsigned long long PortDiagScreenRefreshTicks()
{
    return 0;
}

void PortDiagScreenFigure(PortScreenFigure figure, long long value, long long capacity)
{
    figureValue[figure] = value;
    figureCapacity[figure] = capacity;
}
void PortDiagScreenText(PortScreenText, const char *) {}
// Stub startup wait and frame hooks used by counters module
void PortStartupWaited(int, unsigned long long) {}
void PortStartupFrame(unsigned long long) {}

int main()
{
    // Outside a frame nothing is timed or counted
    CHECK(PortUpdateEnter(PORT_UPDATE_POPULATION) == -1);
    PortUpdateLeave(-1);
    PORT_UPDATE_ADD(PORT_UPDATE_COUNT_FIRES, 10);

    // Ten frames with a camera begin close the first log interval
    u64 base = 1000 * MS;
    for (int i = 0; i < 10; i++)
        Frame(base + (u64)i * FRAME_MS * MS, true);
    CHECK(updateReports == 1);
    CHECK(Has("n=10 update=7000 sum=5000 other=2000 "));
    CHECK(Has(" stream=4000 script=1000 "));
    CHECK(Has(" ctlPed=0 "));
    // Parts of the other time stay in it, and have a line of their own
    CHECK(strstr(otherReport, "n=10 rest=1000 zones=1000 replay=0 ") == otherReport);
    CHECK(Has(" audio=0 "));
    // Group figures: us per frame against the update
    CHECK(figureValue[PORT_FIGURE_UPDATE_STREAM] == 4000 && figureCapacity[PORT_FIGURE_UPDATE_STREAM] == 7000);
    CHECK(figureValue[PORT_FIGURE_UPDATE_SCRIPT] == 1000);
    CHECK(figureValue[PORT_FIGURE_UPDATE_PEDS] == 0 && figureValue[PORT_FIGURE_UPDATE_AUDIO] == 0);
    CHECK(figureValue[PORT_FIGURE_UPDATE_OTHER] == 2000);
    CHECK(figureValue[PORT_FIGURE_PEDS] == 1 && figureValue[PORT_FIGURE_VEHICLES] == 0);
    // Entries and counts per frame
    CHECK(strstr(countsReport, "n=10 ctlPed=1 ctlVeh=0 ") == countsReport);
    CHECK(strstr(countsReport, " anim=3/1 ") != NULL);
    // Verify episode counts report raw totals across the window
    CHECK(strstr(countsReport, " thrown=10") != NULL);
    CHECK(strstr(countsReport, " script=2/15 pre=4/3/12 fx=7 fxMisc=1.00/3.00/5.00 "
                               "vis=10/50/25 cam=2 world=9 pop=2.00/1.00/1.00/3.00 stream=1.00/2.00") != NULL);
    // Verify GSP perf log enables on begin and polls per second
    CHECK(perfLogModeCalls == 1 && perfLogReads == 11);
    CHECK(CountersHas(" gpuparts=-"));
    // Verify each FX class formats four metrics with two decimals
    CHECK(strstr(fxClassReport, "meter=0 particle=0.00/0.00/0.00/0.00 light=") == fxClassReport);
    CHECK(strstr(fxClassReport, " unclassed=0.00/0.00/0.00/0.00") != NULL);

    // Frames without a camera begin: the whole frame is update
    base += 10 * FRAME_MS * MS;
    updateReports = 0;
    for (int i = 0; i < 10; i++)
        Frame(base + (u64)i * FRAME_MS * MS, false);
    CHECK(updateReports == 1);
    CHECK(Has("n=10 update=1001000 "));
    CHECK(Has(" stream=4000 script=1000 "));
    // named stages plus other make the update
    CHECK(Has(" sum=5000 other=996000 "));

    // Verify render stage durations and unattributed time sum to render total
    CHECK(PortRenderStageEnter(PORT_RENDER_SKY) == -1);
    base += 10 * FRAME_MS * MS;
    renderReports = 0;
    for (int i = 0; i < 10; i++)
        RenderFrame(base + (u64)i * FRAME_MS * MS);
    CHECK(renderReports == 1);
    CHECK(strstr(renderReport, "n=10 render=19000 sum=15000 other=4000 sky=2000 lists=1000 detail=2000 far=0 "
                               "veh=2000 char=4000 skin=2000 alpha=2000 water=0 ") == renderReport);
    CHECK(strstr(renderReport, " hud=0 radar=0 text=0 end=0 switches=16 ") != NULL);
    CHECK(strstr(renderReport, " ents=1/0/1/3 skins=1") != NULL);
    // Without a base stage the frame stages and the waits stay empty
    CHECK(strcmp(frameReport, "n=10 begin=0 vramtex=0 rtshadow=0 setup=0 skinq=0 tail=0 bottom=0 vram=0/0/0 "
                              "promoted=0 evicted=0 redraws=0 wait=0/0 gpuidle=0") == 0);

    // Verify a frame opened inside a base stage charges it until the base changes
    base += 10 * FRAME_MS * MS;
    renderReports = 0;
    for (int i = 0; i < 10; i++)
        BaseFrame(base + (u64)i * FRAME_MS * MS);
    CHECK(renderReports == 1);
    CHECK(strstr(renderReport, "n=10 render=14000 sum=12000 other=2000 sky=1000 lists=0 ") == renderReport);
    // Walks per frame and rasters per walk; the wait stays inside its stage
    CHECK(strcmp(frameReport, "n=10 begin=2000 vramtex=3000 rtshadow=2000 setup=2000 skinq=0 tail=0 bottom=2000 "
                              "vram=16/2/400 promoted=10 evicted=20 redraws=10 wait=1000/10 gpuidle=0 "
                              "wait.begin=1000/10") == 0);
    // The base ends with its frame: the next frames open in other again
    base += 10 * FRAME_MS * MS;
    for (int i = 0; i < 10; i++)
        RenderFrame(base + (u64)i * FRAME_MS * MS);
    CHECK(strstr(renderReport, "n=10 render=19000 sum=15000 other=4000 sky=2000 ") == renderReport);
    CHECK(strstr(frameReport, "n=10 begin=0 vramtex=0 rtshadow=0 setup=0 ") == frameReport);

    // The queue empties at 24 ms and the next part follows at 9 ms
    base += 10 * FRAME_MS * MS;
    for (int i = 0; i < 10; i++)
        IdleFrame(base + (u64)i * FRAME_MS * MS, true);
    CHECK(strstr(frameReport, " wait=0/0 gpuidle=986000") != NULL);
    // Without an early part the idle time runs to the latched present at 19 ms
    base += 10 * FRAME_MS * MS;
    for (int i = 0; i < 10; i++)
        IdleFrame(base + (u64)i * FRAME_MS * MS, false);
    CHECK(strstr(frameReport, " wait=0/0 gpuidle=996000") != NULL);
    // A frame without a measured queue tail adds no idle time
    base += 10 * FRAME_MS * MS;
    for (int i = 0; i < 10; i++)
        RenderFrame(base + (u64)i * FRAME_MS * MS);
    CHECK(strstr(frameReport, " wait=0/0 gpuidle=0") != NULL);

#ifdef GTASA_3DS_COLL_PARTS
    // Verify collision query durations fold back into parent update stages
    base += 10 * FRAME_MS * MS;
    updateReports = 0;
    for (int i = 0; i < 10; i++)
        CollFrame(base + (u64)i * FRAME_MS * MS);
    CHECK(updateReports == 1);
    long ctlPed = Field(updateReport, " ctlPed=");
    long collUs = Field(updateReport, " coll=");
    long streamUs = Field(updateReport, " stream=");
    // 640 x 500 ticks, 64 x 1000 ticks, 2000 ticks
    CHECK(ctlPed == (long)(QUERIES * 500ull * 1000000 / SYSCLOCK_ARM11));
    CHECK(collUs == (long)(COLLISIONS * 1000ull * 1000000 / SYSCLOCK_ARM11));
    CHECK(streamUs == (long)(2000ull * 1000000 / SYSCLOCK_ARM11));
    // Callers: all calls counted, timed ones scaled; nested ones not
    CHECK(Field(collReport, " queryPed=") == ctlPed);
    CHECK(strstr(collReport, " queryPed=") && Field(strstr(collReport, " queryPed=") + 10, "/") == QUERIES);
    CHECK(Field(collReport, " collPed=") == collUs);
    CHECK(Field(collReport, " collTest=") == 0);
    CHECK(Field(collReport, " passes=") == collUs && Field(collReport, " rest=") == 0);
    // Parts: the line test is 3/5 of a query, the walk 4/5 of a call
    CHECK(Field(collPartsReport, " lineTest=") == (long)(QUERIES * 300ull * 1000000 / SYSCLOCK_ARM11));
    CHECK(Field(collPartsReport, " walk=") == (long)(COLLISIONS * 800ull * 1000000 / SYSCLOCK_ARM11));
    CHECK(Field(collPartsReport, " store=") == streamUs);
#endif

    // Verify GSP GPU operation deltas report per frame across counter wraps:
    // - the first frame jumps across the wrap: not counted
    // - eight frames advance; the last has no list
    base += 10 * FRAME_MS * MS;
    countersReport[0] = 0;
    for (int i = 0; i < GSPGPU_EVENT_MAX; i++)
        perfLog.entries[i].totalDurationUs = 0xffffe000u;
    GpuFrames(base, 9, 300, 250, 5000, 900);
    GpuFrames(base + 9 * FRAME_MS * MS, 1, 40, 0, 0, 0);
    CHECK(CountersHas(" gpuparts=300/250/5000/900"));
    CHECK(perfLog.entries[GSPGPU_EVENT_P3D].totalDurationUs < 0x10000u);
    // A reset log: that frame is not counted
    base += 10 * FRAME_MS * MS;
    countersReport[0] = 0;
    perfLog.entries[GSPGPU_EVENT_P3D].totalDurationUs = 0;
    GpuFrames(base, 10, 100, 100, 4000, 800);
    CHECK(CountersHas(" gpuparts=100/100/4000/800"));
    // A snap reads as it opens and closes
    base += 10 * FRAME_MS * MS;
    PortCountersSnap("-");
    GpuFrames(base, 10, 200, 150, 3000, 700);
    PortCountersSnap("g");
    CHECK(strstr(snapReport, "label=g n=10 ") == snapReport);
    CHECK(strstr(snapReport, " gpuparts=200/150/3000/700") != NULL);
    // Verify per-window and per-snap tail percentiles and VBlank overrun counts
    CHECK(CountersHas(" pct=1001000/1001000/1001000 o33=10/10"));
    CHECK(strstr(snapReport, " pct=1001000/1001000/1001000 o33=10/10") != NULL);
    // Verify snapped update counts reset raw totals per snap interval
    CHECK(strstr(countsSnapReport, "label=g ") == countsSnapReport);
    CHECK(strstr(countsSnapReport, " thrown=10") != NULL);
    CHECK(strstr(countsSnapReport, " script=2/15 pre=4/3/12 fx=7 fxMisc=1.00/3.00/5.00 "
                                   "vis=10/50/25 cam=2 world=9 pop=2.00/1.00/1.00/3.00 stream=1.00/2.00") != NULL);
    // An emulator without the call: stale words cleared
    base += 10 * FRAME_MS * MS;
    countersReport[0] = 0;
    perfLogUnimplemented = true;
    GpuFrames(base, 10, 100, 100, 4000, 800);
    CHECK(CountersHas(" gpuparts=-"));
    // A failed read: logged once, no more reads
    base += 10 * FRAME_MS * MS;
    countersReport[0] = 0;
    perfLogUnimplemented = false;
    perfLogResult = (Result)0xd8e007f7;
    int reads = perfLogReads;
    GpuFrames(base, 10, 100, 100, 4000, 800);
    CHECK(perfLogReads == reads + 1 && perfLogModeCalls == 1);
    CHECK(strcmp(eventReport, "counters: gpu parts: perf log failed 0xd8e007f7") == 0);
    CHECK(CountersHas(" gpuparts=-"));

    // Verify fractional hundredth counts and PORT_COLL_QUERY gating across a 10-frame window
    base += 10 * FRAME_MS * MS;
    countsReport[0] = 0;
    for (int i = 0; i < 10; i++) {
        u64 frameBase = base + (u64)i * FRAME_MS * MS;
        tick = frameBase;
        PortCountersFrameStart();
        tick = frameBase + 1 * MS;
        int cam = PortUpdateEnter(PORT_UPDATE_CAMERA);
        {
            PORT_COLL_QUERY();
            {
                PORT_COLL_QUERY();
            }
        }
        PortUpdateLeave(cam);
        {
            PORT_COLL_QUERY();
        }
        if (i < 3)
            PORT_UPDATE_ADD(PORT_UPDATE_COUNT_FIRES, 1);
        if (i < 4)
            PORT_UPDATE_COUNT(PORT_UPDATE_COUNT_PED_CREATED);
        if (i == 0)
            PortStreamRemoved(20, 64);
        if (i < 2) {
            PortStreamConvertBegin();
            PortStreamConvertEnd(10 + i, PORT_STREAM_MAP, 512, 5, 10);
        }
        tick = frameBase + FRAME_MS * MS;
        PortCountersFrameEnd();
    }
    CHECK(strstr(countsReport, " fxMisc=0.30/0.00/0.00 ") != NULL);
    CHECK(strstr(countsReport, " cam=1 ") != NULL);
    CHECK(strstr(countsReport, " pop=0.40/0.00/0.00/0.00 ") != NULL);
    CHECK(strstr(countsReport, " stream=0.10/0.20") != NULL);

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all update stage checks passed\n");
    return 0;
}
