#include "fx_fill_3ds.h"
#include "render_stage_3ds.h"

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
    // Normal in-front quads
    CHECK(Near(PortFxQuadScreens(1.0f, 1.0f, 10.0f, 0.5f, 0.3f), 0.0667f));
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 1.0f, 0.5f, 0.3f) == 1.0f);
    // Particles straddling near plane project at near distance rather than zero
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 0.0f, 0.5f, 0.3f) == 1.0f);
    CHECK(PortFxQuadScreens(6.0f, 6.0f, -2.0f, 0.5f, 0.3f) == 1.0f);
    CHECK(Near(PortFxQuadScreens(0.02f, 0.02f, 0.04f, 0.5f, 0.3f), 0.8f));
    // Fully behind camera near plane
    CHECK(PortFxQuadScreens(1.0f, 1.0f, -1.0f, 0.5f, 0.3f) == 0.0f);
    CHECK(PortFxQuadScreens(6.0f, 6.0f, -6.5f, 0.5f, 0.3f) == 0.0f);
    // Invalid sizes or view window
    CHECK(PortFxQuadScreens(0.0f, 1.0f, 10.0f, 0.5f, 0.3f) == 0.0f);
    CHECK(PortFxQuadScreens(1.0f, -1.0f, 10.0f, 0.5f, 0.3f) == 0.0f);
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 10.0f, 0.0f, 0.3f) == 0.0f);
    CHECK(PortFxQuadScreens(1.0f, 1.0f, 10.0f, 0.5f, -0.3f) == 0.0f);
}

// Verify clipped screen fraction calculation for rotated screen-space fog billboards
static void CheckScreenQuads()
{
    CHECK(Near(PortFxScreenQuadScreens(200.0f, 120.0f, 100.0f, 60.0f, 400.0f, 240.0f), 0.25f));
    CHECK(PortFxScreenQuadScreens(200.0f, 120.0f, 300.0f, 200.0f, 400.0f, 240.0f) == 1.0f);
    CHECK(PortFxScreenQuadScreens(-200.0f, 120.0f, 50.0f, 50.0f, 400.0f, 240.0f) == 0.0f);
    CHECK(PortFxScreenQuadScreens(500.0f, 120.0f, 50.0f, 50.0f, 400.0f, 240.0f) == 0.0f);
    float edge = PortFxScreenQuadScreens(0.0f, 120.0f, 50.0f, 50.0f, 400.0f, 240.0f);
    CHECK(edge > 0.0f && edge < 0.11f);
    CHECK(PortFxScreenQuadScreens(200.0f, 120.0f, 0.0f, 50.0f, 400.0f, 240.0f) == 0.0f);
    CHECK(PortFxScreenQuadScreens(200.0f, 120.0f, 50.0f, 50.0f, 0.0f, 240.0f) == 0.0f);
}

// Verify near-plane and screen-bounds clipping for projected triangle fill
static void CheckTriangles()
{
    const float a[4] = {-1.0f, -1.0f, 0.0f, 1.0f};
    const float b[4] = {1.0f, -1.0f, 0.0f, 1.0f};
    const float c[4] = {1.0f, 1.0f, 0.0f, 1.0f};
    const float d[4] = {-1.0f, 1.0f, 0.0f, 1.0f};
    CHECK(Near(PortFxTriangleScreens(a, b, c) + PortFxTriangleScreens(a, c, d), 1.0f));
    CHECK(Near(PortFxTriangleScreens(a, c, b), 0.5f));

    const float off1[4] = {2.0f, 0.0f, 0.0f, 1.0f};
    const float off2[4] = {3.0f, 0.0f, 0.0f, 1.0f};
    const float off3[4] = {2.0f, 1.0f, 0.0f, 1.0f};
    CHECK(PortFxTriangleScreens(off1, off2, off3) == 0.0f);

    const float behind1[4] = {-1.0f, -1.0f, 0.0f, -1.0f};
    const float behind2[4] = {1.0f, -1.0f, 0.0f, -1.0f};
    const float behind3[4] = {0.0f, 1.0f, 0.0f, -1.0f};
    CHECK(PortFxTriangleScreens(behind1, behind2, behind3) == 0.0f);

    const float near1[4] = {-1.0f, -1.0f, 0.0f, 1.0f};
    const float near2[4] = {1.0f, -1.0f, 0.0f, 1.0f};
    const float near3[4] = {0.0f, 1.0f, 0.0f, -1.0f};
    float crossing = PortFxTriangleScreens(near1, near2, near3);
    CHECK(crossing == crossing && crossing >= 0.0f && crossing <= 1.0f);

    const float huge1[4] = {-100.0f, -100.0f, 0.0f, 1.0f};
    const float huge2[4] = {100.0f, -100.0f, 0.0f, 1.0f};
    const float huge3[4] = {0.0f, 100.0f, 0.0f, 1.0f};
    CHECK(PortFxTriangleScreens(huge1, huge2, huge3) <= 1.0f);
    CHECK(Near(PortFxTriangleScreens(huge1, huge2, huge3), 1.0f));
}

static void ResetClasses()
{
    for (int i = 0; i < PORT_FX_CLASSES; i++)
        PortFxClassSet((PortFxClass)i, true);
    for (int i = 0; i < 4; i++)
        PortFxClassPop();
    PortFxMeterSet(false);
    PortFxClassWindow(NULL);
    PortFxClassWindow(NULL, true);
}

// Verify render-stage class lookup, scoped overrides, and class toggle switches
static void CheckClasses()
{
    ResetClasses();
    CHECK(PortFxClassForStage(PORT_RENDER_SKY) == PORT_FX_CLOUD);
    CHECK(PortFxClassForStage(PORT_RENDER_WATER) == PORT_FX_WATER);
    CHECK(PortFxClassForStage(PORT_RENDER_SHADOWS) == PORT_FX_GROUND);
    CHECK(PortFxClassForStage(PORT_RENDER_CORONAS) == PORT_FX_LIGHT);
    CHECK(PortFxClassForStage(PORT_RENDER_PARTICLES) == PORT_FX_PARTICLE);
    CHECK(PortFxClassForStage(PORT_RENDER_POST) == PORT_FX_POST);
    CHECK(PortFxClassForStage(PORT_RENDER_HUD) == PORT_FX_HUD);
    CHECK(PortFxClassForStage(PORT_RENDER_VEHICLES) == PORT_FX_WORLD);
    CHECK(PortFxClassForStage(PORT_RENDER_OTHER) == PORT_FX_UNCLASSED);

    CHECK(PortFxClassCurrent(PORT_RENDER_SKY) == PORT_FX_CLOUD);
    {
        PortFxClassScope light(PORT_FX_LIGHT);
        CHECK(PortFxClassCurrent(PORT_RENDER_SKY) == PORT_FX_LIGHT);
        {
            PortFxClassScope beam(PORT_FX_BEAM);
            CHECK(PortFxClassCurrent(PORT_RENDER_SKY) == PORT_FX_BEAM);
        }
        CHECK(PortFxClassCurrent(PORT_RENDER_SKY) == PORT_FX_LIGHT);
    }
    CHECK(PortFxClassCurrent(PORT_RENDER_SKY) == PORT_FX_CLOUD);

    PortFxFillBeginFrame();
    PortFxFillBeginFrame();
    CHECK(PortFxClassDraw(PORT_FX_PARTICLE, 2));
    PortFxClassFill(PORT_FX_PARTICLE, 0.5f);
    PortFxMeterSet(true);
    PortFxClassFill(PORT_FX_PARTICLE, 0.25f);
    PortFxClassSet(PORT_FX_PARTICLE, false);
    CHECK(!PortFxClassDraw(PORT_FX_PARTICLE, 3));
    PortFxClassTotals totals;
    PortFxClassWindow(&totals);
    CHECK(totals.frames == 2);
    CHECK(totals.classes[PORT_FX_PARTICLE].draws == 1);
    CHECK(totals.classes[PORT_FX_PARTICLE].triangles == 2);
    CHECK(Near(totals.classes[PORT_FX_PARTICLE].screens, 0.25f));
    CHECK(totals.classes[PORT_FX_PARTICLE].dropped == 1);
    PortFxClassWindow(&totals);
    CHECK(totals.frames == 0 && totals.classes[PORT_FX_PARTICLE].draws == 0);
    ResetClasses();
}

// Verify default 2.8 screenful budget, exhaustion queries, and cap bypass.
static void CheckDefaultBudget()
{
    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.3f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(!PortFxFillExhausted());

    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(1.0f, false));
    CHECK(PortFxFillTake(1.0f, false));
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.8f, false));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.1f, false));
    CHECK(!PortFxFillTake(0.1f));

    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.25f));
    CHECK(PortFxFillTake(2.55f, false));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.01f, false));
}

// Verify stereoscopic scaling tightens both per-particle cap and total budget.
static void CheckStereoScaling()
{
    PortFxFillSetCap(25);
    PortFxFillSetBudget(28);
    PortFxFillSetStereoActive(true);

    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.19f));
    CHECK(PortFxFillTake(0.18f));
    CHECK(!PortFxFillExhausted());

    // Default 2.8 screens scales by 0.60x to 1.68 screens in stereo mode.
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(1.0f, false));
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.68f, false));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.05f, false));

    // Restoring mono mode re-enables exact 25 percent cap and 2.8 screen budget.
    PortFxFillSetStereoActive(false);
    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.25f));
    CHECK(!PortFxFillTake(0.26f));
    CHECK(PortFxFillTake(2.55f, false));
    CHECK(PortFxFillExhausted());
}

// Verify heat-haze mask quad visibility and clamped normalized screen bounds tracking.
static void CheckHeatHazeBounds()
{
    float minX = -1.0f, minY = -1.0f, maxX = -1.0f, maxY = -1.0f;
    PortFxHeatHazeBegin();
    CHECK(!PortFxHeatHazeGetBounds(&minX, &minY, &maxX, &maxY));

    // Completely off-screen quads must not mark heat haze visible.
    PortFxHeatHazeRecordQuad(-0.5f, 0.2f, 0.0f, 0.4f);
    PortFxHeatHazeRecordQuad(1.0f, 0.2f, 1.5f, 0.4f);
    PortFxHeatHazeRecordQuad(0.2f, -0.5f, 0.4f, 0.0f);
    PortFxHeatHazeRecordQuad(0.2f, 1.0f, 0.4f, 1.5f);
    CHECK(!PortFxHeatHazeGetBounds(&minX, &minY, &maxX, &maxY));

    // Partially off-screen and inverted quads expand and clamp to [0, 1].
    PortFxHeatHazeRecordQuad(0.3f, 0.2f, 0.5f, 0.4f);
    CHECK(PortFxHeatHazeGetBounds(&minX, &minY, &maxX, &maxY));
    CHECK(Near(minX, 0.3f) && Near(minY, 0.2f) && Near(maxX, 0.5f) && Near(maxY, 0.4f));

    PortFxHeatHazeRecordQuad(0.8f, 1.2f, -0.2f, 0.7f);
    CHECK(PortFxHeatHazeGetBounds(&minX, &minY, &maxX, &maxY));
    CHECK(Near(minX, 0.0f) && Near(minY, 0.2f) && Near(maxX, 0.8f) && Near(maxY, 1.0f));

    PortFxHeatHazeBegin();
    CHECK(!PortFxHeatHazeGetBounds(&minX, &minY, &maxX, &maxY));
}

static void ResetFill()
{
    PortFxFillSetStereoActive(false);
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

// Verify independent fill-measurement windows accumulate and reset separately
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
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.3f));
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.3f));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.3f));
    CHECK(!PortFxFillTake(0.01f));
    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.3f));

    PortFxFillSetCap(0);
    PortFxFillSetBudget(0);
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.5f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(PortFxFillTake(1.0f));
    CHECK(PortFxFillTake(0.01f));
}

int main()
{
    CheckQuads();
    CheckScreenQuads();
    CheckTriangles();
    CheckClasses();
    CheckDefaultBudget();
    CheckStereoScaling();
    CheckHeatHazeBounds();
    CheckWindowTotals();
    CheckCap();
    CheckWindows();
    CheckBudget();
    if (failures)
        return 1;
    printf("fx fill ok\n");
    return 0;
}
