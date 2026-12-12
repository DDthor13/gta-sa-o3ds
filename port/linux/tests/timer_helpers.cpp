// CTimer's time helpers (Timer.h, #4427; docs/timers.md): each gives what the expression it replaced gave at every
// clock and time, across 2^31 and 2^32 ms, and PC's own plain comparison wherever the two are less than 2^31 ms
// apart and the clock hasn't wrapped. And the cases the game's timers meet at the wrap: a deadline set just before it,
// a "none" of 0, a fire's end of 0, MarkTarget's "held" of -1 and a gang roadblock's wreck, whose death is put ahead
// of the clock. Run by ctest.
#include "Core/Timer.h"

#include <stdio.h>

uint32 CTimer::m_snTimeInMilliseconds;
uint32 CTimer::m_snPreviousTimeInMilliseconds;

static int failures;
static unsigned long checks;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(condition)) {                                                                                            \
            if (failures < 20)                                                                                         \
                fprintf(stderr, "%s:%d: %s (clock %u, time %u)\n", __FILE__, __LINE__, #condition, clock, time);      \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// values on either side of the clock's edges: 0, a 40 ms step, 2^31 and 2^32
static uint32 edges[64];
static int numEdges;

static void AddEdges(uint32 centre)
{
    for (int offset = -3; offset <= 3; offset++)
        edges[numEdges++] = centre + (uint32)offset;
}

static uint32 seed = 12345;
static uint32 Random()
{
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static void CheckPair(uint32 clock, uint32 time)
{
    CTimer::m_snTimeInMilliseconds = clock;

    // the written-out forms the helpers replaced (#5373, #5431, #5487-#5495)
    CHECK(CTimer::GetTimeDifference(clock, time) == (int32)(clock - time));
    CHECK(CTimer::GetTimeSince(time) == (int32)(CTimer::GetTimeInMilliseconds() - time));
    CHECK(CTimer::HasPassed(time) == ((int32)(CTimer::GetTimeInMilliseconds() - time) > 0));
    CHECK(CTimer::HasReached(time) == ((int32)(CTimer::GetTimeInMilliseconds() - time) >= 0));
    CHECK(!CTimer::HasReached(time) == ((int32)(CTimer::GetTimeInMilliseconds() - time) < 0));
    CHECK(!CTimer::HasPassed(time) == ((int32)(CTimer::GetTimeInMilliseconds() - time) <= 0));
    CHECK(CTimer::IsAhead(time) == ((int32)(time - CTimer::GetTimeInMilliseconds()) > 0));
    CHECK(CTimer::HasPassedOrUnset(time) ==
          (time == 0 || (int32)(CTimer::GetTimeInMilliseconds() - time) > 0));
    CHECK(CTimer::HasReachedOrUnset(time) ==
          (time == 0 || (int32)(CTimer::GetTimeInMilliseconds() - time) >= 0));

    // PC's plain comparisons, wherever the two are less than 2^31 apart without a wrap between them
    uint32 distance = clock > time ? clock - time : time - clock;
    if (distance < 0x80000000u)
    {
        CHECK(CTimer::HasPassed(time) == (clock > time));
        CHECK(CTimer::HasReached(time) == (clock >= time));
        CHECK(CTimer::IsAhead(time) == (time > clock));
        CHECK(CTimer::HasPassedOrUnset(time) == (time == 0 || clock > time));
    }
    // IsAhead is !HasReached but at exactly 2^31 apart
    if (distance != 0x80000000u)
        CHECK(CTimer::IsAhead(time) == !CTimer::HasReached(time));

    // the steps (#4956): `now / step != previous / step`, the previous frame's clock as `time`
    static const uint32 steps[] = {1, 7, 40, 160, 1280, 4096, 40960, 60000};
    CTimer::m_snPreviousTimeInMilliseconds = time;
    for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
    {
        uint32 step = steps[i];
        CHECK(CTimer::IsNewStep(step) ==
              (CTimer::GetTimeInMilliseconds() / step != CTimer::GetPreviousTimeInMilliseconds() / step));
        CHECK(CTimer::IsNewStepSince(clock, time, step) == (clock / step != time / step));
    }
}

// The game's cases across the wrap, frame by frame at 25 fps
static void CheckWrap()
{
    uint32 clock = 0, time = 0;  // for CHECK's message

    // a deadline set as `now + 2000` 1000 ms before the 2^32 wrap: passed 2000 ms later, after the wrap (PC: at once)
    uint32 set = 0xFFFFFFFFu - 999u;
    time = set + 2000u;
    for (clock = set; clock != set + 4000u; clock += 40u)
    {
        CTimer::m_snTimeInMilliseconds = clock;
        CHECK(CTimer::HasPassed(time) == (clock - set > 2000u));
    }
    // and across 2^31, where the clock's top bit sets
    set = 0x7FFFFFFFu - 999u;
    time = set + 2000u;
    for (clock = set; clock != set + 4000u; clock += 40u)
    {
        CTimer::m_snTimeInMilliseconds = clock;
        CHECK(CTimer::HasPassed(time) == (clock - set > 2000u));
    }

    // 0 for "none" (a pick-up's regeneration, a vehicle's audio timers): always past with the OrUnset forms, as in PC's
    // `now > 0`, at every clock but 0 itself
    time = 0;
    for (int i = 0; i < numEdges; i++)
    {
        clock = edges[i];
        CTimer::m_snTimeInMilliseconds = clock;
        CHECK(CTimer::HasPassedOrUnset(0));
        CHECK(CTimer::HasReachedOrUnset(0));
    }

    // the lock-on marker (#5540): MarkTarget's clearTargetTimer of -1 is "held", tested at the call. With the test
    // the mark is never cleared; without it the signed difference took -1 for a time just past
    time = (uint32)-1;
    for (int i = 0; i < numEdges; i++)
    {
        clock = edges[i];
        CTimer::m_snTimeInMilliseconds = clock;
        bool cleared = time && time != (uint32)-1 && CTimer::HasPassed(time);
        CHECK(!cleared);
    }

    // a fire's end of 0 (#4427, sentA): StartScriptFire leaves CFire::m_nTimeToBurn 0, and once the script's flag is
    // cleared PC's `now < end` burns the fire down a level at once and the merge's `end > now + 7000` takes the new
    // end, at every clock. With the test at the call the same; without it the signed difference had 0 ahead of the
    // clock from 2^31 on. A real end, 7000 ms ahead, stays ahead at every clock
    for (int i = 0; i < numEdges; i++)
    {
        clock = edges[i];
        CTimer::m_snTimeInMilliseconds = clock;
        time = 0;
        CHECK(!(time != 0 && CTimer::IsAhead(time)));
        CHECK(!(time != 0 && CTimer::GetTimeDifference(time, clock + 7000u) > 0));
        time = clock + 7000u;
        CHECK(time != 0 && CTimer::IsAhead(time));
    }

    // a gang roadblock's wreck (#4427, sentA): CRoadBlocks puts its death ROADBLOCK_WRECK_DEATH_TIME_DELAY (1000000 ms)
    // ahead of the clock, and CCarCtrl::PossiblyRemoveVehicle removes a wreck once the clock is past the death plus
    // WRECK_REMOVAL_TIME (60000 ms): kept 1060 s from when it was made, made at a small clock, before 2^31 and before
    // 2^32. The unsigned time since the death (`now - death > 60000`) read a death ahead of the clock as long past
    static const uint32 made[] = {1000000u, 0x7FFFFFFFu - 500000u, 0xFFFFFFFFu - 500000u};
    for (unsigned i = 0; i < sizeof(made) / sizeof(made[0]); i++)
    {
        uint32 death = made[i] + 1000000u;
        time = death + 60000u;
        for (clock = made[i]; clock != made[i] + 1200000u; clock += 40u)
        {
            CTimer::m_snTimeInMilliseconds = clock;
            CHECK(CTimer::HasPassed(death + 60000u) == (clock - made[i] > 1060000u));
        }
    }

    // a step at every 40 ms across the wrap: 2^32 isn't a multiple of 40, so the steps start again at 0
    unsigned count = 0;
    uint32 previous = 0xFFFFFFFFu - 400u;
    for (clock = previous + 10u; clock != 0xFFFFFFFFu - 400u + 810u; clock += 10u)
    {
        CTimer::m_snTimeInMilliseconds = clock;
        CTimer::m_snPreviousTimeInMilliseconds = previous;
        if (CTimer::IsNewStep(40))
            count++;
        previous = clock;
    }
    time = count;
    // 800 ms from 2^32 - 401: the 10 multiples of 40 up to 2^32 - 16, then the wrap's 0, then 40 to 360
    CHECK(count == 20);
}

// A step check's count at different frame rates (#4956): a minute of the game clock from just before 2^32, in frames
// of `frameMs` (cycling through `jitter` for uneven frames). IsNewStep(40) counts what the written-out form counted
// at every rate, one step per 40 ms from 25 fps up
static void CheckFrameRate(const uint32 *frameMs, int numFrameMs)
{
    uint32 clock = 0xFFFFFFFFu - 30000u, time = 0;
    unsigned helper = 0, written = 0;
    for (int frame = 0; clock - (0xFFFFFFFFu - 30000u) < 60000u; frame++)
    {
        CTimer::m_snPreviousTimeInMilliseconds = clock;
        clock += frameMs[frame % numFrameMs];
        CTimer::m_snTimeInMilliseconds = clock;
        if (CTimer::IsNewStep(40))
            helper++;
        if (CTimer::GetTimeInMilliseconds() / 40 != CTimer::GetPreviousTimeInMilliseconds() / 40)
            written++;
    }
    time = helper;
    CHECK(helper == written);
    CHECK(helper >= 1499 && helper <= 1501);  // 60000 / 40, give or take the wrap's restart at 0
}

int main()
{
    static const uint32 fps25[] = {40}, fps60[] = {16, 17, 17}, fps144[] = {7, 7, 7, 7, 7, 7, 8},
                        uncapped[] = {1}, uneven[] = {3, 5, 4, 7, 2, 6, 4};
    CheckFrameRate(fps25, 1);
    CheckFrameRate(fps60, 3);
    CheckFrameRate(fps144, 7);
    CheckFrameRate(uncapped, 1);
    CheckFrameRate(uneven, 7);

    AddEdges(0);
    AddEdges(40);
    AddEdges(0x7FFFFFFFu);
    AddEdges(0x80000000u);
    AddEdges(0xFFFFFFFFu);
    AddEdges(0xFFFFFFFFu - 40u);
    AddEdges(4140000000u);  // a load over this starts the clock again from 1 (CSimpleVariablesSaveStructure::Extract)

    for (int i = 0; i < numEdges; i++)
        for (int j = 0; j < numEdges; j++)
            CheckPair(edges[i], edges[j]);
    for (int i = 0; i < 200000; i++)
    {
        uint32 clock = Random();
        CheckPair(clock, Random());
        CheckPair(clock, clock + (Random() & 0xFFFF));
        CheckPair(clock, clock - (Random() & 0xFFFF));
    }
    CheckWrap();

    if (failures)
    {
        fprintf(stderr, "timer_helpers: %d of %lu checks failed\n", failures, checks);
        return 1;
    }
    printf("timer_helpers: %lu checks\n", checks);
    return 0;
}
