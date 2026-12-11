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

static void ResetFill()
{
    PortFxFillSetCap(0);
    PortFxFillSetBudget(0);
    PortFxFillBeginFrame();
    PortFxFillTotals totals;
    PortFxFillWindow(&totals);
}

static void CheckWindowTotals()
{
    ResetFill();
    PortFxFillBeginFrame();
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.5f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(PortFxFillTake(1.0f));
    CHECK(PortFxFillTake(0.01f));

    PortFxFillTotals totals;
    PortFxFillWindow(&totals);
    CHECK(totals.frames == 2);
    CHECK(totals.particles == 4);
    CHECK(Near(totals.screens, 1.76f));
    CHECK(totals.largest == 1.0f);
    CHECK(totals.drawnParticles == 4);
    CHECK(Near(totals.drawnScreens, 1.76f));
    CHECK(totals.sizeParticles[0] == 1 && Near(totals.sizeScreens[0], 0.01f));
    CHECK(totals.sizeParticles[1] == 0 && totals.sizeScreens[1] == 0.0f);
    CHECK(totals.sizeParticles[2] == 1 && Near(totals.sizeScreens[2], 0.25f));
    CHECK(totals.sizeParticles[3] == 2 && Near(totals.sizeScreens[3], 1.5f));

    PortFxFillWindow(&totals);
    CHECK(totals.frames == 0);
    CHECK(totals.particles == 0 && totals.screens == 0.0f && totals.largest == 0.0f);
    CHECK(totals.drawnParticles == 0 && totals.drawnScreens == 0.0f);
    for (int i = 0; i < 4; i++)
        CHECK(totals.sizeParticles[i] == 0 && totals.sizeScreens[i] == 0.0f);
}

static void CheckCap()
{
    ResetFill();
    PortFxFillSetCap(30);
    CHECK(!PortFxFillTake(0.5f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(!PortFxFillTake(1.0f));
    CHECK(PortFxFillTake(0.01f));

    PortFxFillTotals totals;
    PortFxFillWindow(&totals);
    CHECK(totals.drawnParticles == 2);
    CHECK(Near(totals.drawnScreens, 0.26f));
}

// task-6.119: two windows, read apart
static void CheckWindows()
{
    ResetFill();
    PortFxFillTotals totals;
    PortFxFillWindow(NULL, true);
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.5f));
    PortFxFillWindow(&totals);
    CHECK(totals.frames == 1 && totals.particles == 1);
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.25f));
    PortFxFillWindow(&totals, true);
    CHECK(totals.frames == 2 && totals.particles == 2 && Near(totals.screens, 0.75f));
    PortFxFillWindow(&totals, true);
    CHECK(totals.frames == 0 && totals.particles == 0);
    PortFxFillWindow(&totals);
    CHECK(totals.frames == 1 && totals.particles == 1 && Near(totals.screens, 0.25f));
}

static void CheckBudget()
{
    ResetFill();
    PortFxFillSetBudget(5);
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.3f));
    CHECK(PortFxFillTake(0.3f));
    CHECK(!PortFxFillTake(0.3f));
    CHECK(!PortFxFillTake(0.01f));
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.3f));

    PortFxFillSetCap(0);
    PortFxFillSetBudget(0);
    CHECK(PortFxFillTake(0.5f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(PortFxFillTake(1.0f));
    CHECK(PortFxFillTake(0.01f));
}

int main()
{
    CheckQuads();
    CheckWindowTotals();
    CheckCap();
    CheckWindows();
    CheckBudget();
    if (failures)
        return 1;
    printf("fx fill ok\n");
    return 0;
}
