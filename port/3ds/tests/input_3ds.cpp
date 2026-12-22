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

// Only these buttons are down, -1 for none, and no action is sent.
static void CheckOnly(const Port3dsMappedState &output, int first, int second)
{
    for (int button = 0; button < 16; button++)
        CHECK(output.buttons[button] == (button == first || button == second ? 0x80 : 0));
    CHECK(output.actions == 0);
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

        // A partner down before Select keeps its own function, and Select stays a tap
        chord = Port3dsChordState();
        CheckOnly(MapStep(&chord, c.partner), c.bareButton, -1);
        CheckOnly(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c.bareButton, -1);
        CheckOnly(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c.bareButton, -1);
        CheckOnly(MapStep(&chord, c.partner), c.bareButton, 8);
        CheckOnly(MapStep(&chord, c.partner), c.bareButton, -1);
        CheckOnly(MapStep(&chord, 0), -1, -1);

        // Released during Select and pressed again, it forms the chord
        MapStep(&chord, c.partner);
        CheckOnly(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c.bareButton, -1);
        CheckOnly(MapStep(&chord, PORT3DS_BUTTON_SELECT), -1, -1);
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
        CheckChordOutput(MapStep(&chord, c.partner), c, false);
        // Select pressed again finds it down, so it neither chords nor acts alone
        CheckOnly(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), -1, -1);
        CheckOnly(MapStep(&chord, 0), -1, 8);

        // Pressed on the same frame as Select, it forms the chord
        chord = Port3dsChordState();
        CheckChordOutput(MapStep(&chord, PORT3DS_BUTTON_SELECT | c.partner), c, true);
    }

    // One shoulder held first keeps working while the other forms a chord
    const unsigned select = PORT3DS_BUTTON_SELECT, left = PORT3DS_BUTTON_L, right = PORT3DS_BUTTON_R;
    Port3dsChordState chord = {};
    CheckOnly(MapStep(&chord, right), 7, -1);
    CheckOnly(MapStep(&chord, select | right), 7, -1);
    CheckOnly(MapStep(&chord, select | right | left), 7, 9);
    CheckOnly(MapStep(&chord, right | left), 7, -1);
    chord = Port3dsChordState();
    MapStep(&chord, left);
    CheckOnly(MapStep(&chord, select | left | right), 6, 10);
    CheckOnly(MapStep(&chord, select | left), 6, -1);
    CheckOnly(MapStep(&chord, left), 6, -1);

    // Both held first keep both functions
    chord = Port3dsChordState();
    MapStep(&chord, left | right);
    CheckOnly(MapStep(&chord, select | left | right), 6, 7);
    Port3dsMappedState both = MapStep(&chord, left | right);
    CHECK(both.buttons[6] == 0x80 && both.buttons[7] == 0x80 && both.buttons[8] == 0x80);

    // Suppressed L does not block unrelated R
    chord = Port3dsChordState();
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

static int32_t Abs32(int32_t value)
{
    return value < 0 ? -value : value;
}

static void CheckCStickConfigClamp()
{
    CHECK(PORT_3DS_CSTICK_SENS_MIN == 25);
    CHECK(PORT_3DS_CSTICK_SENS_MAX == 200);
    CHECK(PORT_3DS_CSTICK_SENS_DEFAULT == 100);
    CHECK(PORT_3DS_CSTICK_SENS_STEP == 5);
    CHECK(PORT_3DS_CPAD_SENS_MIN == 25);
    CHECK(PORT_3DS_CPAD_SENS_MAX == 200);
    CHECK(PORT_3DS_CPAD_SENS_DEFAULT == 100);
    CHECK(PORT_3DS_CPAD_SENS_STEP == 5);
    CHECK(PORT_3DS_CSTICK_DEADZONE_MIN == 5);
    CHECK(PORT_3DS_CSTICK_DEADZONE_MAX == 40);
    CHECK(PORT_3DS_CSTICK_DEADZONE_DEFAULT == 15);
    CHECK(PORT_3DS_CSTICK_DEADZONE_STEP == 5);

    CHECK(Port3dsClampCStickSensitivity(10) == PORT_3DS_CSTICK_SENS_MIN);
    CHECK(Port3dsClampCStickSensitivity(-100) == PORT_3DS_CSTICK_SENS_MIN);
    CHECK(Port3dsClampCStickSensitivity(25) == 25);
    CHECK(Port3dsClampCStickSensitivity(50) == 50);
    CHECK(Port3dsClampCStickSensitivity(100) == 100);
    CHECK(Port3dsClampCStickSensitivity(135) == 135);
    CHECK(Port3dsClampCStickSensitivity(200) == 200);
    CHECK(Port3dsClampCStickSensitivity(500) == PORT_3DS_CSTICK_SENS_MAX);
    CHECK(Port3dsClampCirclePadSensitivity(10) == PORT_3DS_CPAD_SENS_MIN);
    CHECK(Port3dsClampCirclePadSensitivity(65) == 65);
    CHECK(Port3dsClampCirclePadSensitivity(300) == PORT_3DS_CPAD_SENS_MAX);
    CHECK(Port3dsClampStickCurve(-1) == PORT_3DS_STICK_CURVE_LINEAR);
    CHECK(Port3dsClampStickCurve(PORT_3DS_STICK_CURVE_SMOOTH) == PORT_3DS_STICK_CURVE_SMOOTH);
    CHECK(Port3dsClampStickCurve(9) == PORT_3DS_STICK_CURVE_FINE);

    CHECK(Port3dsClampCStickDeadzone(0) == PORT_3DS_CSTICK_DEADZONE_MIN);
    CHECK(Port3dsClampCStickDeadzone(-20) == PORT_3DS_CSTICK_DEADZONE_MIN);
    CHECK(Port3dsClampCStickDeadzone(5) == 5);
    CHECK(Port3dsClampCStickDeadzone(15) == 15);
    CHECK(Port3dsClampCStickDeadzone(27) == 27);
    CHECK(Port3dsClampCStickDeadzone(40) == 40);
    CHECK(Port3dsClampCStickDeadzone(99) == PORT_3DS_CSTICK_DEADZONE_MAX);

    // Out-of-range configuration values clamp cleanly inside the C-Stick mapper itself.
    const Port3dsCStickConfig lowRaw = {10, 0};
    const Port3dsCStickConfig lowClamped = {25, 5};
    const Port3dsCStickConfig highRaw = {500, 99};
    const Port3dsCStickConfig highClamped = {200, 40};
    const int16_t samples[][2] = {{7, 0}, {10, 0}, {62, 0}, {80, 40}, {156, 0}};
    for (int i = 0; i < 5; i++) {
        int32_t xA = 0, yA = 0, xB = 0, yB = 0;
        Port3dsMapCStick(samples[i][0], samples[i][1], lowRaw, &xA, &yA);
        Port3dsMapCStick(samples[i][0], samples[i][1], lowClamped, &xB, &yB);
        CHECK(xA == xB && yA == yB);

        Port3dsMapCStick(samples[i][0], samples[i][1], highRaw, &xA, &yA);
        Port3dsMapCStick(samples[i][0], samples[i][1], highClamped, &xB, &yB);
        CHECK(xA == xB && yA == yB);
    }
}

static void CheckCStickDeadzoneAndRamp()
{
    const Port3dsCStickConfig def = {PORT_3DS_CSTICK_SENS_DEFAULT, PORT_3DS_CSTICK_DEADZONE_DEFAULT};
    int32_t outX = 999, outY = 999;

    // Neutral input and null output pointers stay safe and produce zero.
    Port3dsMapCStick(0, 0, def, &outX, &outY);
    CHECK(outX == 0 && outY == 0);
    Port3dsMapCStick(100, 50, def, NULL, NULL);
    outX = 999;
    Port3dsMapCStick(156, 0, def, &outX, NULL);
    CHECK(outX == 2000);
    outY = 999;
    Port3dsMapCStick(0, 156, def, NULL, &outY);
    CHECK(outY == -2000);

    // Reject cardinal and diagonal drift inside the 15 percent radial deadzone.
    const int16_t inside[][2] = {
        {23, 0}, {-23, 0}, {0, 23}, {0, -23},
        {16, 16}, {-16, 16}, {16, -16}, {-16, -16},
    };
    for (int i = 0; i < 8; i++) {
        outX = 999;
        outY = 999;
        Port3dsMapCStick(inside[i][0], inside[i][1], def, &outX, &outY);
        CHECK(outX == 0 && outY == 0);
    }

    // Start smoothly near zero right past the cardinal and diagonal deadzone boundary.
    Port3dsMapCStick(24, 0, def, &outX, &outY);
    CHECK(outX > 0 && outX < 25 && outY == 0);
    Port3dsMapCStick(17, 17, def, &outX, &outY);
    CHECK(outX > 0 && outX < 25 && outY == -outX);

    // Confirm monotonic ramp without a sudden jump across the full travel range.
    int32_t prevX = 0;
    for (int16_t raw = 24; raw <= 156; raw++) {
        Port3dsMapCStick(raw, 0, def, &outX, &outY);
        CHECK(outX >= prevX);
        CHECK(outX - prevX <= 25);
        CHECK(outY == 0);
        prevX = outX;
    }
    CHECK(prevX == 2000);

    // Verify minimum and maximum deadzone thresholds reject inputs inside each radius.
    const Port3dsCStickConfig minDz = {100, PORT_3DS_CSTICK_DEADZONE_MIN};
    Port3dsMapCStick(7, 0, minDz, &outX, &outY);
    CHECK(outX == 0 && outY == 0);
    Port3dsMapCStick(8, 0, minDz, &outX, &outY);
    CHECK(outX > 0 && outX < 25 && outY == 0);

    const Port3dsCStickConfig maxDz = {100, PORT_3DS_CSTICK_DEADZONE_MAX};
    Port3dsMapCStick(62, 0, maxDz, &outX, &outY);
    CHECK(outX == 0 && outY == 0);
    Port3dsMapCStick(44, 44, maxDz, &outX, &outY);
    CHECK(outX == 0 && outY == 0);
    Port3dsMapCStick(63, 0, maxDz, &outX, &outY);
    CHECK(outX > 0 && outX < 25 && outY == 0);
}

static void CheckCStickAngleAndSign()
{
    const Port3dsCStickConfig def = {PORT_3DS_CSTICK_SENS_DEFAULT, PORT_3DS_CSTICK_DEADZONE_DEFAULT};
    int32_t outX = 0, outY = 0;

    // Preserve legacy Y-axis sign inversion where positive hardware Y maps negative.
    Port3dsMapCStick(0, 156, def, &outX, &outY);
    CHECK(outX == 0 && outY == -2000);
    CHECK(outY == Map(0, 0, 0, 0, 156).rightY);

    Port3dsMapCStick(0, -156, def, &outX, &outY);
    CHECK(outX == 0 && outY == 2000);
    CHECK(outY == Map(0, 0, 0, 0, -156).rightY);

    Port3dsMapCStick(156, 0, def, &outX, &outY);
    CHECK(outX == 2000 && outY == 0);
    Port3dsMapCStick(-156, 0, def, &outX, &outY);
    CHECK(outX == -2000 && outY == 0);

    // Preserve exact 45-degree radial symmetry across quadrants, magnitudes, and sensitivities.
    const int sensitivities[] = {50, 100, 150, 200};
    const int16_t mags[] = {40, 80, 120, 156};
    const int16_t signs[] = {-1, 1};
    for (int s = 0; s < 4; s++) {
        Port3dsCStickConfig cfg = {sensitivities[s], 15};
        for (int m = 0; m < 4; m++) {
            for (int sx = 0; sx < 2; sx++) {
                for (int sy = 0; sy < 2; sy++) {
                    int16_t rx = (int16_t)(mags[m] * signs[sx]);
                    int16_t ry = (int16_t)(mags[m] * signs[sy]);
                    Port3dsMapCStick(rx, ry, cfg, &outX, &outY);
                    CHECK(Abs32(outX) == Abs32(outY));
                    CHECK(outX != 0);
                    CHECK((rx > 0) == (outX > 0));
                    CHECK((ry > 0) == (outY < 0));
                    CHECK(outX >= -2000 && outX <= 2000);
                    CHECK(outY >= -2000 && outY <= 2000);
                }
            }
        }
    }

    // Saturate full diagonal throw onto the circular radius rather than square corners.
    Port3dsMapCStick(156, 156, def, &outX, &outY);
    CHECK(outX == 1414 && outY == -1414);

    // Preserve non-45-degree ratios between horizontal and vertical deflection components.
    Port3dsMapCStick(120, 40, def, &outX, &outY);
    CHECK(outX > 0 && outY < 0);
    CHECK(Abs32(Abs32(outX) - 3 * Abs32(outY)) <= 3);
}

static void CheckCStickSensitivity()
{
    const Port3dsCStickConfig sens50 = {50, 15};
    const Port3dsCStickConfig sens100 = {100, 15};
    const Port3dsCStickConfig sens150 = {150, 15};
    const Port3dsCStickConfig sens200 = {200, 15};
    int32_t x50 = 0, x100 = 0, x150 = 0, x200 = 0, outY = 0;

    // Scale mid-throw linearly by sensitivity percentage and clamp cleanly at maximum.
    Port3dsMapCStick(90, 0, sens50, &x50, &outY);
    Port3dsMapCStick(90, 0, sens100, &x100, &outY);
    Port3dsMapCStick(90, 0, sens150, &x150, &outY);
    Port3dsMapCStick(90, 0, sens200, &x200, &outY);
    CHECK(x50 > 495 && x50 < 510);
    CHECK(x100 > 995 && x100 < 1015);
    CHECK(x150 > 1495 && x150 < 1520);
    CHECK(x200 == 2000);
    CHECK(Abs32(x100 - 2 * x50) <= 2);

    // Check full-throw output across sensitivity settings without exceeding pad bounds.
    Port3dsMapCStick(156, 0, sens50, &x50, &outY);
    Port3dsMapCStick(156, 0, sens100, &x100, &outY);
    Port3dsMapCStick(156, 0, sens150, &x150, &outY);
    Port3dsMapCStick(156, 0, sens200, &x200, &outY);
    CHECK(x50 == 1000 && x100 == 2000 && x150 == 2000 && x200 == 2000);

    // Allow worn nubs with reduced physical throw to saturate at 150 percent sensitivity.
    int32_t worn100 = 0, worn150 = 0, sat150 = 0;
    Port3dsMapCStick(102, 0, sens100, &worn100, &outY);
    Port3dsMapCStick(102, 0, sens150, &worn150, &outY);
    CHECK(worn100 < 1200 && worn150 > 1750 && worn150 <= 2000);
    Port3dsMapCStick(112, 0, sens150, &sat150, &outY);
    CHECK(sat150 == 2000);

    const Port3dsCStickConfig sens150LowDz = {150, 5};
    Port3dsMapCStick(107, 0, sens150LowDz, &sat150, &outY);
    CHECK(sat150 == 2000);

    // Clamp extreme out-of-range raw inputs cleanly within [-2000, 2000] at 200 percent.
    int32_t outX = 0;
    Port3dsMapCStick(32767, 0, sens200, &outX, &outY);
    CHECK(outX == 2000 && outY == 0);
    Port3dsMapCStick(-32768, 0, sens200, &outX, &outY);
    CHECK(outX == -2000 && outY == 0);
    Port3dsMapCStick(0, 32767, sens200, &outX, &outY);
    CHECK(outX == 0 && outY == -2000);
    Port3dsMapCStick(0, -32768, sens200, &outX, &outY);
    CHECK(outX == 0 && outY == 2000);
}

static void CheckCStickMapInputAndSpecialStick()
{
    Port3dsChordState chord = {};
    Port3dsInputState input = {PORT3DS_BUTTON_A, 78, 78, 16, 16};
    Port3dsMappedState legacyDefault;
    Port3dsMappedState legacyNull;
    Port3dsMappedState curved;

    // Passing NULL preserves legacy linear stick scaling for backward compatibility.
    Port3dsMapInput(input, &legacyDefault, &chord);
    chord = Port3dsChordState();
    Port3dsMapInput(input, &legacyNull, &chord, NULL);
    CHECK(legacyDefault.rightX == 205 && legacyDefault.rightY == -205);
    CHECK(legacyNull.rightX == legacyDefault.rightX && legacyNull.rightY == legacyDefault.rightY);

    // Passing a C-Stick configuration applies radial deadzone without altering left pad or buttons.
    const Port3dsCStickConfig def = {PORT_3DS_CSTICK_SENS_DEFAULT, PORT_3DS_CSTICK_DEADZONE_DEFAULT};
    chord = Port3dsChordState();
    Port3dsMapInput(input, &curved, &chord, &def);
    CHECK(curved.leftX == 1000 && curved.leftY == -1000);
    CHECK(curved.rightX == 0 && curved.rightY == 0);
    CHECK(curved.buttons[1] == 0x80);

    // Route sensitivity scaling and over-range integer inputs safely through Port3dsMapInput.
    const Port3dsCStickConfig sens150 = {150, 15};
    Port3dsInputState satInput = {0, 0, 0, 112, 0};
    Port3dsMapInput(satInput, &curved, NULL, &sens150);
    CHECK(curved.rightX == 2000 && curved.rightY == 0);

    Port3dsInputState extremeInput = {0, 0, 0, 100000, -100000};
    Port3dsMapInput(extremeInput, &curved, NULL, &def);
    CHECK(curved.rightX == 1414 && curved.rightY == 1414);

    // Confirm radial C-Stick output composes cleanly with the special-vehicle axis filter.
    int32_t cx = 0, cy = 0;
    int camX = 999, specialY = 999, yawX = 999;
    Port3dsMapCStick(16, 16, def, &cx, &cy);
    Port3dsFilterSpecialVehicleStick((int)cx, (int)cy, &camX, &specialY, &yawX);
    CHECK(camX == 0 && specialY == 0 && yawX == 0);

    Port3dsMapCStick(120, 40, def, &cx, &cy);
    Port3dsFilterSpecialVehicleStick((int)cx, (int)cy, &camX, &specialY, &yawX);
    CHECK(camX == (int)cx && specialY == 0 && yawX == (int)cx && camX > 0);

    Port3dsMapCStick(80, 80, def, &cx, &cy);
    Port3dsFilterSpecialVehicleStick((int)cx, (int)cy, &camX, &specialY, &yawX);
    CHECK(camX == 0 && specialY == (int)cy && yawX == 0 && specialY < 0);

    // Response curves soften small deflections while preserving full-throw saturation.
    const Port3dsStickConfig lin = {100, 12, PORT_3DS_STICK_CURVE_LINEAR};
    const Port3dsStickConfig smooth = {100, 12, PORT_3DS_STICK_CURVE_SMOOTH};
    const Port3dsStickConfig fine = {100, 12, PORT_3DS_STICK_CURVE_FINE};
    int32_t linMid = 0, smoothMid = 0, fineMid = 0, dummyY = 0;
    Port3dsMapStick(87, 0, lin, &linMid, &dummyY);
    Port3dsMapStick(87, 0, smooth, &smoothMid, &dummyY);
    Port3dsMapStick(87, 0, fine, &fineMid, &dummyY);
    CHECK(fineMid > 0 && fineMid < smoothMid && smoothMid < linMid);

    int32_t linFull = 0, smoothFull = 0, fineFull = 0;
    Port3dsMapStick(156, 0, lin, &linFull, &dummyY);
    Port3dsMapStick(156, 0, smooth, &smoothFull, &dummyY);
    Port3dsMapStick(156, 0, fine, &fineFull, &dummyY);
    CHECK(linFull == 2000 && smoothFull == 2000 && fineFull == 2000);

    // Circle Pad config softens mid-throw below 100% while preserving full steering authority.
    const Port3dsStickConfig cpadCfg = {50, 12, PORT_3DS_STICK_CURVE_SMOOTH};
    const Port3dsStickConfig cpadCfg25 = {25, 12, PORT_3DS_STICK_CURVE_FINE};
    Port3dsInputState cpadIn = {0, 18, 0, 87, 0};
    Port3dsMapInput(cpadIn, &curved, NULL, &def, &cpadCfg, PORT_3DS_STICK_CURVE_FINE);
    CHECK(curved.leftX == 0 && curved.leftY == 0);
    CHECK(curved.rightX > 0 && curved.rightX < linMid);

    cpadIn.circleX = 87;
    Port3dsMapInput(cpadIn, &curved, NULL, &def, &cpadCfg, PORT_3DS_STICK_CURVE_SMOOTH);
    CHECK(curved.leftX > 0 && curved.leftX < smoothMid && curved.leftY == 0);

    cpadIn.circleX = 156;
    Port3dsMapInput(cpadIn, &curved, NULL, &def, &cpadCfg, PORT_3DS_STICK_CURVE_SMOOTH);
    CHECK(curved.leftX == 2000 && curved.leftY == 0);

    Port3dsMapInput(cpadIn, &curved, NULL, &def, &cpadCfg25, PORT_3DS_STICK_CURVE_SMOOTH);
    CHECK(curved.leftX == 2000 && curved.leftY == 0);

    // Low-sensitivity Circle Pad clamping uses Circle Pad bounds and reaches full authority.
    const Port3dsStickConfig cpadLowRaw = {5, 12, PORT_3DS_STICK_CURVE_LINEAR};
    const Port3dsStickConfig cpadLowClamped = {PORT_3DS_CPAD_SENS_MIN, 12, PORT_3DS_STICK_CURVE_LINEAR};
    int32_t cpRawX = 0, cpClampedX = 0;
    Port3dsMapStick(87, 0, cpadLowRaw, &cpRawX, &dummyY);
    Port3dsMapStick(87, 0, cpadLowClamped, &cpClampedX, &dummyY);
    CHECK(cpRawX == cpClampedX && cpRawX > 0 && cpRawX < linMid);
    Port3dsMapStick(156, 0, cpadLowRaw, &cpRawX, &dummyY);
    CHECK(cpRawX == 2000);

    // Continuous look scaling preserves micro-deflections without a 100/128 threshold jump.
    CHECK(Port3dsScaleLookAxis(0, 78) == 0);
    CHECK(Port3dsScaleLookAxis(1, 78) == 1);
    CHECK(Port3dsScaleLookAxis(-1, 78) == -1);
    CHECK(Port3dsScaleLookAxis(32, 78) == 20);
    CHECK(Port3dsScaleLookAxis(64, 78) == 39);
    CHECK(Port3dsScaleLookAxis(128, 78) == 78);
    CHECK(Port3dsScaleLookAxis(-128, 78) == -78);
}

static bool FloatNear(float a, float b, float eps = 1e-5f)
{
    float diff = a - b;
    return (diff < 0.0f ? -diff : diff) <= eps;
}

static void CheckCameraSensitivity()
{
    // Verify default state and clamping across the supported sensitivity percentage bounds.
    CHECK(FloatNear(Port3dsCameraScaleY(), Port3dsCameraScaleForPercent(PORT_3DS_CSTICK_SENS_DEFAULT)));
    CHECK(FloatNear(Port3dsCameraScaleX(), 1.0f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(-100), 0.25f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(0), 0.25f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(24), 0.25f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(25), 0.25f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(50), 0.5f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(100), 1.0f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(150), 1.5f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(200), 2.0f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(201), 2.0f));
    CHECK(FloatNear(Port3dsCameraScaleForPercent(500), 2.0f));

    Port3dsSetCameraSensitivity(10, 10);
    CHECK(FloatNear(Port3dsCameraScaleY(), Port3dsCameraScaleForPercent(PORT_3DS_CSTICK_SENS_MIN)));
    CHECK(FloatNear(Port3dsCameraScaleX(), 0.25f));
    Port3dsSetCameraSensitivity(500, 500);
    CHECK(FloatNear(Port3dsCameraScaleY(), Port3dsCameraScaleForPercent(PORT_3DS_CSTICK_SENS_MAX)));
    CHECK(FloatNear(Port3dsCameraScaleX(), 2.0f));

    Port3dsSetCameraSensitivity(50, 150);
    CHECK(FloatNear(Port3dsCameraScaleX(), 0.5f) && FloatNear(Port3dsCameraScaleY(), 1.5f));

    // Confirm full-throw pad axes stay unclipped while camera rates scale cleanly.
    const int pcts[] = {25, 50, 100, 150, 200};
    const float expectedScales[] = {0.25f, 0.5f, 1.0f, 1.5f, 2.0f};
    const Port3dsCStickConfig padCStick = {PORT_3DS_CSTICK_SENS_DEFAULT, PORT_3DS_CSTICK_DEADZONE_DEFAULT};
    const float pedBaseBeta = 0.007f * 0.007f * 128.0f * 128.0f * ((70.0f / 80.0f) * 0.0714285746f);
    for (int i = 0; i < 5; i++) {
        Port3dsSetCameraSensitivity(pcts[i], pcts[i]);
        CHECK(FloatNear(Port3dsCameraScaleY(), Port3dsCameraScaleForPercent(pcts[i])));
        const float scale = Port3dsCameraScaleX();
        CHECK(FloatNear(scale, expectedScales[i]));

        Port3dsMappedState mapped;
        Port3dsInputState fullRight = {0, 0, 0, 156, 0};
        Port3dsMapInput(fullRight, &mapped, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
        CHECK(mapped.rightX == 2000 && mapped.rightY == 0);
        const float padRightX = mapped.rightX * 0.0005f * 128.0f;
        CHECK(FloatNear(padRightX, 128.0f));

        Port3dsInputState fullLeft = {0, 0, 0, -156, 0};
        Port3dsMapInput(fullLeft, &mapped, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
        CHECK(mapped.rightX == -2000 && mapped.rightY == 0);
        CHECK(FloatNear(mapped.rightX * 0.0005f * 128.0f, -128.0f));

        Port3dsInputState fullUp = {0, 0, 0, 0, 156};
        Port3dsMapInput(fullUp, &mapped, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
        CHECK(mapped.rightX == 0 && mapped.rightY == -2000);
        CHECK(FloatNear(mapped.rightY * 0.0005f * 128.0f, -128.0f));

        Port3dsInputState fullDown = {0, 0, 0, 0, -156};
        Port3dsMapInput(fullDown, &mapped, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
        CHECK(mapped.rightX == 0 && mapped.rightY == 2000);
        CHECK(FloatNear(mapped.rightY * 0.0005f * 128.0f, 128.0f));

        const float scaledBeta = pedBaseBeta * scale;
        CHECK(FloatNear(scaledBeta / pedBaseBeta, expectedScales[i]));
        CHECK(scaledBeta <= Port3dsScaleCameraSpeedCap(0.1f, scale));
    }

    // Preserve radial deadzone and stick curves regardless of camera sensitivity.
    Port3dsSetCameraSensitivity(200, 200);
    Port3dsMappedState dzIn;
    Port3dsInputState driftInput = {0, 0, 0, 23, 0};
    Port3dsMapInput(driftInput, &dzIn, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
    CHECK(dzIn.rightX == 0 && dzIn.rightY == 0);

    Port3dsMappedState edgeIn;
    Port3dsInputState edgeInput = {0, 0, 0, 24, 0};
    Port3dsMapInput(edgeInput, &edgeIn, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_LINEAR);
    CHECK(edgeIn.rightX > 0 && edgeIn.rightX < 25 && edgeIn.rightY == 0);

    Port3dsMappedState linOut, smoothOut, fineOut, smoothLowSens;
    Port3dsInputState midInput = {0, 0, 0, 87, 0};
    Port3dsMapInput(midInput, &linOut, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_LINEAR);
    Port3dsMapInput(midInput, &smoothOut, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
    Port3dsMapInput(midInput, &fineOut, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_FINE);
    CHECK(fineOut.rightX > 0 && fineOut.rightX < smoothOut.rightX && smoothOut.rightX < linOut.rightX);

    Port3dsSetCameraSensitivity(25, 25);
    Port3dsMapInput(midInput, &smoothLowSens, NULL, &padCStick, NULL, PORT_3DS_STICK_CURVE_SMOOTH);
    CHECK(smoothLowSens.rightX == smoothOut.rightX && smoothLowSens.rightY == smoothOut.rightY);

    // Expand ped and vehicle speed caps above unity without shrinking below.
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.1f, 0.25f), 0.1f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.1f, 0.5f), 0.1f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.1f, 1.0f), 0.1f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.1f, 1.5f), 0.15f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.1f, 2.0f), 0.2f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.05f, 0.25f), 0.05f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.05f, 0.5f), 0.05f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.05f, 1.0f), 0.05f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.05f, 1.5f), 0.075f));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(0.05f, 2.0f), 0.10f));

    // Expand vertical fDiffAlphaCap at 200% so fTargetAlpha cannot outrun Alpha.
    const float pedTimeStep = 1.6666667f;
    const float baseAlphaDiffCap = pedTimeStep * 0.1f;
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(baseAlphaDiffCap, 0.5f), baseAlphaDiffCap));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(baseAlphaDiffCap, 1.0f), baseAlphaDiffCap));
    CHECK(FloatNear(Port3dsScaleCameraSpeedCap(baseAlphaDiffCap, 2.0f), baseAlphaDiffCap * 2.0f));

    // Keep expanded cap during post-release EMA decay so vertical look decelerates smoothly.
    const float baseSpeedCap = 0.1f;
    const float scale200 = Port3dsCameraScaleForPercent(200);
    const float expandedCap = Port3dsScaleCameraSpeedCap(baseSpeedCap, scale200);
    const float emaKeep = 0.76f;
    float alphaSpeed = 0.19f;
    // Frame 1 after stick release: previous speed exceeds base cap, so EMA decays without snapping.
    float prevSpeed = alphaSpeed;
    bool decelerating = scale200 > 1.0f && (prevSpeed > baseSpeedCap || prevSpeed < -baseSpeedCap);
    CHECK(decelerating);
    float activeCap = decelerating ? expandedCap : baseSpeedCap;
    alphaSpeed = emaKeep * prevSpeed;
    if (alphaSpeed > activeCap)
        alphaSpeed = activeCap;
    CHECK(FloatNear(alphaSpeed, 0.1444f));
    CHECK(alphaSpeed > baseSpeedCap && alphaSpeed < prevSpeed);

    // Frame 2 after stick release: still above base cap, continues smooth EMA decay.
    prevSpeed = alphaSpeed;
    decelerating = scale200 > 1.0f && (prevSpeed > baseSpeedCap || prevSpeed < -baseSpeedCap);
    CHECK(decelerating);
    activeCap = decelerating ? expandedCap : baseSpeedCap;
    alphaSpeed = emaKeep * prevSpeed;
    if (alphaSpeed > activeCap)
        alphaSpeed = activeCap;
    CHECK(FloatNear(alphaSpeed, 0.109744f));

    // Frame 3 decays below base cap; subsequent frames return to the unexpanded cap.
    prevSpeed = alphaSpeed;
    alphaSpeed = emaKeep * prevSpeed;
    CHECK(alphaSpeed < baseSpeedCap);
    decelerating = scale200 > 1.0f && (alphaSpeed > baseSpeedCap || alphaSpeed < -baseSpeedCap);
    CHECK(!decelerating);

    Port3dsSetCameraSensitivity(PORT_3DS_CSTICK_SENS_DEFAULT, PORT_3DS_CSTICK_SENS_DEFAULT);
}

static void CheckLowriderDpadHydraulics()
{
    // Inactive mode leaves D-Pad buttons and C-Stick output untouched.
    {
        Port3dsInputState in = {};
        in.buttons = PORT3DS_BUTTON_DPAD_UP;
        in.cStickX = 100;
        Port3dsMappedState out;
        Port3dsMapInput(in, &out, NULL);
        const int origRightX = out.rightX;
        CHECK(!Port3dsApplyLowriderDpadHydraulics(&out, false));
        CHECK(out.buttons[12] == 0x80);
        CHECK(out.rightX == origRightX && out.rightY == 0);
    }

    // Active mode maps all 4 cardinals and 4 diagonals to exact full-scale axes.
    struct Case {
        unsigned buttons;
        int expectX;
        int expectY;
    };
    const Case cases[] = {
        {PORT3DS_BUTTON_DPAD_UP, 0, -2000},
        {PORT3DS_BUTTON_DPAD_DOWN, 0, 2000},
        {PORT3DS_BUTTON_DPAD_LEFT, -2000, 0},
        {PORT3DS_BUTTON_DPAD_RIGHT, 2000, 0},
        {PORT3DS_BUTTON_DPAD_UP | PORT3DS_BUTTON_DPAD_RIGHT, 2000, -2000},
        {PORT3DS_BUTTON_DPAD_UP | PORT3DS_BUTTON_DPAD_LEFT, -2000, -2000},
        {PORT3DS_BUTTON_DPAD_DOWN | PORT3DS_BUTTON_DPAD_RIGHT, 2000, 2000},
        {PORT3DS_BUTTON_DPAD_DOWN | PORT3DS_BUTTON_DPAD_LEFT, -2000, 2000},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        Port3dsInputState in = {};
        in.buttons = cases[i].buttons;
        in.cStickX = 60;
        in.cStickY = -40;
        Port3dsMappedState out;
        Port3dsMapInput(in, &out, NULL);
        CHECK(Port3dsApplyLowriderDpadHydraulics(&out, true));
        CHECK(out.rightX == cases[i].expectX && out.rightY == cases[i].expectY);
        CHECK(out.buttons[12] == 0 && out.buttons[13] == 0 && out.buttons[14] == 0 && out.buttons[15] == 0);
    }

    // Active mode with idle D-Pad preserves C-Stick hydraulics seamlessly.
    {
        Port3dsInputState in = {};
        in.cStickX = 120;
        in.cStickY = -90;
        Port3dsMappedState out;
        Port3dsMapInput(in, &out, NULL);
        const int origX = out.rightX;
        const int origY = out.rightY;
        CHECK(!Port3dsApplyLowriderDpadHydraulics(&out, true));
        CHECK(out.rightX == origX && out.rightY == origY);
    }

    // Select+D-Pad chords keep their actions without firing hydraulics or radio keys.
    {
        Port3dsChordState chord = {};
        Port3dsInputState in = {};
        in.buttons = PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_RIGHT;
        Port3dsMappedState out;
        Port3dsMapInput(in, &out, &chord);
        CHECK(!Port3dsApplyLowriderDpadHydraulics(&out, true));
        CHECK(out.actions == PORT3DS_ACTION_SCREEN_PAGE);
        CHECK(out.rightX == 0 && out.rightY == 0);
        CHECK(out.buttons[13] == 0);

        // Releasing Select while D-Pad Right stays held keeps hydraulics suppressed until release.
        in.buttons = PORT3DS_BUTTON_DPAD_RIGHT;
        Port3dsMapInput(in, &out, &chord);
        CHECK(!Port3dsApplyLowriderDpadHydraulics(&out, true));
        CHECK(out.rightX == 0 && out.rightY == 0);
    }

    // Opposite D-Pad directions cancel cleanly without leaking D-Pad buttons.
    {
        Port3dsInputState in = {};
        in.buttons = PORT3DS_BUTTON_DPAD_LEFT | PORT3DS_BUTTON_DPAD_RIGHT;
        Port3dsMappedState out;
        Port3dsMapInput(in, &out, NULL);
        CHECK(!Port3dsApplyLowriderDpadHydraulics(&out, true));
        CHECK(out.rightX == 0 && out.rightY == 0);
        CHECK(out.buttons[13] == 0 && out.buttons[15] == 0);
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
    CheckCStickConfigClamp();
    CheckCStickDeadzoneAndRamp();
    CheckCStickAngleAndSign();
    CheckCStickSensitivity();
    CheckCStickMapInputAndSpecialStick();
    CheckCameraSensitivity();
    CheckLowriderDpadHydraulics();
    return failures ? 1 : 0;
}
