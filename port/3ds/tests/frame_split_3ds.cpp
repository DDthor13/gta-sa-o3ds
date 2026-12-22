// Host unit tests of the frame matrix sync split: owners, timed syncs, counts and the report line
#include "frame_split_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;
u64 tick;
char report[800];
char snapReport[800];

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// One millisecond in ticks, rounded up so a conversion is exact
const u64 MS = SYSCLOCK_ARM11 / 1000 + 1;

// Stand-ins for root frames, spaced as frames are
char roots[300][176];

// A hierarchy with this many matrices, of which some hold an object
void Sync(int root, int type, int matrices, int holders, unsigned ms)
{
    portFrameSplitSeen[0] += matrices;
    portFrameSplitSeen[1] += holders;
    tick += ms * MS;
    PortFrameSplitRoot(roots[root], type);
}

PortFrameSplitTotals Frame(bool resolved)
{
    PortFrameSplitTotals totals;
    PortFrameSplitFrameStart();
    // A query recomputes a hierarchy before the syncs
    PortFrameSplitEarlyBegin();
    portFrameSplitSeen[0] += 7;
    tick += 2 * MS;
    PortFrameSplitEarlyEnd();
    PortFrameSplitPedRoots(3);
    PortFrameSplitSyncBegin();
    Sync(2, -1, 5, 1, 1);
    PortFrameSplitSyncEnd();
    PORT_FRAME_SPLIT_MAIN(true);
    PortFrameSplitSyncBegin();
    Sync(0, -1, 30, 20, 4);
    Sync(1, -1, 25, 15, 3);
    // The same root dirtied again after the first sync
    Sync(2, -1, 5, 1, 1);
    Sync(3, 1, 1, 1, 1);
    Sync(4, 4, 1, 1, 2);
    // A query inside a sync belongs to the sync
    PortFrameSplitEarlyBegin();
    PortFrameSplitEarlyEnd();
    Sync(5, 1, 1, 1, 1);
    Sync(6, 3, 1, 1, 0);
    PortFrameSplitSyncEnd();
    PORT_FRAME_SPLIT_MAIN(false);
    PORT_FRAME_SPLIT_DRAWN(roots[0]);
    // Drawn without a sync in this frame
    PORT_FRAME_SPLIT_DRAWN(roots[9]);
    if (resolved)
        PORT_FRAME_SPLIT_RESOLVE();
    PortFrameSplitFrameEnd(&totals);
    return totals;
}

}  // namespace

unsigned long long PortCountersNow()
{
    return tick;
}

void PortFrameSplitWalkPools()
{
    PortFrameSplitOwner(roots[0], PORT_FRAME_OWNER_VEHICLE);
    PortFrameSplitOwner(roots[1], PORT_FRAME_OWNER_VEHICLE);
    PortFrameSplitOwner(roots[2], PORT_FRAME_OWNER_PED);
    PortFrameSplitOwner(roots[3], PORT_FRAME_OWNER_OBJECT);
    PortFrameSplitOwner(roots[9], PORT_FRAME_OWNER_VEHICLE);
}

void PortDiagReport(const char *event, const char *detail)
{
    if (strcmp(event, "counters frames") == 0)
        snprintf(report, sizeof(report), "%s", detail);
    else if (strcmp(event, "counters frames snap") == 0)
        snprintf(snapReport, sizeof(snapReport), "%s", detail);
}

int main()
{
    PortFrameSplitTotals sum;
    memset(&sum, 0, sizeof(sum));
    const unsigned FRAMES = 400;
    for (unsigned i = 0; i < FRAMES; i++) {
        PortFrameSplitTotals frame = Frame(true);
        u64 kinds = 0;
        for (int k = 0; k < PORT_FRAME_KINDS; k++)
            kinds += frame.kindTicks[k];
        CHECK(kinds == (frame.timedFrames ? 13 * MS : 0));
        CHECK(frame.syncTicks[0] + frame.syncTicks[1] == kinds);
        PortFrameSplitAdd(&sum, &frame);
    }
    CHECK(sum.frames == FRAMES);
    CHECK(sum.timedFrames > FRAMES / PORT_FRAME_SPLIT_EVERY / 2 &&
          sum.timedFrames < FRAMES / PORT_FRAME_SPLIT_EVERY * 2);
    PortFrameSplitWrite(&sum, NULL);
    PortFrameSplitWrite(&sum, "cut");
    CHECK(strstr(report, " main=12000 else=1000 early=2000/1.0/7.0 pedRoots=3.0 vehDrawn=4000/1.0/30.0/20.0 "
                         "vehUndrawn=3000/1.0/25.0/15.0 ped=2000/2.0/10.0/2.0 obj=1000/1.0/1.0/1.0 "
                         "camera=2000/1.0/1.0/1.0 light=0/1.0/1.0/1.0 atomic=1000/1.0/1.0/1.0 "
                         "bare=0/0.0/0.0/0.0 lost=0 ") != NULL);
    CHECK(strncmp(snapReport, "label=cut n=400 ", 16) == 0);

    // Owners stay unnamed when no scene is drawn
    PortFrameSplitTotals dark = Frame(false);
    CHECK(dark.roots[PORT_FRAME_KIND_VEHICLE_DRAWN] == 0 && dark.roots[PORT_FRAME_KIND_BARE] == 4);

    // Hierarchies past the table are counted, not lost silently
    PortFrameSplitFrameStart();
    PortFrameSplitSyncBegin();
    for (int i = 0; i < 300; i++)
        Sync(i, -1, 2, 1, 0);
    PortFrameSplitSyncEnd();
    PortFrameSplitFrameEnd(&dark);
    CHECK(dark.roots[PORT_FRAME_KIND_BARE] == 192 && dark.matrices[PORT_FRAME_KIND_BARE] == 384 && dark.lost == 108);
    if (failures)
        printf("%s\n%d failures\n", report, failures);
    return failures ? 1 : 0;
}
