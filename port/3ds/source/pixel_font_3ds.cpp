#include "pixel_font_3ds.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
#include <rwcore.h>
#include "render_hooks_3ds.h"
#endif

namespace {

struct TierSpec {
    float scaleX;
    int dstHeight;
    int fallbackCapTop;
    int fallbackCapHeight;
    uint8_t horizScale;
};

// Native 3DS 1x (400px/320px) and 2x-wide (800px) tier targets matching font1 proportions.
const TierSpec kTierSpecs[PORT_PIXEL_FONT_TIER_COUNT] = {
    {0.25f, 10, 1, 6, 1},
    {0.30f, 12, 1, 7, 1},
    {0.37f, 15, 2, 9, 1},
    {0.50f, 10, 1, 6, 2},
    {0.60f, 12, 1, 7, 2},
    {0.74f, 15, 2, 9, 2},
};

const float BAKE_SHARPEN = 0.65f;
const float BAKE_GAMMA = 0.72f;
const float BAKE_THRESHOLD_LO = 40.0f;
const float BAKE_THRESHOLD_HI = 235.0f;
// Alpha from which a baked pixel reads as part of a stroke, not as its soft edge.
const uint8_t BAKE_STROKE_ALPHA = 128u;
const int MAX_CELL_W = 24;
const int MAX_CELL_H = 18;
const uint8_t REF_CAP_SLOT = (uint8_t)('H' - ' ');

PortPixelFontTier g_tiers[PORT_PIXEL_FONT_TIER_COUNT];
bool g_tiersReady = false;

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
RwTexture *g_pixelFontTexture = NULL;
uint8_t *g_sourceAlpha = NULL;
int g_sourceWidth = 0;
int g_sourceHeight = 0;

void FreeSourceAlpha()
{
    free(g_sourceAlpha);
    g_sourceAlpha = NULL;
    g_sourceWidth = 0;
    g_sourceHeight = 0;
}
#endif

int ClampInt(int v, int lo, int hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

float ClampFloat(float v, float lo, float hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

void BuildToneLut(uint8_t lut[256])
{
    for (int i = 0; i < 256; i++) {
        float v = (float)i;
        if (v <= BAKE_THRESHOLD_LO) {
            lut[i] = 0u;
        } else if (v >= BAKE_THRESHOLD_HI) {
            lut[i] = 255u;
        } else {
            float n = (v - BAKE_THRESHOLD_LO) / (BAKE_THRESHOLD_HI - BAKE_THRESHOLD_LO);
            int mapped = (int)floorf(powf(n, BAKE_GAMMA) * 255.0f + 0.5f);
            lut[i] = (uint8_t)ClampInt(mapped, 0, 255);
        }
    }
}

void ResampleGlyphCell(const uint8_t *srcAlpha, int srcWidth, int srcHeight, int slot, int dstW, int dstH,
                       const uint8_t toneLut[256], uint8_t outPixels[MAX_CELL_H * MAX_CELL_W])
{
    const int row = slot >> 4;
    const int col = slot & 15;
    const float cellW = (float)srcWidth / 16.0f;
    const float cellH = (float)srcHeight / 12.8f;
    const float cellX0 = (float)col * cellW;
    const float cellY0 = (float)row * cellH;
    // Inset slightly inside each cell to avoid bleeding from neighbor glyphs.
    const float cropX0 = cellX0 + cellW * (0.5f / 32.0f);
    const float cropW = cellW * (31.0f / 32.0f);
    const float cropY0 = cellY0 + cellH * (2.0f / 40.0f);
    const float cropH = cellH * (36.0f / 40.0f);

    float boxBuf[MAX_CELL_H * MAX_CELL_W];
    for (int dy = 0; dy < dstH; dy++) {
        const float ya = cropY0 + (float)dy * cropH / (float)dstH;
        const float yb = cropY0 + (float)(dy + 1) * cropH / (float)dstH;
        const int iy0 = ClampInt((int)floorf(ya), 0, srcHeight - 1);
        const int iy1 = ClampInt((int)ceilf(yb) - 1, 0, srcHeight - 1);

        for (int dx = 0; dx < dstW; dx++) {
            const float xa = cropX0 + (float)dx * cropW / (float)dstW;
            const float xb = cropX0 + (float)(dx + 1) * cropW / (float)dstW;
            const int ix0 = ClampInt((int)floorf(xa), 0, srcWidth - 1);
            const int ix1 = ClampInt((int)ceilf(xb) - 1, 0, srcWidth - 1);

            float acc = 0.0f;
            float wsum = 0.0f;
            for (int sy = iy0; sy <= iy1; sy++) {
                float wy = ((float)(sy + 1) < yb ? (float)(sy + 1) : yb) - ((float)sy > ya ? (float)sy : ya);
                if (wy <= 0.0f)
                    continue;
                const uint8_t *srcRow = srcAlpha + (size_t)sy * (size_t)srcWidth;
                for (int sx = ix0; sx <= ix1; sx++) {
                    float wx = ((float)(sx + 1) < xb ? (float)(sx + 1) : xb) - ((float)sx > xa ? (float)sx : xa);
                    if (wx <= 0.0f)
                        continue;
                    float wt = wx * wy;
                    acc += (float)srcRow[sx] * wt;
                    wsum += wt;
                }
            }
            boxBuf[dy * dstW + dx] = (wsum > 0.0f) ? (acc / wsum) : 0.0f;
        }
    }

    // Apply mild 4-neighbor unsharp lift and contrast curve for bold GTA legibility.
    for (int dy = 0; dy < dstH; dy++) {
        for (int dx = 0; dx < dstW; dx++) {
            float v = boxBuf[dy * dstW + dx];
            float nb = 0.0f;
            int nc = 0;
            if (dy > 0) {
                nb += boxBuf[(dy - 1) * dstW + dx];
                nc++;
            }
            if (dy + 1 < dstH) {
                nb += boxBuf[(dy + 1) * dstW + dx];
                nc++;
            }
            if (dx > 0) {
                nb += boxBuf[dy * dstW + (dx - 1)];
                nc++;
            }
            if (dx + 1 < dstW) {
                nb += boxBuf[dy * dstW + (dx + 1)];
                nc++;
            }
            if (nc > 0)
                v += BAKE_SHARPEN * (v - nb / (float)nc);
            int iv = ClampInt((int)floorf(ClampFloat(v, 0.0f, 255.0f) + 0.5f), 0, 255);
            outPixels[dy * dstW + dx] = toneLut[iv];
        }
    }
}

}  // namespace

bool PortPixelFontBakeFromFont1(const uint8_t *srcAlpha, int srcWidth, int srcHeight, const uint8_t *propWidths,
                                int propWidthCount, uint8_t unpropWidth, uint8_t *outAtlas, size_t outAtlasBytes,
                                PortPixelFontTier outTiers[PORT_PIXEL_FONT_TIER_COUNT])
{
    const size_t expectedBytes = (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    if (!srcAlpha || !propWidths || !outAtlas || !outTiers)
        return false;
    if (srcWidth < 64 || srcHeight < 64 || propWidthCount < PORT_PIXEL_FONT_GLYPH_COUNT ||
        outAtlasBytes < expectedBytes)
        return false;

    memset(outAtlas, 0, expectedBytes);
    memset(outTiers, 0, sizeof(PortPixelFontTier) * PORT_PIXEL_FONT_TIER_COUNT);

    uint8_t toneLut[256];
    BuildToneLut(toneLut);

    int cursorX = 1;
    int cursorY = 1;
    int shelfH = 0;
    int packedTotal = 0;
    uint8_t cellPixels[MAX_CELL_H * MAX_CELL_W];

    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const TierSpec &spec = kTierSpecs[t];
        const int dstW = ClampInt((int)floorf(32.0f * spec.scaleX + 0.5f), 4, MAX_CELL_W);
        const int dstH = ClampInt(spec.dstHeight, 6, MAX_CELL_H);

        PortPixelFontTier &tier = outTiers[t];
        tier.cellHeight = (uint8_t)dstH;
        tier.capTop = (uint8_t)spec.fallbackCapTop;
        tier.capHeight = (uint8_t)spec.fallbackCapHeight;
        tier.horizScale = spec.horizScale;
        tier.baseScaleX = spec.scaleX / (float)spec.horizScale;
        const int hScale = (int)spec.horizScale;
        const int monoPx = (int)floorf((float)(unpropWidth ? unpropWidth : 24u) * spec.scaleX + 0.5f);
        tier.monoAdvance = (uint8_t)ClampInt(monoPx, 4 * hScale, 48);

        for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            PortPixelFontGlyph &glyph = tier.glyphs[slot];
            const int rawWidth = (int)propWidths[slot];
            const int advPx = (int)floorf((float)rawWidth * spec.scaleX + 0.5f);
            glyph.advance = (uint8_t)ClampInt(advPx, (slot == 0) ? (2 * hScale) : hScale, 48);
            if (slot == 0)
                continue;

            ResampleGlyphCell(srcAlpha, srcWidth, srcHeight, slot, dstW, dstH, toneLut, cellPixels);

            int minX = dstW;
            int maxX = -1;
            int minY = dstH;
            int maxY = -1;
            int strokeMaxX = -1;
            for (int y = 0; y < dstH; y++) {
                for (int x = 0; x < dstW; x++) {
                    if (cellPixels[y * dstW + x] >= BAKE_STROKE_ALPHA && x > strokeMaxX)
                        strokeMaxX = x;
                    if (cellPixels[y * dstW + x] != 0u) {
                        if (x < minX)
                            minX = x;
                        if (x > maxX)
                            maxX = x;
                        if (y < minY)
                            minY = y;
                        if (y > maxY)
                            maxY = y;
                    }
                }
            }
            if (maxX < minX || maxY < minY)
                continue;

            const int gw = maxX - minX + 1;
            const int gh = maxY - minY + 1;
            if (cursorX + gw + 1 > PORT_PIXEL_FONT_ATLAS_WIDTH) {
                cursorY += shelfH + 1;
                cursorX = 1;
                shelfH = 0;
            }
            if (cursorY + gh + 1 > PORT_PIXEL_FONT_ATLAS_HEIGHT)
                continue;

            for (int y = 0; y < gh; y++) {
                uint8_t *dstRow =
                    outAtlas + (size_t)(cursorY + y) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH + (size_t)cursorX;
                const uint8_t *srcRow = cellPixels + (minY + y) * dstW + minX;
                memcpy(dstRow, srcRow, (size_t)gw);
            }

            glyph.atlasX = (uint16_t)cursorX;
            glyph.atlasY = (uint16_t)cursorY;
            glyph.width = (uint8_t)gw;
            glyph.height = (uint8_t)gh;
            glyph.offsetX = (int8_t)minX;
            glyph.offsetY = (int8_t)minY;
            // Leave one column after the last stroke so neighbouring strokes never touch.
            // - a soft edge may sit in that column; a glyph of soft pixels only counts in full
            const int strokeEnd = (strokeMaxX >= 0 ? strokeMaxX : maxX) + 1;
            const int inkAdvance = strokeEnd + hScale;
            if ((int)glyph.advance < inkAdvance)
                glyph.advance = (uint8_t)ClampInt(inkAdvance, 2 * hScale, 48);

            if (slot == (int)REF_CAP_SLOT) {
                tier.capTop = (uint8_t)minY;
                tier.capHeight = (uint8_t)gh;
            }

            cursorX += gw + 1;
            if (gh > shelfH)
                shelfH = gh;
            packedTotal++;
        }
    }

    return packedTotal > 0;
}

const PortPixelFontTier *PortPixelFontGetTier(int tier)
{
    if (!g_tiersReady || tier < 0 || tier >= PORT_PIXEL_FONT_TIER_COUNT)
        return NULL;
    return &g_tiers[tier];
}

#if defined(GTASA_3DS_HOST_TEST)
void PortPixelFontSetTestTiers(const PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT], bool ready)
{
    if (tiers && ready) {
        memcpy(g_tiers, tiers, sizeof(g_tiers));
        g_tiersReady = true;
    } else {
        memset(g_tiers, 0, sizeof(g_tiers));
        g_tiersReady = false;
    }
}
#endif

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
void PortPixelFontCacheSourceAlpha(const uint8_t *alpha, int width, int height)
{
    FreeSourceAlpha();
    if (!alpha || width < 64 || height < 64 || width > 1024 || height > 1024)
        return;
    const size_t bytes = (size_t)width * (size_t)height;
    g_sourceAlpha = (uint8_t *)malloc(bytes);
    if (!g_sourceAlpha)
        return;
    memcpy(g_sourceAlpha, alpha, bytes);
    g_sourceWidth = width;
    g_sourceHeight = height;
}

void PortPixelFontInit(const uint8_t *propWidths, int propWidthCount, uint8_t unpropWidth)
{
    if (g_pixelFontTexture) {
        FreeSourceAlpha();
        return;
    }
    if (!g_sourceAlpha)
        return;

    const size_t atlasBytes = (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    const size_t tiersBytes = sizeof(PortPixelFontTier) * PORT_PIXEL_FONT_TIER_COUNT;
    uint8_t *atlas = (uint8_t *)malloc(atlasBytes);
    PortPixelFontTier *bakedTiers = (PortPixelFontTier *)malloc(tiersBytes);
    if (!atlas || !bakedTiers) {
        free(bakedTiers);
        free(atlas);
        FreeSourceAlpha();
        return;
    }

    const bool baked = PortPixelFontBakeFromFont1(g_sourceAlpha, g_sourceWidth, g_sourceHeight, propWidths,
                                                  propWidthCount, unpropWidth, atlas, atlasBytes, bakedTiers);
    FreeSourceAlpha();
    if (!baked) {
        free(bakedTiers);
        free(atlas);
        return;
    }

    RwRaster *raster =
        PortRenderCreateAlphaFontRaster(PORT_PIXEL_FONT_ATLAS_WIDTH, PORT_PIXEL_FONT_ATLAS_HEIGHT, atlas, true);
    free(atlas);
    if (!raster) {
        free(bakedTiers);
        return;
    }
    RwTexture *texture = RwTextureCreate(raster);
    if (!texture) {
        RwRasterDestroy(raster);
        free(bakedTiers);
        return;
    }
    RwTextureSetName(texture, "font1_px");
    RwTextureSetFilterMode(texture, rwFILTERNEAREST);
    RwTextureSetAddressingU(texture, rwTEXTUREADDRESSCLAMP);
    RwTextureSetAddressingV(texture, rwTEXTUREADDRESSCLAMP);
    memcpy(g_tiers, bakedTiers, tiersBytes);
    free(bakedTiers);
    g_tiersReady = true;
    g_pixelFontTexture = texture;
}

void PortPixelFontShutdown()
{
    FreeSourceAlpha();
    g_tiersReady = false;
    if (!g_pixelFontTexture)
        return;
    RwTextureDestroy(g_pixelFontTexture);
    g_pixelFontTexture = NULL;
}

bool PortPixelFontReady()
{
    return g_pixelFontTexture != NULL && g_tiersReady;
}

void PortPixelFontSetRenderState()
{
    if (!g_pixelFontTexture)
        return;
    // Rely on per-raster nearestOnly clamping to avoid leaking global filter state.
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)RwTextureGetRaster(g_pixelFontTexture));
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
}
#endif
