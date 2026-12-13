#include "grass_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// Verify default grass reach values before any script step
static void CheckDefault()
{
    float start = -1.0f;
    float length = -1.0f;
    CHECK(PortGrassReach(&start, &length));
    CHECK(start == GTASA_3DS_GRASS_FADE_START_DEFAULT);
    CHECK(length == GTASA_3DS_GRASS_FADE_END_DEFAULT - GTASA_3DS_GRASS_FADE_START_DEFAULT);
    CHECK(start == 30.0f && length == 20.0f);
}

// greach START END, then greach 0 0
static void CheckScriptSteps()
{
    float start = -1.0f;
    float length = -1.0f;
    PortGrassSetReach(40.0f, 70.0f);
    CHECK(PortGrassReach(&start, &length));
    CHECK(start == 40.0f && length == 30.0f);
    // the game's reach: values left untouched
    PortGrassSetReach(0.0f, 0.0f);
    start = 60.0f;
    length = 20.0f;
    CHECK(!PortGrassReach(&start, &length));
    CHECK(start == 60.0f && length == 20.0f);
    PortGrassSetReach(GTASA_3DS_GRASS_FADE_START_DEFAULT, GTASA_3DS_GRASS_FADE_END_DEFAULT);
    CHECK(PortGrassReach(&start, &length));
    CHECK(start == 30.0f && length == 20.0f);
}

int main()
{
    CheckDefault();
    CheckScriptSteps();
    if (failures)
        return 1;
    printf("grass reach ok\n");
    return 0;
}
