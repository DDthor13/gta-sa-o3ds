#ifndef GTASA_3DS_PIXEL_FONT_H
#define GTASA_3DS_PIXEL_FONT_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "font_snap_3ds.h"

// Fixed dimensions for the 6-tier runtime-baked native 3DS GPU_A8 font atlas.
const int PORT_PIXEL_FONT_ATLAS_WIDTH = 512;
const int PORT_PIXEL_FONT_ATLAS_HEIGHT = 512;
const int PORT_PIXEL_FONT_GLYPH_COUNT = 156;
const int PORT_PIXEL_FONT_BASE_TIER_COUNT = 3;
const int PORT_PIXEL_FONT_TIER_COUNT = 6;

struct PortPixelFontGlyph {
    uint16_t atlasX;
    uint16_t atlasY;
    uint8_t width;
    uint8_t height;
    uint8_t advance;
    int8_t offsetX;
    int8_t offsetY;
};

struct PortPixelFontTier {
    uint8_t cellHeight;
    uint8_t capTop;
    uint8_t capHeight;
    uint8_t monoAdvance;
    uint8_t horizScale;
    float baseScaleX;
    PortPixelFontGlyph glyphs[PORT_PIXEL_FONT_GLYPH_COUNT];
};

struct PortPixelFontQuadCoords {
    float x0;
    float y0;
    float x1;
    float y1;
    float u0;
    float v0;
    float u1;
    float v1;
};

// Select a native pixel-exact tier (0..2 normal, 3..5 wide 800px), or -1.
inline int PortPixelFontSelectTier(bool isStandardMain, float slope, float scaleX, float scaleY, float visualScaleX,
                                   bool wide800 = false)
{
    if (!isStandardMain || slope != 0.0f || scaleX <= 0.0f || scaleY <= 0.0f || visualScaleX <= 0.0f)
        return -1;
    float physCellH = scaleY * 20.0f;
    if (physCellH < 7.5f || physCellH > 18.0f)
        return -1;
    float aspect = (scaleX * visualScaleX) / scaleY;
    if (aspect < 0.34f || aspect > 0.85f)
        return -1;
    int baseTier = 2;
    if (physCellH < 10.6f)
        baseTier = 0;
    else if (physCellH < 14.2f)
        baseTier = 1;
    return wide800 ? (baseTier + PORT_PIXEL_FONT_BASE_TIER_COUNT) : baseTier;
}

// Bake standard 400px and wide 800px GPU_A8 tiers from font1 alpha and widths.
bool PortPixelFontBakeFromFont1(const uint8_t *srcAlpha, int srcWidth, int srcHeight, const uint8_t *propWidths,
                                int propWidthCount, uint8_t unpropWidth, uint8_t *outAtlas, size_t outAtlasBytes,
                                PortPixelFontTier outTiers[PORT_PIXEL_FONT_TIER_COUNT]);

// Access active runtime-baked tier metadata (NULL when uninitialized or out of range).
const PortPixelFontTier *PortPixelFontGetTier(int tier);

// Return true when slot is whitespace or has baked pixels in the selected tier.
inline bool PortPixelFontCanRenderSlot(int tierIndex, uint8_t slot)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!tier || slot >= PORT_PIXEL_FONT_GLYPH_COUNT)
        return false;
    if (slot == 0 || slot == 63)
        return true;
    const PortPixelFontGlyph &g = tier->glyphs[slot];
    return g.width > 0 && g.height > 0;
}

// Compute the glyph width ratio for text the game narrows for a European language.
// - every other language keeps its glyphs at exact 1:1 width
// - layoutScaleX is the HUD box factor inside scaleX, which is not narrowing
inline float PortPixelFontHorizRatio(int tierIndex, float scaleX, float scaleY, float visualScaleX,
                                     bool languageNarrows, float layoutScaleX)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!languageNarrows || !tier || scaleX <= 0.0f || scaleY <= 0.0f || visualScaleX <= 0.0f ||
        tier->baseScaleX <= 0.0f)
        return 1.0f;
    if (layoutScaleX > 0.0f && layoutScaleX < 1.0f)
        scaleX /= layoutScaleX;
    float aspect = (scaleX * visualScaleX) / scaleY;
    if (aspect >= 0.47f)
        return 1.0f;
    float byTier = (scaleX * visualScaleX) / tier->baseScaleX;
    float byAspect = aspect / 0.52f;
    float ratio = byTier < byAspect ? byTier : byAspect;
    if (ratio < 0.65f)
        ratio = 0.65f;
    if (ratio > 1.0f)
        ratio = 1.0f;
    return ratio;
}

// Return integer physical pixel advance for a glyph slot in the selected tier.
inline int PortPixelFontAdvancePx(int tierIndex, uint8_t slot, bool proportional, int edgeAmount)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!tier || slot >= PORT_PIXEL_FONT_GLYPH_COUNT)
        return 0;
    int base = proportional ? (int)tier->glyphs[slot].advance : (int)tier->monoAdvance;
    int hScale = tier->horizScale > 0 ? (int)tier->horizScale : 1;
    if (edgeAmount > 0 && slot != 0 && slot != 63)
        base += hScale;
    return base;
}

// Convert integer physical glyph advance into logical screen coordinates for the active tier.
inline float PortPixelFontAdvanceLogical(int tierIndex, uint8_t slot, bool proportional, int edgeAmount,
                                         float visualScaleX, float horizRatio = 1.0f)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!tier || visualScaleX <= 0.0f)
        return 0.0f;
    if (horizRatio <= 0.0f)
        horizRatio = 1.0f;
    float hScale = tier->horizScale > 0 ? (float)tier->horizScale : 1.0f;
    return ((float)PortPixelFontAdvancePx(tierIndex, slot, proportional, edgeAmount) * horizRatio) /
           (visualScaleX * hScale);
}

// Compute pixel-aligned quad coordinates and exact integer texel UVs for one glyph.
inline bool PortPixelFontComputeQuad(int tierIndex, uint8_t slot, float x, float y, float scaleY, bool proportional,
                                     float physScaleX, float visualScaleX, float originX,
                                     PortPixelFontQuadCoords *outQuad, float horizRatio = 1.0f)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!tier || !outQuad || slot >= PORT_PIXEL_FONT_GLYPH_COUNT || physScaleX <= 0.0f || visualScaleX <= 0.0f)
        return false;
    const PortPixelFontGlyph &g = tier->glyphs[slot];
    if (g.width == 0 || g.height == 0)
        return false;
    if (horizRatio <= 0.0f)
        horizRatio = 1.0f;

    float snappedX = PortFontSnapToPixelGrid(x, physScaleX, originX);
    float snappedY = PortFontSnapToPixelGrid(y, 1.0f, 0.0f);
    int glyphOffX = proportional ? (int)g.offsetX : ((int)tier->monoAdvance - (int)g.width) / 2;
    float hScale = tier->horizScale > 0 ? (float)tier->horizScale : 1.0f;
    float glyphScaleX = horizRatio / (visualScaleX * hScale);
    float capTopY = floorf(snappedY + scaleY * 9.625f - (float)tier->capHeight * 0.5f + 0.5f);

    outQuad->x0 = snappedX + (float)glyphOffX * glyphScaleX;
    outQuad->y0 = capTopY + (float)((int)g.offsetY - (int)tier->capTop);
    outQuad->x1 = outQuad->x0 + (float)g.width * glyphScaleX;
    outQuad->y1 = outQuad->y0 + (float)g.height;

    const float invW = 1.0f / (float)PORT_PIXEL_FONT_ATLAS_WIDTH;
    const float invH = 1.0f / (float)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    outQuad->u0 = (float)g.atlasX * invW;
    outQuad->v0 = (float)g.atlasY * invH;
    outQuad->u1 = (float)((int)g.atlasX + (int)g.width) * invW;
    outQuad->v1 = (float)((int)g.atlasY + (int)g.height) * invH;
    return true;
}

#if defined(GTASA_3DS_HOST_TEST)
void PortPixelFontSetTestTiers(const PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT], bool ready);
#endif

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
// Cache decoded font1 level-0 alpha temporarily until CFont::Initialise bakes native tiers.
void PortPixelFontCacheSourceAlpha(const uint8_t *alpha, int width, int height);
// Bake native 1:1 tiers from cached font1 alpha and upload the GPU_A8 atlas.
void PortPixelFontInit(const uint8_t *propWidths, int propWidthCount, uint8_t unpropWidth);
void PortPixelFontShutdown();
bool PortPixelFontReady();
void PortPixelFontSetRenderState();
#endif

#endif
