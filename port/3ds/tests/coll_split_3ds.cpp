// Host unit tests of the collision pass split: timed parts, counts and report lines
#include "coll_split_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;
u64 tick;
char passesReport[800];
char pairsReport[800];

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// One millisecond in ticks, rounded up so a conversion is exact
const u64 MS = SYSCLOCK_ARM11 / 1000 + 1;

void Test(PortCollPairKind kind, int hits, bool near)
{
    int touching = 0;
    PORT_COLL_SPLIT_PAIR(kind, touching, {
        tick += MS;
        if (near) {
            PORT_COLL_SPLIT_NEAR();
            tick += 2 * MS;
            PORT_COLL_SPLIT_SCAN(40);
            PORT_COLL_SPLIT_PRIMS(5);
            tick += 3 * MS;
        }
        touching = hits;
    });
}

void Respond()
{
    PORT_COLL_SPLIT_RESPONSE();
    tick += MS;
    {
        // Friction inside an impulse is counted, and timed with it
        PORT_COLL_SPLIT_RESPONSE();
        tick += MS;
    }
}

void Walk()
{
    PORT_COLL_SPLIT_WALK(false);
    tick += MS;
    PORT_COLL_SPLIT_NODE(false);
    PORT_COLL_SPLIT_NODE(true);
    PORT_COLL_SPLIT_NODE(true);
    Test(PORT_COLL_PAIR_VEH_MAP, 0, false);
    Test(PORT_COLL_PAIR_VEH_VEH, 2, true);
    Respond();
}

void Mover(PortCollMover mover)
{
    PORT_COLL_SPLIT_MOVER(mover);
    tick += 4 * MS;
    Walk();
    PORT_COLL_SPLIT_RELINK();
    tick += MS;
}

PortCollSplitTotals Frame()
{
    PortCollSplitTotals totals;
    PortCollSplitFrameStart();
    // A task's test outside the passes changes nothing
    Walk();
    PORT_COLL_SPLIT_PASS(PORT_COLL_PASS_FIRST);
    tick += MS;
    Mover(PORT_COLL_MOVER_VEHICLE);
    PORT_COLL_SPLIT_PASS(PORT_COLL_PASS_REPEAT);
    Mover(PORT_COLL_MOVER_PED);
    PORT_COLL_SPLIT_PASS(PORT_COLL_PASS_STUCK);
    PORT_COLL_SPLIT_PASS(PORT_COLL_PASS_SHIFT);
    PORT_COLL_SPLIT_PASS(PORT_COLL_PASSES);
    Walk();
    PortCollSplitFrameEnd(&totals);
    return totals;
}

}  // namespace

unsigned long long PortCountersNow()
{
    return tick;
}

void PortDiagReport(const char *event, const char *detail)
{
    if (strcmp(event, "counters passes") == 0)
        snprintf(passesReport, sizeof(passesReport), "%s", detail);
    else if (strcmp(event, "counters pairs snap") == 0)
        snprintf(pairsReport, sizeof(pairsReport), "%s", detail);
}

int main()
{
    PortCollSplitTotals sum;
    memset(&sum, 0, sizeof(sum));
    const unsigned FRAMES = 400;
    for (unsigned i = 0; i < FRAMES; i++) {
        PortCollSplitTotals frame = Frame();
        CHECK(!portCollSplitActive && !portCollSplitTimed);
        u64 parts = 0;
        for (int p = 0; p < PORT_COLL_PART_COUNT; p++)
            parts += frame.partTicks[p];
        u64 passes = 0;
        for (int p = 0; p < PORT_COLL_PASSES; p++)
            passes += frame.passTicks[p];
        // 1 in the loop, then per mover 4 + 1 + 1 + 6 + 2 + 1
        CHECK(parts == (frame.timedFrames ? 31 * MS : 0) && passes == parts);
        PortCollSplitAdd(&sum, &frame);
    }
    CHECK(sum.frames == FRAMES);
    CHECK(sum.timedFrames > FRAMES / PORT_COLL_SPLIT_EVERY / 2 && sum.timedFrames < FRAMES / PORT_COLL_SPLIT_EVERY * 2);
    CHECK(sum.passTicks[PORT_COLL_PASS_FIRST] == sum.timedFrames * 16 * MS);
    CHECK(sum.moverTicks[PORT_COLL_MOVER_VEHICLE] == sum.timedFrames * 15 * MS);
    CHECK(sum.pairTicks[PORT_COLL_PAIR_VEH_MAP] == sum.timedFrames * 2 * MS);
    CHECK(sum.pairTicks[PORT_COLL_PAIR_VEH_VEH] == sum.timedFrames * 12 * MS);
    CHECK(sum.pairResponseTicks[PORT_COLL_PAIR_VEH_VEH] == sum.timedFrames * 4 * MS);
    CHECK(sum.pairs[PORT_COLL_PAIR_VEH_VEH] == 2 * FRAMES && sum.pairsAgain[PORT_COLL_PAIR_VEH_VEH] == FRAMES);

    PortCollSplitWrite(&sum, FRAMES * 40 * MS, NULL);
    PortCollSplitWrite(&sum, FRAMES * 40 * MS, "cut");
    CHECK(strstr(passesReport, " stage=40000 first=16000 repeat=15000 stuck=0 shift=0 loop=1000 move=8000 walk=2000 "
                               "narrow=4000 select=4000 prims=6000 response=4000 relink=2000 ") != NULL);
    CHECK(strstr(passesReport, " ped=15000/1.0/1.0 veh=15000/1.0/1.0 obj=0/0.0/0.0 nodes=2.0/4.0 ") != NULL);
    CHECK(strstr(passesReport, " responses=4.0 relinks=2.0 ") != NULL);
    CHECK(strncmp(pairsReport, "label=cut n=400 ", 16) == 0);
    CHECK(strstr(pairsReport, " vehVeh=12000/4000/2.0/1.0/2.0/2.0/10.0/80.0 vehMap=2000/0/2.0/1.0/0.0/0.0/0.0/0.0 ") != NULL);
    if (failures)
        printf("%s\n%s\n%d failures\n", passesReport, pairsReport, failures);
    return failures ? 1 : 0;
}
