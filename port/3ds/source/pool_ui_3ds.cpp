#include "pool_ui_3ds.h"

#include <stdio.h>

#include "diag_hooks_3ds.h"

#include "Control/script.h"
#include "Core/Pad.h"
#include "win/GameState.h"

extern uint32 gGameState;

namespace {

// The game script keeps its stage in this local variable.
const int STAGE_LOCAL = 34;
// This one is 1 while the player, not the opponent, has the turn.
const int PLAYER_TURN_LOCAL = 230;
// Script sprite slots of the cue ball and the cue tip.
const int CUE_BALL_SPRITE = 0;
const int CUE_TIP_SPRITE = 1;

PortPoolTouchState g_poolTouch;

bool IsGameRunning()
{
    if (gGameState != GS_PLAYING_GAME)
        return false;
    for (CRunningScript *script = CTheScripts::pActiveScripts; script; script = script->pNext)
        if (PortPoolIsGameScript(script->ScriptName, SCRIPT_TEXT_LABEL_LENGTH, script->IsThisAMissionScript != 0,
                                 script->bActive != 0))
            return true;
    return false;
}

// Read the strike point from the sprites the script drew this frame.
bool ReadCueTip(float *outTipX, float *outTipY)
{
    const intro_script_rectangle *ball = NULL;
    const intro_script_rectangle *tip = NULL;
    for (int i = 0; i < CTheScripts::NumberOfIntroRectanglesThisFrame && i < NUM_INTRO_RECTANGLES; i++) {
        const intro_script_rectangle &rect = CTheScripts::IntroRectangles[i];
        if (rect.eWindowType != WINDOW_SPRITE_NO_ROTATION)
            continue;
        if (rect.ScriptSpriteIndex == CUE_BALL_SPRITE)
            ball = &rect;
        else if (rect.ScriptSpriteIndex == CUE_TIP_SPRITE)
            tip = &rect;
    }
    if (!ball || !tip)
        return false;
    const float width = ball->ScriptRectMaxX - ball->ScriptRectMinX;
    const float height = ball->ScriptRectMaxY - ball->ScriptRectMinY;
    if (width <= 0.0f || height <= 0.0f)
        return false;
    *outTipX = (tip->ScriptRectMinX + tip->ScriptRectMaxX - ball->ScriptRectMinX - ball->ScriptRectMaxX) * 0.5f /
               width * PORT_POOL_BALL_WIDTH;
    *outTipY = (tip->ScriptRectMinY + tip->ScriptRectMaxY - ball->ScriptRectMinY - ball->ScriptRectMaxY) * 0.5f /
               height * PORT_POOL_BALL_HEIGHT;
    return true;
}

void MergeStick(int16 *axis, int touch)
{
    *axis = (int16)PortPoolMergeAxis(*axis, touch);
}

}  // namespace

bool PortPoolUiSync()
{
    const PortPoolPhase previous = g_poolTouch.phase;
    PortPoolPhase phase = PORT_POOL_PHASE_NONE;
    int stage = 0;
    float tipX = 0.0f;
    float tipY = 0.0f;
    bool cueBallShown = false;
    if (IsGameRunning()) {
        stage = CTheScripts::LocalVariablesForCurrentMission[STAGE_LOCAL];
        const bool playerTurn = CTheScripts::LocalVariablesForCurrentMission[PLAYER_TURN_LOCAL] == 1;
        cueBallShown = ReadCueTip(&tipX, &tipY);
        phase = PortPoolPhaseForStage(stage, playerTurn, cueBallShown);
    }
    if (phase == PORT_POOL_PHASE_NONE) {
        if (previous != PORT_POOL_PHASE_NONE) {
            PortPoolTouchInit(g_poolTouch);
            PortDiagEvent("pool ui", "inactive");
        }
        return false;
    }
    if (previous == PORT_POOL_PHASE_NONE)
        PortDiagEvent("pool ui", "active");

    PortPoolSetPhase(g_poolTouch, phase);
    if (cueBallShown)
        PortPoolSetTip(g_poolTouch, tipX, tipY);
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_poolTouch.phase != previous) {
        char detail[64];
        snprintf(detail, sizeof(detail), "stage=%d %s tip=%.1f,%.1f", stage, PortPoolPhaseTitle(g_poolTouch.phase),
                 g_poolTouch.tipX, g_poolTouch.tipY);
        PortDiagEvent("pool ui: phase", detail);
    }
#endif
    return true;
}

PortPoolTouchState &PortPoolUiState()
{
    return g_poolTouch;
}

void PortPoolUiApplyPad(bool viewActive)
{
    if (!viewActive) {
        PortPoolTouchCancel(g_poolTouch);
        return;
    }
    CControllerState &pad = CPad::GetPad(0)->PCTempJoyState;
    PortPoolPad touch;
    PortPoolSamplePad(g_poolTouch, pad.LeftStickX != 0 || pad.LeftStickY != 0, &touch);
    MergeStick(&pad.LeftStickX, touch.leftX);
    MergeStick(&pad.LeftStickY, touch.leftY);
    MergeStick(&pad.RightStickY, touch.rightY);
    if (touch.buttons & PORT_POOL_CROSS)
        pad.ButtonCross = PAD_BUTTON_DOWN;
    if (touch.buttons & PORT_POOL_SQUARE)
        pad.ButtonSquare = PAD_BUTTON_DOWN;
    if (touch.buttons & PORT_POOL_TRIANGLE)
        pad.ButtonTriangle = PAD_BUTTON_DOWN;
    if (touch.buttons & PORT_POOL_SELECT)
        pad.Select = PAD_BUTTON_DOWN;
}
