#include "pixel_font_3ds.h"

#include <math.h>
#include <stdio.h>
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
}

static void CheckAtlasAndGlyphCoverage()
{
    uint8_t atlas[PORT_PIXEL_FONT_ATLAS_WIDTH * PORT_PIXEL_FONT_ATLAS_HEIGHT];
    memset(atlas, 0x55, sizeof(atlas));
    PortPixelFontExpandAtlas(atlas, sizeof(atlas));

    // Only strict 0 or 255 values exist in the binary pixel-hinted atlas.
    int litCount = 0;
    for (size_t i = 0; i < sizeof(atlas); i++) {
        CHECK(atlas[i] == 0u || atlas[i] == 255u);
        if (atlas[i] == 255u)
            litCount++;
    }
    CHECK(litCount > 5000);

    int prevCapH = 0;
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier *tier = PortPixelFontGetTier(t);
        CHECK(tier != NULL);
        CHECK(tier->capHeight > prevCapH);
        prevCapH = tier->capHeight;

        // Every visible slot (except space 0 and nbsp 63) must have valid atlas bounds and lit pixels.
        for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            const PortPixelFontGlyph &g = tier->glyphs[slot];
            CHECK(g.advance >= 2 && g.advance <= 12);
            if (slot == 0 || slot == 63) {
                CHECK(g.width == 0 && g.height == 0);
                continue;
            }
            CHECK(g.width > 0 && g.height > 0);
            CHECK((int)g.atlasX + (int)g.width < PORT_PIXEL_FONT_ATLAS_WIDTH);
            CHECK((int)g.atlasY + (int)g.height < PORT_PIXEL_FONT_ATLAS_HEIGHT);
            int glyphLit = 0;
            for (int py = 0; py < (int)g.height; py++) {
                for (int px = 0; px < (int)g.width; px++) {
                    if (atlas[((int)g.atlasY + py) * PORT_PIXEL_FONT_ATLAS_WIDTH + (int)g.atlasX + px] == 255u)
                        glyphLit++;
                }
            }
            CHECK(glyphLit > 0);
        }

        // Digits 0..9 must share identical tabular advance within each tier.
        int digitAdv = tier->glyphs[16].advance;
        for (int d = 17; d <= 25; d++)
            CHECK((int)tier->glyphs[d].advance == digitAdv);

        // Edge tracking adds +1px to visible glyphs and leaves spaces unchanged.
        CHECK(PortPixelFontAdvancePx(t, 33, true, 0) + 1 == PortPixelFontAdvancePx(t, 33, true, 1));
        CHECK(PortPixelFontAdvancePx(t, 0, true, 0) == PortPixelFontAdvancePx(t, 0, true, 1));
        CHECK(PortPixelFontAdvancePx(t, 33, false, 0) == (int)tier->monoAdvance);
    }
    CHECK(PortPixelFontGetTier(-1) == NULL);
    CHECK(PortPixelFontGetTier(PORT_PIXEL_FONT_TIER_COUNT) == NULL);
}

static void CheckExactPixelQuadsAcrossModes()
{
    PortPixelFontQuadCoords q;
    const uint8_t slotA = (uint8_t)('A' - ' ');
    const PortPixelFontTier *t1 = PortPixelFontGetTier(1);
    const PortPixelFontGlyph &gA = t1->glyphs[slotA];

    // 400x240 gameplay (physScaleX = 1.0, visualScaleX = 1.0): exact 1:1 texel-to-pixel.
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.3f, 100.4f, 0.62f, true, 1.0f, 1.0f, 0.0f, &q));
    CHECK(IsInteger(q.x0) && IsInteger(q.y0) && IsInteger(q.x1) && IsInteger(q.y1));
    CHECK(Near(q.x1 - q.x0, (float)gA.width));
    CHECK(Near(q.y1 - q.y0, (float)gA.height));

    // 800x240 wide squeezed frontend (physScaleX = 1.6, visualScaleX = 0.8, originX = -50): exact 2:1 integer wide px.
    CHECK(PortPixelFontComputeQuad(1, slotA, 117.3f, 100.4f, 0.62f, true, 1.6f, 0.8f, -50.0f, &q));
    float physX0 = (q.x0 - (-50.0f)) * 1.6f;
    float physX1 = (q.x1 - (-50.0f)) * 1.6f;
    CHECK(IsInteger(physX0) && IsInteger(physX1));
    CHECK(Near(physX1 - physX0, (float)gA.width * 2.0f));
    CHECK(IsInteger(q.y0) && IsInteger(q.y1));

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

int main()
{
    CheckTierSelection();
    CheckAtlasAndGlyphCoverage();
    CheckExactPixelQuadsAcrossModes();
    if (failures)
        return 1;
    printf("pixel font ok\n");
    return 0;
}
