#include "input_3ds.h"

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

}  // namespace

int Port3dsClampCStickSensitivity(int pct)
{
    return ClampInt(pct, PORT_3DS_CSTICK_SENS_MIN, PORT_3DS_CSTICK_SENS_MAX);
}

int Port3dsClampCStickDeadzone(int pct)
{
    return ClampInt(pct, PORT_3DS_CSTICK_DEADZONE_MIN, PORT_3DS_CSTICK_DEADZONE_MAX);
}

void Port3dsMapCStick(int16_t rawX, int16_t rawY, const Port3dsCStickConfig &cfg, int32_t *outX, int32_t *outY)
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
    float t = (r - dz) / (1.0f - dz);
    float sens = (float)Port3dsClampCStickSensitivity(cfg.sensitivityPct) / 100.0f;
    float scaled = ClampFloat(t * sens, 0.0f, 1.0f);
    float dirX = nx / r;
    // Invert Y so positive hardware deflection maps to negative pad up.
    float dirY = -ny / r;
    float magnitude = scaled * (float)AXIS_MAX;

    if (outX)
        *outX = RoundAxis(dirX * magnitude);
    if (outY)
        *outY = RoundAxis(dirY * magnitude);
}

void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output, Port3dsChordState *chord,
                     const Port3dsCStickConfig *cstick)
{
    memset(output, 0, sizeof(*output));
    output->leftX = ScaleStick(input.circleX);
    // libctru up is positive
    output->leftY = -ScaleStick(input.circleY);
    if (cstick != NULL) {
        int32_t rightX = 0;
        int32_t rightY = 0;
        int16_t rawX = (int16_t)ClampInt(input.cStickX, -STICK_MAX, STICK_MAX);
        int16_t rawY = (int16_t)ClampInt(input.cStickY, -STICK_MAX, STICK_MAX);
        Port3dsMapCStick(rawX, rawY, *cstick, &rightX, &rightY);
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

    if (chord)
        chord->suppressedPartners &= input.buttons;

    if (input.buttons & PORT3DS_BUTTON_SELECT) {
        unsigned activePartners = input.buttons & SELECT_CHORD_PARTNERS;
        if (chord) {
            if (activePartners) {
                chord->selectChordUsed = true;
                chord->suppressedPartners |= activePartners;
            }
            chord->selectHeld = true;
        } else if (!activePartners) {
            SetButton(output, 8, true);
        }
        if (input.buttons & PORT3DS_BUTTON_L) {
            output->buttons[6] = 0;
            SetButton(output, 9, true);
        }
        if (input.buttons & PORT3DS_BUTTON_R) {
            output->buttons[7] = 0;
            SetButton(output, 10, true);
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_UP) {
            output->buttons[12] = 0;
            output->actions |= PORT3DS_ACTION_WALK;
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_DOWN) {
            output->buttons[14] = 0;
            output->actions |= PORT3DS_ACTION_RADIO_TRACK_SKIP;
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_RIGHT) {
            output->buttons[13] = 0;
            output->actions |= PORT3DS_ACTION_SCREEN_PAGE;
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_LEFT) {
            output->buttons[15] = 0;
            output->actions |= PORT3DS_ACTION_SCREEN_LOG;
        }
    } else if (chord) {
        // Pulse standalone Select on release only if no chord partner was used.
        if (chord->selectHeld && !chord->selectChordUsed)
            SetButton(output, 8, true);
        chord->selectHeld = false;
        chord->selectChordUsed = false;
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

const char *Port3dsJoyButtonName(int joyButton)
{
    if (joyButton < 1 || joyButton > 16)
        return NULL;
    return joyButtonNames[joyButton - 1];
}
