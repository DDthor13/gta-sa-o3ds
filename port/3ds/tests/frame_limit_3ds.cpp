#include "frame_limit_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckSanitizeFrameLimit()
{
    CHECK(Port3dsSanitizeFrameLimit(20) == 20);
    CHECK(Port3dsSanitizeFrameLimit(30) == 30);
    CHECK(Port3dsSanitizeFrameLimit(60) == 30);
    CHECK(Port3dsSanitizeFrameLimit(0) == 30);
    CHECK(Port3dsSanitizeFrameLimit(25) == 30);
    CHECK(Port3dsSanitizeFrameLimit(140) == 30);
    CHECK(Port3dsSanitizeFrameLimit(-1) == 30);
}

static void CheckCycleFrameLimit()
{
    int limit = 30;
    limit = Port3dsCycleFrameLimit(limit);
    CHECK(limit == 20);
    limit = Port3dsCycleFrameLimit(limit);
    CHECK(limit == 30);

    CHECK(Port3dsCycleFrameLimit(60) == 20);
    CHECK(Port3dsCycleFrameLimit(0) == 20);
}

static void CheckFrameLimitVBlanks()
{
    CHECK(Port3dsFrameLimitVBlanks(30, false) == 2u);
    CHECK(Port3dsFrameLimitVBlanks(20, false) == 3u);
    CHECK(Port3dsFrameLimitVBlanks(30, true) == 1u);
    CHECK(Port3dsFrameLimitVBlanks(20, true) == 1u);
    CHECK(Port3dsFrameLimitVBlanks(60, false) == 2u);
    CHECK(Port3dsFrameLimitVBlanks(0, true) == 1u);
}

static void CheckOverrunReanchor()
{
    // Unpaced startup always anchors at the current VBlank.
    CHECK(Port3dsReanchorTargetVBlank(50u, 10u, false) == 50u);
    // Early or exact arrival preserves the scheduled target VBlank.
    CHECK(Port3dsReanchorTargetVBlank(99u, 100u, true) == 100u);
    CHECK(Port3dsReanchorTargetVBlank(100u, 100u, true) == 100u);
    // Any positive overrun (1, 2, or more VBlanks late) re-anchors immediately to avoid cascading debt.
    CHECK(Port3dsReanchorTargetVBlank(101u, 100u, true) == 101u);
    CHECK(Port3dsReanchorTargetVBlank(102u, 100u, true) == 102u);
    // Signed wraparound across 32-bit VBlank rollover stays consistent.
    CHECK(Port3dsReanchorTargetVBlank(0x00000001u, 0xFFFFFFFEu, true) == 0x00000001u);
    CHECK(Port3dsReanchorTargetVBlank(0xFFFFFFFEu, 0x00000001u, true) == 0x00000001u);

    CHECK(!Port3dsStereoFrameOverran(35.0f, 2));
    CHECK(Port3dsStereoFrameOverran(35.1f, 2));
    CHECK(Port3dsStereoFrameOverran(25.0f, 3));
    CHECK(Port3dsStereoFrameHasHeadroom(32.9f));
    CHECK(!Port3dsStereoFrameHasHeadroom(33.0f));
    // Pipelined completion uses max(activeCpu + gpuWait, max(frameEnd, gpuStart + gpuDraw)).
    // Overlapped CPU+GPU frame: GPU started at 8.0 ms and ran 22.0 ms (finishing at 30.0 ms < 33.0 ms).
    float overlappedMs = Port3dsStereoCompletedFrameMs(25.5f, 0.0f, 8.0f, 24.0f, 22.0f);
    CHECK(overlappedMs > 29.99f && overlappedMs < 30.01f);
    CHECK(Port3dsStereoFrameHasHeadroom(overlappedMs));
    // Short GPU draw finishing before frameEnd is bounded below by frameEnd.
    float shortGpuMs = Port3dsStereoCompletedFrameMs(25.0f, 0.0f, 8.0f, 24.0f, 10.0f);
    CHECK(shortGpuMs > 24.99f && shortGpuMs < 25.01f);
    CHECK(Port3dsStereoFrameHasHeadroom(shortGpuMs));
    // Non-overlapped fallback (gpuStart == frameEnd) matches frameEnd + gpuDraw.
    CHECK(Port3dsStereoCompletedFrameMs(25.5f, 0.0f, 13.4f, 13.4f, 19.0f) < PORT_3DS_STEREO_HEADROOM_MS);
    CHECK(!Port3dsStereoFrameHasHeadroom(Port3dsStereoCompletedFrameMs(31.0f, 0.0f, 15.0f, 15.0f, 27.0f)));
    // Heavy GPU tail past 33 ms even with early submit prevents premature upshift.
    CHECK(!Port3dsStereoFrameHasHeadroom(Port3dsStereoCompletedFrameMs(26.0f, 0.0f, 8.0f, 24.0f, 26.0f)));
    // CPU + GPU wait exceeding 33 ms prevents premature upshift.
    CHECK(!Port3dsStereoFrameHasHeadroom(Port3dsStereoCompletedFrameMs(28.0f, 6.0f, 8.0f, 13.0f, 16.0f)));
}

static void CheckStereoPacingHysteresis()
{
    Port3dsStereoPacingState state;
    Port3dsStereoPacingReset(state, 2u);
    CHECK(state.effectiveVBlanks == 2u);
    CHECK(state.downshiftStreak == 0);
    CHECK(state.upshiftStreak == 0);

    // Non-consecutive overruns do not downshift to 20 FPS.
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(state.downshiftStreak == 1);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(state.downshiftStreak == 2);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(state.downshiftStreak == 3);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, false, true) == 2u);
    CHECK(state.downshiftStreak == 0);

    // Four consecutive overruns lock cleanly down to 3 VBlanks (20 FPS).
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 3u);
    CHECK(state.effectiveVBlanks == 3u);
    CHECK(state.downshiftStreak == 0);
    CHECK(state.upshiftStreak == 0);

    // Non-consecutive headroom resets the 8-frame upshift streak.
    for (int i = 0; i < 7; i++) {
        CHECK(Port3dsStereoPacingStep(state, 2u, true, false, true) == 3u);
        CHECK(state.upshiftStreak == i + 1);
    }
    CHECK(Port3dsStereoPacingStep(state, 2u, true, false, false) == 3u);
    CHECK(state.upshiftStreak == 0);

    // Eight consecutive comfortable frames upshift smoothly back to 2 VBlanks (30 FPS).
    for (int i = 0; i < 7; i++)
        CHECK(Port3dsStereoPacingStep(state, 2u, true, false, true) == 3u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, false, true) == 2u);
    CHECK(state.effectiveVBlanks == 2u);
    CHECK(state.upshiftStreak == 0);

    // Turning stereo off immediately resets streaks and restores base VBlanks.
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 2u);
    CHECK(Port3dsStereoPacingStep(state, 2u, true, true, false) == 3u);
    CHECK(Port3dsStereoPacingStep(state, 2u, false, true, false) == 2u);
    CHECK(state.downshiftStreak == 0);
    CHECK(state.upshiftStreak == 0);
    CHECK(state.effectiveVBlanks == 2u);

    // Manual 20 FPS cap (baseVBlanks == 3) and title fades (baseVBlanks == 1) pass through unchanged.
    CHECK(Port3dsStereoPacingStep(state, 3u, true, false, true) == 3u);
    CHECK(state.upshiftStreak == 0);
    CHECK(state.downshiftStreak == 0);
    CHECK(Port3dsStereoPacingStep(state, 1u, true, true, false) == 1u);

    // Overlapped stereo frames under 33 ms completed time upshift cleanly from 3 to 2 VBlanks.
    Port3dsStereoPacingReset(state, 2u);
    for (int i = 0; i < PORT_3DS_STEREO_DOWNSHIFT_STREAK; i++)
        Port3dsStereoPacingStep(state, 2u, true, true, false);
    CHECK(state.effectiveVBlanks == 3u);
    for (int i = 0; i < PORT_3DS_STEREO_UPSHIFT_STREAK; i++) {
        float completedMs = Port3dsStereoCompletedFrameMs(26.0f, 0.0f, 8.0f, 24.0f, 22.0f);
        bool hasHeadroom = Port3dsStereoFrameHasHeadroom(completedMs) && Port3dsStereoFrameHasHeadroom(26.0f);
        unsigned int vblanks = Port3dsStereoPacingStep(state, 2u, true, false, hasHeadroom);
        CHECK(vblanks == (i + 1 < PORT_3DS_STEREO_UPSHIFT_STREAK ? 3u : 2u));
    }
    CHECK(state.effectiveVBlanks == 2u);
}

int main()
{
    CheckSanitizeFrameLimit();
    CheckCycleFrameLimit();
    CheckFrameLimitVBlanks();
    CheckOverrunReanchor();
    CheckStereoPacingHysteresis();
    if (failures)
        return 1;
    printf("frame limit 3ds ok\n");
    return 0;
}
