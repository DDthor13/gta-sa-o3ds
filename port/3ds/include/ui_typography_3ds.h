#ifndef GTASA_3DS_UI_TYPOGRAPHY_H
#define GTASA_3DS_UI_TYPOGRAPHY_H

// Aspect-preserving typography helpers for the 3DS 400x240 top screen.
// CFont::PrintChar draws width = ScaleX * 32 and height = 0.5 * ScaleY * cellH
// where cellH = 32 for glyph indices >= 192 (SPACEAGE) and 40 for indices < 192 (BANK/STANDARD/HEADING).

enum PortUiFrontendTier {
    PORT_UI_TIER_TITLE,
    PORT_UI_TIER_HEADING,
    PORT_UI_TIER_MENU_PRIMARY,
    PORT_UI_TIER_MENU_COMPACT,
    PORT_UI_TIER_SUBTITLE_BODY,
    PORT_UI_TIER_HINT_FOOTER,
    PORT_UI_TIER_COUNT
};

// Direct 400x240 pixel-space and 640x448 virtual canvas dimensions.
const float PORT_UI_DIRECT_WIDTH = 400.0f;
const float PORT_UI_DIRECT_HEIGHT = 240.0f;
const float PORT_UI_VIRTUAL_WIDTH = 640.0f;
const float PORT_UI_VIRTUAL_HEIGHT = 448.0f;

// Squeezed 4:3 frontend physical-pixel scale factors on 400x240.
const float PORT_UI_FRONTEND_PHYS_MULT_X = 0.5f;
const float PORT_UI_FRONTEND_PHYS_MULT_Y = 240.0f / 448.0f;

// Compute direct pixel-space CFont scale factors preserving glyph aspect ratio.
inline void PortUiDirectFontScale(bool tallGlyph, float targetPxHeight, float widthRatio, float *outX, float *outY)
{
    const float clampedH = targetPxHeight > 0.0f ? targetPxHeight : 0.0f;
    const float clampedR = widthRatio > 0.0f ? widthRatio : 0.0f;
    const float div = tallGlyph ? 20.0f : 16.0f;
    const float sy = clampedH / div;
    const float sx = sy * (div / 32.0f) * clampedR;
    if (outX)
        *outX = sx;
    if (outY)
        *outY = sy;
}

// Return 640x448 virtual scale pair for a frontend typography tier.
inline void PortUiFrontendVirtualScale(PortUiFrontendTier tier, float *outVx, float *outVy)
{
    float vx = 0.76f;
    float vy = 1.30f;
    switch (tier) {
    case PORT_UI_TIER_TITLE:
        vx = 1.25f;
        vy = 2.10f;
        break;
    case PORT_UI_TIER_HEADING:
        vx = 0.95f;
        vy = 1.65f;
        break;
    case PORT_UI_TIER_MENU_PRIMARY:
        vx = 0.86f;
        vy = 1.55f;
        break;
    case PORT_UI_TIER_MENU_COMPACT:
        vx = 0.74f;
        vy = 1.38f;
        break;
    case PORT_UI_TIER_SUBTITLE_BODY:
        vx = 0.76f;
        vy = 1.30f;
        break;
    case PORT_UI_TIER_HINT_FOOTER:
        vx = 0.64f;
        vy = 1.10f;
        break;
    default:
        break;
    }
    if (outVx)
        *outVx = vx;
    if (outVy)
        *outVy = vy;
}

// Compute StretchX/StretchY CFont scale for squeezed 4:3 virtual frontend space.
inline void PortUiFrontendFontScale(PortUiFrontendTier tier, float screenWidth, float screenHeight, float *outX,
                                    float *outY)
{
    float vx = 0.0f;
    float vy = 0.0f;
    PortUiFrontendVirtualScale(tier, &vx, &vy);
    const float scaleX = screenWidth > 0.0f ? screenWidth / PORT_UI_VIRTUAL_WIDTH : 1.0f;
    const float scaleY = screenHeight > 0.0f ? screenHeight / PORT_UI_VIRTUAL_HEIGHT : 1.0f;
    if (outX)
        *outX = vx * scaleX;
    if (outY)
        *outY = vy * scaleY;
}

// Compute rendered physical cell width and height in pixels for a given scale.
inline void PortUiGlyphPixelSize(float physScaleX, float physScaleY, bool tallGlyph, float *outW, float *outH)
{
    const float halfH = tallGlyph ? 20.0f : 16.0f;
    if (outW)
        *outW = physScaleX * 32.0f;
    if (outH)
        *outH = physScaleY * halfH;
}

// Compute virtual CFont::GetHeight() line advance in 640x448 units for scale vy.
inline float PortUiVirtualLineAdvance(float vy)
{
    return vy * 18.0f;
}

// Shrink both horizontal and vertical scales uniformly when text exceeds maxWidth.
inline void PortUiFitScaleUniform(float maxWidth, float measuredWidth, float *ioScaleX, float *ioScaleY)
{
    if (maxWidth <= 0.0f || measuredWidth <= maxWidth || measuredWidth <= 1.0f)
        return;
    const float shrink = maxWidth / measuredWidth;
    if (ioScaleX)
        *ioScaleX *= shrink;
    if (ioScaleY)
        *ioScaleY *= shrink;
}

#endif
