#ifndef GTASA_3DS_PIXEL_FONT_H
#define GTASA_3DS_PIXEL_FONT_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "font_snap_3ds.h"

// Fixed dimensions for the 3-tier runtime-baked native 3DS GPU_A8 font atlas.
const int PORT_PIXEL_FONT_ATLAS_WIDTH = 256;
const int PORT_PIXEL_FONT_ATLAS_HEIGHT = 256;
const int PORT_PIXEL_FONT_GLYPH_COUNT = 192;
const int PORT_PIXEL_FONT_TIER_COUNT = 3;

struct PortPixelFontGlyph {
    uint8_t atlasX;
    uint8_t atlasY;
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

// Select a pixel-exact tier (0..2) for unslanted small STANDARD text, or -1 for fonts.txd.
inline int PortPixelFontSelectTier(bool isStandardMain, float slope, float scaleX, float scaleY, float visualScaleX)
{
    if (!isStandardMain || slope != 0.0f || scaleX <= 0.0f || scaleY <= 0.0f || visualScaleX <= 0.0f)
        return -1;
    float physCellH = scaleY * 20.0f;
    if (physCellH < 7.5f || physCellH > 18.0f)
        return -1;
    float aspect = (scaleX * visualScaleX) / scaleY;
    if (aspect < 0.34f || aspect > 0.85f)
        return -1;
    if (physCellH < 10.6f)
        return 0;
    if (physCellH < 14.2f)
        return 1;
    return 2;
}

// Bake three 1:1 native-3DS GPU_A8 tiers directly from decoded font1 alpha and fonts.dat widths.
bool PortPixelFontBakeFromFont1(const uint8_t *srcAlpha, int srcWidth, int srcHeight, const uint8_t *propWidths,
                                int propWidthCount, uint8_t unpropWidth, uint8_t *outAtlas, size_t outAtlasBytes,
                                PortPixelFontTier outTiers[PORT_PIXEL_FONT_TIER_COUNT]);

// Access active runtime-baked tier metadata (NULL when uninitialized or out of range).
const PortPixelFontTier *PortPixelFontGetTier(int tier);

// Return integer physical pixel advance for a glyph slot in the selected tier.
inline int PortPixelFontAdvancePx(int tierIndex, uint8_t slot, bool proportional, int edgeAmount)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!tier || slot >= PORT_PIXEL_FONT_GLYPH_COUNT)
        return 0;
    int base = proportional ? (int)tier->glyphs[slot].advance : (int)tier->monoAdvance;
    if (edgeAmount > 0 && slot != 0 && slot != 63)
        base += 1;
    return base;
}

// Compute pixel-aligned quad coordinates and exact integer texel UVs for one glyph.
inline bool PortPixelFontComputeQuad(int tierIndex, uint8_t slot, float x, float y, float scaleY, bool proportional,
                                     float physScaleX, float visualScaleX, float originX,
                                     PortPixelFontQuadCoords *outQuad)
{
    const PortPixelFontTier *tier = PortPixelFontGetTier(tierIndex);
    if (!tier || !outQuad || slot >= PORT_PIXEL_FONT_GLYPH_COUNT || physScaleX <= 0.0f || visualScaleX <= 0.0f)
        return false;
    const PortPixelFontGlyph &g = tier->glyphs[slot];
    if (g.width == 0 || g.height == 0)
        return false;

    float snappedX = PortFontSnapToPixelGrid(x, physScaleX, originX);
    float snappedY = PortFontSnapToPixelGrid(y, 1.0f, 0.0f);
    int glyphOffX = proportional ? (int)g.offsetX : ((int)tier->monoAdvance - (int)g.width) / 2;
    float invVisualX = 1.0f / visualScaleX;
    float capTopY = floorf(snappedY + scaleY * 9.625f - (float)tier->capHeight * 0.5f + 0.5f);

    outQuad->x0 = snappedX + (float)glyphOffX * invVisualX;
    outQuad->y0 = capTopY + (float)((int)g.offsetY - (int)tier->capTop);
    outQuad->x1 = outQuad->x0 + (float)g.width * invVisualX;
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
