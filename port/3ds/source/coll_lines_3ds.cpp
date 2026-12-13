// Profile world collision line queries by function and caller address:
// - one slot per query function and return address
// - outermost queries of the main thread only
// - every call timed, the model tests from the tallies
// - a log line beside the collision parts, top slots by time

#include <3ds.h>

#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "lines_rate_3ds.h"
#include "update_stage_3ds.h"

// Run collision line queries at half rate when enabled.
static bool linesHalfRate;

void PortLinesHalfRateSet(bool on)
{
    linesHalfRate = on;
}

bool PortLinesHalfRate()
{
    return linesHalfRate;
}

#ifdef GTASA_3DS_COLL_PARTS

namespace {

const int SLOTS = 48;
// Slots on a line, by time
const int LINE_SLOTS = 9;

struct Slot {
    const char *query;
    const void *caller;
};

struct Counts {
    unsigned calls;
    unsigned tests;
    unsigned passes;
    unsigned triangles;
    unsigned skips;
    unsigned blockers;
    unsigned long long ticks;
};

struct Window {
    // The last one takes slots past the table
    Counts slot[SLOTS + 1];
};

// Short names of the query functions
// Map query function names to short labels; clear1st tests last blocker first.
const char *const QUERY_NAMES[][2] = {{"GetIsLineOfSightClear", "clear"},
                                      {"PortIsLineOfSightClear", "clear1st"},
                                      {"ProcessLineOfSight", "process"},
                                      {"ProcessVerticalLine", "vertical"},
                                      {"ProcessVerticalLine_FillGlobeColPoints", "globe"},
                                      {"FindGroundZForCoord", "ground"},
                                      {"FindGroundZFor3DCoord", "ground3d"},
                                      {"FindRoofZFor3DCoord", "roof"},
                                      {"FindLowestZForCoord", "lowest"},
                                      {"TestSphereAgainstWorld", "sphere"},
                                      {"CameraConeCastVsWorldCollision", "cone"}};

Slot slots[SLOTS];
int slotCount;
// Accumulated collision query ticks for the current frame.
unsigned long long frameTicks;
Window logged;
Window snapped;
int depth;
int current;
unsigned long long start;
unsigned startTests;
unsigned startPasses;
unsigned startTriangles;
unsigned startSkips;
unsigned startBlockers;

const char *ShortName(const char *query)
{
    for (size_t i = 0; i < sizeof(QUERY_NAMES) / sizeof(QUERY_NAMES[0]); i++)
        if (!strcmp(query, QUERY_NAMES[i][0]))
            return QUERY_NAMES[i][1];
    return query;
}

int FindSlot(const char *query, const void *caller)
{
    for (int i = 0; i < slotCount; i++)
        if (slots[i].caller == caller && slots[i].query == query)
            return i;
    if (slotCount == SLOTS)
        return SLOTS;
    slots[slotCount].query = query;
    slots[slotCount].caller = caller;
    return slotCount++;
}

void AddTo(Counts &into, const Counts &from)
{
    into.calls += from.calls;
    into.tests += from.tests;
    into.passes += from.passes;
    into.triangles += from.triangles;
    into.skips += from.skips;
    into.blockers += from.blockers;
    into.ticks += from.ticks;
}

unsigned long PerFrame(unsigned long long value, unsigned frames)
{
    return (unsigned long)((value + frames / 2) / frames);
}

unsigned long PerFrameUs(unsigned long long ticks, unsigned frames)
{
    return (unsigned long)(ticks * 1000000ULL / SYSCLOCK_ARM11 / frames);
}

// Calls per frame in tenths
int Tenths(char *text, size_t size, unsigned calls, unsigned frames)
{
    unsigned long tenths = PerFrame((unsigned long long)calls * 10, frames);
    return snprintf(text, size, "%lu.%lu", tenths / 10, tenths % 10);
}

}  // namespace

// 0 other thread, 1 nested, 2 outermost
int PortCollLinesEnter(const char *query, const void *caller)
{
    if (threadGetCurrent())
        return 0;
    if (depth++)
        return 1;
    current = FindSlot(query, caller);
    startTests = portCollTally[PORT_COLL_TALLY_LINE_TESTS];
    startPasses = portCollTally[PORT_COLL_TALLY_LINE_PASSES];
    startTriangles = portCollTally[PORT_COLL_TALLY_LINE_TRIANGLES];
    startSkips = portCollTally[PORT_COLL_TALLY_LINE_SKIPS];
    startBlockers = portCollTally[PORT_COLL_TALLY_LINE_BLOCKER];
    start = svcGetSystemTick();
    return 2;
}

void PortCollLinesLeave(int state)
{
    if (!state)
        return;
    depth--;
    if (state != 2)
        return;
    Counts call;
    call.ticks = svcGetSystemTick() - start;
    frameTicks += call.ticks;
    call.calls = 1;
    call.tests = portCollTally[PORT_COLL_TALLY_LINE_TESTS] - startTests;
    call.passes = portCollTally[PORT_COLL_TALLY_LINE_PASSES] - startPasses;
    call.triangles = portCollTally[PORT_COLL_TALLY_LINE_TRIANGLES] - startTriangles;
    call.skips = portCollTally[PORT_COLL_TALLY_LINE_SKIPS] - startSkips;
    call.blockers = portCollTally[PORT_COLL_TALLY_LINE_BLOCKER] - startBlockers;
    AddTo(logged.slot[current], call);
    AddTo(snapped.slot[current], call);
}

// The frame's query ticks since the last take
unsigned long long PortCollLinesFrameTake()
{
    unsigned long long ticks = frameTicks;
    frameTicks = 0;
    return ticks;
}

// Totals, then slots: query@caller=calls/tests/passes/triangles/us
void PortCollLinesWrite(unsigned frames, const char *label)
{
    Window &w = label ? snapped : logged;
    if (!frames)
        frames = 1;
    Counts total;
    memset(&total, 0, sizeof(total));
    for (int i = 0; i <= SLOTS; i++)
        AddTo(total, w.slot[i]);
    char detail[460];
    int used = label ? snprintf(detail, sizeof(detail), "label=%s ", label) : 0;
    used += snprintf(detail + used, sizeof(detail) - used, "n=%u calls=", frames);
    used += Tenths(detail + used, sizeof(detail) - used, total.calls, frames);
    // Log triangles skipped and lines answered by the cached last blocker.
    used += snprintf(detail + used, sizeof(detail) - used, " tests=%lu passes=%lu tris=%lu skips=%lu blockers=",
                     PerFrame(total.tests, frames), PerFrame(total.passes, frames), PerFrame(total.triangles, frames),
                     PerFrame(total.skips, frames));
    used += Tenths(detail + used, sizeof(detail) - used, total.blockers, frames);
    used += snprintf(detail + used, sizeof(detail) - used, " us=%lu", PerFrameUs(total.ticks, frames));
    // Largest first; written slots are cleared
    Counts taken[SLOTS + 1];
    memcpy(taken, w.slot, sizeof(taken));
    for (int n = 0; n < LINE_SLOTS; n++) {
        int best = -1;
        for (int i = 0; i <= SLOTS; i++)
            if (taken[i].calls && (best < 0 || taken[i].ticks > taken[best].ticks))
                best = i;
        if (best < 0 || used <= 0 || (size_t)used >= sizeof(detail) - 48)
            break;
        const Counts &c = taken[best];
        if (best < SLOTS)
            used += snprintf(detail + used, sizeof(detail) - used, " %s@%lx=", ShortName(slots[best].query),
                             (unsigned long)slots[best].caller);
        else
            used += snprintf(detail + used, sizeof(detail) - used, " rest=");
        used += Tenths(detail + used, sizeof(detail) - used, c.calls, frames);
        used += snprintf(detail + used, sizeof(detail) - used, "/%lu/%lu/%lu/%lu", PerFrame(c.tests, frames),
                         PerFrame(c.passes, frames), PerFrame(c.triangles, frames), PerFrameUs(c.ticks, frames));
        taken[best].calls = 0;
    }
    PortDiagReport(label ? "counters coll lines snap" : "counters coll lines", detail);
    if (!label)
        memset(&logged, 0, sizeof(logged));
}

void PortCollLinesSnap()
{
    memset(&snapped, 0, sizeof(snapped));
}

#endif
