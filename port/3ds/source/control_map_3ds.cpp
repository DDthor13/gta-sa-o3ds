#include "control_map_3ds.h"

#include <string.h>

#include "input_3ds.h"

namespace {

const char VERSION_PREFIX[] = "1:";
const unsigned char BUTTON_DOWN = 0x80;
// Virtual joypad button 12 is Start, which always pauses.
const int START_SLOT = 11;
const int CHORD_INPUTS = PORT3DS_MAP_SELECT_UP;
// Inputs that some menu page reads; L, R, Select and its chords do nothing there.
const unsigned MENU_INPUTS = 1u << PORT3DS_MAP_A | 1u << PORT3DS_MAP_B | 1u << PORT3DS_MAP_X | 1u << PORT3DS_MAP_Y |
                             1u << PORT3DS_MAP_ZL | 1u << PORT3DS_MAP_ZR | 1u << PORT3DS_MAP_DPAD_UP |
                             1u << PORT3DS_MAP_DPAD_RIGHT | 1u << PORT3DS_MAP_DPAD_DOWN | 1u << PORT3DS_MAP_DPAD_LEFT;

const Port3dsControlMap defaultMap = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16},
    {PORT3DS_SOURCE_CIRCLE_X, PORT3DS_SOURCE_CIRCLE_Y, PORT3DS_SOURCE_CSTICK_X, PORT3DS_SOURCE_CSTICK_Y},
    {0, 0, 0, 0},
};

const unsigned char swappedSticks[PORT3DS_AXES] = {
    PORT3DS_SOURCE_CSTICK_X,
    PORT3DS_SOURCE_CSTICK_Y,
    PORT3DS_SOURCE_CIRCLE_X,
    PORT3DS_SOURCE_CIRCLE_Y,
};

const Port3dsFunctionInfo functions[PORT3DS_MAP_INPUTS] = {
    {"FIRE", "Fire", "Fire vehicle weapon"},
    {"SPRINT / ACCELERATE", "Sprint, sniper zoom out", "Accelerate"},
    {"JUMP / BRAKE", "Jump, sniper zoom in", "Brake, reverse"},
    {"ENTER / EXIT", "Enter vehicle", "Exit vehicle"},
    {"PREV WEAPON / LOOK LEFT", "Previous weapon or target", "Look left"},
    {"NEXT WEAPON / LOOK RIGHT", "Next weapon or target", "Look right"},
    {"ALT FIRE / PHONE", "Alternate fire, answer phone, centre camera", "Alternate fire"},
    {"AIM / HANDBRAKE", "Aim, lock target", "Handbrake"},
    {"CAMERA VIEW", "Change camera distance", "Change camera view"},
    {"CROUCH / HORN", "Crouch", "Horn"},
    {"LOOK BACK / SUB-MISSION", "Look behind", "Sub-mission, landing gear"},
    {"GROUP FWD / NEXT RADIO", "Group forward", "Next radio station"},
    {"YES / TRIP SKIP", "Conversation yes", "Conversation yes, trip skip"},
    {"GROUP BACK / PREV RADIO", "Group back", "Previous radio station"},
    {"NO", "Conversation no", "Conversation no"},
    {"WALK", "Walk", "None"},
    {"SKIP USER TRACK", "None", "Skip user radio track"},
};

bool IsPermutation(const unsigned char *values, int count)
{
    unsigned seen = 0;
    for (int i = 0; i < count; i++) {
        if (values[i] >= count || (seen & (1u << values[i])))
            return false;
        seen |= 1u << values[i];
    }
    return true;
}

int Exchange(unsigned char *values, int count, int target, int value)
{
    if (target < 0 || target >= count || value < 0 || value >= count || values[target] == value)
        return -1;
    int holder = 0;
    while (holder < count && values[holder] != value)
        holder++;
    if (holder == count)
        return -1;
    values[holder] = values[target];
    values[target] = (unsigned char)value;
    return holder;
}

int ButtonSlot(int input)
{
    return input < START_SLOT ? input : input + 1;
}

unsigned ChordAction(int input)
{
    return input == PORT3DS_MAP_SELECT_UP ? PORT3DS_ACTION_WALK : PORT3DS_ACTION_RADIO_TRACK_SKIP;
}

}  // namespace

const Port3dsControlMap &Port3dsDefaultControlMap()
{
    return defaultMap;
}

bool Port3dsControlMapValid(const Port3dsControlMap &map)
{
    if (!IsPermutation(map.buttons, PORT3DS_MAP_INPUTS) || !IsPermutation(map.axes, PORT3DS_AXES))
        return false;
    for (int i = 0; i < PORT3DS_AXES; i++)
        if (map.inverted[i] > 1)
            return false;
    return true;
}

int Port3dsAssignButton(Port3dsControlMap *map, int function, int input)
{
    return Exchange(map->buttons, PORT3DS_MAP_INPUTS, function, input);
}

int Port3dsAssignAxis(Port3dsControlMap *map, int axis, int source)
{
    return Exchange(map->axes, PORT3DS_AXES, axis, source);
}

void Port3dsCycleAxis(Port3dsAxisCycle *cycle, Port3dsControlMap *map, int axis, int step)
{
    if (axis < 0 || axis >= PORT3DS_AXES)
        return;
    if (!cycle->started || cycle->axis != axis || memcmp(cycle->last, map->axes, sizeof(cycle->last)) != 0) {
        cycle->started = true;
        cycle->axis = axis;
        memcpy(cycle->base, map->axes, sizeof(cycle->base));
    }
    const int source = (map->axes[axis] + (step < 0 ? PORT3DS_AXES - 1 : 1)) % PORT3DS_AXES;
    memcpy(map->axes, cycle->base, sizeof(map->axes));
    Port3dsAssignAxis(map, axis, source);
    memcpy(cycle->last, map->axes, sizeof(cycle->last));
}

void Port3dsResetButtons(Port3dsControlMap *map)
{
    memcpy(map->buttons, defaultMap.buttons, sizeof(map->buttons));
}

void Port3dsResetSticks(Port3dsControlMap *map)
{
    memcpy(map->axes, defaultMap.axes, sizeof(map->axes));
    memcpy(map->inverted, defaultMap.inverted, sizeof(map->inverted));
}

void Port3dsSetStickPreset(Port3dsControlMap *map, int preset)
{
    if (preset == PORT3DS_STICKS_DEFAULT)
        memcpy(map->axes, defaultMap.axes, sizeof(map->axes));
    else if (preset == PORT3DS_STICKS_SWAPPED)
        memcpy(map->axes, swappedSticks, sizeof(map->axes));
}

int Port3dsGetStickPreset(const Port3dsControlMap &map)
{
    if (memcmp(map.axes, defaultMap.axes, sizeof(map.axes)) == 0)
        return PORT3DS_STICKS_DEFAULT;
    if (memcmp(map.axes, swappedSticks, sizeof(map.axes)) == 0)
        return PORT3DS_STICKS_SWAPPED;
    return PORT3DS_STICKS_CUSTOM;
}

void Port3dsImportStickInversions(Port3dsControlMap *map, const bool flags[6])
{
    for (int stick = 0; stick < 2; stick++) {
        const int x = stick * 2;
        const int y = x + 1;
        // A stick swap sent its X axis to the game's Y axis and back.
        const bool swap = flags[4 + stick];
        map->axes[x] = (unsigned char)(swap ? y : x);
        map->axes[y] = (unsigned char)(swap ? x : y);
        map->inverted[x] = flags[map->axes[x]] ? 1 : 0;
        map->inverted[y] = flags[map->axes[y]] ? 1 : 0;
    }
}

bool Port3dsEncodeControlMap(const Port3dsControlMap &map, char *text, size_t size)
{
    if (size < (size_t)PORT3DS_CONTROL_MAP_TEXT || !Port3dsControlMapValid(map))
        return false;
    char *out = text;
    memcpy(out, VERSION_PREFIX, 2);
    out += 2;
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++)
        *out++ = (char)('A' + map.buttons[i]);
    *out++ = ':';
    for (int i = 0; i < PORT3DS_AXES; i++)
        *out++ = (char)('0' + map.axes[i]);
    *out++ = ':';
    for (int i = 0; i < PORT3DS_AXES; i++)
        *out++ = (char)('0' + map.inverted[i]);
    *out = '\0';
    return true;
}

bool Port3dsDecodeControlMap(const char *text, Port3dsControlMap *map)
{
    *map = defaultMap;
    if (!text || strlen(text) != (size_t)(PORT3DS_CONTROL_MAP_TEXT - 1) || strncmp(text, VERSION_PREFIX, 2) != 0)
        return false;
    Port3dsControlMap read;
    const char *in = text + 2;
    // Out-of-range characters wrap to large values that validation rejects.
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++)
        read.buttons[i] = (unsigned char)(*in++ - 'A');
    if (*in++ != ':')
        return false;
    for (int i = 0; i < PORT3DS_AXES; i++)
        read.axes[i] = (unsigned char)(*in++ - '0');
    if (*in++ != ':')
        return false;
    for (int i = 0; i < PORT3DS_AXES; i++)
        read.inverted[i] = (unsigned char)(*in++ - '0');
    if (!Port3dsControlMapValid(read))
        return false;
    *map = read;
    return true;
}

const char *Port3dsMapInputName(int input)
{
    if (input < 0 || input >= PORT3DS_MAP_INPUTS)
        return "";
    if (input < CHORD_INPUTS)
        return Port3dsJoyButtonName(ButtonSlot(input) + 1);
    return input == PORT3DS_MAP_SELECT_UP ? "Select+D-Pad Up" : "Select+D-Pad Down";
}

const Port3dsFunctionInfo &Port3dsMapFunctionInfo(int function)
{
    return functions[function >= 0 && function < PORT3DS_MAP_INPUTS ? function : 0];
}

const char *Port3dsJoyButtonInputName(const Port3dsControlMap &map, int joyButton)
{
    const int slot = joyButton - 1;
    if (slot < 0 || slot == START_SLOT || slot > ButtonSlot(CHORD_INPUTS - 1))
        return Port3dsJoyButtonName(joyButton);
    return Port3dsMapInputName(map.buttons[slot < START_SLOT ? slot : slot - 1]);
}

const char *Port3dsAxisSourceName(int source)
{
    static const char *const names[PORT3DS_AXES] = {"CIRCLE PAD X", "CIRCLE PAD Y", "C-STICK X", "C-STICK Y"};
    return source >= 0 && source < PORT3DS_AXES ? names[source] : "";
}

const char *Port3dsAxisDirectionName(const Port3dsControlMap &map, int axis, bool positive)
{
    static const char *const names[PORT3DS_AXES][2] = {
        {"Circle Pad Left", "Circle Pad Right"},
        {"Circle Pad Up", "Circle Pad Down"},
        {"C-Stick Left", "C-Stick Right"},
        {"C-Stick Up", "C-Stick Down"},
    };
    if (axis < 0 || axis >= PORT3DS_AXES)
        return "";
    const bool physical = map.inverted[axis] ? !positive : positive;
    return names[map.axes[axis]][physical ? 1 : 0];
}

unsigned Port3dsHeldMapInputs(const Port3dsMappedState &state)
{
    unsigned held = 0;
    for (int i = 0; i < CHORD_INPUTS; i++)
        if (state.buttons[ButtonSlot(i)])
            held |= 1u << i;
    for (int i = CHORD_INPUTS; i < PORT3DS_MAP_INPUTS; i++)
        if (state.actions & ChordAction(i))
            held |= 1u << i;
    return held;
}

void Port3dsRemapButtons(const Port3dsControlMap &map, bool inMenu, Port3dsRemapState *remap,
                         Port3dsMappedState *state)
{
    const unsigned held = Port3dsHeldMapInputs(*state);
    const unsigned pressed = held & ~remap->held;
    remap->held = held;
    if (!remap->started) {
        remap->started = true;
        memcpy(remap->buttons, map.buttons, sizeof(remap->buttons));
    }
    if (inMenu && !remap->inMenu)
        remap->carried = held;
    else if (inMenu)
        remap->menuPressed |= pressed & MENU_INPUTS;
    remap->carried &= held;
    remap->menuPressed &= held;

    remap->resumed = 0;
    if (!inMenu) {
        // A press made in the menu was never used under the old assignment.
        const unsigned used = remap->inMenu ? remap->carried : held;
        for (int i = 0; i < PORT3DS_MAP_INPUTS; i++)
            if (remap->buttons[i] != map.buttons[i])
                remap->suppressed |= used & (1u << map.buttons[i]);
        memcpy(remap->buttons, map.buttons, sizeof(remap->buttons));
        remap->suppressed |= remap->menuPressed;
        remap->resumed = remap->carried & ~remap->suppressed;
        remap->carried = 0;
        remap->menuPressed = 0;
    }
    remap->inMenu = inMenu;
    remap->suppressed &= held;
    Port3dsMapHeldInputs(map, held & ~remap->suppressed & ~remap->carried, state);
}

void Port3dsMapHeldInputs(const Port3dsControlMap &map, unsigned held, Port3dsMappedState *state)
{
    for (int i = 0; i < CHORD_INPUTS; i++)
        state->buttons[ButtonSlot(i)] = held & (1u << map.buttons[i]) ? BUTTON_DOWN : 0;
    for (int i = CHORD_INPUTS; i < PORT3DS_MAP_INPUTS; i++) {
        state->actions &= ~ChordAction(i);
        if (held & (1u << map.buttons[i]))
            state->actions |= ChordAction(i);
    }
}

void Port3dsCaptureBegin(Port3dsCaptureState *capture)
{
    capture->active = true;
    capture->released = false;
    capture->result = PORT3DS_CAPTURE_WAITING;
}

void Port3dsCaptureCancel(Port3dsCaptureState *capture)
{
    capture->active = false;
    capture->released = false;
    capture->result = PORT3DS_CAPTURE_IDLE;
}

void Port3dsCaptureFeed(Port3dsCaptureState *capture, unsigned held, bool startHeld)
{
    if (!capture->active || capture->result != PORT3DS_CAPTURE_WAITING)
        return;
    if (!capture->released) {
        capture->released = held == 0 && !startHeld;
        return;
    }
    if (startHeld) {
        capture->result = PORT3DS_CAPTURE_CANCELLED;
        return;
    }
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++) {
        if (held & (1u << i)) {
            capture->result = i;
            return;
        }
    }
}

int Port3dsCaptureTake(Port3dsCaptureState *capture)
{
    if (!capture->active)
        return PORT3DS_CAPTURE_IDLE;
    const int result = capture->result;
    if (result != PORT3DS_CAPTURE_WAITING)
        Port3dsCaptureCancel(capture);
    return result;
}
