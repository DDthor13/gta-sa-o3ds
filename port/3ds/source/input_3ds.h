#ifndef GTASA_INPUT_3DS_H
#define GTASA_INPUT_3DS_H

enum Port3dsButton
{
    PORT3DS_BUTTON_A = 1u << 0,
    PORT3DS_BUTTON_B = 1u << 1,
    PORT3DS_BUTTON_SELECT = 1u << 2,
    PORT3DS_BUTTON_START = 1u << 3,
    PORT3DS_BUTTON_DPAD_RIGHT = 1u << 4,
    PORT3DS_BUTTON_DPAD_LEFT = 1u << 5,
    PORT3DS_BUTTON_DPAD_UP = 1u << 6,
    PORT3DS_BUTTON_DPAD_DOWN = 1u << 7,
    PORT3DS_BUTTON_R = 1u << 8,
    PORT3DS_BUTTON_L = 1u << 9,
    PORT3DS_BUTTON_X = 1u << 10,
    PORT3DS_BUTTON_Y = 1u << 11,
    PORT3DS_BUTTON_ZL = 1u << 14,
    PORT3DS_BUTTON_ZR = 1u << 15,
};

enum Port3dsAction
{
    PORT3DS_ACTION_ESCAPE = 1u << 0,
    PORT3DS_ACTION_WALK = 1u << 1,
    PORT3DS_ACTION_RADIO_TRACK_SKIP = 1u << 2,
    // task-8.10: lower screen chords, not game keys
    PORT3DS_ACTION_SCREEN_PAGE = 1u << 3,
    PORT3DS_ACTION_SCREEN_LOG = 1u << 4,
};

struct Port3dsInputState
{
    unsigned buttons;
    int circleX, circleY;
    int cStickX, cStickY;
};

struct Port3dsMappedState
{
    int leftX, leftY, rightX, rightY;
    unsigned char buttons[16];
    unsigned actions;
};

// task-49: Select chord filter state
struct Port3dsChordState
{
    bool selectHeld;
    bool selectChordUsed;
    unsigned suppressedPartners;
};

// task-49: superseded
// void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output);
void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output, Port3dsChordState *chord);
// task-7.8: control name of a JOY button
const char *Port3dsJoyButtonName(int joyButton);

#endif
