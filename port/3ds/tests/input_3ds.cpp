#include "../source/input_3ds.h"
#include "special_stick_3ds.h"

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

static Port3dsMappedState MapStep(Port3dsChordState *chord, unsigned buttons = 0, int circleX = 0, int circleY = 0,
                                  int cStickX = 0, int cStickY = 0)
{
    Port3dsInputState input = {buttons, circleX, circleY, cStickX, cStickY};
    Port3dsMappedState output;
    Port3dsMapInput(input, &output, chord);
    return output;
}

static Port3dsMappedState Map(unsigned buttons = 0, int circleX = 0, int circleY = 0, int cStickX = 0, int cStickY = 0)
{
    Port3dsChordState chord = {};
    return MapStep(&chord, buttons, circleX, circleY, cStickX, cStickY);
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
        PORT3DS_BUTTON_START, PORT3DS_BUTTON_DPAD_UP, PORT3DS_BUTTON_DPAD_RIGHT,
        PORT3DS_BUTTON_DPAD_DOWN, PORT3DS_BUTTON_DPAD_LEFT,
    };
    const int logical[] = {0, 1, 2, 3, 4, 5, 6, 7, 11, 12, 13, 14, 15};
    for (int nativeIndex = 0; nativeIndex < 13; nativeIndex++) {
        Port3dsMappedState output = Map(native[nativeIndex]);
        for (int button = 0; button < 16; button++) {
            if (button == logical[nativeIndex])
                CHECK(output.buttons[button] == 0x80);
            else
                CHECK(output.buttons[button] == 0);
        }
    }
    CHECK((Map(PORT3DS_BUTTON_START).actions & PORT3DS_ACTION_ESCAPE) != 0);

    // Select fires one pulse on release
    Port3dsChordState chord = {};
    Port3dsMappedState held = MapStep(&chord, PORT3DS_BUTTON_SELECT);
    for (int button = 0; button < 16; button++)
        CHECK(held.buttons[button] == 0);
    Port3dsMappedState released = MapStep(&chord, 0);
    for (int button = 0; button < 16; button++)
        CHECK(released.buttons[button] == (button == 8 ? 0x80 : 0));
    Port3dsMappedState after = MapStep(&chord, 0);
    for (int button = 0; button < 16; button++)
        CHECK(after.buttons[button] == 0);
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

static void CheckSelectTap()
{
    // Multi-frame clean hold then release
    Port3dsChordState chord = {};
    CHECK(MapStep(&chord, PORT3DS_BUTTON_SELECT).buttons[8] == 0);
    CHECK(MapStep(&chord, PORT3DS_BUTTON_SELECT).buttons[8] == 0);
    CHECK(MapStep(&chord, PORT3DS_BUTTON_SELECT).buttons[8] == 0);
    CHECK(MapStep(&chord, 0).buttons[8] == 0x80);
    CHECK(MapStep(&chord, 0).buttons[8] == 0);

    // Rapid consecutive taps
    CHECK(MapStep(&chord, PORT3DS_BUTTON_SELECT).buttons[8] == 0);
    CHECK(MapStep(&chord, 0).buttons[8] == 0x80);
    CHECK(MapStep(&chord, PORT3DS_BUTTON_SELECT).buttons[8] == 0);
    CHECK(MapStep(&chord, 0).buttons[8] == 0x80);
    CHECK(MapStep(&chord, 0).buttons[8] == 0);

    // Select tap while holding A and Circle Pad
    Port3dsMappedState out = MapStep(&chord, PORT3DS_BUTTON_A | PORT3DS_BUTTON_SELECT, 156, -78);
    CHECK(out.buttons[1] == 0x80 && out.buttons[8] == 0);
    CHECK(out.leftX == 2000 && out.leftY == 1000);
    out = MapStep(&chord, PORT3DS_BUTTON_A, 156, -78);
    CHECK(out.buttons[1] == 0x80 && out.buttons[8] == 0x80);
    CHECK(out.leftX == 2000 && out.leftY == 1000);
    out = MapStep(&chord, PORT3DS_BUTTON_A, 156, -78);
    CHECK(out.buttons[1] == 0x80 && out.buttons[8] == 0);
}

struct SelectChordCase
{
    unsigned partner;
    int bareButton;
    int chordButton;
    unsigned chordAction;
};

static void CheckChordOutput(const Port3dsMappedState &output, const SelectChordCase &c, bool active)
{
    CHECK(output.buttons[8] == 0);
    CHECK(output.buttons[c.bareButton] == 0);
    if (c.chordButton >= 0) {
        CHECK(output.buttons[c.chordButton] == (active ? 0x80 : 0));
        CHECK(output.actions == 0);
    } else {
        for (int button = 0; button < 16; button++)
            CHECK(output.buttons[button] == 0);
        CHECK(output.actions == (active ? c.chordAction : 0));
    }
}

static void CheckSelectChords()
{
    const SelectChordCase cases[] = {
        {PORT3DS_BUTTON_L, 6, 9, 0},
        {PORT3DS_BUTTON_R, 7, 10, 0},
        {PORT3DS_BUTTON_DPAD_UP, 12, -1, PORT3DS_ACTION_WALK},
        {PORT3DS_BUTTON_DPAD_DOWN, 14, -1, PORT3DS_ACTION_RADIO_TRACK_SKIP},
        // Lower-screen Select chords map only to port actions, never buttons
        {PORT3DS_BUTTON_DPAD_RIGHT, 13, -1, PORT3DS_ACTION_SCREEN_PAGE},
        {PORT3DS_BUTTON_DPAD_LEFT, 15, -1, PORT3DS_ACTION_SCREEN_LOG},
    };

    for (int i = 0; i < 6; i++) {
        const SelectChordCase &c = cases[i];

        // Select first, partner released first
        Port3dsChordState chord = {};
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT), c, false);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT), c, false);
        CheckChordOutput(MapStep(&chord, 0), c, false);
        CheckChordOutput(MapStep(&chord, 0), c, false);

        // Multiple partner taps under one Select hold
        chord = Port3dsChordState();
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT), c, false);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT), c, false);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT), c, false);
        CheckChordOutput(MapStep(&chord, 0), c, false);

        // Select released before partner stays suppressed until release
        chord = Port3dsChordState();
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT), c, false);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
        CheckChordOutput(MapStep(&chord, c.partner), c, false);
        CheckChordOutput(MapStep(&chord, c.partner), c, false);
        CheckChordOutput(MapStep(&chord, 0), c, false);
        Port3dsMappedState fresh = MapStep(&chord, c.partner);
        CHECK(fresh.buttons[c.bareButton] == 0x80 && fresh.buttons[8] == 0 && fresh.actions == 0);

        // Partner pressed before Select suppresses trailing leak
        chord = Port3dsChordState();
        Port3dsMappedState before = MapStep(&chord, c.partner);
        CHECK(before.buttons[c.bareButton] == 0x80 && before.buttons[8] == 0);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
        CheckChordOutput(MapStep(&chord, c.partner), c, false);
        CheckChordOutput(MapStep(&chord, 0), c, false);
        fresh = MapStep(&chord, c.partner);
        CHECK(fresh.buttons[c.bareButton] == 0x80 && fresh.buttons[8] == 0);
    }

    // Suppressed L does not block unrelated R
    Port3dsChordState chord = {};
    MapStep(&chord, PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L);
    Port3dsMappedState mixed = MapStep(&chord, PORT3DS_BUTTON_L | PORT3DS_BUTTON_R);
    CHECK(mixed.buttons[6] == 0 && mixed.buttons[7] == 0x80 && mixed.buttons[8] == 0 && mixed.buttons[9] == 0);

    // Null chord fallback preserves stateless behavior
    Port3dsMappedState nullSelect = MapStep(NULL, PORT3DS_BUTTON_SELECT);
    CHECK(nullSelect.buttons[8] == 0x80);
    Port3dsMappedState nullChord = MapStep(NULL, PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L);
    CHECK(nullChord.buttons[8] == 0 && nullChord.buttons[6] == 0 && nullChord.buttons[9] == 0x80);

    // D-pad left and right alone stay game buttons
    Port3dsMappedState output = Map(PORT3DS_BUTTON_DPAD_LEFT);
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
        Port3dsMappedState output;
        if (native[i] == PORT3DS_BUTTON_SELECT) {
            Port3dsChordState chord = {};
            MapStep(&chord, PORT3DS_BUTTON_SELECT);
            output = MapStep(&chord, 0);
        } else {
            output = Map(native[i]);
        }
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

// Check special-vehicle C-Stick axis dominance filter cases
static void CheckSpecialStickCase(int rightX, int rightY, int expectCamX, int expectSpecialY, int expectYawX)
{
    int camX = 999, specialY = 999, yawX = 999;
    Port3dsFilterSpecialVehicleStick(rightX, rightY, &camX, &specialY, &yawX);
    CHECK(camX == expectCamX);
    CHECK(specialY == expectSpecialY);
    CHECK(yawX == expectYawX);
    CHECK(Port3dsSpecialVehicleCameraX(rightX, rightY) == expectCamX);
    CHECK(Port3dsSpecialVehicleUpDown(rightX, rightY) == expectSpecialY);
    CHECK(Port3dsSpecialVehicleYawX(rightX, rightY) == expectYawX);
}

static void CheckSpecialVehicleStick()
{
    // Neutral input yields all zeroes
    CheckSpecialStickCase(0, 0, 0, 0, 0);
    // Null output pointers are ignored safely
    Port3dsFilterSpecialVehicleStick(120, 40, NULL, NULL, NULL);

    // Pure vertical up/down: special wins, camera and yaw zeroed
    CheckSpecialStickCase(0, 128, 0, 128, 0);
    CheckSpecialStickCase(0, -128, 0, -128, 0);
    CheckSpecialStickCase(0, 1, 0, 1, 0);
    CheckSpecialStickCase(0, -1, 0, -1, 0);

    // Sloppy nub diagonals (|X| <= 1.5 * |Y|): vertical special wins
    const int diagPairs[][2] = {
        {60, 100},
        {90, 90},
        {110, 80},
        {150, 100},
        {3, 2},
    };
    const int signs[] = {-1, 1};
    for (int i = 0; i < 5; i++) {
        for (int sx = 0; sx < 2; sx++) {
            for (int sy = 0; sy < 2; sy++) {
                int x = diagPairs[i][0] * signs[sx];
                int y = diagPairs[i][1] * signs[sy];
                CheckSpecialStickCase(x, y, 0, y, 0);
            }
        }
    }

    // Pure horizontal look: camera and yaw win, special zeroed
    CheckSpecialStickCase(128, 0, 128, 0, 128);
    CheckSpecialStickCase(-128, 0, -128, 0, -128);
    CheckSpecialStickCase(1, 0, 1, 0, 1);
    CheckSpecialStickCase(-1, 0, -1, 0, -1);

    // Deliberate horizontal look (|X| > 1.5 * |Y|): horizontal wins
    const int horizPairs[][2] = {
        {120, 40},
        {100, 60},
        {151, 100},
        {4, 2},
    };
    for (int i = 0; i < 4; i++) {
        for (int sx = 0; sx < 2; sx++) {
            for (int sy = 0; sy < 2; sy++) {
                int x = horizPairs[i][0] * signs[sx];
                int y = horizPairs[i][1] * signs[sy];
                CheckSpecialStickCase(x, y, x, 0, x);
            }
        }
    }
}

int main()
{
    CheckNeutral();
    CheckButtons();
    CheckSticks();
    CheckSelectTap();
    CheckSelectChords();
    CheckButtonNames();
    CheckSpecialVehicleStick();
    return failures ? 1 : 0;
}
