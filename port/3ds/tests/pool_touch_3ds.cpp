#include "bottom_ui_state_3ds.h"
#include "pool_touch_3ds.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

bool Near(float a, float b, float tolerance)
{
    return fabsf(a - b) <= tolerance;
}

PortPoolTouchState StateIn(PortPoolPhase phase)
{
    PortPoolTouchState state;
    PortPoolTouchInit(state);
    PortPoolSetPhase(state, phase);
    return state;
}

// Move the tip as the script does: five sprite units per frame at full stick.
void RunTip(PortPoolTouchState &state, const PortPoolPad &pad, float step)
{
    float x = state.tipX + (float)pad.leftX / 128.0f * step;
    float y = state.tipY + (float)pad.leftY / 128.0f * step;
    const float length = sqrtf(x * x + y * y);
    if (length > PORT_POOL_TIP_REACH) {
        x *= PORT_POOL_TIP_REACH / length;
        y *= PORT_POOL_TIP_REACH / length;
    }
    PortPoolSetTip(state, x, y);
}

void CheckActivation()
{
    CHECK(PortPoolIsGameScript("POOL2", 8, true, true));
    CHECK(PortPoolIsGameScript("pool2", 8, true, true));
    CHECK(PortPoolIsGameScript("pool2", 5, true, true));
    // The table's ambient script runs near every pool table.
    CHECK(!PortPoolIsGameScript("pool", 8, true, true));
    CHECK(!PortPoolIsGameScript("POOL", 8, false, true));
    CHECK(!PortPoolIsGameScript("pool2", 8, false, true));
    CHECK(!PortPoolIsGameScript("pool2", 8, true, false));
    CHECK(!PortPoolIsGameScript("pool21", 8, true, true));
    CHECK(!PortPoolIsGameScript("noname", 8, true, true));
    CHECK(!PortPoolIsGameScript(NULL, 8, true, true));
}

void CheckPhases()
{
    // Setup, betting and leaving keep the normal bottom layout.
    CHECK(PortPoolPhaseForStage(0, true, false) == PORT_POOL_PHASE_NONE);
    CHECK(PortPoolPhaseForStage(1, true, false) == PORT_POOL_PHASE_NONE);
    CHECK(PortPoolPhaseForStage(1, false, true) == PORT_POOL_PHASE_NONE);
    CHECK(PortPoolPhaseForStage(99, true, false) == PORT_POOL_PHASE_NONE);
    CHECK(PortPoolPhaseForStage(2, true, false) == PORT_POOL_PHASE_WAIT);
    CHECK(PortPoolPhaseForStage(3, true, false) == PORT_POOL_PHASE_CHALK);
    CHECK(PortPoolPhaseForStage(4, true, false) == PORT_POOL_PHASE_PLACE);
    CHECK(PortPoolPhaseForStage(5, true, false) == PORT_POOL_PHASE_AIM);
    CHECK(PortPoolPhaseForStage(7, true, true) == PORT_POOL_PHASE_SHOOT);
    CHECK(PortPoolPhaseForStage(7, true, false) == PORT_POOL_PHASE_WATCH);
    CHECK(PortPoolPhaseForStage(8, true, true) == PORT_POOL_PHASE_WATCH);
    CHECK(PortPoolPhaseForStage(10, true, false) == PORT_POOL_PHASE_CONTINUE);
    CHECK(PortPoolPhaseForStage(11, true, false) == PORT_POOL_PHASE_RESULT);
    CHECK(PortPoolPhaseForStage(4, false, false) == PORT_POOL_PHASE_OPPONENT);
    CHECK(PortPoolPhaseForStage(5, false, false) == PORT_POOL_PHASE_OPPONENT);
    CHECK(PortPoolPhaseForStage(7, false, true) == PORT_POOL_PHASE_OPPONENT);
    CHECK(PortPoolPhaseForStage(3, false, false) == PORT_POOL_PHASE_OPPONENT_CHALK);
    CHECK(PortPoolPhaseForStage(9, true, false) == PORT_POOL_PHASE_WATCH);
    // Balls rolling after the opponent's shot still belong to that turn.
    CHECK(PortPoolPhaseForStage(8, false, false) == PORT_POOL_PHASE_OPPONENT);
    CHECK(PortPoolPhaseForStage(9, false, false) == PORT_POOL_PHASE_OPPONENT);
    CHECK(strcmp(PortPoolPhaseTitle(PORT_POOL_PHASE_WATCH), "SHOT IN PROGRESS") == 0);
    CHECK(strcmp(PortPoolPhaseTitle(PORT_POOL_PHASE_OPPONENT), "OPPONENT'S TURN") == 0);
    CHECK(strcmp(PortPoolPhaseTitle(PORT_POOL_PHASE_OPPONENT_CHALK), "OPPONENT'S TURN") == 0);
    CHECK(PortPoolPhaseForStage(-1, true, false) == PORT_POOL_PHASE_WAIT);
    CHECK(PortPoolPhaseForStage(999, true, false) == PORT_POOL_PHASE_WAIT);
}

void CheckLayouts()
{
    for (int p = PORT_POOL_PHASE_NONE; p <= PORT_POOL_PHASE_RESULT; p++) {
        PortPoolLayout layout;
        PortPoolGetLayout((PortPoolPhase)p, &layout);
        CHECK(layout.count >= 0 && layout.count <= PORT_POOL_MAX_WIDGETS);
        for (int i = 0; i < layout.count; i++) {
            const PortBottomRect &a = layout.widgets[i].rect;
            CHECK(a.x0 >= 0 && a.y0 >= 28 && a.x1 <= 320 && a.y1 <= 240);
            CHECK(a.x1 - a.x0 >= 40 && a.y1 - a.y0 >= 32);
            CHECK(layout.widgets[i].label && layout.widgets[i].label[0]);
            CHECK(PortPoolHitTest((PortPoolPhase)p, (a.x0 + a.x1) / 2, (a.y0 + a.y1) / 2) == layout.widgets[i].id);
            for (int j = i + 1; j < layout.count; j++) {
                const PortBottomRect &b = layout.widgets[j].rect;
                CHECK(!(a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0));
            }
        }
    }
    CHECK(PortPoolHitTest(PORT_POOL_PHASE_AIM, 160, 10) == PORT_POOL_WIDGET_NONE);
    CHECK(PortPoolHitTest(PORT_POOL_PHASE_WATCH, 160, 120) == PORT_POOL_WIDGET_NONE);
    CHECK(PortPoolHitTest(PORT_POOL_PHASE_OPPONENT, 160, 120) == PORT_POOL_WIDGET_NONE);
    CHECK(PortPoolHitTest(PORT_POOL_PHASE_OPPONENT_CHALK, 160, 100) == PORT_POOL_WIDGET_SKIP);
}

void CheckTipMapping()
{
    float x = 9.0f, y = 9.0f;
    PortPoolTouchToTip(PORT_POOL_BALL_CX, PORT_POOL_BALL_CY, &x, &y);
    CHECK(x == 0.0f && y == 0.0f);
    // Any far touch is limited to the reach the script allows.
    PortPoolTouchToTip(PORT_POOL_BALL_CX + 200, PORT_POOL_BALL_CY, &x, &y);
    CHECK(Near(x, PORT_POOL_TIP_REACH, 0.01f) && Near(y, 0.0f, 0.01f));
    PortPoolTouchToTip(PORT_POOL_BALL_CX - 60, PORT_POOL_BALL_CY - 60, &x, &y);
    CHECK(x < 0.0f && y < 0.0f && Near(sqrtf(x * x + y * y), PORT_POOL_TIP_REACH, 0.01f));
    // Inside the reach, the tip lands where the finger is.
    PortPoolTouchToTip(PORT_POOL_BALL_CX + 20, PORT_POOL_BALL_CY - 30, &x, &y);
    float screenX = 0.0f, screenY = 0.0f;
    PortPoolTipToScreen(x, y, &screenX, &screenY);
    CHECK(Near(screenX, (float)(PORT_POOL_BALL_CX + 20), 0.01f));
    CHECK(Near(screenY, (float)(PORT_POOL_BALL_CY - 30), 0.01f));
}

void CheckTipDrive()
{
    // Script steps of 5 units, and of about 8 units at low frame rates.
    const float steps[] = {5.0f, 4.2f, 8.0f};
    for (int s = 0; s < 3; s++) {
        PortPoolTouchState state = StateIn(PORT_POOL_PHASE_SHOOT);
        PortPoolTouchDown(state, PORT_POOL_BALL_CX + 30, PORT_POOL_BALL_CY + 25);
        PortPoolPad pad;
        // A released tap still finishes the movement, then lets go.
        PortPoolTouchUp(state);
        for (int i = 0; i < 40; i++) {
            PortPoolSamplePad(state, false, &pad);
            RunTip(state, pad, steps[s]);
        }
        CHECK(Near(state.tipX, state.tipTargetX, 0.2f) && Near(state.tipY, state.tipTargetY, 0.2f));
        CHECK(!state.tipTargetActive);
        PortPoolSamplePad(state, false, &pad);
        CHECK(pad.leftX == 0 && pad.leftY == 0 && pad.rightY == 0 && pad.buttons == 0);
    }

    // The physical stick takes over at once, and stays in control.
    PortPoolTouchState state = StateIn(PORT_POOL_PHASE_SHOOT);
    PortPoolPad pad;
    PortPoolTouchDown(state, PORT_POOL_BALL_CX + 30, PORT_POOL_BALL_CY);
    PortPoolTouchUp(state);
    PortPoolSamplePad(state, true, &pad);
    CHECK(pad.leftX == 0 && pad.leftY == 0);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX == 0 && pad.leftY == 0);

    // A tip that never moves cannot hold the stick forever.
    PortPoolTouchDown(state, PORT_POOL_BALL_CX + 30, PORT_POOL_BALL_CY);
    PortPoolTouchUp(state);
    for (int i = 0; i < 40; i++)
        PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX == 0 && !state.tipTargetActive);
}

void CheckStroke()
{
    CHECK(PortPoolStrokeStick(100, 100) == 0);
    CHECK(PortPoolStrokeStick(100, 100 - PORT_POOL_STROKE_SLACK) == 0);
    CHECK(PortPoolStrokeStick(100, 100 + PORT_POOL_STROKE_PULL) == 128);
    CHECK(PortPoolStrokeStick(100, 230) == 128);
    CHECK(PortPoolStrokeStick(100, 100 - PORT_POOL_STROKE_PUSH) == -128);
    CHECK(PortPoolStrokeStick(100, 0) == -128);
    int previous = -128;
    for (int y = 40; y <= 190; y++) {
        const int value = PortPoolStrokeStick(100, y);
        CHECK(value >= previous);
        previous = value;
    }

    PortPoolTouchState state = StateIn(PORT_POOL_PHASE_SHOOT);
    PortPoolPad pad;
    PortPoolTouchDown(state, 240, 110);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.rightY == 0 && pad.buttons == 0);
    PortPoolTouchMove(state, 240, 220);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.rightY == 128);
    CHECK(state.strokeAnchorY == 220 - PORT_POOL_STROKE_PULL);
    PortPoolTouchMove(state, 240, 90);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.rightY == -128);
    PortPoolTouchUp(state);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.rightY == 0);

    // A touch can never shoot before the finger moves up.
    for (int y = 36; y < 232; y++) {
        PortPoolTouchDown(state, 240, y);
        PortPoolSamplePad(state, false, &pad);
        CHECK(pad.rightY >= 0);
    }
}

void CheckButtons()
{
    PortPoolTouchState state = StateIn(PORT_POOL_PHASE_AIM);
    PortPoolPad pad;
    // A tap shorter than a frame still reaches the script.
    PortPoolTouchDown(state, 100, 210);
    PortPoolTouchUp(state);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.buttons == PORT_POOL_CROSS);
    PortPoolSamplePad(state, false, &pad);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.buttons == 0);

    // A held button stays down, and sliding off releases it.
    PortPoolTouchDown(state, 260, 210);
    for (int i = 0; i < 50; i++) {
        PortPoolSamplePad(state, false, &pad);
        CHECK(pad.buttons == PORT_POOL_TRIANGLE);
    }
    PortPoolTouchMove(state, 260, 100);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.buttons == 0);

    // Held buttons do not carry into the next phase, except quitting.
    PortPoolTouchDown(state, 100, 210);
    PortPoolSetPhase(state, PORT_POOL_PHASE_SHOOT);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.buttons == 0 && state.held == PORT_POOL_WIDGET_NONE);
    PortPoolTouchMove(state, 240, 60);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.rightY == 0);
    state = StateIn(PORT_POOL_PHASE_CHALK);
    PortPoolTouchDown(state, 260, 210);
    PortPoolSetPhase(state, PORT_POOL_PHASE_AIM);
    for (int i = 0; i < 5; i++)
        PortPoolSamplePad(state, false, &pad);
    CHECK(pad.buttons == PORT_POOL_TRIANGLE);
    PortPoolSetPhase(state, PORT_POOL_PHASE_WATCH);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.buttons == 0);
}

void CheckStickPads()
{
    PortPoolTouchState state = StateIn(PORT_POOL_PHASE_AIM);
    PortPoolPad pad;
    PortPoolTouchDown(state, 160, 80);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX == 0 && pad.leftY == 0);
    PortPoolTouchMove(state, 185, 100);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX > 0 && pad.leftX < 32 && pad.leftY == 0);
    PortPoolTouchMove(state, 20, 80);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX == -128);
    PortPoolTouchUp(state);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX == 0);

    state = StateIn(PORT_POOL_PHASE_PLACE);
    PortPoolTouchDown(state, 160, 100);
    PortPoolTouchMove(state, 160, 40);
    PortPoolSamplePad(state, false, &pad);
    CHECK(pad.leftX == 0 && pad.leftY == -128);
}

void CheckMerge()
{
    CHECK(PortPoolMergeAxis(0, 40) == 40);
    CHECK(PortPoolMergeAxis(-100, 40) == -100);
    CHECK(PortPoolMergeAxis(-30, 0) == -30);
    CHECK(PortPoolMergeAxis(30, -128) == -128);
}

void CheckBottomView()
{
    PortBottomUiState ui;
    PortBottomStateInit(ui, false);
    ui.gameplayStarted = true;
    ui.inGameplayScene = true;
    const int modes[] = {PORT_BOTTOM_MODE_FULL_MAP, PORT_BOTTOM_MODE_GROVE_SPLIT, PORT_BOTTOM_MODE_PANORAMA,
                         PORT_BOTTOM_MODE_TOUCH_STICKS};
    for (int i = 0; i < 4; i++) {
        PortBottomStateSetScreenMode(ui, modes[i]);
        const PortBottomUiView chosen = PortBottomResolveView(ui);
        ui.poolActive = true;
        CHECK(PortBottomResolveView(ui) == PORT_BOTTOM_VIEW_POOL);
        CHECK(!PortBottomViewHasMap(PORT_BOTTOM_VIEW_POOL) && !PortBottomViewHasHud(PORT_BOTTOM_VIEW_POOL));
        CHECK(PortBottomWantsGpuOutput(ui));
        ui.inMenu = true;
        CHECK(PortBottomResolveView(ui) == PORT_BOTTOM_VIEW_MENU);
        ui.inMenu = false;
        ui.inGameplayScene = false;
        CHECK(PortBottomResolveView(ui) == PORT_BOTTOM_VIEW_IDLE);
        ui.inGameplayScene = true;
        ui.poolActive = false;
        CHECK(PortBottomResolveView(ui) == chosen);
    }
    // A held touch stick stops driving once a pool game takes the screen.
    PortBottomStateSetScreenMode(ui, PORT_BOTTOM_MODE_TOUCH_STICKS);
    PortBottomTouchDown(ui, PORT_TOUCH_STICK_LEFT_CENTER_X, PORT_TOUCH_STICK_CENTER_Y - 30, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(ui) == PORT_TOUCH_STICK_LEFT);
    ui.poolActive = true;
    CHECK(PortBottomActiveTouchStick(ui) == PORT_TOUCH_STICK_NONE);
    PortBottomTouchCancel(ui);
    ui.poolActive = false;
    PortBottomTouchDown(ui, PORT_TOUCH_STICK_RIGHT_CENTER_X, PORT_TOUCH_STICK_CENTER_Y, 0.0f, 1.0f);
    CHECK(PortBottomActiveTouchStick(ui) == PORT_TOUCH_STICK_RIGHT);
    PortBottomTouchCancel(ui);
    PortBottomStateSetScreenMode(ui, PORT_BOTTOM_MODE_OFF);
    ui.poolActive = true;
    CHECK(PortBottomResolveView(ui) == PORT_BOTTOM_VIEW_NONE);

    PortBottomRenderFingerprint a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    b.poolHash = 1;
    CHECK(!PortBottomFingerprintEqual(a, b));
    PortPoolTouchState state = StateIn(PORT_POOL_PHASE_SHOOT);
    const uint32_t idle = PortPoolRenderHash(state);
    PortPoolSetTip(state, 5.0f, 0.0f);
    CHECK(PortPoolRenderHash(state) != idle);
}

}  // namespace

int main()
{
    CheckActivation();
    CheckPhases();
    CheckLayouts();
    CheckTipMapping();
    CheckTipDrive();
    CheckStroke();
    CheckButtons();
    CheckStickPads();
    CheckMerge();
    CheckBottomView();
    if (failures)
        printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
