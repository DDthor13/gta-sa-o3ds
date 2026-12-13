// Stereoscopic 3D slider state tracking with hysteresis thresholds.
#ifndef GTASA_3DS_STEREO_STATE_H
#define GTASA_3DS_STEREO_STATE_H

struct PortStereoState {
    bool enabled;
    float slider;
    bool active;
};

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

#endif
