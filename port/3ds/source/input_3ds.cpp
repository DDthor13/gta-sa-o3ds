#include "input_3ds.h"

#include <string.h>

namespace {

const int STICK_MAX = 156;
const int AXIS_MAX = 2000;
const unsigned char BUTTON_DOWN = 0x80;

int ScaleStick(int value)
{
    if (value > STICK_MAX)
        value = STICK_MAX;
    else if (value < -STICK_MAX)
        value = -STICK_MAX;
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

// task-49: superseded
// void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output)
void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output, Port3dsChordState *chord)
{
    memset(output, 0, sizeof(*output));
    output->leftX = ScaleStick(input.circleX);
    // task-7.7: superseded
    // output->leftY = ScaleStick(input.circleY);
    // libctru up is positive
    output->leftY = -ScaleStick(input.circleY);
    output->rightX = ScaleStick(input.cStickX);
    // task-7.7: superseded
    // output->rightY = ScaleStick(input.cStickY);
    output->rightY = -ScaleStick(input.cStickY);

    SetButton(output, 0, (input.buttons & PORT3DS_BUTTON_B) != 0);
    SetButton(output, 1, (input.buttons & PORT3DS_BUTTON_A) != 0);
    SetButton(output, 2, (input.buttons & PORT3DS_BUTTON_X) != 0);
    SetButton(output, 3, (input.buttons & PORT3DS_BUTTON_Y) != 0);
    SetButton(output, 4, (input.buttons & PORT3DS_BUTTON_ZL) != 0);
    SetButton(output, 5, (input.buttons & PORT3DS_BUTTON_ZR) != 0);
    SetButton(output, 6, (input.buttons & PORT3DS_BUTTON_L) != 0);
    SetButton(output, 7, (input.buttons & PORT3DS_BUTTON_R) != 0);
    // task-49: superseded
    // SetButton(output, 8, (input.buttons & PORT3DS_BUTTON_SELECT) != 0);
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
            // task-49: superseded
            // output->buttons[8] = 0;
            SetButton(output, 9, true);
        }
        if (input.buttons & PORT3DS_BUTTON_R) {
            output->buttons[7] = 0;
            // task-49: superseded
            // output->buttons[8] = 0;
            SetButton(output, 10, true);
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_UP) {
            // task-49: superseded
            // output->buttons[8] = 0;
            output->buttons[12] = 0;
            output->actions |= PORT3DS_ACTION_WALK;
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_DOWN) {
            // task-49: superseded
            // output->buttons[8] = 0;
            output->buttons[14] = 0;
            output->actions |= PORT3DS_ACTION_RADIO_TRACK_SKIP;
        }
        // task-8.10: next lower screen page
        if (input.buttons & PORT3DS_BUTTON_DPAD_RIGHT) {
            // task-49: superseded
            // output->buttons[8] = 0;
            output->buttons[13] = 0;
            output->actions |= PORT3DS_ACTION_SCREEN_PAGE;
        }
        // task-8.10: lower screen pages to the log
        if (input.buttons & PORT3DS_BUTTON_DPAD_LEFT) {
            // task-49: superseded
            // output->buttons[8] = 0;
            output->buttons[15] = 0;
            output->actions |= PORT3DS_ACTION_SCREEN_LOG;
        }
    } else if (chord) {
        // task-49: pulse Select on clean release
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
