#ifndef GTASA_3DS_CONTROL_MAP_H
#define GTASA_3DS_CONTROL_MAP_H

#include <stddef.h>

struct Port3dsMappedState;

// Remappable physical inputs; each value also names the function it drives by default.
enum Port3dsMapInputId
{
    PORT3DS_MAP_B,
    PORT3DS_MAP_A,
    PORT3DS_MAP_X,
    PORT3DS_MAP_Y,
    PORT3DS_MAP_ZL,
    PORT3DS_MAP_ZR,
    PORT3DS_MAP_L,
    PORT3DS_MAP_R,
    PORT3DS_MAP_SELECT,
    PORT3DS_MAP_SELECT_L,
    PORT3DS_MAP_SELECT_R,
    PORT3DS_MAP_DPAD_UP,
    PORT3DS_MAP_DPAD_RIGHT,
    PORT3DS_MAP_DPAD_DOWN,
    PORT3DS_MAP_DPAD_LEFT,
    PORT3DS_MAP_SELECT_UP,
    PORT3DS_MAP_SELECT_DOWN,
    PORT3DS_MAP_INPUTS,
};

enum Port3dsGameAxis
{
    PORT3DS_AXIS_MOVE_X,
    PORT3DS_AXIS_MOVE_Y,
    PORT3DS_AXIS_CAMERA_X,
    PORT3DS_AXIS_CAMERA_Y,
    PORT3DS_AXES,
};

// Whole stick axes; each value also names the game axis it drives by default.
enum Port3dsAxisSource
{
    PORT3DS_SOURCE_CIRCLE_X,
    PORT3DS_SOURCE_CIRCLE_Y,
    PORT3DS_SOURCE_CSTICK_X,
    PORT3DS_SOURCE_CSTICK_Y,
};

enum Port3dsStickPreset
{
    PORT3DS_STICKS_DEFAULT,
    PORT3DS_STICKS_SWAPPED,
    PORT3DS_STICKS_CUSTOM,
};

// Encoded text is "1:" plus input letters, source digits, and inversion digits.
const int PORT3DS_CONTROL_MAP_TEXT = 2 + PORT3DS_MAP_INPUTS + 1 + PORT3DS_AXES + 1 + PORT3DS_AXES + 1;

// Both tables are permutations, so every function and axis keeps one source.
struct Port3dsControlMap
{
    unsigned char buttons[PORT3DS_MAP_INPUTS];
    unsigned char axes[PORT3DS_AXES];
    unsigned char inverted[PORT3DS_AXES];
};

struct Port3dsFunctionInfo
{
    const char *label;
    const char *onFoot;
    const char *inVehicle;
};

const Port3dsControlMap &Port3dsDefaultControlMap();
bool Port3dsControlMapValid(const Port3dsControlMap &map);

// Assign an input to a function; its previous function takes the released input.
// Returns the function that was exchanged, or -1 when nothing changed.
int Port3dsAssignButton(Port3dsControlMap *map, int function, int input);
// Assign a whole stick axis; the axis that held it takes the released source.
int Port3dsAssignAxis(Port3dsControlMap *map, int axis, int source);

// Steps an axis through the sources relative to the map it started from.
// A full turn therefore restores every other axis to its first source.
struct Port3dsAxisCycle
{
    bool started;
    int axis;
    unsigned char base[PORT3DS_AXES];
    unsigned char last[PORT3DS_AXES];
};

void Port3dsCycleAxis(Port3dsAxisCycle *cycle, Port3dsControlMap *map, int axis, int step);

void Port3dsResetButtons(Port3dsControlMap *map);
void Port3dsResetSticks(Port3dsControlMap *map);
// Apply a whole-stick preset while keeping each game axis inversion.
void Port3dsSetStickPreset(Port3dsControlMap *map, int preset);
int Port3dsGetStickPreset(const Port3dsControlMap &map);
// Import separate per-stick inversion flags ordered left X, left Y, right X, right Y, left swap, right swap.
void Port3dsImportStickInversions(Port3dsControlMap *map, const bool flags[6]);

bool Port3dsEncodeControlMap(const Port3dsControlMap &map, char *text, size_t size);
// Leaves the map at defaults and returns false on any malformed text.
bool Port3dsDecodeControlMap(const char *text, Port3dsControlMap *map);

const char *Port3dsMapInputName(int input);
const Port3dsFunctionInfo &Port3dsMapFunctionInfo(int function);
// Name the input that drives a virtual joypad button numbered from 1 to 16.
const char *Port3dsJoyButtonInputName(const Port3dsControlMap &map, int joyButton);
const char *Port3dsAxisSourceName(int source);
// Name the physical stick direction that moves a game axis right or down.
const char *Port3dsAxisDirectionName(const Port3dsControlMap &map, int axis, bool positive);

// Bit mask of remappable inputs held in a state that is not remapped yet.
unsigned Port3dsHeldMapInputs(const Port3dsMappedState &state);

// Keeps each press on the side of the menu it began on; the masks hold physical inputs.
struct Port3dsRemapState
{
    bool started;
    bool inMenu;
    // Assignment last used in play, because menus always use the default layout.
    unsigned char buttons[PORT3DS_MAP_INPUTS];
    unsigned held;
    // Down since before the menu opened: nothing in the menu, working again in play.
    unsigned carried;
    // Pressed in the menu on a button that menus use: held back in play.
    unsigned menuPressed;
    // Does nothing on either side until the button is released.
    unsigned suppressed;
    // Carried inputs that work again on this first frame of play, otherwise zero.
    unsigned resumed;
};

void Port3dsRemapButtons(const Port3dsControlMap &map, bool inMenu, Port3dsRemapState *remap,
                         Port3dsMappedState *state);

// Replace a state's remappable inputs by the functions of the given physical inputs.
void Port3dsMapHeldInputs(const Port3dsControlMap &map, unsigned held, Port3dsMappedState *state);

enum Port3dsCaptureResult
{
    PORT3DS_CAPTURE_IDLE = -3,
    PORT3DS_CAPTURE_WAITING = -2,
    PORT3DS_CAPTURE_CANCELLED = -1,
};

// Waits for all inputs to be released, then takes the next one pressed.
struct Port3dsCaptureState
{
    bool active;
    bool released;
    int result;
};

void Port3dsCaptureBegin(Port3dsCaptureState *capture);
void Port3dsCaptureCancel(Port3dsCaptureState *capture);
void Port3dsCaptureFeed(Port3dsCaptureState *capture, unsigned held, bool startHeld);
// Returns an input id once, or one of the capture result values.
int Port3dsCaptureTake(Port3dsCaptureState *capture);

// The stored gameplay map and its button capture, owned by the frontend.
const Port3dsControlMap &PortControlMap();
void PortSetControlMap(const Port3dsControlMap &map);
void PortControlCaptureFeed(unsigned held, bool startHeld);

#endif
