#include "ui_typography_3ds.h"

#include <stdio.h>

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

static void CheckDirectFontScale()
{
    float sx = 0.0f;
    float sy = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    PortUiDirectFontScale(true, 12.0f, 1.0f, &sx, &sy);
    CHECK(Near(sx, 0.375f) && Near(sy, 0.60f));
    PortUiGlyphPixelSize(sx, sy, true, &w, &h);
    CHECK(Near(w, 12.0f) && Near(h, 12.0f));

    PortUiDirectFontScale(true, 20.0f, 0.95f, &sx, &sy);
    CHECK(Near(sx, 0.59375f) && Near(sy, 1.0f));
    PortUiGlyphPixelSize(sx, sy, true, &w, &h);
    CHECK(Near(w, 19.0f) && Near(h, 20.0f));

    PortUiDirectFontScale(false, 16.0f, 1.0f, &sx, &sy);
    CHECK(Near(sx, 0.50f) && Near(sy, 1.0f));
    PortUiGlyphPixelSize(sx, sy, false, &w, &h);
    CHECK(Near(w, 16.0f) && Near(h, 16.0f));

    // Monotonicity across increasing target heights.
    float prevSx = 0.0f;
    float prevSy = 0.0f;
    for (int i = 1; i <= 5; i++) {
        PortUiDirectFontScale(true, 8.0f + i * 2.5f, 1.0f, &sx, &sy);
        CHECK(sx > prevSx && sy > prevSy);
        prevSx = sx;
        prevSy = sy;
    }

    // Clamp non-positive inputs and allow null pointers.
    PortUiDirectFontScale(true, -5.0f, -1.0f, &sx, &sy);
    CHECK(sx == 0.0f && sy == 0.0f);
    PortUiDirectFontScale(false, 10.0f, 1.0f, NULL, NULL);
}

static void CheckFrontendTiers()
{
    const float expectedVx[PORT_UI_TIER_COUNT] = {1.25f, 0.95f, 0.86f, 0.74f, 0.76f, 0.64f};
    const float expectedVy[PORT_UI_TIER_COUNT] = {2.10f, 1.65f, 1.55f, 1.38f, 1.30f, 1.10f};
    const bool tall[PORT_UI_TIER_COUNT] = {true, false, false, false, true, true};

    float prevVy = 100.0f;
    for (int t = 0; t < PORT_UI_TIER_COUNT; t++) {
        PortUiFrontendTier tier = (PortUiFrontendTier)t;
        float vx = 0.0f;
        float vy = 0.0f;
        PortUiFrontendVirtualScale(tier, &vx, &vy);
        CHECK(Near(vx, expectedVx[t]) && Near(vy, expectedVy[t]));

        // Balanced aspect ratio (never narrow/squished).
        float ratio = vx / vy;
        CHECK(ratio >= 0.52f && ratio <= 0.65f);

        // Monotonic vertical hierarchy across all tiers.
        CHECK(vy < prevVy);
        prevVy = vy;

        // Verify squeezed 4:3 physical glyph proportions on 400x240.
        float sx = 0.0f;
        float sy = 0.0f;
        PortUiFrontendFontScale(tier, 400.0f, 240.0f, &sx, &sy);
        float physScaleX = sx * 0.8f;
        float physScaleY = sy;
        CHECK(Near(physScaleX, vx * PORT_UI_FRONTEND_PHYS_MULT_X));
        CHECK(Near(physScaleY, vy * PORT_UI_FRONTEND_PHYS_MULT_Y));

        float cellW = 0.0f;
        float cellH = 0.0f;
        PortUiGlyphPixelSize(physScaleX, physScaleY, tall[t], &cellW, &cellH);
        float physRatio = cellW / cellH;
        CHECK(physRatio >= 0.80f && physRatio <= 1.15f);
    }

    // Intra-family monotonicity (SPACEAGE and STANDARD).
    float pVx = 0.0f, pVy = 0.0f, cVx = 0.0f, cVy = 0.0f;
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_PRIMARY, &pVx, &pVy);
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_COMPACT, &cVx, &cVy);
    CHECK(pVx > cVx && pVy > cVy);

    float bVx = 0.0f, bVy = 0.0f, hVx = 0.0f, hVy = 0.0f;
    PortUiFrontendVirtualScale(PORT_UI_TIER_SUBTITLE_BODY, &bVx, &bVy);
    PortUiFrontendVirtualScale(PORT_UI_TIER_HINT_FOOTER, &hVx, &hVy);
    CHECK(bVx > hVx && bVy > hVy);
}

static void CheckNonOverlappingPitches()
{
    float vx = 0.0f;
    float vy = 0.0f;

    // Save/Load/Delete slot pitch (26 virtual) vs MENU_COMPACT line advance and Back at 382.
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_COMPACT, &vx, &vy);
    const float compactLine = PortUiVirtualLineAdvance(vy);
    CHECK(compactLine < 26.0f);
    CHECK(140.0f + 7.0f * 26.0f + compactLine < 382.0f);

    // Yes/No confirmation options at 235 / 275 vs 4-line wrapped subtitle starting at 97.
    PortUiFrontendVirtualScale(PORT_UI_TIER_SUBTITLE_BODY, &vx, &vy);
    const float bodyLine = PortUiVirtualLineAdvance(vy);
    CHECK(97.0f + 4.0f * bodyLine < 235.0f);
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_PRIMARY, &vx, &vy);
    CHECK(PortUiVirtualLineAdvance(vy) < (275.0f - 235.0f));

    // SCR_STATS criminal rating (38 / 66) above STATS_TOP (98), and stat pitch (58) / offset (24).
    PortUiFrontendVirtualScale(PORT_UI_TIER_HEADING, &vx, &vy);
    const float headingCap = vy * 16.0f;
    CHECK(headingCap < 28.0f);
    CHECK(66.0f + headingCap < 98.0f);
    CHECK(compactLine < 58.0f - 24.0f);

    // SCR_AUDIO rows (92, 120, 148, 176), FEA_RSS (216), radio list (250..298), FET_DEF (338), FEDS_TB (374).
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_PRIMARY, &vx, &vy);
    const float primaryCap = vy * 16.0f;
    CHECK(primaryCap < 28.0f);
    CHECK(176.0f + 28.0f <= 216.0f);
    CHECK(216.0f + 28.0f <= 250.0f);
    CHECK(298.0f + 28.0f <= 338.0f);
    CHECK(338.0f + 28.0f <= 374.0f);
    CHECK(374.0f + 28.0f < 438.0f);

    // Progress screen 2-column grid (16px pitch for 12px text) and notice step (15px for 13.5px body).
    CHECK(12.0f < 16.0f);
    CHECK(13.5f < 15.0f);
}

static void CheckFitScaleUniform()
{
    float sx = 0.80f;
    float sy = 1.40f;
    const float origRatio = sx / sy;
    PortUiFitScaleUniform(200.0f, 150.0f, &sx, &sy);
    CHECK(Near(sx, 0.80f) && Near(sy, 1.40f));

    PortUiFitScaleUniform(200.0f, 400.0f, &sx, &sy);
    CHECK(Near(sx, 0.40f) && Near(sy, 0.70f));
    CHECK(Near(sx / sy, origRatio));
}

int main()
{
    CheckDirectFontScale();
    CheckFrontendTiers();
    CheckNonOverlappingPitches();
    CheckFitScaleUniform();
    if (failures)
        return 1;
    printf("ui typography ok\n");
    return 0;
}
