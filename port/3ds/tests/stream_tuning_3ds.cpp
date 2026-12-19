#include "stream_tuning_3ds.h"

#include <math.h>
#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool NearFloat(float actual, float expected, float eps)
{
    float diff = actual - expected;
    if (diff < 0.0f)
        diff = -diff;
    return diff <= eps;
}

static void CheckSmoothRestUs()
{
    // First measurement initializes the smoothed trailing-frame duration directly without damping.
    CHECK(PortStreamSmoothRestUs(0u, 0u) == 0u);
    CHECK(PortStreamSmoothRestUs(0u, 12000u) == 12000u);

    // Steady-state frame cost remains unchanged across frames.
    CHECK(PortStreamSmoothRestUs(10000u, 10000u) == 10000u);

    // Single-frame render or explosion spikes are damped to a quarter step.
    uint32_t afterSpike = PortStreamSmoothRestUs(10000u, 30000u);
    CHECK(afterSpike == 15000u);

    // Subsequent normal frames decay smoothly back toward the steady baseline.
    uint32_t step1 = PortStreamSmoothRestUs(afterSpike, 10000u);
    CHECK(step1 == 13750u);
    uint32_t step2 = PortStreamSmoothRestUs(step1, 10000u);
    CHECK(step2 == 12812u);

    // Maximum unsigned inputs avoid 32-bit multiplication overflow.
    CHECK(PortStreamSmoothRestUs(0xffffffffu, 0xffffffffu) == 0xffffffffu);
}

static void CheckBudgetUs()
{
    const uint32_t marginUs = 2000u;
    const uint32_t minUs = 3000u;
    const uint32_t maxUs = 20000u;

    // 30 FPS keeps the base floor even under heavy request queues.
    CHECK(PortStreamEffectiveMinBudgetUs(33333u, 25, minUs, maxUs) == 3000u);
    CHECK(PortStreamBudgetUs(10000, 9000u, 33333u, 25, marginUs, minUs, maxUs) == 3000u);
    CHECK(PortStreamBudgetUs(10000, 9000u, 41999u, 25, marginUs, minUs, maxUs) == 3000u);

    // 20 FPS pacing keeps the base floor while the queue stays below ten requests.
    CHECK(PortStreamEffectiveMinBudgetUs(50000u, 0, minUs, maxUs) == 3000u);
    CHECK(PortStreamEffectiveMinBudgetUs(50000u, 9, minUs, maxUs) == 3000u);
    CHECK(PortStreamBudgetUs(10000, 9000u, 50000u, 9, marginUs, minUs, maxUs) == 3000u);

    // 20 FPS pacing raises the floor by 2500 us when ten or more models wait.
    CHECK(PortStreamEffectiveMinBudgetUs(42000u, 10, minUs, maxUs) == 5500u);
    CHECK(PortStreamEffectiveMinBudgetUs(50000u, 20, minUs, maxUs) == 5500u);
    CHECK(PortStreamBudgetUs(10000, 9000u, 42000u, 10, marginUs, minUs, maxUs) == 5500u);
    CHECK(PortStreamBudgetUs(10000, 9000u, 50000u, 20, marginUs, minUs, maxUs) == 5500u);
    CHECK(PortStreamBudgetUs(-5000, 12000u, 50000u, 20, marginUs, minUs, maxUs) == 5500u);

    // Spare frame time above the effective floor is used directly up to maxUs.
    CHECK(PortStreamBudgetUs(25000, 10000u, 33333u, 20, marginUs, minUs, maxUs) == 13000u);
    CHECK(PortStreamBudgetUs(25000, 10000u, 50000u, 20, marginUs, minUs, maxUs) == 13000u);
    CHECK(PortStreamBudgetUs(40000, 5000u, 50000u, 20, marginUs, minUs, maxUs) == 20000u);

    // Scaled floor never exceeds maxUs when maxUs is tightly bounded.
    CHECK(PortStreamEffectiveMinBudgetUs(50000u, 20, 4000u, 5000u) == 5000u);
    CHECK(PortStreamBudgetUs(0, 10000u, 50000u, 20, marginUs, 4000u, 5000u) == 5000u);
}

static void CheckRingOffsetXY()
{
    float dx = 99.0f;
    float dy = 99.0f;

    // Stationary and on-foot speeds keep the streaming ring centered on the camera.
    PortStreamRingOffsetXY(0.0f, 0.0f, 80.0f, &dx, &dy);
    CHECK(dx == 0.0f && dy == 0.0f);

    PortStreamRingOffsetXY(3.0f, 4.0f, 80.0f, &dx, &dy);
    CHECK(dx == 0.0f && dy == 0.0f);

    PortStreamRingOffsetXY(12.0f, 0.0f, 80.0f, &dx, &dy);
    CHECK(dx == 0.0f && dy == 0.0f);

    PortStreamRingOffsetXY(0.0f, -12.0f, 80.0f, &dx, &dy);
    CHECK(dx == 0.0f && dy == 0.0f);

    // Driving speeds ramp smoothly from zero above 12 m/s without a jump discontinuity.
    PortStreamRingOffsetXY(12.5f, 0.0f, 80.0f, &dx, &dy);
    CHECK(NearFloat(dx, 0.5f, 1e-4f) && NearFloat(dy, 0.0f, 1e-4f));

    PortStreamRingOffsetXY(18.0f, -24.0f, 80.0f, &dx, &dy);
    CHECK(NearFloat(dx, 10.8f, 1e-4f) && NearFloat(dy, -14.4f, 1e-4f));
    CHECK(NearFloat(sqrtf(dx * dx + dy * dy), 18.0f, 1e-4f));

    // Shift clamps to half of streamingRadius at reduced 0.3x and 0.5x draw scales.
    PortStreamRingOffsetXY(60.0f, 80.0f, 24.0f, &dx, &dy);
    CHECK(NearFloat(dx, 7.2f, 1e-4f) && NearFloat(dy, 9.6f, 1e-4f));
    CHECK(NearFloat(sqrtf(dx * dx + dy * dy), 12.0f, 1e-4f));

    PortStreamRingOffsetXY(60.0f, 80.0f, 40.0f, &dx, &dy);
    CHECK(NearFloat(dx, 12.0f, 1e-4f) && NearFloat(dy, 16.0f, 1e-4f));
    CHECK(NearFloat(sqrtf(dx * dx + dy * dy), 20.0f, 1e-4f));

    // Default 80 m radius clamps to 40 m; larger radii cap at 45 m.
    PortStreamRingOffsetXY(60.0f, 80.0f, 80.0f, &dx, &dy);
    CHECK(NearFloat(dx, 24.0f, 1e-4f) && NearFloat(dy, 32.0f, 1e-4f));
    CHECK(NearFloat(sqrtf(dx * dx + dy * dy), 40.0f, 1e-4f));

    PortStreamRingOffsetXY(60.0f, 80.0f, 100.0f, &dx, &dy);
    CHECK(NearFloat(dx, 27.0f, 1e-4f) && NearFloat(dy, 36.0f, 1e-4f));
    CHECK(NearFloat(sqrtf(dx * dx + dy * dy), 45.0f, 1e-4f));

    PortStreamRingOffsetXY(-90.0f, 0.0f, 100.0f, &dx, &dy);
    CHECK(NearFloat(dx, -45.0f, 1e-4f) && NearFloat(dy, 0.0f, 1e-4f));

    // Non-positive radii keep the streaming ring centered on the camera.
    PortStreamRingOffsetXY(60.0f, 80.0f, 0.0f, &dx, &dy);
    CHECK(dx == 0.0f && dy == 0.0f);

    PortStreamRingOffsetXY(60.0f, 80.0f, -10.0f, &dx, &dy);
    CHECK(dx == 0.0f && dy == 0.0f);

    // Null output pointers are ignored safely.
    PortStreamRingOffsetXY(60.0f, 80.0f, 80.0f, NULL, NULL);
}

static void CheckHintShift()
{
    CHECK(PortStreamHintShift(-5.0f) == 3);
    CHECK(PortStreamHintShift(0.0f) == 3);
    CHECK(PortStreamHintShift(20.0f) == 3);
    CHECK(PortStreamHintShift(35.0f) == 3);
    CHECK(PortStreamHintShift(35.01f) == 5);
    CHECK(PortStreamHintShift(55.0f) == 5);
    CHECK(PortStreamHintShift(100.0f) == 5);
}

static void CheckLeadMax()
{
    CHECK(NearFloat(PortStreamLeadMax(-10.0f), 60.0f, 1e-4f));
    CHECK(NearFloat(PortStreamLeadMax(0.0f), 60.0f, 1e-4f));
    CHECK(NearFloat(PortStreamLeadMax(35.0f), 60.0f, 1e-4f));
    CHECK(NearFloat(PortStreamLeadMax(43.75f), 75.0f, 1e-4f));
    CHECK(NearFloat(PortStreamLeadMax(52.5f), 90.0f, 1e-4f));
    CHECK(NearFloat(PortStreamLeadMax(70.0f), 120.0f, 1e-4f));
    CHECK(NearFloat(PortStreamLeadMax(120.0f), 120.0f, 1e-4f));
}

static void CheckTexPoolHysteresisTarget()
{
    const size_t oneMiB = 1024u * 1024u;
    const size_t halfMiB = 512u * 1024u;
    CHECK(PortStreamTexPoolHysteresisTarget(0u, oneMiB) == oneMiB + halfMiB);
    CHECK(PortStreamTexPoolHysteresisTarget(256u * 1024u, oneMiB) == oneMiB + 768u * 1024u);

    const size_t maxSize = (size_t)-1;
    CHECK(PortStreamTexPoolHysteresisTarget(maxSize, oneMiB) == maxSize);
    CHECK(PortStreamTexPoolHysteresisTarget(maxSize - 1024u, 2048u) == maxSize);
}

static void CheckAudioYieldMaxWaits()
{
    CHECK(PortStreamAudioYieldMaxWaits(30, false) == 30);
    CHECK(PortStreamAudioYieldMaxWaits(30, true) == 15);
    CHECK(PortStreamAudioYieldMaxWaits(5, true) == 2);
    CHECK(PortStreamAudioYieldMaxWaits(3, true) == 2);
    CHECK(PortStreamAudioYieldMaxWaits(2, true) == 2);
    CHECK(PortStreamAudioYieldMaxWaits(1, true) == 1);
    CHECK(PortStreamAudioYieldMaxWaits(0, true) == 0);
    CHECK(PortStreamAudioYieldMaxWaits(-4, true) == 0);
}

int main()
{
    CheckSmoothRestUs();
    CheckBudgetUs();
    CheckRingOffsetXY();
    CheckHintShift();
    CheckLeadMax();
    CheckTexPoolHysteresisTarget();
    CheckAudioYieldMaxWaits();
    if (failures)
        return 1;
    printf("stream tuning 3ds ok\n");
    return 0;
}
