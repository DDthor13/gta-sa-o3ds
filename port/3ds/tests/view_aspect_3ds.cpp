#include "view_aspect_3ds.h"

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
    float difference = value - expected;
    if (difference < 0.0f)
        difference = -difference;
    return difference < 0.0001f;
}

static void CheckDefault()
{
    CHECK(PortViewAspectMode() == 1);
    CHECK(Near(PortViewAspect(4.0f / 3.0f, 400.0f, 240.0f), 1.6667f));
    CHECK(Near(PortViewAspect(16.0f / 9.0f, 400.0f, 240.0f), 1.6667f));
    CHECK(Near(PortViewAspect(5.0f / 4.0f, 400.0f, 240.0f), 1.5625f));
    CHECK(PortViewSpriteHeight(400.0f, 240.0f) == 300.0f);
    CHECK(PortViewSpriteHeight(640.0f, 480.0f) == 480.0f);
    CHECK(PortHudLayoutMode() == 1);
    CHECK(Near(PortHudMultX(400.0f, 240.0f, false), 0.5f));
    CHECK(Near(PortHudCanvasLeft(400.0f, 240.0f, false), 40.0f));
}

static void CheckGameAspect()
{
    PortViewAspectSetMode(0);
    CHECK(PortViewAspectMode() == 0);
    CHECK(PortViewAspect(4.0f / 3.0f, 400.0f, 240.0f) == 4.0f / 3.0f);
    CHECK(PortViewAspect(16.0f / 9.0f, 400.0f, 240.0f) == 16.0f / 9.0f);
    CHECK(PortViewAspect(5.0f / 4.0f, 400.0f, 240.0f) == 5.0f / 4.0f);
    CHECK(PortViewSpriteHeight(400.0f, 240.0f) == 240.0f);
    CHECK(PortViewSpriteHeight(640.0f, 480.0f) == 480.0f);
}

static void CheckBadDimensions()
{
    PortViewAspectSetMode(1);
    CHECK(PortViewAspect(4.0f / 3.0f, 400.0f, 0.0f) == 4.0f / 3.0f);
    CHECK(PortViewAspect(16.0f / 9.0f, 0.0f, 240.0f) == 16.0f / 9.0f);
    CHECK(Near(PortHudMultX(400.0f, 0.0f, false), 0.625f));
    CHECK(Near(PortHudCanvasLeft(400.0f, 0.0f, false), 0.0f));
}

static void CheckOutOfRangeMode()
{
    PortViewAspectSetMode(2);
    CHECK(PortViewAspectMode() == 1);
    CHECK(Near(PortViewAspect(4.0f / 3.0f, 400.0f, 240.0f), 1.6667f));
    CHECK(PortViewSpriteHeight(400.0f, 240.0f) == 300.0f);
    PortViewAspectSetMode(-1);
    CHECK(PortViewAspectMode() == 1);
}

static void CheckHudLayout()
{
    PortHudLayoutSetMode(1);
    CHECK(Near(PortHudMultX(400.0f, 240.0f, true), 0.625f));
    CHECK(Near(PortHudCanvasLeft(400.0f, 240.0f, true), 0.0f));
    CHECK(Near(PortHudMultX(640.0f, 480.0f, false), 1.0f));
    CHECK(Near(PortHudCanvasLeft(640.0f, 480.0f, false), 0.0f));
    CHECK(Near(PortHudMultX(640.0f, 480.0f, true), 1.0f));
    CHECK(Near(PortHudCanvasLeft(640.0f, 480.0f, true), 0.0f));
    CHECK(Near(PortHudMultX(300.0f, 240.0f, false), 0.46875f));
    CHECK(Near(PortHudCanvasLeft(300.0f, 240.0f, false), 0.0f));

    PortHudLayoutSetMode(0);
    CHECK(PortHudLayoutMode() == 0);
    CHECK(Near(PortHudMultX(400.0f, 240.0f, false), 0.625f));
    CHECK(Near(PortHudCanvasLeft(400.0f, 240.0f, false), 0.0f));
    CHECK(Near(PortHudMultX(640.0f, 480.0f, false), 1.0f));
    CHECK(Near(PortHudCanvasLeft(640.0f, 480.0f, false), 0.0f));

    PortHudLayoutSetMode(2);
    CHECK(PortHudLayoutMode() == 1);
}

static void CheckHudSqueezeRange()
{
    PortHudLayoutSetMode(1);
    float left;
    float right;
    PortHudSqueezeRange(400.0f, 240.0f, true, &left, &right);
    CHECK(Near(left, -50.0f) && Near(right, 450.0f));
    PortHudSqueezeRange(400.0f, 240.0f, false, &left, &right);
    CHECK(Near(left, 0.0f) && Near(right, 400.0f));
    PortHudLayoutSetMode(0);
    PortHudSqueezeRange(400.0f, 240.0f, true, &left, &right);
    CHECK(Near(left, 0.0f) && Near(right, 400.0f));
    PortHudLayoutSetMode(1);
    PortHudSqueezeRange(640.0f, 480.0f, true, &left, &right);
    CHECK(Near(left, 0.0f) && Near(right, 640.0f));
    PortHudSqueezeRange(300.0f, 240.0f, true, &left, &right);
    CHECK(Near(left, 0.0f) && Near(right, 300.0f));
    PortHudSqueezeRange(400.0f, 0.0f, true, &left, &right);
    CHECK(Near(left, 0.0f) && Near(right, 400.0f));
}

static void CheckHudCanvasSpan()
{
    PortHudLayoutSetMode(1);
    float left = 0.0f;
    float right = 640.0f;
    PortHudCanvasSpan(&left, &right, 400.0f, 240.0f, false);
    CHECK(Near(left, 0.0f) && Near(right, 400.0f));
    left = -10.0f;
    right = 700.0f;
    PortHudCanvasSpan(&left, &right, 400.0f, 240.0f, false);
    CHECK(Near(left, -6.25f) && Near(right, 437.5f));
    left = 100.0f;
    right = 300.0f;
    PortHudCanvasSpan(&left, &right, 400.0f, 240.0f, false);
    CHECK(Near(left, 90.0f) && Near(right, 190.0f));

    PortHudLayoutSetMode(0);
    left = 100.0f;
    right = 300.0f;
    PortHudCanvasSpan(&left, &right, 400.0f, 240.0f, false);
    CHECK(Near(left, 62.5f) && Near(right, 187.5f));
    PortHudLayoutSetMode(1);
}

int main()
{
    CheckDefault();
    CheckGameAspect();
    CheckBadDimensions();
    CheckOutOfRangeMode();
    CheckHudLayout();
    CheckHudSqueezeRange();
    CheckHudCanvasSpan();
    if (failures)
        return 1;
    printf("view aspect ok\n");
    return 0;
}
