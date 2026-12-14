#ifndef GTASA_3DS_FONT_SNAP_H
#define GTASA_3DS_FONT_SNAP_H

#include <math.h>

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

#endif
