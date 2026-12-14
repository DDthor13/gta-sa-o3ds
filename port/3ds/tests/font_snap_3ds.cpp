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
    CheckEdgeCases();
    return failures ? 1 : 0;
}
