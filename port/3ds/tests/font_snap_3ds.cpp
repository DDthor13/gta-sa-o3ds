#include "font_snap_3ds.h"
#include "view_aspect_3ds.h"

#include <math.h>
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
    return diff < 0.0001f;
}

static bool IsIntegerPixel(float value)
{
    float rounded = floorf(value + 0.5f);
    return Near(value, rounded);
}

static void CheckHudMoneyPlacement()
{
    PortHudLayoutSetMode(1);
    float left = 0.0f;
    float right = 400.0f;
    PortHudSqueezeRange(400.0f, 240.0f, false, &left, &right);
    float scaleX = PortFontPixelScaleX(400.0f, left, right);
    CHECK(Near(scaleX, 1.0f));
    CHECK(Near(left, 0.0f));

    // Money counter setup: ScaleX=0.275, non-prop advance ~6.17 px, glyph quad 8.80 px.
    float step = PortFontSnapMonospaceSpan(6.17f, scaleX);
    float quadWidth = PortFontSnapMonospaceSpan(0.275f * 32.0f, scaleX);
    CHECK(Near(step, 6.0f));
    CHECK(Near(quadWidth, 9.0f));

    float totalWidth = step * 9.0f;
    float startX = PortFontSnapToPixelGrid(384.0f - totalWidth, scaleX, left);
    CHECK(Near(startX, 330.0f));

    float x = startX;
    for (int i = 0; i < 9; i++) {
        CHECK(IsIntegerPixel(x));
        CHECK(IsIntegerPixel(x + quadWidth));
        x = PortFontSnapToPixelGrid(x + step, scaleX, left);
    }
    CHECK(Near(x, 384.0f));
}

static void CheckSqueezedFrontendSnap()
{
    PortHudLayoutSetMode(1);
    float left = 0.0f;
    float right = 400.0f;
    PortHudSqueezeRange(400.0f, 240.0f, true, &left, &right);
    float scaleX = PortFontPixelScaleX(400.0f, left, right);
    CHECK(Near(scaleX, 0.8f));

    float snappedStart = PortFontSnapToPixelGrid(123.3f, scaleX, left);
    float snappedStep = PortFontSnapMonospaceSpan(6.17f, scaleX);
    float snappedWidth = PortFontSnapMonospaceSpan(8.80f, scaleX);

    float physStart = (snappedStart - left) * scaleX;
    float physStep = snappedStep * scaleX;
    float physWidth = snappedWidth * scaleX;
    CHECK(IsIntegerPixel(physStart));
    CHECK(IsIntegerPixel(physStep));
    CHECK(IsIntegerPixel(physWidth));
    CHECK(Near(physStep, 5.0f));
    CHECK(Near(physWidth, 7.0f));
}

static void CheckWideModeAndSymmetricEdges()
{
    PortHudLayoutSetMode(1);
    float left = 0.0f;
    float right = 400.0f;
    PortHudSqueezeRange(400.0f, 240.0f, true, &left, &right);

    // 800x240 squeezed frontend: 1.6 physical wide cols per virtual unit, 0.8 visual px per unit.
    float wideScaleX = PortFontPixelScaleX(800.0f, left, right);
    float edgeScaleX = PortFontPixelScaleX(400.0f, left, right);
    CHECK(Near(wideScaleX, 1.6f));
    CHECK(Near(edgeScaleX, 0.8f));

    // Edge=1 (SCALE_HUD_X(1) = 0.625) snaps to 1 visual px (= 2 wide columns = 1.25 virtual units).
    float edgeX = PortFontSnapEdgeOffset(0.625f, edgeScaleX);
    float edgeY = PortFontSnapEdgeOffset(240.0f / 448.0f, 1.0f);
    CHECK(Near(edgeX, 1.25f));
    CHECK(Near(edgeY, 1.0f));

    // Proportional and monospace base positions keep exact symmetric left/right physical outline offsets.
    float baseX = PortFontSnapToPixelGrid(117.3f, wideScaleX, left);
    float leftPhys = (PortFontSnapToPixelGrid(baseX - edgeX, wideScaleX, left) - left) * wideScaleX;
    float midPhys = (baseX - left) * wideScaleX;
    float rightPhys = (PortFontSnapToPixelGrid(baseX + edgeX, wideScaleX, left) - left) * wideScaleX;
    CHECK(Near(midPhys - leftPhys, 2.0f));
    CHECK(Near(rightPhys - midPhys, 2.0f));

    // Bottom 320x240 clock/cash: SCALE_HUD_X(1) = 0.50 must not collapse the left outline to zero.
    float bottomEdgeX = PortFontSnapEdgeOffset(0.5f, 1.0f);
    CHECK(Near(bottomEdgeX, 1.0f));
    CHECK(Near(PortFontSnapToPixelGrid(100.0f - bottomEdgeX, 1.0f, 0.0f), 99.0f));
    CHECK(Near(PortFontSnapToPixelGrid(100.0f + bottomEdgeX, 1.0f, 0.0f), 101.0f));
    CHECK(Near(PortFontSnapEdgeOffset(-0.3f, 1.0f), -1.0f));
    CHECK(Near(PortFontSnapEdgeOffset(0.0f, 1.0f), 0.0f));
}

static void CheckAlphaNormalizationAndMipDownsample()
{
    // font1 peak alpha 221 normalizes cleanly to 255 while keeping zero transparent.
    uint8_t font1[4] = {0, 110, 170, 221};
    CHECK(PortFontNormalizeAlpha(font1, 4) == 221);
    CHECK(font1[0] == 0);
    CHECK(font1[1] == 127);
    CHECK(font1[2] == 196);
    CHECK(font1[3] == 255);

    // Already-full alpha atlas stays untouched.
    uint8_t font2[3] = {0, 128, 255};
    CHECK(PortFontNormalizeAlpha(font2, 3) == 255);
    CHECK(font2[1] == 128);

    // 2x2 coverage-preserving downsample boosts thin vertical strokes without bloating empty/faint fringes.
    const uint8_t src[16] = {
        255, 0,   0,   0,
        255, 0,   0,   32,
        255, 255, 255, 255,
        255, 255, 128, 0,
    };
    uint8_t dst[4] = {0, 0, 0, 0};
    PortFontDownsampleAlphaMip(src, 4, 4, dst);
    CHECK(dst[0] == 152);  // Thin stroke (avg 128, max 255) boosted crisply above pure box average.
    CHECK(dst[1] == 8);    // Faint corner (avg 8 < 24) stays unboosted.
    CHECK(dst[2] == 255);  // Solid fill remains 255.
    CHECK(dst[3] == 178);  // Anti-aliased edge (avg 160, max 255) preserves crisp contrast.
}

static void CheckEdgeCases()
{
    CHECK(Near(PortFontPixelScaleX(0.0f, 0.0f, 400.0f), 1.0f));
    CHECK(Near(PortFontPixelScaleX(400.0f, 100.0f, 100.0f), 1.0f));
    CHECK(Near(PortFontSnapMonospaceSpan(0.0f, 1.0f), 0.0f));
    CHECK(Near(PortFontSnapMonospaceSpan(0.2f, 1.0f), 1.0f));
    CHECK(Near(PortFontSnapToPixelGrid(12.3f, 0.0f, 0.0f), 12.3f));
}

int main()
{
    CheckHudMoneyPlacement();
    CheckSqueezedFrontendSnap();
    CheckWideModeAndSymmetricEdges();
    CheckAlphaNormalizationAndMipDownsample();
    CheckEdgeCases();
    return failures ? 1 : 0;
}
