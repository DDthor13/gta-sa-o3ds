#ifndef GTASA_3DS_CORONA_BATCH_H
#define GTASA_3DS_CORONA_BATCH_H

#include <stddef.h>

// Tracks active texture raster, projection mode, and depth-test state across corona draws.
struct PortCoronaBatchState {
    const void *raster;
    bool is3D;
    bool zTestEnabled;
};

// Actions emitted by a corona batch transition before buffering the next sprite.
struct PortCoronaBatchActions {
    bool flush;
    bool setRaster;
    bool setZTest;
    bool zTestValue;
};

// Initializes corona batch state to match render entry defaults with depth test enabled.
inline void PortCoronaBatchInit(PortCoronaBatchState &state)
{
    state.raster = NULL;
    state.is3D = true;
    state.zTestEnabled = true;
}

// Computes required sprite buffer flushes and state updates for the next corona draw.
inline PortCoronaBatchActions PortCoronaBatchTransition(PortCoronaBatchState &state, const void *nextRaster,
                                                          bool nextIs3D)
{
    PortCoronaBatchActions actions;
    actions.flush = (state.raster != NULL) && (state.raster != nextRaster || state.is3D != nextIs3D);
    // Flushing buffered 2D sprites restores hardware depth testing to enabled.
    if (actions.flush && !state.is3D)
        state.zTestEnabled = true;
    actions.setRaster = (state.raster != nextRaster);
    actions.setZTest = (state.zTestEnabled != nextIs3D);
    actions.zTestValue = nextIs3D;
    state.raster = nextRaster;
    state.is3D = nextIs3D;
    state.zTestEnabled = nextIs3D;
    return actions;
}

// Applies near-camera depth fade matching unbuffered rotated sprite rendering, returning false when culled.
inline bool PortCoronaApplyNearFade(float screenZ, unsigned char &r, unsigned char &g, unsigned char &b,
                                    short &intensity16)
{
    if (screenZ < 1.3f)
        return false;
    if (screenZ < 2.3f)
    {
        int scale = (int)((screenZ - 1.3f) * 255.0f);
        r = (unsigned char)((r * scale) >> 8);
        g = (unsigned char)((g * scale) >> 8);
        b = (unsigned char)((b * scale) >> 8);
        intensity16 = (short)((intensity16 * scale) >> 8);
    }
    return true;
}

#endif
