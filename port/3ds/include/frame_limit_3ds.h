#ifndef GTASA_3DS_FRAME_LIMIT_H
#define GTASA_3DS_FRAME_LIMIT_H

#include <stdint.h>

static const float PORT_3DS_STEREO_OVERRUN_MS = 35.0f;
static const float PORT_3DS_STEREO_HEADROOM_MS = 33.0f;
static const int PORT_3DS_STEREO_DOWNSHIFT_STREAK = 4;
static const int PORT_3DS_STEREO_UPSHIFT_STREAK = 8;

// Clamp persisted or external frame caps to the supported 3DS VBlank divisors.
inline int Port3dsSanitizeFrameLimit(int limit)
{
    return limit == 20 ? 20 : 30;
}

// Compute the active VBlank interval for 60 Hz fades or gameplay limits.
inline unsigned int Port3dsFrameLimitVBlanks(int limit, bool titleFade)
{
    return titleFade ? 1u : (limit == 20 ? 3u : 2u);
}

// Toggle the frame limiter setting between 30 FPS and 20 FPS.
inline int Port3dsCycleFrameLimit(int current)
{
    return Port3dsSanitizeFrameLimit(current) == 30 ? 20 : 30;
}

// Hysteresis state stepping between 2 and 3 VBlanks during stereoscopic 3D play.
struct Port3dsStereoPacingState {
    int downshiftStreak;
    int upshiftStreak;
    unsigned int effectiveVBlanks;
};

// Reset stereo frame-pacing hysteresis streaks and restore the base VBlank interval.
inline void Port3dsStereoPacingReset(Port3dsStereoPacingState &state, unsigned int baseVBlanks = 2u)
{
    state.downshiftStreak = 0;
    state.upshiftStreak = 0;
    state.effectiveVBlanks = baseVBlanks >= 1u ? baseVBlanks : 2u;
}

// Update active VBlank cadence using consecutive overrun and headroom streaks in stereo 3D.
inline unsigned int Port3dsStereoPacingStep(Port3dsStereoPacingState &state, unsigned int baseVBlanks,
                                            bool stereoActive, bool frameOverran2VBlanks, bool frameUnderHeadroomMs)
{
    if (!stereoActive || baseVBlanks >= 3u || baseVBlanks < 2u) {
        state.downshiftStreak = 0;
        state.upshiftStreak = 0;
        state.effectiveVBlanks = baseVBlanks;
        return state.effectiveVBlanks;
    }

    if (state.effectiveVBlanks != 2u && state.effectiveVBlanks != 3u)
        state.effectiveVBlanks = 2u;

    if (state.effectiveVBlanks == 2u) {
        state.upshiftStreak = 0;
        if (frameOverran2VBlanks) {
            state.downshiftStreak++;
            if (state.downshiftStreak >= PORT_3DS_STEREO_DOWNSHIFT_STREAK) {
                state.effectiveVBlanks = 3u;
                state.downshiftStreak = 0;
            }
        } else {
            state.downshiftStreak = 0;
        }
    } else {
        state.downshiftStreak = 0;
        if (frameUnderHeadroomMs) {
            state.upshiftStreak++;
            if (state.upshiftStreak >= PORT_3DS_STEREO_UPSHIFT_STREAK) {
                state.effectiveVBlanks = 2u;
                state.upshiftStreak = 0;
            }
        } else {
            state.upshiftStreak = 0;
        }
    }

    return state.effectiveVBlanks;
}

// Re-anchor next target VBlank when the current VBlank already passed it.
inline uint32_t Port3dsReanchorTargetVBlank(uint32_t nowVBlank, uint32_t nextTargetVBlank, bool framePaced)
{
    if (!framePaced || (int32_t)(nowVBlank - nextTargetVBlank) > 0)
        return nowVBlank;
    return nextTargetVBlank;
}

// Return true when a frame exceeded the 2-VBlank budget by wall time or VBlanks.
inline bool Port3dsStereoFrameOverran(float lastFrameMs, int32_t vblanksElapsed)
{
    return lastFrameMs > PORT_3DS_STEREO_OVERRUN_MS || vblanksElapsed > 2;
}

// Return true when active frame completion holds safe margin below 30 FPS.
inline bool Port3dsStereoFrameHasHeadroom(float lastCompletedMs)
{
    return lastCompletedMs < PORT_3DS_STEREO_HEADROOM_MS;
}

// Compute pipelined frame completion time from CPU work, GPU wait, first GPU submit, and draw time.
inline float Port3dsStereoCompletedFrameMs(float activeCpuMs, float gpuWaitMs, float gpuStartMs, float frameEndMs,
                                           float gpuDrawMs)
{
    float cpuTotalMs = activeCpuMs + gpuWaitMs;
    float gpuFinishMs = gpuStartMs + gpuDrawMs;
    float gpuEndMs = frameEndMs > gpuFinishMs ? frameEndMs : gpuFinishMs;
    return cpuTotalMs > gpuEndMs ? cpuTotalMs : gpuEndMs;
}

// Update the renderer gameplay frame cap and active VBlank pacing interval.
void PortRenderSetFrameLimit(int limit);

#endif
