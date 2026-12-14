// Stereoscopic 3D slider state tracking with hysteresis thresholds.
#ifndef GTASA_3DS_STEREO_STATE_H
#define GTASA_3DS_STEREO_STATE_H

struct PortStereoState {
    bool enabled;
    float slider;
    bool active;
};

#include <stdint.h>

static const float PORT_STEREO_ENTER_THRESHOLD = 0.01f;
static const float PORT_STEREO_EXIT_THRESHOLD = 0.005f;

static inline float PortStereoClampSlider(float value)
{
    if (!(value == value) || value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

static inline bool PortStereoUpdate(PortStereoState &state, float rawSlider)
{
    state.slider = PortStereoClampSlider(rawSlider);
    if (!state.enabled) {
        state.active = false;
        return false;
    }
    if (!state.active) {
        if (state.slider > PORT_STEREO_ENTER_THRESHOLD)
            state.active = true;
    } else {
        if (state.slider < PORT_STEREO_EXIT_THRESHOLD)
            state.active = false;
    }
    return state.active;
}

static inline void PortStereoSetEnabled(PortStereoState &state, bool enabled)
{
    state.enabled = enabled;
    if (!enabled)
        state.active = false;
    else if (state.slider > PORT_STEREO_ENTER_THRESHOLD)
        state.active = true;
}

static const float PORT_STEREO_MAX_NDC_SHIFT = 0.035f;
static const float PORT_STEREO_CONVERGENCE_Z = 5.0f;
static const float PORT_STEREO_CLOSE_CONVERGENCE_Z = 3.2f;
static const float PORT_STEREO_MAX_POP_RATIO = 1.15f;

// Select active stereo convergence plane based on interior or close-aim camera context.
static inline float PortStereoConvergenceForContext(bool inInterior, bool closeAim)
{
    return (inInterior || closeAim) ? PORT_STEREO_CLOSE_CONVERGENCE_Z : PORT_STEREO_CONVERGENCE_Z;
}

// Pack stereoParams uniform as (stereoX, stereoY, signedMaxPopFactor, eyeSign) for shaders.
static inline void PortStereoPackUniform(float stereoX, float stereoY, float out[4])
{
    if (!out)
        return;
    out[0] = stereoX;
    out[1] = stereoY;
    float absX = stereoX < 0.0f ? -stereoX : stereoX;
    out[2] = absX > 0.0f ? (-PORT_STEREO_MAX_POP_RATIO * absX) : 0.0f;
    out[3] = stereoX > 0.0f ? 1.0f : (stereoX < 0.0f ? -1.0f : 0.0f);
}

// Compute off-axis clip-space shift (x * w + y) along tilted 3DS horizontal axis:
// - rotated top screen maps +NDC_y left, so left eye shifts distant depth positive
static inline void PortStereoEyeParams(float slider, int eyeSign, float maxNdcShift, float convergenceZ, float *outX,
                                       float *outY)
{
    if (!outX || !outY)
        return;
    float clamped = PortStereoClampSlider(slider);
    if (eyeSign == 0 || maxNdcShift <= 0.0f || clamped <= 0.0f) {
        *outX = 0.0f;
        *outY = 0.0f;
        return;
    }
    float shift = clamped * maxNdcShift;
    float sign = eyeSign < 0 ? 1.0f : -1.0f;
    float x = sign * shift;
    *outX = x;
    *outY = -x * convergenceZ;
}

struct PortStereoSlice {
    void *cmdPtr;
    uint32_t words;
};

struct PortStereoRecorder {
    enum { MAX_SLICES = 128 };
    PortStereoSlice slices[MAX_SLICES];
    unsigned count;
    bool active;
    bool overflow;
};

// Reset recorded GPU command slice buffer and disable active capture.
static inline void PortStereoRecorderReset(PortStereoRecorder &rec)
{
    rec.count = 0;
    rec.active = false;
    rec.overflow = false;
}

// Append one submitted GPU command slice while recording, flagging overflow past capacity.
static inline bool PortStereoRecorderAdd(PortStereoRecorder &rec, void *cmdPtr, uint32_t words)
{
    if (!rec.active || !cmdPtr || words == 0)
        return false;
    if (rec.count >= PortStereoRecorder::MAX_SLICES) {
        rec.overflow = true;
        return false;
    }
    rec.slices[rec.count].cmdPtr = cmdPtr;
    rec.slices[rec.count].words = words;
    rec.count++;
    return true;
}

#endif
