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

}  // namespace

void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output)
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
    SetButton(output, 8, (input.buttons & PORT3DS_BUTTON_SELECT) != 0);
    SetButton(output, 11, (input.buttons & PORT3DS_BUTTON_START) != 0);
    SetButton(output, 12, (input.buttons & PORT3DS_BUTTON_DPAD_UP) != 0);
    SetButton(output, 13, (input.buttons & PORT3DS_BUTTON_DPAD_RIGHT) != 0);
    SetButton(output, 14, (input.buttons & PORT3DS_BUTTON_DPAD_DOWN) != 0);
    SetButton(output, 15, (input.buttons & PORT3DS_BUTTON_DPAD_LEFT) != 0);

    if (input.buttons & PORT3DS_BUTTON_START)
        output->actions |= PORT3DS_ACTION_ESCAPE;

    if (input.buttons & PORT3DS_BUTTON_SELECT) {
        if (input.buttons & PORT3DS_BUTTON_L) {
            output->buttons[6] = 0;
            output->buttons[8] = 0;
            SetButton(output, 9, true);
        }
        if (input.buttons & PORT3DS_BUTTON_R) {
            output->buttons[7] = 0;
            output->buttons[8] = 0;
            SetButton(output, 10, true);
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_UP) {
            output->buttons[8] = 0;
            output->buttons[12] = 0;
            output->actions |= PORT3DS_ACTION_WALK;
        }
        if (input.buttons & PORT3DS_BUTTON_DPAD_DOWN) {
            output->buttons[8] = 0;
            output->buttons[14] = 0;
            output->actions |= PORT3DS_ACTION_RADIO_TRACK_SKIP;
        }
    }
}
