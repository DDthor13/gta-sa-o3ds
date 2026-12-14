#ifndef GTASA_3DS_WIDE_AA_H
#define GTASA_3DS_WIDE_AA_H

#include <stdint.h>

// Top-screen 2D super-resolution output modes when stereoscopic 3D is inactive.
enum PortTop2DMode {
    PORT_TOP_2D_NORMAL = 0,
    PORT_TOP_2D_SSAA_2X = 1,
    PORT_TOP_2D_WIDE_800 = 2,
    PORT_TOP_2D_COUNT = 3,
};

// Clamp any external or persisted mode value to a valid PortTop2DMode.
inline int PortTop2DSanitizeMode(int mode)
{
    return (mode >= PORT_TOP_2D_NORMAL && mode < PORT_TOP_2D_COUNT) ? mode : PORT_TOP_2D_NORMAL;
}

// Resolve active top-screen mode, falling back to 400x240 during stereo 3D or unsupported wide output.
inline int PortTop2DResolveEffectiveMode(int requestedMode, bool stereoOutputActive, bool wideSupported)
{
    if (stereoOutputActive)
        return PORT_TOP_2D_NORMAL;
    int clean = PortTop2DSanitizeMode(requestedMode);
    if (clean == PORT_TOP_2D_WIDE_800 && !wideSupported)
        return PORT_TOP_2D_NORMAL;
    return clean;
}

// Return rotated PICA200 framebuffer width (LCD vertical axis).
inline int PortTop2DTargetWidth(int effectiveMode)
{
    return effectiveMode == PORT_TOP_2D_SSAA_2X ? 480 : 240;
}

// Return rotated PICA200 framebuffer height (LCD horizontal axis).
inline int PortTop2DTargetHeight(int effectiveMode)
{
    return effectiveMode == PORT_TOP_2D_WIDE_800 ? 800 : 400;
}

// Return top render target VRAM size in bytes (RGBA8 + D24S8 = 8 BPP).
inline uint32_t PortTop2DTargetBytes(int effectiveMode)
{
    return (uint32_t)PortTop2DTargetWidth(effectiveMode) * (uint32_t)PortTop2DTargetHeight(effectiveMode) * 8u;
}

// Return true when native 800x240 LCD wide output should be enabled.
inline bool PortTop2DUsesWideOutput(int effectiveMode)
{
    return effectiveMode == PORT_TOP_2D_WIDE_800;
}

// Return GX display transfer scaling selector (0 = none, 1 = 2x1 along PICA X).
inline uint32_t PortTop2DTransferScale(int effectiveMode)
{
    return effectiveMode == PORT_TOP_2D_SSAA_2X ? 1u : 0u;
}

// Return full GX display transfer flags for RGBA8-to-RGB8 top-screen output.
inline uint32_t PortTop2DTransferFlags(int effectiveMode)
{
#ifdef GX_TRANSFER_SCALING
    uint32_t scale =
        effectiveMode == PORT_TOP_2D_SSAA_2X ? (uint32_t)GX_TRANSFER_SCALE_X : (uint32_t)GX_TRANSFER_SCALE_NO;
    return (uint32_t)(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |
                      GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) |
                      GX_TRANSFER_SCALING(scale));
#else
    const uint32_t outFmtRgb8 = 1u << 12;
    const uint32_t scale = PortTop2DTransferScale(effectiveMode) << 24;
    return outFmtRgb8 | scale;
#endif
}

// Compute 4:3 centered scissor rectangle in rotated PICA200 framebuffer coordinates.
inline void PortTop2DScissorSqueezedBounds(int effectiveMode, uint32_t *left, uint32_t *top, uint32_t *right,
                                           uint32_t *bottom)
{
    const uint32_t targetW = (uint32_t)PortTop2DTargetWidth(effectiveMode);
    const uint32_t targetH = (uint32_t)PortTop2DTargetHeight(effectiveMode);
    if (left)
        *left = 0u;
    if (top)
        *top = targetH / 10u;
    if (right)
        *right = targetW;
    if (bottom)
        *bottom = (targetH * 9u) / 10u;
}

// Return compact diagnostic label for a top-screen 2D mode.
inline const char *PortTop2DModeName(int mode)
{
    switch (PortTop2DSanitizeMode(mode)) {
    case PORT_TOP_2D_SSAA_2X:
        return "2xAA";
    case PORT_TOP_2D_WIDE_800:
        return "800x240";
    default:
        return "400x240";
    }
}

#endif
