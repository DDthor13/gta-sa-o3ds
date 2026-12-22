#include "pool_touch_3ds.h"

#include <math.h>
#include <string.h>
#include <strings.h>

namespace {

const char GAME_SCRIPT_NAME[] = "POOL2";
const int TAP_MIN_SAMPLES = 2;
const int TIP_SETTLE_SAMPLES = 30;
const float TIP_SETTLED = 0.15f;
// Sprite units a fully deflected stick moves the tip in one frame.
const float TIP_STEP = 5.0f;
const int STICK_SLACK = 3;
const int AIM_TRAVEL = 90;
const int MOVE_TRAVEL = 45;

// The script's stage numbers, in the order a game runs them.
enum
{
    STAGE_WAGER = 1,
    STAGE_CHALK = 3,
    STAGE_PLACE = 4,
    STAGE_AIM = 5,
    STAGE_SHOOT = 7,
    STAGE_BALLS_MOVING = 8,
    STAGE_FOULS = 9,
    STAGE_TURN_OVER = 10,
    STAGE_WINNER = 11,
};

void AddWidget(PortPoolLayout *layout, PortPoolWidgetId id, int x0, int y0, int x1, int y1, unsigned button,
               const char *label)
{
    PortPoolWidget &widget = layout->widgets[layout->count++];
    widget.id = id;
    widget.rect.x0 = x0;
    widget.rect.y0 = y0;
    widget.rect.x1 = x1;
    widget.rect.y1 = y1;
    widget.button = button;
    widget.label = label;
}

bool Contains(const PortBottomRect &rect, int x, int y)
{
    return x >= rect.x0 && x < rect.x1 && y >= rect.y0 && y < rect.y1;
}

bool FindWidget(PortPoolPhase phase, PortPoolWidgetId id, PortPoolWidget *out)
{
    PortPoolLayout layout;
    PortPoolGetLayout(phase, &layout);
    for (int i = 0; i < layout.count; i++) {
        if (layout.widgets[i].id == id) {
            *out = layout.widgets[i];
            return true;
        }
    }
    return false;
}

int ClampStick(float value)
{
    if (value > (float)PORT_POOL_STICK_MAX)
        return PORT_POOL_STICK_MAX;
    if (value < (float)-PORT_POOL_STICK_MAX)
        return -PORT_POOL_STICK_MAX;
    return (int)(value >= 0.0f ? value + 0.5f : value - 0.5f);
}

// Square the deflection so small finger offsets give fine movement.
void OffsetToStick(int dx, int dy, int travel, int *outX, int *outY)
{
    *outX = 0;
    *outY = 0;
    const float length = sqrtf((float)(dx * dx + dy * dy));
    if (length <= (float)STICK_SLACK)
        return;
    float t = (length - (float)STICK_SLACK) / (float)(travel - STICK_SLACK);
    if (t > 1.0f)
        t = 1.0f;
    const float scale = t * t * (float)PORT_POOL_STICK_MAX / length;
    *outX = ClampStick((float)dx * scale);
    *outY = ClampStick((float)dy * scale);
}

uint32_t HashAdd(uint32_t hash, int value)
{
    return (hash ^ (uint32_t)value) * 16777619u;
}

}  // namespace

bool PortPoolIsGameScript(const char *name, int nameSize, bool missionScript, bool running)
{
    if (!name || !missionScript || !running)
        return false;
    const int length = (int)sizeof(GAME_SCRIPT_NAME) - 1;
    if (nameSize < length || strncasecmp(name, GAME_SCRIPT_NAME, length) != 0)
        return false;
    return nameSize == length || name[length] == '\0';
}

PortPoolPhase PortPoolPhaseForStage(int stage, bool playerTurn, bool cueBallShown)
{
    switch (stage) {
    case STAGE_WAGER:
        return PORT_POOL_PHASE_WAGER;
    case STAGE_CHALK:
        return PORT_POOL_PHASE_CHALK;
    case STAGE_PLACE:
        return playerTurn ? PORT_POOL_PHASE_PLACE : PORT_POOL_PHASE_WATCH;
    case STAGE_AIM:
        return playerTurn ? PORT_POOL_PHASE_AIM : PORT_POOL_PHASE_WATCH;
    case STAGE_SHOOT:
        // The script draws the cue ball only while the player may shoot.
        return playerTurn && cueBallShown ? PORT_POOL_PHASE_SHOOT : PORT_POOL_PHASE_WATCH;
    case STAGE_BALLS_MOVING:
    case STAGE_FOULS:
        return PORT_POOL_PHASE_WATCH;
    case STAGE_TURN_OVER:
        return PORT_POOL_PHASE_CONTINUE;
    case STAGE_WINNER:
        return PORT_POOL_PHASE_RESULT;
    default:
        return PORT_POOL_PHASE_WAIT;
    }
}

const char *PortPoolPhaseTitle(PortPoolPhase phase)
{
    switch (phase) {
    case PORT_POOL_PHASE_WAGER:
        return "PLACE YOUR BET";
    case PORT_POOL_PHASE_CHALK:
        return "CHALKING THE CUE";
    case PORT_POOL_PHASE_PLACE:
        return "PLACE THE CUE BALL";
    case PORT_POOL_PHASE_AIM:
        return "AIM";
    case PORT_POOL_PHASE_SHOOT:
        return "SPIN AND SHOT";
    case PORT_POOL_PHASE_WATCH:
        return "SHOT IN PROGRESS";
    case PORT_POOL_PHASE_CONTINUE:
        return "END OF TURN";
    case PORT_POOL_PHASE_RESULT:
        return "GAME OVER";
    default:
        return "PLEASE WAIT";
    }
}

void PortPoolGetLayout(PortPoolPhase phase, PortPoolLayout *out)
{
    out->count = 0;
    switch (phase) {
    case PORT_POOL_PHASE_WAGER:
        AddWidget(out, PORT_POOL_WIDGET_BET_LOWER, 8, 36, 156, 132, PORT_POOL_CIRCLE, "LOWER BET");
        AddWidget(out, PORT_POOL_WIDGET_BET_RAISE, 164, 36, 312, 132, PORT_POOL_SQUARE, "RAISE BET");
        AddWidget(out, PORT_POOL_WIDGET_START, 8, 140, 204, 232, PORT_POOL_CROSS, "START GAME");
        AddWidget(out, PORT_POOL_WIDGET_LEAVE, 212, 140, 312, 232, PORT_POOL_TRIANGLE, "LEAVE");
        break;
    case PORT_POOL_PHASE_CHALK:
        AddWidget(out, PORT_POOL_WIDGET_SKIP, 8, 36, 312, 180, PORT_POOL_CROSS, "SKIP");
        AddWidget(out, PORT_POOL_WIDGET_QUIT, 212, 188, 312, 232, PORT_POOL_TRIANGLE, "HOLD TO QUIT");
        break;
    case PORT_POOL_PHASE_PLACE:
        AddWidget(out, PORT_POOL_WIDGET_MOVE_BALL, 8, 36, 312, 180, 0, "SLIDE TO MOVE BALL");
        AddWidget(out, PORT_POOL_WIDGET_PLACE_BALL, 8, 188, 112, 232, PORT_POOL_CROSS, "PLACE BALL");
        AddWidget(out, PORT_POOL_WIDGET_INFO, 120, 188, 204, 232, PORT_POOL_SQUARE, "INFO");
        AddWidget(out, PORT_POOL_WIDGET_QUIT, 212, 188, 312, 232, PORT_POOL_TRIANGLE, "HOLD TO QUIT");
        break;
    case PORT_POOL_PHASE_AIM:
        AddWidget(out, PORT_POOL_WIDGET_AIM, 8, 36, 312, 124, 0, "SLIDE AND HOLD TO TURN");
        AddWidget(out, PORT_POOL_WIDGET_VIEW, 8, 132, 156, 180, PORT_POOL_SELECT, "CHANGE VIEW");
        AddWidget(out, PORT_POOL_WIDGET_INFO, 164, 132, 312, 180, PORT_POOL_SQUARE, "INFO (TOP VIEW)");
        AddWidget(out, PORT_POOL_WIDGET_TAKE_SHOT, 8, 188, 204, 232, PORT_POOL_CROSS, "TAKE SHOT");
        AddWidget(out, PORT_POOL_WIDGET_QUIT, 212, 188, 312, 232, PORT_POOL_TRIANGLE, "HOLD TO QUIT");
        break;
    case PORT_POOL_PHASE_SHOOT:
        AddWidget(out, PORT_POOL_WIDGET_CUE_BALL, 8, 36, 164, 188, 0, "STRIKE POINT");
        AddWidget(out, PORT_POOL_WIDGET_STROKE, 172, 36, 312, 232, 0, "CUE STROKE");
        AddWidget(out, PORT_POOL_WIDGET_BACK, 8, 196, 164, 232, PORT_POOL_TRIANGLE, "BACK TO AIM");
        break;
    case PORT_POOL_PHASE_CONTINUE:
        AddWidget(out, PORT_POOL_WIDGET_CONTINUE, 8, 36, 312, 232, PORT_POOL_CROSS, "CONTINUE");
        break;
    default:
        break;
    }
}

PortPoolWidgetId PortPoolHitTest(PortPoolPhase phase, int x, int y)
{
    PortPoolLayout layout;
    PortPoolGetLayout(phase, &layout);
    for (int i = 0; i < layout.count; i++)
        if (Contains(layout.widgets[i].rect, x, y))
            return layout.widgets[i].id;
    return PORT_POOL_WIDGET_NONE;
}

void PortPoolTouchToTip(int x, int y, float *outTipX, float *outTipY)
{
    float tipX = (float)(x - PORT_POOL_BALL_CX) / (float)PORT_POOL_BALL_R * PORT_POOL_BALL_WIDTH * 0.5f;
    float tipY = (float)(y - PORT_POOL_BALL_CY) / (float)PORT_POOL_BALL_R * PORT_POOL_BALL_HEIGHT * 0.5f;
    const float length = sqrtf(tipX * tipX + tipY * tipY);
    if (length > PORT_POOL_TIP_REACH) {
        tipX *= PORT_POOL_TIP_REACH / length;
        tipY *= PORT_POOL_TIP_REACH / length;
    }
    *outTipX = tipX;
    *outTipY = tipY;
}

void PortPoolTipToScreen(float tipX, float tipY, float *outX, float *outY)
{
    *outX = (float)PORT_POOL_BALL_CX + tipX * 2.0f / PORT_POOL_BALL_WIDTH * (float)PORT_POOL_BALL_R;
    *outY = (float)PORT_POOL_BALL_CY + tipY * 2.0f / PORT_POOL_BALL_HEIGHT * (float)PORT_POOL_BALL_R;
}

void PortPoolTouchInit(PortPoolTouchState &state)
{
    memset(&state, 0, sizeof(state));
}

void PortPoolSetPhase(PortPoolTouchState &state, PortPoolPhase phase)
{
    if (state.phase == phase)
        return;
    // Quit needs a hold that may span the short phases before aiming.
    const bool keepQuit = state.held == PORT_POOL_WIDGET_QUIT &&
                          PortPoolHitTest(phase, state.x, state.y) == PORT_POOL_WIDGET_QUIT;
    if (!keepQuit)
        PortPoolTouchCancel(state);
    state.phase = phase;
}

void PortPoolSetTip(PortPoolTouchState &state, float tipX, float tipY)
{
    state.tipX = tipX;
    state.tipY = tipY;
}

void PortPoolTouchDown(PortPoolTouchState &state, int x, int y)
{
    PortPoolTouchCancel(state);
    PortPoolWidget widget;
    if (!FindWidget(state.phase, PortPoolHitTest(state.phase, x, y), &widget))
        return;
    state.held = widget.id;
    state.startX = x;
    state.startY = y;
    if (widget.button) {
        state.tapButton = widget.button;
        state.tapSamples = TAP_MIN_SAMPLES;
    }
    // Leave room below the finger for a full pull back.
    const int lowestAnchor = widget.rect.y1 - PORT_POOL_STROKE_PULL;
    state.strokeAnchorY = y < lowestAnchor ? y : lowestAnchor;
    PortPoolTouchMove(state, x, y);
}

void PortPoolTouchMove(PortPoolTouchState &state, int x, int y)
{
    if (state.held == PORT_POOL_WIDGET_NONE)
        return;
    state.x = x;
    state.y = y;
    if (state.held == PORT_POOL_WIDGET_CUE_BALL) {
        PortPoolTouchToTip(x, y, &state.tipTargetX, &state.tipTargetY);
        state.tipTargetActive = true;
        state.tipSettleSamples = TIP_SETTLE_SAMPLES;
    } else if (state.held == PORT_POOL_WIDGET_STROKE && y - state.strokeAnchorY > PORT_POOL_STROKE_PULL) {
        // A longer pull drags the rest position along with the finger.
        state.strokeAnchorY = y - PORT_POOL_STROKE_PULL;
    }
}

void PortPoolTouchUp(PortPoolTouchState &state)
{
    state.held = PORT_POOL_WIDGET_NONE;
}

void PortPoolTouchCancel(PortPoolTouchState &state)
{
    state.held = PORT_POOL_WIDGET_NONE;
    state.tapButton = 0;
    state.tapSamples = 0;
    state.tipTargetActive = false;
}

bool PortPoolWidgetPressed(const PortPoolTouchState &state, PortPoolWidgetId id)
{
    PortPoolWidget widget;
    return id != PORT_POOL_WIDGET_NONE && state.held == id && FindWidget(state.phase, id, &widget) &&
           Contains(widget.rect, state.x, state.y);
}

int PortPoolStrokeStick(int anchorY, int y)
{
    const int offset = y - anchorY;
    if (offset > PORT_POOL_STROKE_SLACK)
        return ClampStick((float)((offset - PORT_POOL_STROKE_SLACK) * PORT_POOL_STICK_MAX) /
                          (float)(PORT_POOL_STROKE_PULL - PORT_POOL_STROKE_SLACK));
    if (offset < -PORT_POOL_STROKE_SLACK)
        return ClampStick((float)((offset + PORT_POOL_STROKE_SLACK) * PORT_POOL_STICK_MAX) /
                          (float)(PORT_POOL_STROKE_PUSH - PORT_POOL_STROKE_SLACK));
    return 0;
}

void PortPoolSamplePad(PortPoolTouchState &state, bool physicalLeftStick, PortPoolPad *out)
{
    memset(out, 0, sizeof(*out));
    PortPoolWidget widget;
    if (PortPoolWidgetPressed(state, state.held) && FindWidget(state.phase, state.held, &widget))
        out->buttons |= widget.button;
    if (state.tapSamples > 0) {
        state.tapSamples--;
        out->buttons |= state.tapButton;
    }

    const int dx = state.x - state.startX;
    const int dy = state.y - state.startY;
    if (state.held == PORT_POOL_WIDGET_AIM) {
        int unusedY;
        OffsetToStick(dx, 0, AIM_TRAVEL, &out->leftX, &unusedY);
    } else if (state.held == PORT_POOL_WIDGET_MOVE_BALL) {
        OffsetToStick(dx, dy, MOVE_TRAVEL, &out->leftX, &out->leftY);
    } else if (state.held == PORT_POOL_WIDGET_STROKE) {
        out->rightY = PortPoolStrokeStick(state.strokeAnchorY, state.y);
    }

    if (!state.tipTargetActive)
        return;
    if (physicalLeftStick) {
        state.tipTargetActive = false;
        return;
    }
    const float errorX = state.tipTargetX - state.tipX;
    const float errorY = state.tipTargetY - state.tipY;
    const bool settled = fabsf(errorX) < TIP_SETTLED && fabsf(errorY) < TIP_SETTLED;
    if (!settled) {
        out->leftX = ClampStick(errorX / TIP_STEP * (float)PORT_POOL_STICK_MAX);
        out->leftY = ClampStick(errorY / TIP_STEP * (float)PORT_POOL_STICK_MAX);
    }
    // After release, finish a quick tap's movement and then let go.
    if (state.held != PORT_POOL_WIDGET_CUE_BALL && (settled || --state.tipSettleSamples <= 0))
        state.tipTargetActive = false;
}

int PortPoolMergeAxis(int physical, int touch)
{
    const int physicalSize = physical < 0 ? -physical : physical;
    const int touchSize = touch < 0 ? -touch : touch;
    return touchSize > physicalSize ? touch : physical;
}

uint32_t PortPoolRenderHash(const PortPoolTouchState &state)
{
    uint32_t hash = 2166136261u;
    hash = HashAdd(hash, (int)state.phase);
    hash = HashAdd(hash, (int)state.held);
    hash = HashAdd(hash, PortPoolWidgetPressed(state, state.held) ? 1 : 0);
    if (state.held == PORT_POOL_WIDGET_AIM || state.held == PORT_POOL_WIDGET_MOVE_BALL ||
        state.held == PORT_POOL_WIDGET_STROKE) {
        hash = HashAdd(hash, state.x);
        hash = HashAdd(hash, state.y);
        hash = HashAdd(hash, state.strokeAnchorY);
    }
    if (state.phase == PORT_POOL_PHASE_SHOOT) {
        hash = HashAdd(hash, (int)(state.tipX * 4.0f));
        hash = HashAdd(hash, (int)(state.tipY * 4.0f));
    }
    return hash;
}
