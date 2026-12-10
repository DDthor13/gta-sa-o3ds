#include "fx_fill_3ds.h"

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

static void CheckQuads()
{
    CHECK(Near(PortFxQuadScreens(1.0f, 1.0f, 10.0f, 0.5f, 0.3f), 0.0667f));
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 1.0f, 0.5f, 0.3f) == 1.0f);
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 0.0f, 0.5f, 0.3f) == 0.0f);
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 10.0f, 0.0f, 0.3f) == 0.0f);
}

static void CheckFrameTotals()
{
    PortFxFillFrame(NULL, NULL, NULL);
    PortFxFillAdd(0.5f);
    PortFxFillAdd(0.25f);
    PortFxFillAdd(1.0f);

    unsigned particles = 0;
    float screens = 0.0f;
    float largest = 0.0f;
    PortFxFillFrame(&particles, &screens, &largest);
    CHECK(particles == 3);
    CHECK(Near(screens, 1.75f));
    CHECK(largest == 1.0f);

    particles = 99;
    screens = largest = 99.0f;
    PortFxFillFrame(&particles, &screens, &largest);
    CHECK(particles == 0 && screens == 0.0f && largest == 0.0f);

    PortFxFillAdd(0.5f);
    PortFxFillFrame(NULL, NULL, NULL);
    PortFxFillFrame(&particles, &screens, &largest);
    CHECK(particles == 0 && screens == 0.0f && largest == 0.0f);
}

int main()
{
    CheckQuads();
    CheckFrameTotals();
    if (failures)
        return 1;
    printf("fx fill ok\n");
    return 0;
}
