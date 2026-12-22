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
    // Frame stages meter their fill as unscoped time did
    for (int stage = PORT_RENDER_FRAME_BEGIN; stage < PORT_RENDER_STAGES; stage++)
        CHECK(PortFxClassForStage(stage) == PORT_FX_UNCLASSED);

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

// Verify default 2.8 screenful budget, tiered limits, exhaustion queries, and cap bypass.
static void CheckDefaultBudget()
{
    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.3f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(!PortFxFillExhausted());

    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(1.0f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(1.2f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.6f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.1f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.1f));

    // Large normal quads stop at half budget while small particles continue to 78 percent.
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.25f));
    CHECK(PortFxFillTake(1.16f, false));
    CHECK(!PortFxFillTake(0.08f));
    CHECK(!PortFxFillExhausted());
    for (int i = 0; i < 11; i++)
        CHECK(PortFxFillTake(0.07f));
    CHECK(PortFxFillTake(0.02f));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.01f, false));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_FLAME));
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
    CHECK(PortFxFillTake(0.85f, false));
    CHECK(!PortFxFillTake(0.10f));
    CHECK(!PortFxFillExhausted());
    for (int i = 0; i < 7; i++)
        CHECK(PortFxFillTake(0.07f));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.35f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.05f, false, PORT_FX_FILL_PLAYER_FLAME));

    // Restoring mono mode re-enables exact 25 percent cap and 2.8 screen budget.
    PortFxFillSetStereoActive(false);
    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.25f));
    CHECK(!PortFxFillTake(0.26f));
    CHECK(PortFxFillTake(2.55f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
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
    CHECK(PortFxFillTake(0.15f));
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.15f));
    CHECK(!PortFxFillTake(0.15f));
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.05f));
    CHECK(PortFxFillTake(0.05f));
    CHECK(PortFxFillExhausted());
    CHECK(!PortFxFillTake(0.01f));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.10f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.01f, false, PORT_FX_FILL_PLAYER_FLAME));
    PortFxFillBeginFrame();
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.15f));

    PortFxFillSetCap(0);
    PortFxFillSetBudget(0);
    CHECK(!PortFxFillExhausted());
    CHECK(PortFxFillTake(0.5f));
    CHECK(PortFxFillTake(0.25f));
    CHECK(PortFxFillTake(1.0f));
    CHECK(PortFxFillTake(0.01f));
}

// Verify normal-large, normal-small, flame, and player-flame budget reservations in mono and stereo.
static void CheckTieredBudgetReservation()
{
    // Mono mode: 2.80 screens partitioned at 1.40, 2.184, 2.464, and 2.80.
    PortFxFillSetCap(25);
    PortFxFillSetBudget(28);
    PortFxFillSetStereoActive(false);
    PortFxFillBeginFrame();
    for (int i = 0; i < 5; i++)
        CHECK(PortFxFillTake(0.25f, true, PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillTake(0.16f, true, PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillTake(0.08f, true, PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_NORMAL));

    for (int i = 0; i < 11; i++)
        CHECK(PortFxFillTake(0.07f, true, PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillTake(0.015f, true, PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillTake(0.01f, true, PORT_FX_FILL_NORMAL));

    CHECK(!PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(PortFxFillTake(0.18f, false, PORT_FX_FILL_FLAME));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(PortFxFillTake(0.10f, false, PORT_FX_FILL_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(!PortFxFillTake(0.01f, false, PORT_FX_FILL_FLAME));

    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.18f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.16f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.01f, false, PORT_FX_FILL_PLAYER_FLAME));

    // Stereo mode: 1.68 screens partitioned at 0.84, 1.3104, 1.4784, and 1.68.
    PortFxFillSetStereoActive(true);
    PortFxFillBeginFrame();
    for (int i = 0; i < 4; i++)
        CHECK(PortFxFillTake(0.18f, true, PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillTake(0.13f, true, PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillTake(0.08f, true, PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_NORMAL));

    for (int i = 0; i < 6; i++)
        CHECK(PortFxFillTake(0.07f, true, PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillTake(0.055f, true, PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_NORMAL));
    CHECK(!PortFxFillTake(0.01f, true, PORT_FX_FILL_NORMAL));

    CHECK(!PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(PortFxFillTake(0.12f, false, PORT_FX_FILL_FLAME));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(PortFxFillTake(0.045f, false, PORT_FX_FILL_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_FLAME));
    CHECK(!PortFxFillTake(0.01f, false, PORT_FX_FILL_FLAME));

    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.12f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.085f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.01f, false, PORT_FX_FILL_PLAYER_FLAME));
    PortFxFillSetStereoActive(false);
}

// Verify dedicated heat-haze fill budget stays independent of particle fill exhaustion.
static void CheckHeatHazeBudget()
{
    ResetFill();
    PortFxFillSetCap(25);
    PortFxFillSetBudget(28);
    PortFxFillSetStereoActive(false);
    PortFxFillWindow(NULL, false);

    // Exhausting all particle tiers must leave the mono heat-haze budget untouched.
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(2.85f, false, PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillTake(0.18f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillTake(0.18f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillTake(0.10f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(!PortFxFillTake(0.05f, false, PORT_FX_FILL_HEATHAZE));

    // Resetting heat-haze state restores its mask budget without resetting particle fill.
    PortFxHeatHazeBegin();
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(PortFxFillTake(0.18f, false, PORT_FX_FILL_HEATHAZE));

    // Heat-haze fills never consume normal particle budget or flame particle counters.
    PortFxFillWindow(NULL, false);
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.45f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillTake(0.25f, true, PORT_FX_FILL_NORMAL));
    PortFxFillTotals totals;
    PortFxFillWindow(&totals, false);
    CHECK(totals.flameParticles == 0 && totals.flameDrawnParticles == 0);

    // Stereo mode enforces the tighter 0.30 screen heat-haze budget.
    PortFxFillSetStereoActive(true);
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.12f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillTake(0.12f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillTake(0.07f, false, PORT_FX_FILL_HEATHAZE));
    CHECK(PortFxFillExhausted(PORT_FX_FILL_HEATHAZE));
    CHECK(!PortFxFillTake(0.05f, false, PORT_FX_FILL_HEATHAZE));

    PortFxFillSetStereoActive(false);
}

// Verify viewport clipping for centered, edge-clipped, offscreen, stereo, and near-plane quads.
static void CheckClippedQuadScreens()
{
    PortFxFillSetStereoActive(false);
    CHECK(Near(PortFxClippedQuadScreens(0.0f, 0.0f, 1.0f, 1.0f, 10.0f, 0.5f, 0.3f), 0.06667f));
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 10.0f, 10.0f, 1.0f, 0.5f, 0.3f) == 1.0f);
    // Half-offscreen quad along the right edge yields half of its full coverage.
    CHECK(Near(PortFxClippedQuadScreens(5.0f, 0.0f, 2.5f, 2.5f, 10.0f, 0.5f, 0.5f), 0.125f));
    // Corner-clipped quad spanning right and bottom edges yields one quarter coverage.
    CHECK(Near(PortFxClippedQuadScreens(5.0f, -5.0f, 2.5f, 2.5f, 10.0f, 0.5f, 0.5f), 0.0625f));
    // Quads completely outside the viewport bounds return zero screen coverage.
    CHECK(PortFxClippedQuadScreens(10.0f, 0.0f, 2.5f, 2.5f, 10.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(-10.0f, 0.0f, 2.5f, 2.5f, 10.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, 10.0f, 2.5f, 2.5f, 10.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, -10.0f, 2.5f, 2.5f, 10.0f, 0.5f, 0.5f) == 0.0f);
    // Near-plane straddling quads clamp projection depth instead of dropping to zero.
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 1.0f, 1.0f, 0.05f, 0.5f, 0.5f) == 1.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 1.0f, 1.0f, -0.5f, 0.5f, 0.5f) == 1.0f);
    CHECK(Near(PortFxClippedQuadScreens(0.0f, 0.0f, 0.05f, 0.05f, 0.05f, 0.5f, 0.5f), 0.16f));
    // Fully behind-camera and invalid dimension inputs return zero.
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 1.0f, 1.0f, -1.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 1.0f, 1.0f, -2.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 0.0f, 1.0f, 5.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, 0.0f, 1.0f, 1.0f, 5.0f, 0.0f, 0.5f) == 0.0f);
    // Stereo mode adds horizontal NDC margin for eye-shifted particles near screen edges.
    CHECK(PortFxClippedQuadScreens(5.4f, 0.0f, 0.2f, 1.0f, 10.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(-5.4f, 0.0f, 0.2f, 1.0f, 10.0f, 0.5f, 0.5f) == 0.0f);
    PortFxFillSetStereoActive(true);
    CHECK(Near(PortFxClippedQuadScreens(5.4f, 0.0f, 0.2f, 1.0f, 10.0f, 0.5f, 0.5f), 0.008f));
    CHECK(Near(PortFxClippedQuadScreens(-5.4f, 0.0f, 0.2f, 1.0f, 10.0f, 0.5f, 0.5f), 0.008f));
    CHECK(PortFxClippedQuadScreens(6.5f, 0.0f, 0.2f, 1.0f, 10.0f, 0.5f, 0.5f) == 0.0f);
    CHECK(PortFxClippedQuadScreens(0.0f, 5.4f, 1.0f, 0.1f, 10.0f, 0.5f, 0.5f) == 0.0f);
    PortFxFillSetStereoActive(false);
}

// Verify soft size clamping for close flames across mono, stereo, and disabled-cap modes.
static void CheckFlameSoftClamp()
{
    bool clamped = true;
    PortFxFillSetCap(25);
    PortFxFillSetStereoActive(false);

    CHECK(PortFxFlameScaleForCap(0.50f, 0.05f, &clamped) == 0.0f && !clamped);
    CHECK(PortFxFlameScaleForCap(0.50f, -0.5f, &clamped) == 0.0f && !clamped);
    CHECK(PortFxFlameScaleForCap(0.10f, 2.0f, &clamped) == 1.0f && !clamped);
    CHECK(PortFxFlameScaleForCap(0.18f, 2.0f, &clamped) == 1.0f && !clamped);
    CHECK(Near(PortFxFlameScaleForCap(0.72f, 1.0f, &clamped), 0.5f) && clamped);
    float nonSquare = PortFxFlameScaleForCap(0.54f, 1.0f, &clamped);
    CHECK(clamped && Near(nonSquare * nonSquare * 0.54f, 0.18f));
    CHECK(Near(PortFxFlameScaleForCap(0.72f, 1.0f, NULL), 0.5f));

    // Stereo tightens the per-flame cap to 0.12 screens.
    PortFxFillSetStereoActive(true);
    CHECK(PortFxFlameScaleForCap(0.12f, 2.0f, &clamped) == 1.0f && !clamped);
    CHECK(Near(PortFxFlameScaleForCap(0.48f, 1.0f, &clamped), 0.5f) && clamped);

    // Lower explicit fxCap tightens flameCap below 0.18 in mono mode.
    PortFxFillSetStereoActive(false);
    PortFxFillSetCap(10);
    CHECK(Near(PortFxFlameScaleForCap(0.40f, 1.0f, &clamped), 0.5f) && clamped);

    // Disabling fxCap leaves flame scale at 1.0 while still dropping near-plane quads.
    PortFxFillSetCap(0);
    CHECK(PortFxFlameScaleForCap(1.0f, 1.0f, &clamped) == 1.0f && !clamped);
    CHECK(PortFxFlameScaleForCap(1.0f, 0.05f, &clamped) == 0.0f && !clamped);

    PortFxFillSetCap(25);
}

// Verify flame submission, drawn, screen coverage, and soft-clamped window totals.
static void CheckFlameTotals()
{
    ResetFill();
    PortFxFillSetCap(25);
    PortFxFillSetBudget(28);
    PortFxFillSetStereoActive(false);
    PortFxFillWindow(NULL, false);
    PortFxFillWindow(NULL, true);

    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.20f, true, PORT_FX_FILL_NORMAL));
    CHECK(PortFxFillTake(0.10f, false, PORT_FX_FILL_FLAME, false));
    CHECK(PortFxFillTake(0.18f, false, PORT_FX_FILL_FLAME, true));
    CHECK(PortFxFillTake(0.16f, false, PORT_FX_FILL_PLAYER_FLAME, true));
    CHECK(PortFxFillTake(1.83f, false, PORT_FX_FILL_FLAME, false));
    // Flame tier is now exhausted; rejected flame increments flameParticles only.
    CHECK(!PortFxFillTake(0.10f, false, PORT_FX_FILL_FLAME, true));
    CHECK(PortFxFillTake(0.15f, false, PORT_FX_FILL_PLAYER_FLAME, false));

    PortFxFillTotals totals;
    PortFxFillWindow(&totals, false);
    CHECK(totals.frames == 1);
    CHECK(totals.particles == 7 && totals.drawnParticles == 6);
    CHECK(totals.flameParticles == 6);
    CHECK(totals.flameDrawnParticles == 5);
    CHECK(Near(totals.flameDrawnScreens, 2.42f));
    CHECK(totals.flameClamped == 2);

    PortFxFillWindow(&totals, false);
    CHECK(totals.flameParticles == 0 && totals.flameDrawnParticles == 0);
    CHECK(totals.flameDrawnScreens == 0.0f && totals.flameClamped == 0);

    PortFxFillTotals snapTotals;
    PortFxFillWindow(&snapTotals, true);
    CHECK(snapTotals.flameParticles == 6 && snapTotals.flameDrawnParticles == 5);
    CHECK(Near(snapTotals.flameDrawnScreens, 2.42f) && snapTotals.flameClamped == 2);
    PortFxFillWindow(&snapTotals, true);
    CHECK(snapTotals.flameParticles == 0 && snapTotals.flameDrawnParticles == 0);
}

// Draw one frame of smoke first and flames second, as the game orders them.
static void DrawSmokeThenFlames(float smokeQuad, int smokeQuads, float flameQuad, int flameQuads, float *smoke,
                                float *flames, int *flamesDrawn)
{
    PortFxFillBeginFrame();
    *smoke = 0.0f;
    *flames = 0.0f;
    *flamesDrawn = 0;
    for (int i = 0; i < smokeQuads && !PortFxFillExhausted(PORT_FX_FILL_NORMAL); i++)
        if (PortFxFillTake(smokeQuad, true, PORT_FX_FILL_NORMAL))
            *smoke += smokeQuad;
    for (int i = 0; i < flameQuads; i++) {
        float quad = flameQuad * PortFxFlameFit() * PortFxFlameFit();
        if (PortFxFillExhausted(PORT_FX_FILL_FLAME)) {
            PortFxFlameLost(PORT_FX_FLAME_BUDGET);
            continue;
        }
        if (!PortFxFillTake(quad, false, PORT_FX_FILL_FLAME))
            continue;
        *flames += quad;
        (*flamesDrawn)++;
    }
}

// Verify smoke drawn first cannot take the flame share, inside the same total.
static void CheckFlameShare()
{
    float smoke, flames;
    int drawn;
    for (int stereo = 0; stereo < 2; stereo++) {
        ResetFill();
        PortFxFillSetCap(25);
        PortFxFillSetBudget(28);
        PortFxFillSetStereoActive(stereo != 0);
        float budget = stereo ? 1.68f : 2.80f;

        // Smoke without flames keeps its whole tier: 50% for large quads, 78% for small.
        DrawSmokeThenFlames(0.10f, 60, 0.0f, 0, &smoke, &flames, &drawn);
        CHECK(smoke >= budget * 0.50f && smoke < budget * 0.50f + 0.10f);
        DrawSmokeThenFlames(0.07f, 60, 0.0f, 0, &smoke, &flames, &drawn);
        float alone = smoke;
        CHECK(alone >= budget * 0.78f && alone < budget * 0.78f + 0.07f);

        // Heavy smoke starves the first frame only, later frames draw every flame.
        for (int frame = 0; frame < 12; frame++)
            DrawSmokeThenFlames(0.07f, 60, 0.05f, 40, &smoke, &flames, &drawn);
        CHECK(drawn == 40);
        CHECK(flames >= budget * 0.42f);
        CHECK(smoke > budget * 0.30f && smoke < alone);
        CHECK(smoke + flames <= budget);
        CHECK(PortFxFlameFit() < 1.0f && PortFxFlameFit() >= 0.5f);

        // A small fire keeps its size and leaves the smoke alone.
        for (int frame = 0; frame < 80; frame++)
            DrawSmokeThenFlames(0.07f, 60, 0.02f, 5, &smoke, &flames, &drawn);
        CHECK(drawn == 5 && PortFxFlameFit() == 1.0f);
        CHECK(smoke >= budget * 0.70f);

        // A larger share lets more of an excessive flame demand through.
        for (int frame = 0; frame < 12; frame++)
            DrawSmokeThenFlames(0.07f, 60, 0.05f, 60, &smoke, &flames, &drawn);
        float half = flames;
        PortFxFillSetFlameShare(75);
        for (int frame = 0; frame < 12; frame++)
            DrawSmokeThenFlames(0.07f, 60, 0.05f, 60, &smoke, &flames, &drawn);
        CHECK(flames > half * 1.2f && smoke + flames <= budget);
        PortFxFillSetFlameShare(-1);

        // Smoke gets its tier back once the flames are gone.
        for (int frame = 0; frame < 80; frame++)
            DrawSmokeThenFlames(0.07f, 60, 0.0f, 0, &smoke, &flames, &drawn);
        CHECK(Near(smoke, alone));
    }
    PortFxFillSetStereoActive(false);
}

// Draw far flames before near ones, each fitted by its distance.
static void DrawFarThenNear(int farQuads, int nearQuads, float *farScreens, float *nearScreens)
{
    PortFxFillBeginFrame();
    for (int i = 0; i < 60 && !PortFxFillExhausted(PORT_FX_FILL_NORMAL); i++)
        PortFxFillTake(0.07f, true, PORT_FX_FILL_NORMAL);
    *farScreens = *nearScreens = 0.0f;
    for (int i = 0; i < farQuads + nearQuads; i++) {
        float nearness = i < farQuads ? 0.0f : 1.0f;
        float quad = 0.05f * PortFxFlameFit(nearness) * PortFxFlameFit(nearness);
        if (PortFxFillExhausted(PORT_FX_FILL_FLAME))
            PortFxFlameLost(PORT_FX_FLAME_BUDGET);
        else if (PortFxFillTake(quad, false, PORT_FX_FILL_FLAME, false, nearness))
            *(i < farQuads ? farScreens : nearScreens) += quad;
    }
}

// Verify near flames keep their size first and interiors keep a larger share.
static void CheckFlameContext()
{
    ResetFill();
    PortFxFillSetCap(25);
    PortFxFillSetBudget(28);
    PortFxFlameSetContext(false, 10.0f, 20.0f, 5.0f);
    CHECK(PortFxFlameNearness(10.0f, 25.0f, 5.0f) == 1.0f);
    CHECK(Near(PortFxFlameNearness(18.0f, 20.0f, 5.0f), 0.5f));
    CHECK(PortFxFlameNearness(10.0f, 20.0f, 16.0f) == 0.0f);

    // Many far flames shrink and thin out while a near fire keeps its full size.
    float farScreens, nearScreens;
    for (int frame = 0; frame < 20; frame++)
        DrawFarThenNear(120, 10, &farScreens, &nearScreens);
    CHECK(PortFxFlameFit(1.0f) == 1.0f && PortFxFlameFit(0.0f) == 0.5f);
    CHECK(Near(nearScreens, 0.50f));
    CHECK(farScreens > 0.10f && farScreens + nearScreens <= 1.40f);

    // A large near fire still leaves far flames a small part.
    for (int frame = 0; frame < 80; frame++)
        DrawFarThenNear(40, 80, &farScreens, &nearScreens);
    CHECK(farScreens > 0.10f && farScreens < nearScreens);
    CHECK(farScreens + nearScreens <= 1.45f);
    float outdoors = nearScreens;

    // The same fire gets more of the same budget indoors.
    PortFxFlameSetContext(true, 10.0f, 20.0f, 5.0f);
    for (int frame = 0; frame < 80; frame++)
        DrawFarThenNear(0, 80, &farScreens, &nearScreens);
    CHECK(nearScreens > outdoors * 1.3f && nearScreens <= 2.80f * 0.88f);

    // A fixed test share turns the context and the distance off.
    PortFxFillSetFlameShare(50);
    CHECK(PortFxFlameNearness(100.0f, 20.0f, 5.0f) == 1.0f);
    PortFxFillSetFlameShare(-1);
    PortFxFlameSetContext(false, 0.0f, 0.0f, 0.0f);
}

// Draw one frame in the game's order: smoke, then flames, then the spray.
// The smoke comes as large quads, then as small ones that fill the tier.
static void DrawSmokeFlamesSpray(int smokeQuads, int flameQuads, float sprayQuad, int sprayQuads, float *smoke,
                                 float *flames, float *spray, float *sprayShare)
{
    PortFxFillBeginFrame();
    *smoke = *flames = *spray = *sprayShare = 0.0f;
    for (int i = 0; i < smokeQuads && !PortFxFillExhausted(PORT_FX_FILL_NORMAL); i++)
        if (PortFxFillTake(0.10f, true, PORT_FX_FILL_NORMAL))
            *smoke += 0.10f;
    for (int i = 0; i < smokeQuads && !PortFxFillExhausted(PORT_FX_FILL_NORMAL); i++)
        if (PortFxFillTake(0.05f, true, PORT_FX_FILL_NORMAL))
            *smoke += 0.05f;
    for (int i = 0; i < flameQuads; i++) {
        float quad = 0.05f * PortFxFlameFit() * PortFxFlameFit();
        if (PortFxFillExhausted(PORT_FX_FILL_FLAME))
            PortFxFlameLost(PORT_FX_FLAME_BUDGET);
        else if (PortFxFillTake(quad, false, PORT_FX_FILL_FLAME))
            *flames += quad;
    }
    for (int i = 0; i < sprayQuads && !PortFxFillExhausted(PORT_FX_FILL_SPRAY); i++) {
        int tier = PortFxSprayTier(sprayQuad);
        if (!PortFxFillTake(sprayQuad, tier == PORT_FX_FILL_NORMAL, tier))
            continue;
        *spray += sprayQuad;
        if (tier == PORT_FX_FILL_SPRAY)
            *sprayShare += sprayQuad;
    }
}

// Verify the spray share draws spray quads the smoke tier leaves out.
static void CheckSprayShare()
{
    float smoke, flames, spray, fromShare;
    for (int stereo = 0; stereo < 2; stereo++) {
        ResetFill();
        PortFxFillSetCap(25);
        PortFxFillSetBudget(28);
        PortFxFillSetStereoActive(stereo != 0);
        float share = (stereo ? 1.68f : 2.80f) * 0.10f;
        float ceiling = (stereo ? 1.68f : 2.80f) * 0.88f;

        // Smoke and flames without spray settle as they did before.
        for (int frame = 0; frame < 12; frame++)
            DrawSmokeFlamesSpray(60, 40, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        float smokeAlone = smoke, flamesAlone = flames;
        CHECK(smokeAlone > 0.0f && flamesAlone > 0.0f && spray == 0.0f);

        // With the smoke tier full, the first spray quads are drawn below the flame ceiling.
        DrawSmokeFlamesSpray(60, 40, 0.03f, 50, &smoke, &flames, &spray, &fromShare);
        CHECK(Near(smoke, smokeAlone) && spray == fromShare);
        CHECK(fromShare > 0.0f && fromShare <= share + 0.0001f && smoke + flames + spray < ceiling + 0.03f);

        // Within a few frames the smoke pays for the share, the flames keep theirs.
        for (int frame = 0; frame < 4; frame++)
            DrawSmokeFlamesSpray(60, 40, 0.03f, 50, &smoke, &flames, &spray, &fromShare);
        CHECK(fromShare > share - 0.03f && fromShare <= share + 0.0001f);
        CHECK(smoke < smokeAlone && smoke + spray <= smokeAlone + 0.101f);
        CHECK(Near(flames, flamesAlone));

        // The smoke gets the share back in the frame after the spraying ends.
        DrawSmokeFlamesSpray(60, 40, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        DrawSmokeFlamesSpray(60, 40, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        CHECK(Near(smoke, smokeAlone) && Near(flames, flamesAlone));

        // Smoke held back by the frame ceiling alone pays for the share as well.
        for (int frame = 0; frame < 80; frame++)
            DrawSmokeFlamesSpray(60, 0, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        float smokeOnly = smoke;
        for (int frame = 0; frame < 3; frame++)
            DrawSmokeFlamesSpray(60, 0, 0.03f, 50, &smoke, &flames, &spray, &fromShare);
        CHECK(fromShare > share - 0.03f && smoke + spray <= smokeOnly + 0.051f);
        DrawSmokeFlamesSpray(60, 0, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        DrawSmokeFlamesSpray(60, 0, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        CHECK(Near(smoke, smokeOnly));

        // A quad larger than the whole share is never drawn from it.
        DrawSmokeFlamesSpray(0, 0, 0.40f, 50, &smoke, &flames, &spray, &fromShare);
        CHECK(PortFxSprayTier(0.40f) == PORT_FX_FILL_SPRAY && spray == 0.0f);

        // With room in the smoke tier, spray quads are drawn there as before.
        for (int frame = 0; frame < 80; frame++)
            DrawSmokeFlamesSpray(0, 0, 0.0f, 0, &smoke, &flames, &spray, &fromShare);
        DrawSmokeFlamesSpray(0, 0, 0.05f, 10, &smoke, &flames, &spray, &fromShare);
        CHECK(Near(spray, 0.50f) && fromShare == 0.0f);
    }
    PortFxFillSetStereoActive(false);

    // A quad that does not fit leaves the rest of the share to smaller ones.
    ResetFill();
    PortFxFillSetCap(25);
    PortFxFillSetBudget(28);
    PortFxFillBeginFrame();
    CHECK(PortFxFillTake(0.20f, false, PORT_FX_FILL_SPRAY));
    CHECK(!PortFxFillTake(0.10f, false, PORT_FX_FILL_SPRAY));
    CHECK(PortFxFillTake(0.05f, false, PORT_FX_FILL_SPRAY));
    CHECK(!PortFxFillExhausted(PORT_FX_FILL_SPRAY));

    // Quads of the spray share are counted apart from flames in the window totals.
    PortFxFillTotals totals;
    PortFxFillWindow(&totals);
    CHECK(totals.sprayParticles == 3 && totals.sprayDrawnParticles == 2);
    CHECK(Near(totals.sprayDrawnScreens, 0.25f) && totals.flameParticles == 0);

    // The share ends at the ceiling of the flames, below the whole budget.
    PortFxFillBeginFrame();
    for (int i = 0; i < 10; i++)
        PortFxFillTake(0.25f, false, PORT_FX_FILL_PLAYER_FLAME);
    CHECK(PortFxFillExhausted(PORT_FX_FILL_SPRAY) && !PortFxFillExhausted(PORT_FX_FILL_PLAYER_FLAME));
    CHECK(!PortFxFillTake(0.03f, false, PORT_FX_FILL_SPRAY));

    // Without a budget there is no share, and the spray stays in the normal tier.
    ResetFill();
    PortFxFillSetCap(25);
    PortFxFillBeginFrame();
    CHECK(PortFxSprayTier(0.50f) == PORT_FX_FILL_NORMAL);
    CHECK(!PortFxFillTake(0.50f, true, PORT_FX_FILL_NORMAL));
}

// Verify flame loss counters accumulate per reason and reset with their window.
static void CheckFlameLosses()
{
    ResetFill();
    PortFxFillTotals totals;
    PortFxFillWindow(NULL, true);
    PortFxFlameEmitted();
    PortFxFlameLost(PORT_FX_FLAME_BUDGET, 3);
    PortFxFlameLost(PORT_FX_FLAME_ALPHA);
    PortFxFillWindow(&totals);
    CHECK(totals.flameEmitted == 1 && totals.flameLost[PORT_FX_FLAME_BUDGET] == 3);
    CHECK(totals.flameLost[PORT_FX_FLAME_ALPHA] == 1 && totals.flameLost[PORT_FX_FLAME_CULLED] == 0);
    PortFxFillWindow(&totals);
    CHECK(totals.flameEmitted == 0 && totals.flameLost[PORT_FX_FLAME_BUDGET] == 0);
    PortFxFillWindow(&totals, true);
    CHECK(totals.flameEmitted == 1 && totals.flameLost[PORT_FX_FLAME_BUDGET] == 3);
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
    CheckTieredBudgetReservation();
    CheckHeatHazeBudget();
    CheckClippedQuadScreens();
    CheckFlameSoftClamp();
    CheckFlameTotals();
    CheckFlameShare();
    CheckFlameContext();
    CheckSprayShare();
    CheckFlameLosses();
    if (failures)
        return 1;
    printf("fx fill ok\n");
    return 0;
}
