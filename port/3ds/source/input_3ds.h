#ifndef GTASA_INPUT_3DS_H
#define GTASA_INPUT_3DS_H

#include <stddef.h>
#include <stdint.h>

struct Port3dsControlMap;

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
    // Lower-screen diagnostic actions triggered by Select chords rather than game inputs.
    PORT3DS_ACTION_SCREEN_PAGE = 1u << 3,
    PORT3DS_ACTION_SCREEN_LOG = 1u << 4,
};

// Sensitivity, deadzone, and response curve bounds for Circle Pad and C-Stick tuning.
const int PORT_3DS_CSTICK_SENS_MIN = 25;
const int PORT_3DS_CSTICK_SENS_MAX = 200;
const int PORT_3DS_CSTICK_SENS_DEFAULT = 100;
const int PORT_3DS_CSTICK_SENS_STEP = 5;

const int PORT_3DS_CPAD_SENS_MIN = 25;
const int PORT_3DS_CPAD_SENS_MAX = 200;
const int PORT_3DS_CPAD_SENS_DEFAULT = 100;
const int PORT_3DS_CPAD_SENS_STEP = 5;
const int PORT_3DS_CPAD_DEADZONE_DEFAULT = 12;

const int PORT_3DS_CSTICK_DEADZONE_MIN = 5;
const int PORT_3DS_CSTICK_DEADZONE_MAX = 40;
const int PORT_3DS_CSTICK_DEADZONE_DEFAULT = 15;
const int PORT_3DS_CSTICK_DEADZONE_STEP = 5;

enum Port3dsStickCurve
{
    PORT_3DS_STICK_CURVE_LINEAR = 0,
    PORT_3DS_STICK_CURVE_SMOOTH = 1,
    PORT_3DS_STICK_CURVE_FINE = 2,
    PORT_3DS_STICK_CURVE_COUNT = 3,
    PORT_3DS_STICK_CURVE_DEFAULT = PORT_3DS_STICK_CURVE_SMOOTH,
};

struct Port3dsCStickConfig
{
    int sensitivityPct;
    int deadzonePct;
};

struct Port3dsStickConfig
{
    int sensitivityPct;
    int deadzonePct;
    int curveMode;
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

// Tracks Select chord state to suppress standalone Select while a chord is active.
struct Port3dsChordState
{
    bool selectHeld;
    bool selectChordUsed;
    unsigned suppressedPartners;
    // Partner buttons down last frame, and those of them down before Select.
    unsigned partnersHeld;
    unsigned heldBeforeSelect;
};

int Port3dsClampCStickSensitivity(int pct);
int Port3dsClampCirclePadSensitivity(int pct);
int Port3dsClampCStickDeadzone(int pct);
int Port3dsClampStickCurve(int mode);
// Scale a continuous [-128, 128] stick axis smoothly into camera look output range.
int16_t Port3dsScaleLookAxis(int16_t stick, int16_t maxOutput);
// Store and query the camera rotation scale of each axis, set from the stick driving it.
void Port3dsSetCameraSensitivity(int horizontalPct, int verticalPct);
float Port3dsCameraScaleForPercent(int pct);
float Port3dsCameraScaleX();
float Port3dsCameraScaleY();
float Port3dsScaleCameraSpeedCap(float baseCap, float scale);
// Map raw stick axes with radial deadzone, response curve, and sensitivity into pad range.
void Port3dsMapStick(int16_t rawX, int16_t rawY, const Port3dsStickConfig &cfg, int32_t *outX, int32_t *outY);
// Map raw C-Stick axes with radial deadzone and sensitivity scaling into pad range.
void Port3dsMapCStick(int16_t rawX, int16_t rawY, const Port3dsCStickConfig &cfg, int32_t *outX, int32_t *outY);
void Port3dsMapInput(const Port3dsInputState &input, Port3dsMappedState *output, Port3dsChordState *chord,
                     const Port3dsCStickConfig *cstick = NULL, const Port3dsStickConfig *circlePad = NULL,
                     int cstickCurveMode = PORT_3DS_STICK_CURVE_LINEAR);
// Replace all four axes with the stick axes the control map assigns to them.
// - deadzone, curve, and sensitivity belong to the physical stick
// - sensitivity shapes movement, while camera axes stay full-range
void Port3dsRouteSticks(const Port3dsInputState &input, const Port3dsControlMap &map,
                        const Port3dsStickConfig &circlePad, const Port3dsStickConfig &cstick,
                        Port3dsMappedState *output);
// Overlay standalone 8-way D-Pad directions onto right stick during Lowrider Challenge.
bool Port3dsApplyLowriderDpadHydraulics(Port3dsMappedState *output, bool active);
const char *Port3dsJoyButtonName(int joyButton);

#endif
