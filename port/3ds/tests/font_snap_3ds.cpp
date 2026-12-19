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

static void CheckScrollCreditsSnapAndShadow()
{
    const float defaultHudHeight = 448.0f;
    const float creditStartBelow = 20.0f;
    const float creditScreenMargin = 20.0f;
    const float creditMsPerPixel = 23.0f;
    const float hudMultY = 240.0f / defaultHudHeight;

    // Verify constant integer spacing and rigid lockstep deltas across 120 frames at 30/60 fps.
    const float frameRates[2] = {30.0f, 60.0f};
    const unsigned int lineStepsVirtual[2] = {22u, 15u};
    const int lineCount = 8;
    const int frameCount = 120;

    for (int rateIdx = 0; rateIdx < 2; rateIdx++) {
        const float fps = frameRates[rateIdx];
        for (int scaleIdx = 0; scaleIdx < 2; scaleIdx++) {
            const unsigned int stepVirtual = lineStepsVirtual[scaleIdx];
            const float startScroll = 200.0f;
            float initialGaps[lineCount - 1] = {0.0f};
            float prevLineY[lineCount] = {0.0f};
            int movedFrames = 0;
            int stillFrames = 0;

            for (int frame = 0; frame < frameCount; frame++) {
                float pixelsScrolled = startScroll + ((float)frame * (1000.0f / fps)) / creditMsPerPixel;
                float scrollY = pixelsScrolled * hudMultY;
                float curLineY[lineCount];

                for (int i = 0; i < lineCount; i++) {
                    unsigned int pixelsDown = (unsigned int)i * stepVirtual;
                    float onScreenY = defaultHudHeight + (float)pixelsDown + creditStartBelow - pixelsScrolled;
                    CHECK(onScreenY > 1.0f && onScreenY < defaultHudHeight + creditScreenMargin);

                    float baseLineY = (defaultHudHeight + (float)pixelsDown + creditStartBelow - 1.0f) * hudMultY;
                    curLineY[i] = PortFontSnapScrollLineY(baseLineY, scrollY);
                    CHECK(IsIntegerPixel(curLineY[i]));
                }

                for (int i = 1; i < lineCount; i++) {
                    float gap = curLineY[i] - curLineY[i - 1];
                    CHECK(IsIntegerPixel(gap));
                    CHECK(gap > 0.0f);
                    if (frame == 0)
                        initialGaps[i - 1] = gap;
                    else
                        CHECK(Near(gap, initialGaps[i - 1]));
                }

                if (frame > 0) {
                    float refDelta = curLineY[0] - prevLineY[0];
                    CHECK(Near(refDelta, 0.0f) || Near(refDelta, -1.0f));
                    if (Near(refDelta, -1.0f))
                        movedFrames++;
                    else
                        stillFrames++;
                    for (int i = 1; i < lineCount; i++)
                        CHECK(Near(curLineY[i] - prevLineY[i], refDelta));
                }

                for (int i = 0; i < lineCount; i++)
                    prevLineY[i] = curLineY[i];
            }

            CHECK(movedFrames > 0);
            CHECK(stillFrames > 0);
        }
    }

    // Verify top boundary near OnScreenY = 1.01 never snaps negative across pixel phases.
    for (unsigned int i = 0; i < 64u; i++) {
        float baseVirtual = defaultHudHeight + (float)(i * 22u) + creditStartBelow;
        float pixelsScrolled = baseVirtual - 1.01f;
        float lineY = PortFontSnapScrollLineY((baseVirtual - 1.0f) * hudMultY, pixelsScrolled * hudMultY);
        CHECK(IsIntegerPixel(lineY));
        CHECK(lineY >= 0.0f);
        CHECK(lineY <= 1.0f);
    }
    CHECK(Near(PortFontSnapScrollLineY(100.499f, 100.494f), 0.0f));
    CHECK(Near(PortFontSnapScrollLineY(100.502f, 100.497f), 1.0f));

    // Verify invariant drop-shadow offset across 400x240 4:3, 400x240 stretched, and 800x240 wide modes.
    const int hudModes[4] = {1, 0, 1, 0};
    const float physWidths[4] = {400.0f, 400.0f, 800.0f, 800.0f};
    const float visualWidths[4] = {400.0f, 400.0f, 400.0f, 400.0f};

    for (int m = 0; m < 4; m++) {
        PortHudLayoutSetMode(hudModes[m]);
        float left = 0.0f;
        float right = 400.0f;
        PortHudSqueezeRange(400.0f, 240.0f, false, &left, &right);
        float snapScaleX = PortFontPixelScaleX(physWidths[m], left, right);
        float edgeScaleX = PortFontPixelScaleX(visualWidths[m], left, right);
        float hudMultX = PortHudMultX(400.0f, 240.0f, false);

        float dropX = PortFontSnapEdgeOffset(hudMultX, edgeScaleX);
        float dropY = PortFontSnapEdgeOffset(hudMultY, 1.0f);
        CHECK(Near(dropX * edgeScaleX, 1.0f));
        CHECK(Near(dropY, 1.0f));

        for (int phase = 0; phase < 16; phase++) {
            float rawX = 200.0f - hudMultX - 37.13f - (float)phase * 0.17f;
            float baseY = (defaultHudHeight + 22.0f * (float)phase + creditStartBelow - 1.0f) * hudMultY;
            float scrollY = (120.0f + (float)phase * 0.73f) * hudMultY;
            float fgX = PortFontSnapToPixelGrid(rawX, snapScaleX, left);
            float fgY = PortFontSnapToPixelGrid(PortFontSnapScrollLineY(baseY, scrollY), 1.0f, 0.0f);
            float shX = PortFontSnapToPixelGrid(fgX + dropX, snapScaleX, left);
            float shY = PortFontSnapToPixelGrid(fgY + dropY, 1.0f, 0.0f);

            float visualDx = (shX - fgX) * edgeScaleX;
            float physDx = (shX - fgX) * snapScaleX;
            float dy = shY - fgY;
            CHECK(Near(visualDx, 1.0f));
            CHECK(Near(physDx, physWidths[m] / visualWidths[m]));
            CHECK(Near(dy, 1.0f));
            CHECK(visualDx > 0.0f && dy > 0.0f);
        }
    }
    PortHudLayoutSetMode(1);

    // Verify wrapped multi-line blocks preserve constant spacing and lockstep scrolling across frames.
    const float creditScales[2] = {1.1f, 0.78f};
    const int wrappedCount = 3;
    for (int s = 0; s < 2; s++) {
        float scaleY = creditScales[s] * hudMultY;
        float wrapStepY = ((scaleY * 32.0f) / 2.0f) + scaleY * 2.0f;
        float baseY = (defaultHudHeight + 88.0f + creditStartBelow - 1.0f) * hudMultY;
        float dropY = PortFontSnapEdgeOffset(hudMultY, 1.0f);
        float initWrapGaps[wrappedCount - 1] = {0.0f};
        float prevSubY[wrappedCount] = {0.0f};

        for (int frame = 0; frame < frameCount; frame++) {
            float pixelsScrolled = 200.0f + ((float)frame * (1000.0f / 30.0f)) / creditMsPerPixel;
            float anchorY = PortFontSnapScrollLineY(baseY, pixelsScrolled * hudMultY);
            float curY = anchorY;
            float subY[wrappedCount];

            for (int w = 0; w < wrappedCount; w++) {
                subY[w] = PortFontSnapToPixelGrid(curY, 1.0f, 0.0f);
                CHECK(IsIntegerPixel(subY[w]));
                CHECK(Near(PortFontSnapToPixelGrid(subY[w] + dropY, 1.0f, 0.0f) - subY[w], 1.0f));
                curY += wrapStepY;
            }

            for (int w = 1; w < wrappedCount; w++) {
                float gap = subY[w] - subY[w - 1];
                CHECK(IsIntegerPixel(gap));
                CHECK(gap > 0.0f);
                if (frame == 0)
                    initWrapGaps[w - 1] = gap;
                else
                    CHECK(Near(gap, initWrapGaps[w - 1]));
            }

            if (frame > 0) {
                float refDelta = subY[0] - prevSubY[0];
                CHECK(Near(refDelta, 0.0f) || Near(refDelta, -1.0f));
                for (int w = 1; w < wrappedCount; w++)
                    CHECK(Near(subY[w] - prevSubY[w], refDelta));
            }

            for (int w = 0; w < wrappedCount; w++)
                prevSubY[w] = subY[w];
        }
    }
}

static void CheckEdgeCases()
{
    CHECK(Near(PortFontPixelScaleX(0.0f, 0.0f, 400.0f), 1.0f));
    CHECK(Near(PortFontPixelScaleX(400.0f, 100.0f, 100.0f), 1.0f));
    CHECK(Near(PortFontSnapMonospaceSpan(0.0f, 1.0f), 0.0f));
    CHECK(Near(PortFontSnapMonospaceSpan(0.2f, 1.0f), 1.0f));
    CHECK(Near(PortFontSnapToPixelGrid(12.3f, 0.0f, 0.0f), 12.3f));
    CHECK(Near(PortFontSnapScrollLineY(0.0f, 0.0f), 0.0f));
    CHECK(Near(PortFontSnapScrollLineY(-10.3f, -10.3f), 0.0f));
    CHECK(Near(PortFontSnapScrollLineY(-10.6f, -5.2f), -6.0f));
    CHECK(Near(PortFontSnapScrollLineY(12000.4f, 11850.6f), 149.0f));
}

int main()
{
    CheckHudMoneyPlacement();
    CheckSqueezedFrontendSnap();
    CheckWideModeAndSymmetricEdges();
    CheckAlphaNormalizationAndMipDownsample();
    CheckScrollCreditsSnapAndShadow();
    CheckEdgeCases();
    return failures ? 1 : 0;
}
