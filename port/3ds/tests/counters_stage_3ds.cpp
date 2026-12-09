// task-8.8: the update split sums to the update time
#include "counters_3ds.h"
#include "update_stage_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"

namespace {

int failures;
// System tick, set by the test
u64 tick;
char updateReport[512];
// task-8.10: superseded, the screen takes figures
// char screenRows[160];
long long figureValue[PORT_FIGURES];
long long figureCapacity[PORT_FIGURES];
char countsReport[512];
int updateReports;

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
    tick = base + 1 * MS;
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
    tick = base + 7 * MS;
    if (begin) {
        PortCountersFrameBegin(tick, tick, tick, 0.0f);
        // After the camera begin, stages are ignored
        CHECK(PortUpdateEnter(PORT_UPDATE_AUDIO) == -1);
    }
    tick = base + FRAME_MS * MS;
    PortCountersFrameEnd();
}

}  // namespace

extern "C" {
u32 __ctru_linear_heap;
u32 __ctru_linear_heap_size;
u64 svcGetSystemTick() { return tick; }
// Main thread: no libctru thread object
Thread threadGetCurrent() { return NULL; }
Result GSPGPU_FlushDataCache(const void *, u32) { return 0; }
u32 envGetHeapSize() { return 0; }
}

void PortDiagReport(const char *event, const char *detail)
{
    if (strcmp(event, "counters update") == 0) {
        snprintf(updateReport, sizeof(updateReport), "%s", detail);
        updateReports++;
    } else if (strcmp(event, "counters update counts") == 0)
        snprintf(countsReport, sizeof(countsReport), "%s", detail);
}

void PortMemoryGetUsage(PortMemoryUsage *usage)
{
    memset(usage, 0, sizeof(*usage));
}

void PortDiagScreenCounters(const char *) {}
void PortThreadsInterval(unsigned long long, bool) {}
// task-6.34: stream counters' dependencies
void PortDiagEvent(const char *, const char *) {}
extern "C" u64 osGetTime()
{
    return 0;
}
unsigned long long PortDiagScreenRefreshTicks()
{
    return 0;
}

// task-8.10: superseded by figures
// void PortDiagScreenUpdateSplit(const char *text)
// {
//     snprintf(screenRows, sizeof(screenRows), "%s", text);
// }
void PortDiagScreenFigure(PortScreenFigure figure, long long value, long long capacity)
{
    figureValue[figure] = value;
    figureCapacity[figure] = capacity;
}
void PortDiagScreenText(PortScreenText, const char *) {}

int main()
{
    // Outside a frame nothing is timed
    CHECK(PortUpdateEnter(PORT_UPDATE_POPULATION) == -1);
    PortUpdateLeave(-1);

    // Ten frames with a camera begin close the first log interval
    u64 base = 1000 * MS;
    for (int i = 0; i < 10; i++)
        Frame(base + (u64)i * FRAME_MS * MS, true);
    CHECK(updateReports == 1);
    CHECK(Has("n=10 update=7000 sum=5000 other=2000 "));
    CHECK(Has(" stream=4000 script=1000 "));
    CHECK(Has(" ctlPed=0 "));
    CHECK(Has(" audio=0 "));
    // task-8.10: superseded, groups are figures
    // // The screen rows hold groups of stages, six to a row, the rest last
    // CHECK(strcmp(screenRows, "st4.0 sc1.0 pc0.0 pd0.0 vh0.0 an0.0\nwd0.0 cl0.0 cm0.0 fx0.0 pl0.0 sh0.0\n"
    //                          "au0.0 vs0.0 pr0.0 ot2.0") == 0);
    // Group figures: us per frame against the update
    CHECK(figureValue[PORT_FIGURE_UPDATE_STREAM] == 4000 && figureCapacity[PORT_FIGURE_UPDATE_STREAM] == 7000);
    CHECK(figureValue[PORT_FIGURE_UPDATE_SCRIPT] == 1000);
    CHECK(figureValue[PORT_FIGURE_UPDATE_PEDS] == 0 && figureValue[PORT_FIGURE_UPDATE_AUDIO] == 0);
    CHECK(figureValue[PORT_FIGURE_UPDATE_OTHER] == 2000);
    CHECK(figureValue[PORT_FIGURE_PEDS] == 1 && figureValue[PORT_FIGURE_VEHICLES] == 0);
    // Entries and counts per frame
    CHECK(strstr(countsReport, "n=10 ctlPed=1 ctlVeh=0 ") == countsReport);
    CHECK(strstr(countsReport, " anim=3/1 ") != NULL);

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

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all update stage checks passed\n");
    return 0;
}
