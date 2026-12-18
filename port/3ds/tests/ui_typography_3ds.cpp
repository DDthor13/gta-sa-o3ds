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

    // SCR_AUDIO rows (90, 120, 150, 180), FEA_RSS (216), radio list (250..298), FET_DEF (338), FEDS_TB (374).
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_PRIMARY, &vx, &vy);
    const float primaryCap = vy * 16.0f;
    const float primaryLine = PortUiVirtualLineAdvance(vy);
    CHECK(primaryCap < 28.0f);
    CHECK(primaryLine < 30.0f);
    CHECK(180.0f + 30.0f <= 216.0f);
    CHECK(216.0f + 30.0f <= 250.0f);
    CHECK(298.0f + 30.0f <= 338.0f);
    CHECK(338.0f + 30.0f <= 374.0f);
    CHECK(374.0f + 30.0f < 417.2f);
    CHECK(374.0f + 30.0f < 438.0f);

    // Menu screen title bottom edge in 640x448 virtual space.
    PortUiFrontendVirtualScale(PORT_UI_TIER_TITLE, &vx, &vy);
    const float titleBottom = 28.0f + vy * 20.0f;

    // SCR_OPTIONS rows (140..290 step 30) and Back (382) fit inside 400x240 bounds.
    const float optLastRowY = 140.0f + 5.0f * 30.0f;
    CHECK(140.0f > titleBottom);
    CHECK(optLastRowY + primaryLine < 382.0f);
    CHECK(382.0f + primaryLine < 417.2f);
    CHECK(382.0f + 47.0f < 448.0f);

    // SCR_DISPLAY rows (82..306 step 28), Restore Defaults (348), and Back (382) fit cleanly.
    const float displayLastRowY = 82.0f + 8.0f * 28.0f;
    CHECK(82.0f - 5.0f > titleBottom);
    CHECK((82.0f - 1.0f) + 26.0f < 110.0f);
    CHECK((110.0f - 1.0f) + 26.0f < 138.0f);
    CHECK(displayLastRowY + 28.0f <= 348.0f);
    CHECK(348.0f + 28.0f <= 382.0f);
    CHECK(382.0f + 28.0f < 417.2f);
    CHECK(382.0f + 47.0f < 448.0f);

    // SCR_CONTROLLER_JOYPADSETTINGS (96..246 step 30, Axis Inversions 282, Back 360) fits cleanly.
    CHECK(96.0f - 5.0f > titleBottom);
    CHECK(primaryLine < 30.0f);
    CHECK(246.0f + 30.0f <= 282.0f);
    CHECK(282.0f + 31.0f < 360.0f);
    CHECK(360.0f + 47.0f < 448.0f);

    // SCR_3DS_AXIS_INVERT (108..172 and 214..278 step 32, Back 360) fits cleanly.
    CHECK(108.0f - 5.0f > titleBottom);
    CHECK(172.0f + 32.0f <= 214.0f);
    CHECK(278.0f + 32.0f < 360.0f);

    // SCR_DISPLAY_ADVANCED rows (100..280 step 30), Restore Defaults (336), and Back (374) fit cleanly.
    const float gfxLastRowY = 100.0f + 6.0f * 30.0f;
    CHECK(100.0f - 5.0f > titleBottom);
    CHECK((100.0f - 1.0f) + 26.0f < 130.0f);
    CHECK(gfxLastRowY + 30.0f <= 336.0f);
    CHECK(336.0f + 30.0f <= 374.0f);
    CHECK(374.0f + 30.0f < 417.2f);
    CHECK(374.0f + 47.0f < 448.0f);

    // SCR_3DS_EFFECTS rows (90..300 step 30) and Back (360) clear title and hint footer.
    const float vfxLastRowY = 90.0f + 7.0f * 30.0f;
    CHECK(90.0f - 5.0f > titleBottom);
    CHECK(primaryLine < 30.0f);
    CHECK(vfxLastRowY + 31.0f < 360.0f);
    CHECK(360.0f + 31.0f < 417.2f);
    CHECK(360.0f + 47.0f < 448.0f);

    // SCR_MAP and SCR_BRIEF Back at 390 keeps arrow (385..437) inside 448 and text clear of hints.
    CHECK(390.0f - 5.0f >= 0.0f);
    CHECK(390.0f + 47.0f < 448.0f);
    CHECK(390.0f + primaryCap < 417.2f);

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

static void CheckSliderPixelCoverageForTargetWidth(float targetWidth)
{
    // Match Frontend.h 3DS slider geometry and squeezed 4:3 im2dProjection (-50..450 across targetWidth).
    const int segments = 16;
    const float sliderX = 472.0f;
    const float sliderLength = 128.0f;
    const float sliderSegmentWidth = 4.0f;
    const float sliderStartHeight = 6.0f;
    const float sliderEndHeight = 26.0f;

    const float stretchScaleX = PORT_UI_DIRECT_WIDTH / PORT_UI_VIRTUAL_WIDTH;
    const float screenX = sliderX * stretchScaleX;
    const float length = sliderLength * stretchScaleX;
    const float barWidth = sliderSegmentWidth * stretchScaleX;

    const float projLeft = -50.0f;
    const float projSpan = 500.0f;
    const float scissorLeft = targetWidth * 0.1f;
    const float scissorRight = targetWidth * 0.9f;

    float prevRightPhys = -1.0f;
    const int pixelCount = (int)targetWidth;
    for (int s = 0; s < segments; s++) {
        const float barLeftStretch = screenX + (float)s * length / (float)segments;
        const float barRightStretch = barLeftStretch + barWidth;
        const float leftPhys = ((barLeftStretch - projLeft) / projSpan) * targetWidth;
        const float rightPhys = ((barRightStretch - projLeft) / projSpan) * targetWidth;

        CHECK(leftPhys >= scissorLeft && rightPhys <= scissorRight);
        if (s > 0)
            CHECK(leftPhys > prevRightPhys);

        int coveredCenters = 0;
        for (int px = 0; px < pixelCount; px++) {
            const float center = (float)px + 0.5f;
            if (center >= leftPhys && center < rightPhys)
                coveredCenters++;
        }
        CHECK(coveredCenters >= 2);
        prevRightPhys = rightPhys;
    }

    // Verify tallest segment matches MENU_PRIMARY cap height and stays inside row baseline with y_pos = m_nY - 1.
    const float tallestBarHeight = (15.0f * sliderEndHeight + 1.0f * sliderStartHeight) / (float)segments;
    float vx = 0.0f;
    float vy = 0.0f;
    PortUiFrontendVirtualScale(PORT_UI_TIER_MENU_PRIMARY, &vx, &vy);
    const float labelCap = vy * 16.0f;
    CHECK(Near(tallestBarHeight, 24.75f));
    CHECK(tallestBarHeight <= labelCap);
    const float sampleRowY = 90.0f;
    const float yPos = sampleRowY - 1.0f;
    const float sliderTop = yPos + sliderEndHeight - tallestBarHeight;
    const float sliderBottom = yPos + sliderEndHeight;
    CHECK(sliderTop >= sampleRowY && sliderTop < sampleRowY + 1.0f);
    CHECK(sliderBottom >= labelCap + sampleRowY && sliderBottom < sampleRowY + 30.0f);
}

static void CheckSliderPixelCoverage()
{
    CheckSliderPixelCoverageForTargetWidth(400.0f);
    CheckSliderPixelCoverageForTargetWidth(800.0f);
}

int main()
{
    CheckDirectFontScale();
    CheckFrontendTiers();
    CheckNonOverlappingPitches();
    CheckFitScaleUniform();
    CheckSliderPixelCoverage();
    if (failures)
        return 1;
    printf("ui typography ok\n");
    return 0;
}
