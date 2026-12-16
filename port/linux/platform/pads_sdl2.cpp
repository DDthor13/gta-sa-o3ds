// The pads on SDL2's game controller API (pads.h), for the Linux and macOS ports and the Windows exes alike (#4427,
// pad1: the Windows exes read their pads here too since the user's decision of 2026-12-11).
//
// Each pad is shaped as the DirectInput pad PC's defaults are written for: a PlayStation 2 pad on a USB adapter, as
// ControllerConfig.cpp's UpdateJoyInConfigMenus_ButtonDown names its buttons. A game controller SDL has a mapping for
// (an Xbox pad through XInput, a DualShock 4 or DualSense, a Switch Pro or Joy-Con pair, and the thousands of pads in
// SDL's database or the player's gamecontrollerdb.txt) gives:
// - the left stick as X and Y, the right stick as Z and Rz, the pair osw.cpp's CapturePad reads for it;
// - its buttons by their place on the pad (SDL's A, B, X, Y are the bottom, right, left and top face buttons), so
//   PC's default bindings and the menus' button names land where a PlayStation 2 pad has them;
// - each trigger as a button of its own (L2, R2) past 0.3 of its travel. Through DirectInput an XInput pad's triggers
//   are one shared Z axis, which pulled together cancel out, and PC reads neither.
// Any other game device SDL knows by type (a wheel, a flight or arcade stick, a throttle; #4644) comes with SDL's own
// axis and button numbers and its first hat, as DirectInput numbers a joystick's. A keyboard's or mouse's HID control
// interface, which SDL lists as a joystick of unknown type, isn't offered.
//
// The ports' window layer (window_sdl2.cpp) starts SDL and passes its hot-plug events here. The Windows exes keep
// their Win32 window, keyboard and DirectInput mouse: PortPadsStart loads SDL2.dll (delay-loaded) and starts only
// SDL's game controller subsystem, with SDL's joystick thread so its device notifications don't go through the game's
// message loop, and PortPadsPump takes SDL's events once a frame.
#ifdef _WIN32
#include <windows.h>
#endif
#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "pads.h"

#ifdef _WIN32
// osw.cpp's: the user folder ("GTA San Andreas User Files"), where sa.ini is
char *InitUserDirectories();
#else
#include "platform.h"
#endif

const char *const portJoystickTypeNames[] = {"unknown",  "gamecontroller", "wheel",   "arcadestick", "flightstick",
                                             "dancepad", "guitar",         "drumkit", "arcadepad",   "throttle"};
const int portJoystickTypeCount = sizeof(portJoystickTypeNames) / sizeof(portJoystickTypeNames[0]);

namespace {

bool virtualOnly;  // $GTASA_PORT_TEST_PAD's runs: SDL's virtual joysticks only

const char *JoystickTypeName(SDL_JoystickType type)
{
    return type >= 0 && type < portJoystickTypeCount ? portJoystickTypeNames[type] : "?";
}

struct Pad
{
    SDL_Joystick *joystick;
    SDL_GameController *controller;  // or NULL: a joystick SDL has no mapping for
    SDL_JoystickID id;
    bool rumbled, rumbleFailed;  // for the log: its first shake, its first failed one
};

std::vector<Pad> pads;

void ClosePads()
{
    for (size_t i = 0; i < pads.size(); i++) {
        if (pads[i].controller)
            SDL_GameControllerClose(pads[i].controller);
        else
            SDL_JoystickClose(pads[i].joystick);
    }
    pads.clear();
}

// a game controller's buttons as DirectInput numbers a PlayStation 2 pad's on a USB adapter, from 0: what PC's
// InitDefaultControlConfigJoyPad and the menus' button names are written for (1 circle, 2 cross, 3 square, 4 triangle,
// 5 L2, 6 R2, 7 L1, 8 R1, 9 select, 10 L3, 11 R3, 12 start, 13-16 the d-pad's up, right, down and left)
const SDL_GameControllerButton controllerButtons[] = {
    SDL_CONTROLLER_BUTTON_B,         SDL_CONTROLLER_BUTTON_A,          SDL_CONTROLLER_BUTTON_X,
    SDL_CONTROLLER_BUTTON_Y,         SDL_CONTROLLER_BUTTON_INVALID,    SDL_CONTROLLER_BUTTON_INVALID,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
    SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_DPAD_UP,   SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT,
};
const int NUM_CONTROLLER_BUTTONS = sizeof(controllerButtons) / sizeof(controllerButtons[0]);

// the triggers are buttons 5 and 6 (L2, R2) past CapturePad's 0.3 of their travel
const int TRIGGER_PRESSED = 32767 * 3 / 10;

// Whether SDL's joystick at a device index is one DirectInput's DI8DEVCLASS_GAMECTRL would give (#4644): a game
// controller SDL has a mapping for, or a joystick of a game device's type (a gamepad, wheel, flight or arcade stick,
// throttle, dance pad, guitar, drum kit). SDL lists every input device with joystick-like controls, so a keyboard's or
// mouse's HID "System Control"/"Consumer Control" interface shows up as a joystick of unknown type: it isn't offered.
// With the test pads only virtual devices are (no real device is opened). Else why it isn't, for the log.
const char *NotAGameController(int index)
{
    if (virtualOnly && !SDL_JoystickIsVirtual(index))
        return "not a virtual pad ($GTASA_PORT_TEST_PAD)";
    if (SDL_IsGameController(index))
        return NULL;
    if (SDL_JoystickGetDeviceType(index) != SDL_JOYSTICK_TYPE_UNKNOWN)
        return NULL;
    return "not a game controller and of unknown type (a keyboard's or mouse's control interface?)";
}

bool IsPad(SDL_JoystickID id)
{
    for (size_t i = 0; i < pads.size(); i++) {
        if (pads[i].id == id)
            return true;
    }
    return false;
}

// the folder gamecontrollerdb.txt is read from: the ports' user folder, or the Windows exes' "GTA San Andreas User
// Files", where sa.ini and the saves are
std::string UserFolder()
{
#ifdef _WIN32
    const char *folder = InitUserDirectories();
#else
    const char *folder = PortUserDirectory();
#endif
    return folder ? folder : ".";
}

// A player's own game controller mappings (#5547): `gamecontrollerdb.txt` in the user folder, in SDL's format (one
// "GUID,name,a:b0,b:b1,...,platform:Linux," line a pad, as SDL's community database and its mapping tools write
// them), read once, at the first enumeration. A pad SDL doesn't know (a Bluetooth phone pad, a cheap clone) is then
// a game controller, and one SDL knows with a button in the wrong place (Start as Back) is put right: a line for a GUID
// SDL knows replaces SDL's. SDL's own $SDL_GAMECONTROLLERCONFIG and $SDL_GAMECONTROLLERCONFIG_FILE still work too.
// SDL takes only the lines of the platform it runs on ("platform:Windows" on Windows)
void LoadUserMappings()
{
    static bool read;
    if (read)
        return;
    read = true;
    std::string path = UserFolder() + "/gamecontrollerdb.txt";
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return;
    fclose(file);
    int added = SDL_GameControllerAddMappingsFromFile(path.c_str());
    if (added < 0)
        fprintf(stderr, "SDL2: %s: %s\n", path.c_str(), SDL_GetError());
    else
        fprintf(stderr, "SDL2: game controller mappings read from %s (%d new)\n", path.c_str(), added);
}

// A joystick's GUID as SDL's mappings name it (32 hex digits)
std::string GuidText(SDL_JoystickGUID guid)
{
    char text[33];
    SDL_JoystickGetGUIDString(guid, text, sizeof(text));
    return text;
}

bool Trace() { return getenv("GTASA_PORT_TRACE") != NULL; }

}  // namespace

void PortPadsSetVirtualOnly(bool only) { virtualOnly = only; }

void PortPadsClose() { ClosePads(); }

bool PortPadsHotplugEvent(const SDL_Event *event)
{
    switch (event->type) {
    // hot-plug (#4641): a pad offered to the game was unplugged, or a game controller that isn't one yet was plugged
    // in (SDL also sends these for the devices there at start, which are pads already)
    case SDL_JOYDEVICEADDED:
        if (NotAGameController(event->jdevice.which) ||
            IsPad(SDL_JoystickGetDeviceInstanceID(event->jdevice.which))) {
            if (Trace())
                fprintf(stderr, "SDL2: joystick %s plugged in, not a new pad\n",
                        SDL_JoystickNameForIndex(event->jdevice.which));
            return false;
        }
        fprintf(stderr, "SDL2: %s plugged in\n", SDL_JoystickNameForIndex(event->jdevice.which));
        return true;
    case SDL_JOYDEVICEREMOVED:
        if (!IsPad(event->jdevice.which))
            return false;
        fprintf(stderr, "SDL2: a pad was unplugged\n");
        return true;
    default:
        return false;
    }
}

int PortPadEnumerate()
{
    if (!PortPadsActive())
        return 0;
    ClosePads();
    LoadUserMappings();
    int total = SDL_NumJoysticks();
    for (int i = 0; i < total; i++) {
        if (const char *why = NotAGameController(i)) {
            fprintf(stderr, "SDL2: skipped joystick %d, %s (%04x:%04x, type %s, GUID %s): %s\n", i,
                    SDL_JoystickNameForIndex(i), SDL_JoystickGetDeviceVendor(i), SDL_JoystickGetDeviceProduct(i),
                    JoystickTypeName(SDL_JoystickGetDeviceType(i)), GuidText(SDL_JoystickGetDeviceGUID(i)).c_str(),
                    why);
            continue;
        }
        Pad pad;
        pad.controller = SDL_IsGameController(i) ? SDL_GameControllerOpen(i) : NULL;
        pad.joystick = pad.controller ? SDL_GameControllerGetJoystick(pad.controller) : SDL_JoystickOpen(i);
        if (!pad.joystick) {
            fprintf(stderr, "SDL2: pad %d: %s\n", i, SDL_GetError());
            continue;
        }
        pad.id = SDL_JoystickInstanceID(pad.joystick);
        pad.rumbled = pad.rumbleFailed = false;
        pads.push_back(pad);
        // the name, GUID and mapping, so a player can report a pad or write a mapping for it (#5547): SDL's mapping
        // as it reads it (GUID, name, then SDL's buttons on the device's: "start:b9"), or none
        char *mapping = pad.controller ? SDL_GameControllerMapping(pad.controller) : NULL;
        fprintf(stderr, "SDL2: pad %d: %s (%04x:%04x, type %s, GUID %s), %s%s\n", (int)pads.size() - 1,
                SDL_JoystickName(pad.joystick), SDL_JoystickGetVendor(pad.joystick),
                SDL_JoystickGetProduct(pad.joystick), JoystickTypeName(SDL_JoystickGetType(pad.joystick)),
                GuidText(SDL_JoystickGetGUID(pad.joystick)).c_str(),
                pad.controller ? "a game controller, mapping " : "a joystick with no game controller mapping (its "
                                                                 "buttons as SDL numbers them)",
                mapping ? mapping : "");
        SDL_free(mapping);
    }
    return (int)pads.size();
}

bool PortPadGetInfo(int index, PortPadInfo *info)
{
    if (index < 0 || index >= (int)pads.size())
        return false;
    const Pad &pad = pads[index];
    memset(info, 0, sizeof(*info));
    const char *name = SDL_JoystickName(pad.joystick);
    snprintf(info->name, sizeof(info->name), "%s", name ? name : "Joystick");
    info->vendor = SDL_JoystickGetVendor(pad.joystick);
    info->product = SDL_JoystickGetProduct(pad.joystick);
    if (pad.controller) {
        // the sticks as the adapter's X, Y (left) and Z, Rz (right): the pair osw.cpp's CapturePad reads for the
        // right stick
        info->axes = 1u << PORT_PAD_AXIS_X | 1u << PORT_PAD_AXIS_Y | 1u << PORT_PAD_AXIS_Z | 1u << PORT_PAD_AXIS_RZ;
        info->buttons = NUM_CONTROLLER_BUTTONS;
        info->povs = 0;
        info->gameController = true;
    } else {
        int axes = SDL_JoystickNumAxes(pad.joystick);
        for (int i = 0; i < axes && i < PORT_PAD_AXES; i++)
            info->axes |= 1u << i;
        info->buttons = SDL_JoystickNumButtons(pad.joystick);
        if (info->buttons > PORT_PAD_BUTTONS)
            info->buttons = PORT_PAD_BUTTONS;
        info->povs = SDL_JoystickNumHats(pad.joystick) > 0 ? 1 : 0;
    }
    return true;
}

bool PortPadGetState(int index, PortPadState *state)
{
    memset(state, 0, sizeof(*state));
    state->pov = 0xffffffffu;
    if (index < 0 || index >= (int)pads.size() || !SDL_JoystickGetAttached(pads[index].joystick))
        return false;
    const Pad &pad = pads[index];
    if (pad.controller) {
        SDL_GameController *c = pad.controller;
        state->axes[PORT_PAD_AXIS_X] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTX);
        state->axes[PORT_PAD_AXIS_Y] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
        state->axes[PORT_PAD_AXIS_Z] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTX);
        state->axes[PORT_PAD_AXIS_RZ] = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_RIGHTY);
        for (int i = 0; i < NUM_CONTROLLER_BUTTONS; i++)
            if (controllerButtons[i] != SDL_CONTROLLER_BUTTON_INVALID &&
                SDL_GameControllerGetButton(c, controllerButtons[i]))
                state->buttons[i] = 0x80;
        if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER_PRESSED)
            state->buttons[4] = 0x80;
        if (SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER_PRESSED)
            state->buttons[5] = 0x80;
        return true;
    }
    SDL_Joystick *j = pad.joystick;
    int axes = SDL_JoystickNumAxes(j);
    for (int i = 0; i < axes && i < PORT_PAD_AXES; i++)
        state->axes[i] = SDL_JoystickGetAxis(j, i);
    int buttons = SDL_JoystickNumButtons(j);
    for (int i = 0; i < buttons && i < PORT_PAD_BUTTONS; i++)
        if (SDL_JoystickGetButton(j, i))
            state->buttons[i] = 0x80;
    if (SDL_JoystickNumHats(j) > 0) {
        static const unsigned hatAngles[16] = {
            // SDL_HAT_ bits: up 1, right 2, down 4, left 8
            0xffffffffu, 0, 9000, 4500, 18000, 0xffffffffu, 13500, 0xffffffffu,
            27000, 31500, 0xffffffffu, 0xffffffffu, 22500, 0xffffffffu, 0xffffffffu, 0xffffffffu,
        };
        state->pov = hatAngles[SDL_JoystickGetHat(j, 0) & 15];
    }
    return true;
}

int PortPadFamily(int index)
{
    if (index < 0 || index >= (int)pads.size() || !pads[index].controller)
        return PORT_PAD_FAMILY_NONE;
    // a test's: $GTASA_PORT_TEST_PAD_FAMILY names the family the test pads are taken for (xbox360, xboxone, ps3, ps4,
    // ps5, switch, joycon), so the prompts can be seen with each family's glyphs (#5680): SDL takes a virtual pad's
    // type as unknown, whatever ids it's given
    static const char *testFamily = getenv("GTASA_PORT_TEST_PAD") ? getenv("GTASA_PORT_TEST_PAD_FAMILY") : NULL;
    if (testFamily) {
        static const char *const names[] = {"xbox360", "xboxone", "ps3", "ps4", "ps5", "switch", "joycon"};
        for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++) {
            if (!strcmp(testFamily, names[i]))
                return PORT_PAD_FAMILY_XBOX360 + i;
        }
    }
    switch ((int)SDL_GameControllerGetType(pads[index].controller)) {
    case SDL_CONTROLLER_TYPE_XBOX360:
        return PORT_PAD_FAMILY_XBOX360;
    case SDL_CONTROLLER_TYPE_XBOXONE:
        return PORT_PAD_FAMILY_XBOXONE;
    case SDL_CONTROLLER_TYPE_PS3:
        return PORT_PAD_FAMILY_PS3;
    case SDL_CONTROLLER_TYPE_PS4:
        return PORT_PAD_FAMILY_PS4;
#if SDL_VERSION_ATLEAST(2, 0, 14)
    case SDL_CONTROLLER_TYPE_PS5:
        return PORT_PAD_FAMILY_PS5;
#endif
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:  // and a pair of Joy-Cons before SDL 2.24
        return PORT_PAD_FAMILY_SWITCH;
#if SDL_VERSION_ATLEAST(2, 24, 0)
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return PORT_PAD_FAMILY_SWITCH;
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        return PORT_PAD_FAMILY_JOYCON;
#endif
    default:  // unknown, virtual, Amazon Luna, Google Stadia, NVIDIA Shield: their face buttons by place
        return PORT_PAD_FAMILY_GENERIC;
    }
}

int PortPadButtonOf(int index, int button)
{
    if (index < 0 || index >= (int)pads.size() || !pads[index].controller || button < 0 ||
        button >= NUM_CONTROLLER_BUTTONS)
        return PORT_PAD_BUTTON_NONE;
    if (button == 4)
        return PORT_PAD_BUTTON_LEFTTRIGGER;
    if (button == 5)
        return PORT_PAD_BUTTON_RIGHTTRIGGER;
    int which;
    switch (controllerButtons[button]) {
    case SDL_CONTROLLER_BUTTON_A: which = PORT_PAD_BUTTON_A; break;
    case SDL_CONTROLLER_BUTTON_B: which = PORT_PAD_BUTTON_B; break;
    case SDL_CONTROLLER_BUTTON_X: which = PORT_PAD_BUTTON_X; break;
    case SDL_CONTROLLER_BUTTON_Y: which = PORT_PAD_BUTTON_Y; break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PORT_PAD_BUTTON_LEFTSHOULDER;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PORT_PAD_BUTTON_RIGHTSHOULDER;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return PORT_PAD_BUTTON_LEFTSTICK;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return PORT_PAD_BUTTON_RIGHTSTICK;
    case SDL_CONTROLLER_BUTTON_BACK: return PORT_PAD_BUTTON_BACK;
    case SDL_CONTROLLER_BUTTON_START: return PORT_PAD_BUTTON_START;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PORT_PAD_BUTTON_DPAD_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PORT_PAD_BUTTON_DPAD_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PORT_PAD_BUTTON_DPAD_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PORT_PAD_BUTTON_DPAD_RIGHT;
    default: return PORT_PAD_BUTTON_NONE;
    }
    // A Switch pad's face buttons: SDL 2 names them by their labels (SDL's A is the right-hand button, labelled A)
    // while SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS is on, its default, and by their places when it's off (SDL's A
    // is then the bottom one, labelled B), so the label is the other of each pair then
#ifdef SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS
    if (PortPadFamily(index) == PORT_PAD_FAMILY_SWITCH &&
        !SDL_GetHintBoolean(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, SDL_TRUE)) {
        static const int labelled[] = {PORT_PAD_BUTTON_B, PORT_PAD_BUTTON_A, PORT_PAD_BUTTON_Y, PORT_PAD_BUTTON_X};
        which = labelled[which];
    }
#endif
    return which;
}

void PortPadRumble(int index, unsigned short low, unsigned short high, unsigned ms)
{
    if (index < 0 || index >= (int)pads.size())
        return;
    Pad &pad = pads[index];
    int result = pad.controller ? SDL_GameControllerRumble(pad.controller, low, high, ms)
                                : SDL_JoystickRumble(pad.joystick, low, high, ms);
    // each pad's first shake, and its first failure, are said without $GTASA_PORT_TRACE, so a player whose pad doesn't
    // shake can tell whether the game asked and what SDL answered (a pad with no motors, a device the user can't
    // write to); $GTASA_PORT_TRACE says every call
    bool first = low && !pad.rumbled;
    bool firstFailure = result < 0 && !pad.rumbleFailed;
    if (low)
        pad.rumbled = true;
    if (result < 0)
        pad.rumbleFailed = true;
    if (Trace() || first || firstFailure)
        fprintf(stderr, "SDL2: pad %d rumble %u/%u for %u ms: %s%s\n", index, low, high, ms,
                result < 0 ? "failed, " : "done",
                result < 0 ? SDL_GetError()
                           : (first && !(pad.controller ? SDL_GameControllerHasRumble(pad.controller)
                                                        : SDL_JoystickHasRumble(pad.joystick))
                                  ? " (SDL says the pad has no rumble)"
                                  : ""));
}

// ---- the Windows exes: SDL2.dll and its events ----

#ifdef _WIN32
namespace {
bool started, active;
}

bool PortPadsActive() { return active; }

bool PortPadsStart()
{
    if (started)
        return active;
    started = true;
    // SDL2.dll is delay-loaded (gtasa.vcxproj's DelayLoadDLLs): nothing of it is called before it's found here, and
    // only from the version this needs (SDL_HINT_JOYSTICK_THREAD is 2.0.22's), which SDL_GetVersion, in every SDL2,
    // says without touching anything newer
    HMODULE library = LoadLibraryA("SDL2.dll");
    if (!library) {
        fprintf(stderr, "pads: no SDL2.dll (error %lu): PC's DirectInput pads\n", GetLastError());
        return false;
    }
    typedef void(SDLCALL * GetVersion)(SDL_version *);
    GetVersion getVersion = (GetVersion)GetProcAddress(library, "SDL_GetVersion");
    SDL_version linked = {0, 0, 0};
    if (getVersion)
        getVersion(&linked);
    if (!getVersion || linked.major != 2 || SDL_VERSIONNUM(linked.major, linked.minor, linked.patch) <
                                                SDL_VERSIONNUM(2, 0, 22)) {
        fprintf(stderr, "pads: SDL2.dll is %d.%d.%d, older than 2.0.22: PC's DirectInput pads\n", linked.major,
                linked.minor, linked.patch);
        return false;
    }
    SDL_SetMainReady();
    // SDL's device detection (its hidden window's device notifications, raw input) on a thread of its own, not the
    // game's message loop
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "pads: SDL_InitSubSystem: %s: PC's DirectInput pads\n", SDL_GetError());
        return false;
    }
    active = true;
    fprintf(stderr, "pads: SDL %d.%d.%d's game controllers\n", linked.major, linked.minor, linked.patch);
    return true;
}

bool PortPadsPump()
{
    if (!active)
        return false;
    // SDL_PollEvent pumps: SDL_JoystickUpdate reads the pads' new state, and with no SDL video nothing else is
    // pumped (the window's messages stay the game's). Only the hot-plug events matter here; the rest are dropped
    bool changed = false;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (PortPadsHotplugEvent(&event))
            changed = true;
    }
    return changed;
}

void PortPadsStop()
{
    if (!active)
        return;
    ClosePads();
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    SDL_Quit();
    active = false;
}
#else
// the ports: the window layer started SDL's pads
bool PortPadsActive() { return true; }
#endif

bool PortPadsBackHeld()
{
    if (!PortPadsActive())
        return false;
    LoadUserMappings();
    bool held = false;
    for (int i = 0; i < SDL_NumJoysticks() && !held; i++) {
        if ((virtualOnly && !SDL_JoystickIsVirtual(i)) || !SDL_IsGameController(i))
            continue;
        // opened for the look only (SDL counts its opens: one the game has stays open); a pad's state is read when it's
        // opened, so a button held since before is seen
        SDL_GameController *controller = SDL_GameControllerOpen(i);
        if (!controller)
            continue;
        SDL_GameControllerUpdate();
        held = SDL_GameControllerGetButton(controller, SDL_CONTROLLER_BUTTON_BACK) != 0;
        if (held)
            fprintf(stderr, "SDL2: %s's Back is held\n", SDL_GameControllerName(controller));
        SDL_GameControllerClose(controller);
    }
    return held;
}
