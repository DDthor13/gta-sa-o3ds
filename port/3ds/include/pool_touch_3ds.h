#ifndef GTASA_3DS_POOL_TOUCH_H
#define GTASA_3DS_POOL_TOUCH_H

#include <stdint.h>

#include "bottom_pickers_3ds.h"

const int PORT_POOL_MAX_WIDGETS = 5;
const int PORT_POOL_STICK_MAX = 128;

// Size of the script's cue-ball sprite and the cue tip's reach.
const float PORT_POOL_BALL_WIDTH = 78.0f;
const float PORT_POOL_BALL_HEIGHT = 67.0f;
const float PORT_POOL_TIP_REACH = PORT_POOL_BALL_WIDTH / 3.2f;

// Cue-ball picture centre and radius on the bottom screen.
const int PORT_POOL_BALL_CX = 86;
const int PORT_POOL_BALL_CY = 112;
const int PORT_POOL_BALL_R = 68;

// Finger travel for a full pull back and a full push.
const int PORT_POOL_STROKE_PULL = 70;
const int PORT_POOL_STROKE_PUSH = 45;
const int PORT_POOL_STROKE_SLACK = 4;

enum PortPoolPhase {
    PORT_POOL_PHASE_NONE = 0,
    PORT_POOL_PHASE_WAIT,
    PORT_POOL_PHASE_WAGER,
    PORT_POOL_PHASE_CHALK,
    PORT_POOL_PHASE_PLACE,
    PORT_POOL_PHASE_AIM,
    PORT_POOL_PHASE_SHOOT,
    PORT_POOL_PHASE_WATCH,
    PORT_POOL_PHASE_CONTINUE,
    PORT_POOL_PHASE_RESULT
};

// Pad buttons read by the script.
enum PortPoolButton {
    PORT_POOL_CROSS = 1 << 0,
    PORT_POOL_SQUARE = 1 << 1,
    PORT_POOL_CIRCLE = 1 << 2,
    PORT_POOL_TRIANGLE = 1 << 3,
    PORT_POOL_SELECT = 1 << 4
};

enum PortPoolWidgetId {
    PORT_POOL_WIDGET_NONE = 0,
    PORT_POOL_WIDGET_BET_LOWER,
    PORT_POOL_WIDGET_BET_RAISE,
    PORT_POOL_WIDGET_START,
    PORT_POOL_WIDGET_LEAVE,
    PORT_POOL_WIDGET_SKIP,
    PORT_POOL_WIDGET_QUIT,
    PORT_POOL_WIDGET_MOVE_BALL,
    PORT_POOL_WIDGET_PLACE_BALL,
    PORT_POOL_WIDGET_INFO,
    PORT_POOL_WIDGET_AIM,
    PORT_POOL_WIDGET_VIEW,
    PORT_POOL_WIDGET_TAKE_SHOT,
    PORT_POOL_WIDGET_CUE_BALL,
    PORT_POOL_WIDGET_STROKE,
    PORT_POOL_WIDGET_BACK,
    PORT_POOL_WIDGET_CONTINUE
};

struct PortPoolWidget {
    PortPoolWidgetId id;
    PortBottomRect rect;
    // Pad button held by the widget, or zero for stick widgets.
    unsigned button;
    const char *label;
};

struct PortPoolLayout {
    int count;
    PortPoolWidget widgets[PORT_POOL_MAX_WIDGETS];
};

struct PortPoolPad {
    int leftX;
    int leftY;
    int rightY;
    unsigned buttons;
};

struct PortPoolTouchState {
    PortPoolPhase phase;
    PortPoolWidgetId held;
    int startX;
    int startY;
    int x;
    int y;
    int strokeAnchorY;
    // Button of a short tap, held for a minimum number of pad samples.
    unsigned tapButton;
    int tapSamples;
    // Requested cue-tip offset from the ball centre, in script sprite units.
    bool tipTargetActive;
    float tipTargetX;
    float tipTargetY;
    int tipSettleSamples;
    // Cue-tip offset last drawn by the script.
    float tipX;
    float tipY;
};

// Return true only for the running mission script of a pool game.
bool PortPoolIsGameScript(const char *name, int nameSize, bool missionScript, bool running);
PortPoolPhase PortPoolPhaseForStage(int stage, bool playerTurn, bool cueBallShown);
const char *PortPoolPhaseTitle(PortPoolPhase phase);

void PortPoolGetLayout(PortPoolPhase phase, PortPoolLayout *out);
PortPoolWidgetId PortPoolHitTest(PortPoolPhase phase, int x, int y);
void PortPoolTouchToTip(int x, int y, float *outTipX, float *outTipY);
void PortPoolTipToScreen(float tipX, float tipY, float *outX, float *outY);

void PortPoolTouchInit(PortPoolTouchState &state);
void PortPoolSetPhase(PortPoolTouchState &state, PortPoolPhase phase);
void PortPoolSetTip(PortPoolTouchState &state, float tipX, float tipY);
void PortPoolTouchDown(PortPoolTouchState &state, int x, int y);
void PortPoolTouchMove(PortPoolTouchState &state, int x, int y);
void PortPoolTouchUp(PortPoolTouchState &state);
void PortPoolTouchCancel(PortPoolTouchState &state);
bool PortPoolWidgetPressed(const PortPoolTouchState &state, PortPoolWidgetId id);

// Cue stroke as a right-stick value: positive pulls back, negative pushes.
int PortPoolStrokeStick(int anchorY, int y);
// Produce one frame of pad input; physical stick use drops a pending tip target.
void PortPoolSamplePad(PortPoolTouchState &state, bool physicalLeftStick, PortPoolPad *out);
// Return whichever stick value is deflected further.
int PortPoolMergeAxis(int physical, int touch);
uint32_t PortPoolRenderHash(const PortPoolTouchState &state);

#endif
