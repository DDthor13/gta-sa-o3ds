#ifndef GTASA_3DS_FONT_SNAP_H
#define GTASA_3DS_FONT_SNAP_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

// Physical horizontal pixel scale across the active 2D projection bounds.
inline float PortFontPixelScaleX(float screenWidth, float left, float right)
{
    if (screenWidth <= 0.0f)
        return 1.0f;
    float span = right - left;
    return span > 0.0f ? screenWidth / span : 1.0f;
}

// Snap a coordinate onto the nearest physical screen pixel boundary.
inline float PortFontSnapToPixelGrid(float value, float scale, float origin)
{
    if (scale <= 0.0f)
        return value;
    float phys = (value - origin) * scale;
    float snapped = floorf(phys + 0.5f);
    return snapped / scale + origin;
}

// Snap base layout and scroll offset separately so scrolling lines move in rigid lockstep.
inline float PortFontSnapScrollLineY(float baseLineY, float scrollY)
{
    return PortFontSnapToPixelGrid(baseLineY, 1.0f, 0.0f) - PortFontSnapToPixelGrid(scrollY, 1.0f, 0.0f);
}

// Snap a positive monospace glyph width or advance to an integer pixel span.
inline float PortFontSnapMonospaceSpan(float span, float scale)
{
    if (span <= 0.0f || scale <= 0.0f)
        return span;
    float phys = span * scale;
    float snapped = floorf(phys + 0.5f);
    if (snapped < 1.0f)
        snapped = 1.0f;
    return snapped / scale;
}

// Snap a nonzero edge or shadow offset to an integer physical pixel distance.
inline float PortFontSnapEdgeOffset(float offset, float scale)
{
    if (offset == 0.0f || scale <= 0.0f)
        return offset;
    float sign = offset < 0.0f ? -1.0f : 1.0f;
    float snapped = floorf(fabsf(offset) * scale + 0.5f);
    if (snapped < 1.0f)
        snapped = 1.0f;
    return sign * (snapped / scale);
}

// Rescale an alpha atlas so its brightest glyph texel reaches full opacity.
inline uint8_t PortFontNormalizeAlpha(uint8_t *alpha, size_t count)
{
    if (!alpha || count == 0)
        return 0;
    uint8_t peak = 0;
    for (size_t i = 0; i < count; i++) {
        if (alpha[i] > peak)
            peak = alpha[i];
    }
    if (peak == 0 || peak == 255)
        return peak;
    uint32_t half = (uint32_t)peak / 2u;
    for (size_t i = 0; i < count; i++) {
        uint32_t v = ((uint32_t)alpha[i] * 255u + half) / (uint32_t)peak;
        alpha[i] = v > 255u ? 255u : (uint8_t)v;
    }
    return peak;
}

// Downsample an alpha font atlas 2x2 while preserving thin stroke coverage.
inline void PortFontDownsampleAlphaMip(const uint8_t *src, uint32_t srcWidth, uint32_t srcHeight, uint8_t *dst)
{
    if (!src || !dst || srcWidth < 2u || srcHeight < 2u)
        return;
    uint32_t dstWidth = srcWidth >> 1;
    uint32_t dstHeight = srcHeight >> 1;
    for (uint32_t y = 0; y < dstHeight; y++) {
        const uint8_t *row0 = src + (size_t)(y * 2u) * srcWidth;
        const uint8_t *row1 = row0 + srcWidth;
        uint8_t *out = dst + (size_t)y * dstWidth;
        for (uint32_t x = 0; x < dstWidth; x++) {
            uint32_t sx = x * 2u;
            uint32_t a00 = row0[sx];
            uint32_t a01 = row0[sx + 1u];
            uint32_t a10 = row1[sx];
            uint32_t a11 = row1[sx + 1u];
            uint32_t avg = (a00 + a01 + a10 + a11 + 2u) >> 2;
            uint32_t maxA = a00 > a01 ? a00 : a01;
            if (a10 > maxA)
                maxA = a10;
            if (a11 > maxA)
                maxA = a11;
            uint32_t result = avg >= 24u ? ((avg * 13u + maxA * 3u + 8u) >> 4) : avg;
            out[x] = result > 255u ? 255u : (uint8_t)result;
        }
    }
}

#endif
