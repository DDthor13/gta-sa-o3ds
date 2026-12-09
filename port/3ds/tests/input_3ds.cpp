#include "../source/input_3ds.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static Port3dsMappedState Map(unsigned buttons = 0, int circleX = 0, int circleY = 0, int cStickX = 0, int cStickY = 0)
{
    Port3dsInputState input = {buttons, circleX, circleY, cStickX, cStickY};
    Port3dsMappedState output;
    Port3dsMapInput(input, &output);
    return output;
}

static void CheckNeutral()
{
    Port3dsMappedState output = Map();
    CHECK(output.leftX == 0 && output.leftY == 0);
    CHECK(output.rightX == 0 && output.rightY == 0);
    CHECK(output.actions == 0);
    for (int i = 0; i < 16; i++)
        CHECK(output.buttons[i] == 0);
}

static void CheckButtons()
{
    const unsigned native[] = {
        PORT3DS_BUTTON_B, PORT3DS_BUTTON_A, PORT3DS_BUTTON_X, PORT3DS_BUTTON_Y,
        PORT3DS_BUTTON_ZL, PORT3DS_BUTTON_ZR, PORT3DS_BUTTON_L, PORT3DS_BUTTON_R,
        PORT3DS_BUTTON_SELECT, PORT3DS_BUTTON_START, PORT3DS_BUTTON_DPAD_UP,
        PORT3DS_BUTTON_DPAD_RIGHT, PORT3DS_BUTTON_DPAD_DOWN, PORT3DS_BUTTON_DPAD_LEFT,
    };
    const int logical[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 13, 14, 15};
    for (int nativeIndex = 0; nativeIndex < 14; nativeIndex++) {
        Port3dsMappedState output = Map(native[nativeIndex]);
        for (int button = 0; button < 16; button++) {
            if (button == logical[nativeIndex])
                CHECK(output.buttons[button] == 0x80);
            else
                CHECK(output.buttons[button] == 0);
        }
    }
    CHECK((Map(PORT3DS_BUTTON_START).actions & PORT3DS_ACTION_ESCAPE) != 0);
}

static void CheckSticks()
{
    // libctru up is positive; pad up is negative
    Port3dsMappedState output = Map(0, 156, 156, -156, -156);
    CHECK(output.leftX == 2000 && output.leftY == -2000);
    CHECK(output.rightX == -2000 && output.rightY == 2000);

    output = Map(0, 78, 78, 39, 39);
    CHECK(output.leftX == 1000 && output.leftY == -1000);
    CHECK(output.rightX == 500 && output.rightY == -500);

    output = Map(0, 1000, 1000, 1000, 1000);
    CHECK(output.leftX == 2000 && output.leftY == -2000);
    CHECK(output.rightX == 2000 && output.rightY == -2000);

    output = Map(0, 0, -1000, 0, -78);
    CHECK(output.leftX == 0 && output.leftY == 2000);
    CHECK(output.rightX == 0 && output.rightY == 1000);
}

static void CheckSelectChords()
{
    Port3dsMappedState output = Map(PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L);
    CHECK(output.buttons[8] == 0 && output.buttons[6] == 0 && output.buttons[9] == 0x80);
    CHECK(output.actions == 0);

    output = Map(PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_R);
    CHECK(output.buttons[8] == 0 && output.buttons[7] == 0 && output.buttons[10] == 0x80);
    CHECK(output.actions == 0);

    output = Map(PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_UP);
    CHECK(output.buttons[8] == 0 && output.buttons[12] == 0);
    CHECK(output.actions == PORT3DS_ACTION_WALK);

    output = Map(PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_DOWN);
    CHECK(output.buttons[8] == 0 && output.buttons[14] == 0);
    CHECK(output.actions == PORT3DS_ACTION_RADIO_TRACK_SKIP);

    // task-8.10: lower screen chords reach no game control
    output = Map(PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_RIGHT);
    for (int button = 0; button < 16; button++)
        CHECK(output.buttons[button] == 0);
    CHECK(output.actions == PORT3DS_ACTION_SCREEN_PAGE);

    output = Map(PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_LEFT);
    for (int button = 0; button < 16; button++)
        CHECK(output.buttons[button] == 0);
    CHECK(output.actions == PORT3DS_ACTION_SCREEN_LOG);

    // D-pad left and right alone stay game buttons
    output = Map(PORT3DS_BUTTON_DPAD_LEFT);
    CHECK(output.buttons[15] == 0x80 && output.actions == 0);
}

static void CheckButtonNames()
{
    // Each name is the button mapped to it
    const unsigned native[] = {
        PORT3DS_BUTTON_A, PORT3DS_BUTTON_B, PORT3DS_BUTTON_X, PORT3DS_BUTTON_Y,
        PORT3DS_BUTTON_L, PORT3DS_BUTTON_R, PORT3DS_BUTTON_ZL, PORT3DS_BUTTON_ZR,
        PORT3DS_BUTTON_SELECT, PORT3DS_BUTTON_START, PORT3DS_BUTTON_DPAD_UP,
        PORT3DS_BUTTON_DPAD_RIGHT, PORT3DS_BUTTON_DPAD_DOWN, PORT3DS_BUTTON_DPAD_LEFT,
        PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L, PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_R,
    };
    const char *names[] = {
        "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Select", "Start", "D-Pad Up",
        "D-Pad Right", "D-Pad Down", "D-Pad Left", "Select+L", "Select+R",
    };
    for (int i = 0; i < 16; i++) {
        Port3dsMappedState output = Map(native[i]);
        int pressed = 0;
        for (int button = 0; button < 16; button++) {
            if (output.buttons[button]) {
                pressed++;
                const char *name = Port3dsJoyButtonName(button + 1);
                CHECK(name && strcmp(name, names[i]) == 0);
            }
        }
        CHECK(pressed == 1);
    }
    CHECK(Port3dsJoyButtonName(0) == NULL);
    CHECK(Port3dsJoyButtonName(17) == NULL);
}

int main()
{
    CheckNeutral();
    CheckButtons();
    CheckSticks();
    CheckSelectChords();
    CheckButtonNames();
    return failures ? 1 : 0;
}
