#include "input_3ds.h"

#include "control_map_3ds.h"

#include <math.h>
#include <string.h>

namespace {

const int STICK_MAX = 156;
const int AXIS_MAX = 2000;
const unsigned char BUTTON_DOWN = 0x80;

int ClampInt(int value, int low, int high)
{
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

float ClampFloat(float value, float low, float high)
{
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

int32_t RoundAxis(float value)
{
    int32_t rounded = value >= 0.0f ? (int32_t)(value + 0.5f) : (int32_t)(value - 0.5f);
    if (rounded > AXIS_MAX)
        rounded = AXIS_MAX;
    else if (rounded < -AXIS_MAX)
        rounded = -AXIS_MAX;
    return rounded;
}

int ScaleStick(int value)
{
    value = ClampInt(value, -STICK_MAX, STICK_MAX);
    return value * AXIS_MAX / STICK_MAX;
}

void SetButton(Port3dsMappedState *output, int button, bool down)
{
    output->buttons[button] = down ? BUTTON_DOWN : 0;
}

// JOY1 to JOY16, as mapped below
const char *const joyButtonNames[16] = {
    "B",      "A",        "X",        "Y",     "ZL",       "ZR",          "L",          "R",
    "Select", "Select+L", "Select+R", "Start", "D-Pad Up", "D-Pad Right", "D-Pad Down", "D-Pad Left",
};

const unsigned SELECT_CHORD_PARTNERS = PORT3DS_BUTTON_L | PORT3DS_BUTTON_R | PORT3DS_BUTTON_DPAD_UP |
                                       PORT3DS_BUTTON_DPAD_DOWN | PORT3DS_BUTTON_DPAD_RIGHT |
                                       PORT3DS_BUTTON_DPAD_LEFT;

int g_cameraSensPctX = PORT_3DS_CSTICK_SENS_DEFAULT;
int g_cameraSensPctY = PORT_3DS_CSTICK_SENS_DEFAULT;

void MapStickAxes(int16_t rawX, int16_t rawY, const Port3dsStickConfig &cfg, bool isCirclePad,
                  bool preserveFullAuthority, int32_t *outX, int32_t *outY)
{
    float nx = ClampFloat((float)rawX / (float)STICK_MAX, -1.0f, 1.0f);
    float ny = ClampFloat((float)rawY / (float)STICK_MAX, -1.0f, 1.0f);
    float r = sqrtf(nx * nx + ny * ny);
    float dz = (float)Port3dsClampCStickDeadzone(cfg.deadzonePct) / 100.0f;

    if (r <= dz) {
        if (outX)
            *outX = 0;
        if (outY)
            *outY = 0;
        return;
    }

    // Rescale smoothly from zero at the deadzone edge to avoid a jump.
    float t = ClampFloat((r - dz) / (1.0f - dz), 0.0f, 1.0f);
    int curve = Port3dsClampStickCurve(cfg.curveMode);
    if (curve == PORT_3DS_STICK_CURVE_SMOOTH)
        t = t * sqrtf(t);
    else if (curve == PORT_3DS_STICK_CURVE_FINE)
        t = t * t;

    int clampedPct = isCirclePad ? Port3dsClampCirclePadSensitivity(cfg.sensitivityPct)
                                 : Port3dsClampCStickSensitivity(cfg.sensitivityPct);
    float sens = (float)clampedPct / 100.0f;
    // Shape low-sensitivity Circle Pad deflection with a power curve preserving full authority.
    float scaled = (preserveFullAuthority && sens < 1.0f) ? powf(t, 1.0f / sens) : ClampFloat(t * sens, 0.0f, 1.0f);
    float dirX = nx / r;
    // Invert Y so positive hardware deflection maps to negative pad up.
    float dirY = -ny / r;
    float magnitude = scaled * (float)AXIS_MAX;

    if (outX)
        *outX = RoundAxis(dirX * magnitude);
    if (outY)
        *outY = RoundAxis(dirY * magnitude);
}

}  // namespace

int Port3dsClampCStickSensitivity(int pct)
{
    return ClampInt(pct, PORT_3DS_CSTICK_SENS_MIN, PORT_3DS_CSTICK_SENS_MAX);
}

int Port3dsClampCirclePadSensitivity(int pct)
{
    return ClampInt(pct, PORT_3DS_CPAD_SENS_MIN, PORT_3DS_CPAD_SENS_MAX);
}

int Port3dsClampCStickDeadzone(int pct)
{
    return ClampInt(pct, PORT_3DS_CSTICK_DEADZONE_MIN, PORT_3DS_CSTICK_DEADZONE_MAX);
}

int Port3dsClampStickCurve(int mode)
{
    return ClampInt(mode, PORT_3DS_STICK_CURVE_LINEAR, PORT_3DS_STICK_CURVE_COUNT - 1);
}

int16_t Port3dsScaleLookAxis(int16_t stick, int16_t maxOutput)
{
    if (stick == 0 || maxOutput <= 0)
        return 0;
    float scaled = (float)stick * ((float)maxOutput / 128.0f);
    int32_t rounded = scaled >= 0.0f ? (int32_t)(scaled + 0.5f) : (int32_t)(scaled - 0.5f);
    if (rounded == 0)
        rounded = stick > 0 ? 1 : -1;
    if (rounded > maxOutput)
        rounded = maxOutput;
    else if (rounded < -maxOutput)
        rounded = -maxOutput;
    return (int16_t)rounded;
}

void Port3dsSetCameraSensitivity(int horizontalPct, int verticalPct)
{
    g_cameraSensPctX = Port3dsClampCStickSensitivity(horizontalPct);
    g_cameraSensPctY = Port3dsClampCStickSensitivity(verticalPct);
}

float Port3dsCameraScaleForPercent(int pct)
{
    return (float)Port3dsClampCStickSensitivity(pct) / 100.0f;
}

float Port3dsCameraScaleX()
{
    return Port3dsCameraScaleForPercent(g_cameraSensPctX);
}

float Port3dsCameraScaleY()
{
    return Port3dsCameraScaleForPercent(g_cameraSensPctY);
}

float Port3dsScaleCameraSpeedCap(float baseCap, float scale)
{
    return (scale > 1.0f) ? (baseCap * scale) : baseCap;
}

void Port3dsMapStick(int16_t rawX, int16_t rawY, const Port3dsStickConfig &cfg, int32_t *outX, int32_t *outY)
{
    MapStickAxes(rawX, rawY, cfg, true, true, outX, outY);
}

void Port3dsMapCStick(int16_t rawX, int16_t rawY, const Port3dsCStickConfig &cfg, int32_t *outX, int32_t *outY)
{
    Port3dsStickConfig fullCfg;
    fullCfg.sensitivityPct = cfg.sensitivityPct;
    fullCfg.deadzonePct = cfg.deadzonePct;
    fullCfg.curveMode = PORT_3DS_STICK_CURVE_LINEAR;
    MapStickAxes(rawX, rawY, fullCfg, false, false, outX, outY);
}

void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output, Port3dsChordState *chord,
                     const Port3dsCStickConfig *cstick, const Port3dsStickConfig *circlePad, int cstickCurveMode)
{
    memset(output, 0, sizeof(*output));
    if (circlePad != NULL) {
        int32_t leftX = 0;
        int32_t leftY = 0;
        int16_t rawX = (int16_t)ClampInt(input.circleX, -STICK_MAX, STICK_MAX);
        int16_t rawY = (int16_t)ClampInt(input.circleY, -STICK_MAX, STICK_MAX);
        MapStickAxes(rawX, rawY, *circlePad, true, true, &leftX, &leftY);
        output->leftX = (int)leftX;
        output->leftY = (int)leftY;
    } else {
        output->leftX = ScaleStick(input.circleX);
        // libctru up is positive
        output->leftY = -ScaleStick(input.circleY);
    }
    if (cstick != NULL) {
        int32_t rightX = 0;
        int32_t rightY = 0;
        int16_t rawX = (int16_t)ClampInt(input.cStickX, -STICK_MAX, STICK_MAX);
        int16_t rawY = (int16_t)ClampInt(input.cStickY, -STICK_MAX, STICK_MAX);
        Port3dsStickConfig rightCfg;
        rightCfg.sensitivityPct = cstick->sensitivityPct;
        rightCfg.deadzonePct = cstick->deadzonePct;
        rightCfg.curveMode = cstickCurveMode;
        MapStickAxes(rawX, rawY, rightCfg, false, false, &rightX, &rightY);
        output->rightX = (int)rightX;
        output->rightY = (int)rightY;
    } else {
        output->rightX = ScaleStick(input.cStickX);
        output->rightY = -ScaleStick(input.cStickY);
    }

    SetButton(output, 0, (input.buttons & PORT3DS_BUTTON_B) != 0);
    SetButton(output, 1, (input.buttons & PORT3DS_BUTTON_A) != 0);
    SetButton(output, 2, (input.buttons & PORT3DS_BUTTON_X) != 0);
    SetButton(output, 3, (input.buttons & PORT3DS_BUTTON_Y) != 0);
    SetButton(output, 4, (input.buttons & PORT3DS_BUTTON_ZL) != 0);
    SetButton(output, 5, (input.buttons & PORT3DS_BUTTON_ZR) != 0);
    SetButton(output, 6, (input.buttons & PORT3DS_BUTTON_L) != 0);
    SetButton(output, 7, (input.buttons & PORT3DS_BUTTON_R) != 0);
    SetButton(output, 11, (input.buttons & PORT3DS_BUTTON_START) != 0);
    SetButton(output, 12, (input.buttons & PORT3DS_BUTTON_DPAD_UP) != 0);
    SetButton(output, 13, (input.buttons & PORT3DS_BUTTON_DPAD_RIGHT) != 0);
    SetButton(output, 14, (input.buttons & PORT3DS_BUTTON_DPAD_DOWN) != 0);
    SetButton(output, 15, (input.buttons & PORT3DS_BUTTON_DPAD_LEFT) != 0);

    if (input.buttons & PORT3DS_BUTTON_START)
        output->actions |= PORT3DS_ACTION_ESCAPE;

    unsigned activePartners = input.buttons & SELECT_CHORD_PARTNERS;
    if (chord) {
        chord->suppressedPartners &= input.buttons;
        if ((input.buttons & PORT3DS_BUTTON_SELECT) && !chord->selectHeld)
            chord->heldBeforeSelect = chord->partnersHeld;
        chord->heldBeforeSelect &= input.buttons;
        chord->partnersHeld = activePartners;
        // A button that was down before Select stays what it was until released.
        activePartners &= ~chord->heldBeforeSelect;
    }

    if (input.buttons & PORT3DS_BUTTON_SELECT) {
        if (chord) {
            if (activePartners) {
                chord->selectChordUsed = true;
                chord->suppressedPartners |= activePartners;
            }
            chord->selectHeld = true;
        } else if (!activePartners) {
            SetButton(output, 8, true);
        }
        if (activePartners & PORT3DS_BUTTON_L) {
            output->buttons[6] = 0;
            SetButton(output, 9, true);
        }
        if (activePartners & PORT3DS_BUTTON_R) {
            output->buttons[7] = 0;
            SetButton(output, 10, true);
        }
        if (activePartners & PORT3DS_BUTTON_DPAD_UP) {
            output->buttons[12] = 0;
            output->actions |= PORT3DS_ACTION_WALK;
        }
        if (activePartners & PORT3DS_BUTTON_DPAD_DOWN) {
            output->buttons[14] = 0;
            output->actions |= PORT3DS_ACTION_RADIO_TRACK_SKIP;
        }
        if (activePartners & PORT3DS_BUTTON_DPAD_RIGHT) {
            output->buttons[13] = 0;
            output->actions |= PORT3DS_ACTION_SCREEN_PAGE;
        }
        if (activePartners & PORT3DS_BUTTON_DPAD_LEFT) {
            output->buttons[15] = 0;
            output->actions |= PORT3DS_ACTION_SCREEN_LOG;
        }
    } else if (chord) {
        // Pulse standalone Select on release only if no chord partner was used.
        if (chord->selectHeld && !chord->selectChordUsed)
            SetButton(output, 8, true);
        chord->selectHeld = false;
        chord->selectChordUsed = false;
    }
    if (chord) {
        if (chord->suppressedPartners & PORT3DS_BUTTON_L)
            output->buttons[6] = 0;
        if (chord->suppressedPartners & PORT3DS_BUTTON_R)
            output->buttons[7] = 0;
        if (chord->suppressedPartners & PORT3DS_BUTTON_DPAD_UP)
            output->buttons[12] = 0;
        if (chord->suppressedPartners & PORT3DS_BUTTON_DPAD_RIGHT)
            output->buttons[13] = 0;
        if (chord->suppressedPartners & PORT3DS_BUTTON_DPAD_DOWN)
            output->buttons[14] = 0;
        if (chord->suppressedPartners & PORT3DS_BUTTON_DPAD_LEFT)
            output->buttons[15] = 0;
    }
}

void Port3dsRouteSticks(const Port3dsInputState &input, const Port3dsControlMap &map,
                        const Port3dsStickConfig &circlePad, const Port3dsStickConfig &cstick,
                        Port3dsMappedState *output)
{
    int *const targets[PORT3DS_AXES] = {&output->leftX, &output->leftY, &output->rightX, &output->rightY};
    for (int axis = 0; axis < PORT3DS_AXES; axis++) {
        const int source = map.axes[axis];
        const bool fromCStick = source >= PORT3DS_SOURCE_CSTICK_X;
        const bool vertical = source == PORT3DS_SOURCE_CIRCLE_Y || source == PORT3DS_SOURCE_CSTICK_Y;
        Port3dsStickConfig cfg = fromCStick ? cstick : circlePad;
        if (axis >= PORT3DS_AXIS_CAMERA_X)
            cfg.sensitivityPct = PORT_3DS_CPAD_SENS_DEFAULT;
        const int16_t rawX = (int16_t)ClampInt(fromCStick ? input.cStickX : input.circleX, -STICK_MAX, STICK_MAX);
        const int16_t rawY = (int16_t)ClampInt(fromCStick ? input.cStickY : input.circleY, -STICK_MAX, STICK_MAX);
        int32_t value = 0;
        Port3dsMapStick(rawX, rawY, cfg, vertical ? NULL : &value, vertical ? &value : NULL);
        *targets[axis] = (int)(map.inverted[axis] ? -value : value);
    }
}

bool Port3dsApplyLowriderDpadHydraulics(Port3dsMappedState *output, bool active)
{
    if (!output || !active)
        return false;
    const bool up = output->buttons[12] != 0;
    const bool right = output->buttons[13] != 0;
    const bool down = output->buttons[14] != 0;
    const bool left = output->buttons[15] != 0;
    // Suppress standalone D-Pad buttons during Lowrider Challenge to prevent radio switching.
    output->buttons[12] = 0;
    output->buttons[13] = 0;
    output->buttons[14] = 0;
    output->buttons[15] = 0;
    const int dirX = (right ? 1 : 0) - (left ? 1 : 0);
    const int dirY = (down ? 1 : 0) - (up ? 1 : 0);
    if (dirX == 0 && dirY == 0)
        return false;
    output->rightX = dirX * AXIS_MAX;
    output->rightY = dirY * AXIS_MAX;
    return true;
}

const char *Port3dsJoyButtonName(int joyButton)
{
    if (joyButton < 1 || joyButton > 16)
        return NULL;
    return joyButtonNames[joyButton - 1];
}
