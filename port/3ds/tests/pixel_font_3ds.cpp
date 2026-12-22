#include "pixel_font_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool Near(float value, float expected)
{
    float diff = value - expected;
    if (diff < 0.0f)
        diff = -diff;
    return diff < 0.0005f;
}

static bool IsInteger(float value)
{
    return Near(value, floorf(value + 0.5f));
}

// Synthesize a realistic 512x512 font1 alpha sheet (16x12.8 grid of 32x40 bold cells).
static void BuildSyntheticFont1(uint8_t *srcAlpha, int width, int height, uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT])
{
    memset(srcAlpha, 0, (size_t)width * (size_t)height);
    for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        propWidths[slot] = (slot == 0) ? 12u : (slot == 63 ? 12u : 22u);
        if (slot == 0 || slot == 63)
            continue;
        int row = slot >> 4;
        int col = slot & 15;
        int x0 = col * 32;
        int y0 = row * 40;
        // Draw bold 6px vertical stems and 5px crossbars with smooth anti-aliased fringes.
        for (int py = 6; py <= 30; py++) {
            for (int px = 3; px <= 21; px++) {
                bool solid = (px >= 4 && px <= 9) || (px >= 15 && px <= 20) || (py >= 16 && py <= 20);
                bool fringe = !solid && ((px == 3 || px == 10 || px == 14 || px == 21) || py == 6 || py == 30);
                uint8_t a = solid ? 255u : (fringe ? 128u : 0u);
                if (a)
                    srcAlpha[(size_t)(y0 + py) * (size_t)width + (size_t)(x0 + px)] = a;
            }
        }
    }
}

static void CheckTierSelection()
{
    // Non-STANDARD styles and slanted text must stay on fonts.txd.
    CHECK(PortPixelFontSelectTier(false, 0.0f, 0.30f, 0.60f, 1.0f) == -1);
    CHECK(PortPixelFontSelectTier(true, 0.15f, 0.30f, 0.60f, 1.0f) == -1);
    // Tiny shrunk text (< 7.5px) and large titles (> 18px) stay on fonts.txd.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.18f, 0.35f, 1.0f) == -1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.55f, 1.00f, 1.0f) == -1);
    // Extreme aspect squishing falls back to fonts.txd.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.10f, 0.60f, 1.0f) == -1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.70f, 0.60f, 1.0f) == -1);

    // Tier 0: aircraft telemetry (0.42), bottom badge pills (0.48), bottom radio (0.50).
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.21f, 0.42f, 1.0f) == 0);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.25f, 0.48f, 1.0f) == 0);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.27f, 0.52f, 1.0f) == 0);

    // Tier 1: bottom map zoom (0.55), menu descriptions (0.62), top footer (0.589), subtitles (0.643), SUBTITLE_BODY.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.28f, 0.55f, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.32f, 0.62f, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.40f, 0.589f, 0.8f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.3625f, 0.643f, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.475f, 0.696f, 0.8f) == 1);

    // Tier 2: medium STANDARD labels (0.72..0.90).
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.42f, 0.75f, 1.0f) == 2);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.48f, 0.88f, 1.0f) == 2);

    // Wide 800x240 mode maps the same visual scales to 2x-wide tiers 3..5.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.25f, 0.48f, 1.0f, true) == 3);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.32f, 0.62f, 1.0f, true) == 4);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.40f, 0.589f, 0.8f, true) == 4);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.42f, 0.75f, 1.0f, true) == 5);
    CHECK(PortPixelFontSelectTier(false, 0.0f, 0.30f, 0.60f, 1.0f, true) == -1);
}

static void CheckRuntimeBakeAndAtlasPacking()
{
    CHECK(PORT_PIXEL_FONT_GLYPH_COUNT == 156);
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildSyntheticFont1(srcAlpha, srcW, srcH, propWidths);

    // Uninitialized state reports NULL tiers.
    PortPixelFontSetTestTiers(NULL, false);
    CHECK(PortPixelFontGetTier(0) == NULL);

    // Invalid inputs must fail cleanly without writing out of bounds.
    CHECK(!PortPixelFontBakeFromFont1(NULL, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                      PORT_PIXEL_FONT_ATLAS_WIDTH * PORT_PIXEL_FONT_ATLAS_HEIGHT, tiers));
    CHECK(!PortPixelFontBakeFromFont1(srcAlpha, 32, 32, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                      PORT_PIXEL_FONT_ATLAS_WIDTH * PORT_PIXEL_FONT_ATLAS_HEIGHT, tiers));
    CHECK(!PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas, 1024u,
                                      tiers));

    // Bake all 6 tiers (3 normal 1x + 3 wide 2x) from synthetic 512x512 font1 alpha sheet.
    const bool baked =
        PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                   (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT, tiers);
    CHECK(baked);
    PortPixelFontSetTestTiers(tiers, true);

    // Track pixel occupancy to verify zero overlapping glyph boxes in the packed atlas.
    uint8_t *occupied = (uint8_t *)calloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT, 1);
    CHECK(occupied != NULL);

    int peakAlpha = 0;
    int midAlphaCount = 0;
    int prevNormalCapH = 0;
    int prevWideCapH = 0;
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier *tier = PortPixelFontGetTier(t);
        CHECK(tier != NULL);
        const int expectedHScale = (t < PORT_PIXEL_FONT_BASE_TIER_COUNT) ? 1 : 2;
        CHECK((int)tier->horizScale == expectedHScale);
        if (expectedHScale == 1) {
            CHECK(tier->capHeight > prevNormalCapH);
            prevNormalCapH = tier->capHeight;
        } else {
            CHECK(tier->capHeight > prevWideCapH);
            prevWideCapH = tier->capHeight;
            const PortPixelFontTier *base = PortPixelFontGetTier(t - PORT_PIXEL_FONT_BASE_TIER_COUNT);
            CHECK(base != NULL);
            CHECK(tier->capHeight == base->capHeight);
            CHECK(tier->cellHeight == base->cellHeight);
        }

        for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            const PortPixelFontGlyph &g = tier->glyphs[slot];
            CHECK(g.advance >= 2 * expectedHScale && g.advance <= 24 * expectedHScale);
            if (slot == 0 || slot == 63) {
                CHECK(g.width == 0 && g.height == 0);
                continue;
            }
            CHECK(g.width > 0 && g.height > 0);
            CHECK((int)g.atlasX >= 1 && (int)g.atlasY >= 1);
            CHECK((int)g.atlasX + (int)g.width < PORT_PIXEL_FONT_ATLAS_WIDTH);
            CHECK((int)g.atlasY + (int)g.height < PORT_PIXEL_FONT_ATLAS_HEIGHT);
            if (expectedHScale == 2) {
                const PortPixelFontGlyph &baseG = PortPixelFontGetTier(t - PORT_PIXEL_FONT_BASE_TIER_COUNT)->glyphs[slot];
                CHECK(g.width > baseG.width);
            }

            int glyphLit = 0;
            for (int py = 0; py < (int)g.height; py++) {
                for (int px = 0; px < (int)g.width; px++) {
                    size_t idx = (size_t)((int)g.atlasY + py) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH +
                                 (size_t)((int)g.atlasX + px);
                    CHECK(occupied[idx] == 0u);
                    occupied[idx] = 1u;
                    uint8_t a = atlas[idx];
                    if (a > peakAlpha)
                        peakAlpha = a;
                    if (a > 0u && a < 255u)
                        midAlphaCount++;
                    if (a >= 200u)
                        glyphLit++;
                }
            }
            CHECK(glyphLit > 0);
        }

        // Edge tracking adds +horizScale physical pixels to visible glyphs and leaves spaces unchanged.
        CHECK(PortPixelFontAdvancePx(t, 33, true, 0) + expectedHScale == PortPixelFontAdvancePx(t, 33, true, 1));
        CHECK(PortPixelFontAdvancePx(t, 0, true, 0) == PortPixelFontAdvancePx(t, 0, true, 1));
        CHECK(PortPixelFontAdvancePx(t, 33, false, 0) == (int)tier->monoAdvance);
    }

    // Verify full peak white on bold stems plus smooth 8-bit grayscale edge pixels.
    CHECK(peakAlpha == 255);
    CHECK(midAlphaCount > 0);
    CHECK(PortPixelFontGetTier(-1) == NULL);
    CHECK(PortPixelFontGetTier(PORT_PIXEL_FONT_TIER_COUNT) == NULL);

    free(occupied);
    free(atlas);
    free(srcAlpha);
}

// Verify a glyph whose game width is narrower than its strokes still gets a free column.
static void CheckFreeColumnAfterStrokes()
{
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildSyntheticFont1(srcAlpha, srcW, srcH, propWidths);
    // The synthetic ink ends at column 21, so widths from 8 to 40 cover tight and loose glyphs.
    for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++)
        if (slot != 63)
            propWidths[slot] = (uint8_t)(8 + (slot % 9) * 4);
    CHECK(PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     tiers));

    int widened = 0;
    int kept = 0;
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier &tier = tiers[t];
        const int hScale = (int)tier.horizScale;
        const float scaleX = tier.baseScaleX * (float)hScale;
        for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            if (slot == 63)
                continue;
            const PortPixelFontGlyph &g = tier.glyphs[slot];
            CHECK(g.width > 0);
            // A stroke is a pixel at half opacity or more; softer pixels are edges.
            int lastStroke = -1;
            for (int y = 0; y < (int)g.height; y++) {
                const uint8_t *row = atlas + (size_t)((int)g.atlasY + y) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH;
                for (int x = 0; x < (int)g.width; x++)
                    if (row[(int)g.atlasX + x] >= 128u && x > lastStroke)
                        lastStroke = x;
            }
            const int strokeEnd = (int)g.offsetX + (lastStroke >= 0 ? lastStroke + 1 : (int)g.width);
            const int scaled = (int)floorf((float)propWidths[slot] * scaleX + 0.5f);
            CHECK((int)g.advance >= strokeEnd + hScale);
            if (scaled >= strokeEnd + hScale) {
                // A width that already clears the strokes is kept as the game gives it.
                CHECK((int)g.advance == scaled);
                kept++;
            } else {
                CHECK((int)g.advance == strokeEnd + hScale);
                widened++;
            }
        }
    }
    CHECK(widened > 0 && kept > 0);

    free(atlas);
    free(srcAlpha);
}

static void CheckExactPixelQuadsAcrossModes()
{
    PortPixelFontQuadCoords q;
    const uint8_t slotA = (uint8_t)('A' - ' ');
    const PortPixelFontTier *t1 = PortPixelFontGetTier(1);
    CHECK(t1 != NULL);
    const PortPixelFontGlyph &gA = t1->glyphs[slotA];

    // 400x240 gameplay (physScaleX = 1.0, visualScaleX = 1.0): exact 1:1 texel-to-pixel.
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.3f, 100.4f, 0.62f, true, 1.0f, 1.0f, 0.0f, &q));
    CHECK(IsInteger(q.x0) && IsInteger(q.y0) && IsInteger(q.x1) && IsInteger(q.y1));
    CHECK(Near(q.x1 - q.x0, (float)gA.width));
    CHECK(Near(q.y1 - q.y0, (float)gA.height));

    // 800x240 wide squeezed frontend (physScaleX = 1.6, visualScaleX = 0.8, originX = -50): exact 1:1 800px wide tier.
    const PortPixelFontTier *t4 = PortPixelFontGetTier(4);
    CHECK(t4 != NULL);
    const PortPixelFontGlyph &gWideA = t4->glyphs[slotA];
    CHECK(PortPixelFontComputeQuad(4, slotA, 117.3f, 100.4f, 0.62f, true, 1.6f, 0.8f, -50.0f, &q));
    float physX0 = (q.x0 - (-50.0f)) * 1.6f;
    float physX1 = (q.x1 - (-50.0f)) * 1.6f;
    CHECK(IsInteger(physX0) && IsInteger(physX1));
    CHECK(Near(physX1 - physX0, (float)gWideA.width));
    CHECK(IsInteger(q.y0) && IsInteger(q.y1));

    // 800x240 full-width HUD (physScaleX = 2.0, visualScaleX = 1.0, originX = 0): exact 1:1 800px quad and advance.
    CHECK(PortPixelFontComputeQuad(4, slotA, 40.3f, 100.4f, 0.62f, true, 2.0f, 1.0f, 0.0f, &q));
    CHECK(IsInteger(q.x0 * 2.0f) && IsInteger(q.x1 * 2.0f));
    CHECK(Near((q.x1 - q.x0) * 2.0f, (float)gWideA.width));
    float advNormal = PortPixelFontAdvanceLogical(1, slotA, true, 1, 1.0f);
    float advWide = PortPixelFontAdvanceLogical(4, slotA, true, 1, 1.0f);
    CHECK(fabsf(advWide - advNormal) <= 0.6f);

    // Symmetric +/- 1px edge passes shift quad bounds by exact +/- 1 physical pixel.
    PortPixelFontQuadCoords qBase, qLeft, qRight, qUp, qDown;
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qBase));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f - 1.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qLeft));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f + 1.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qRight));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f, 100.0f - 1.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qUp));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f, 100.0f + 1.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qDown));
    CHECK(Near(qBase.x0 - qLeft.x0, 1.0f) && Near(qRight.x0 - qBase.x0, 1.0f));
    CHECK(Near(qBase.y0 - qUp.y0, 1.0f) && Near(qDown.y0 - qBase.y0, 1.0f));

    // Space returns false (emits no quad).
    CHECK(!PortPixelFontComputeQuad(1, 0, 40.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &q));
}

static void CheckEuropeanScalingAndFallback()
{
    const uint8_t slotA = (uint8_t)('A' - ' ');

    // Text the game does not narrow stays at exact 1:1 width in a narrowing language.
    CHECK(Near(PortPixelFontHorizRatio(0, 0.25f, 0.48f, 1.0f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(1, 0.32f, 0.62f, 1.0f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(1, 0.40f, 0.589f, 0.8f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(1, 0.3625f, 0.643f, 1.0f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(4, 0.40f, 0.589f, 0.8f, true, 1.0f), 1.0f));

    // European 0.8x SetScaleLang shrinks horizontal advance and quad width without altering height.
    const float euroRatioT0 = PortPixelFontHorizRatio(0, 0.25f * 0.8f, 0.48f, 1.0f, true, 1.0f);
    const float euroRatioT3 = PortPixelFontHorizRatio(3, 0.25f * 0.8f, 0.48f, 1.0f, true, 1.0f);
    CHECK(Near(euroRatioT0, 0.8f));
    CHECK(Near(euroRatioT3, 0.8f));

    const float euroFooterRatio = PortPixelFontHorizRatio(1, 0.40f * 0.8f, 0.589f, 0.8f, true, 1.0f);
    CHECK(euroFooterRatio > 0.75f && euroFooterRatio < 0.88f);
    const float euroSubRatio = PortPixelFontHorizRatio(1, 0.3625f * 0.8f, 0.643f, 1.0f, true, 1.0f);
    CHECK(euroSubRatio > 0.78f && euroSubRatio < 0.90f);

    // Help text and subtitle scales of the 400x240 screen: full-width HUD, then the 4:3 box.
    const float helpFullX = 0.52f * 0.625f;
    const float helpY = 1.1f * 240.0f / 448.0f;
    const float subFullX = 0.58f * 0.625f;
    const float subY = 1.22f * 240.0f / 448.0f;
    const float box = 0.8f;

    // A language the game does not narrow draws 1:1 glyphs in both layouts.
    CHECK(PortPixelFontHorizRatio(1, helpFullX, helpY, 1.0f, false, 1.0f) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, helpFullX * box, helpY, 1.0f, false, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, subFullX, subY, 1.0f, false, 1.0f) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, subFullX * box, subY, 1.0f, false, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(4, helpFullX * box, helpY, 1.0f, false, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(0, 0.25f * 0.8f, 0.48f, 1.0f, false, 1.0f) == 1.0f);

    // The 4:3 box alone never narrows text, whatever the language.
    CHECK(PortPixelFontHorizRatio(1, helpFullX * box, helpY, 1.0f, true, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, subFullX * box, subY, 1.0f, true, box) == 1.0f);

    // Narrowed text gets one ratio in both layouts.
    const float euroHelpFull = PortPixelFontHorizRatio(1, helpFullX * 0.8f, helpY, 1.0f, true, 1.0f);
    const float euroHelpBox = PortPixelFontHorizRatio(1, helpFullX * 0.8f * box, helpY, 1.0f, true, box);
    CHECK(euroHelpFull > 0.78f && euroHelpFull < 0.90f);
    CHECK(Near(euroHelpBox, euroHelpFull));
    const float euroSubBox = PortPixelFontHorizRatio(1, subFullX * 0.8f * box, subY, 1.0f, true, box);
    CHECK(Near(euroSubBox, PortPixelFontHorizRatio(1, subFullX * 0.8f, subY, 1.0f, true, 1.0f)));

    const float advEn = PortPixelFontAdvanceLogical(0, slotA, true, 1, 1.0f, 1.0f);
    const float advEu = PortPixelFontAdvanceLogical(0, slotA, true, 1, 1.0f, euroRatioT0);
    CHECK(Near(advEu, advEn * 0.8f));

    PortPixelFontQuadCoords qEn, qEu;
    CHECK(PortPixelFontComputeQuad(0, slotA, 40.0f, 100.0f, 0.48f, true, 1.0f, 1.0f, 0.0f, &qEn, 1.0f));
    CHECK(PortPixelFontComputeQuad(0, slotA, 40.0f, 100.0f, 0.48f, true, 1.0f, 1.0f, 0.0f, &qEu, euroRatioT0));
    CHECK(Near(qEu.x1 - qEu.x0, (qEn.x1 - qEn.x0) * 0.8f));
    CHECK(Near(qEu.y1 - qEu.y0, qEn.y1 - qEn.y0));

    // Pack all 155 full-width non-space slots across all 6 tiers without overflowing the 512x512 atlas.
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *fullSrc = (uint8_t *)calloc((size_t)srcW * (size_t)srcH, 1);
    uint8_t *fullAtlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t fullWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier fullTiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(fullSrc != NULL && fullAtlas != NULL);

    const uint8_t unbakedSlot = 100u;
    for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        fullWidths[slot] = (slot == 0) ? 12u : 30u;
        if (slot == 0 || slot == 63 || slot == (int)unbakedSlot)
            continue;
        int row = slot >> 4;
        int col = slot & 15;
        int x0 = col * 32;
        int y0 = row * 40;
        for (int py = 2; py < 38; py++) {
            for (int px = 1; px < 31; px++) {
                fullSrc[(size_t)(y0 + py) * (size_t)srcW + (size_t)(x0 + px)] = 255u;
            }
        }
    }

    CHECK(PortPixelFontBakeFromFont1(fullSrc, srcW, srcH, fullWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 28u, fullAtlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     fullTiers));
    PortPixelFontSetTestTiers(fullTiers, true);

    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier *tier = PortPixelFontGetTier(t);
        CHECK(tier != NULL);
        for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            if (slot == 63 || slot == (int)unbakedSlot)
                continue;
            const PortPixelFontGlyph &g = tier->glyphs[slot];
            CHECK(g.width > 0 && g.height > 0);
            CHECK((int)g.atlasX + (int)g.width < PORT_PIXEL_FONT_ATLAS_WIDTH);
            CHECK((int)g.atlasY + (int)g.height < PORT_PIXEL_FONT_ATLAS_HEIGHT);
        }
    }

    // Space slots stay eligible, while unbaked non-space and out-of-range slots fall back to fonts.txd.
    CHECK(PortPixelFontCanRenderSlot(1, 0));
    CHECK(PortPixelFontCanRenderSlot(1, 63));
    CHECK(PortPixelFontCanRenderSlot(1, slotA));
    CHECK(!PortPixelFontCanRenderSlot(1, unbakedSlot));
    CHECK(!PortPixelFontCanRenderSlot(1, PORT_PIXEL_FONT_GLYPH_COUNT));
    CHECK(!PortPixelFontComputeQuad(1, unbakedSlot, 40.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qEu));

    free(fullAtlas);
    free(fullSrc);
}

int main()
{
    CheckTierSelection();
    CheckRuntimeBakeAndAtlasPacking();
    CheckFreeColumnAfterStrokes();
    CheckExactPixelQuadsAcrossModes();
    CheckEuropeanScalingAndFallback();
    if (failures)
        return 1;
    printf("pixel font ok\n");
    return 0;
}
