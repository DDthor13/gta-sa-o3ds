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

int main()
{
    CheckDefault();
    CheckGameAspect();
    CheckBadDimensions();
    CheckOutOfRangeMode();
    if (failures)
        return 1;
    printf("view aspect ok\n");
    return 0;
}
