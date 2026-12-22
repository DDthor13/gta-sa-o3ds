// sa.ini (#5664): UserSettings.h says what it is. Nothing here is the game's
#include "UserSettings.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#ifdef PLATFORM_3DS
#include <windows.h>
#endif
#endif

// the Linux and macOS ports' compat header names its own fopen (a game path's case-insensitive lookup): this file
// works on real paths, as the port's settings.cpp did
#ifdef fopen
#undef fopen
#endif

char *InitUserDirectories();  // osw.cpp's (osw_linux.cpp's): the user folder

namespace {

bool SameText(const std::string &a, const char *b)
{
    size_t length = strlen(b);
    if (a.size() != length)
        return false;
    for (size_t i = 0; i < length; i++)
    {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return true;
}

std::string Trim(const std::string &text)
{
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return "";
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

// the key's place in UserSettingsKeys, or NUM_USER_SETTINGS_KEYS (after every key) for one the game doesn't write
int KeyIndex(const std::string &section, const std::string &key)
{
    for (int i = 0; i < NUM_USER_SETTINGS_KEYS; i++)
    {
        if (SameText(section, UserSettingsKeys[i].section) && SameText(key, UserSettingsKeys[i].key))
            return i;
    }
    return NUM_USER_SETTINGS_KEYS;
}

const UserSettingsKey *FindSchemaKey(const char *section, const char *key)
{
    int i = KeyIndex(section, key);
    return i < NUM_USER_SETTINGS_KEYS ? &UserSettingsKeys[i] : NULL;
}

}  // namespace

// ---- the text file ----

void CIniDocument::Parse(const std::string &text)
{
    lines.clear();
    unread.clear();
    std::string section;
    size_t start = 0;
    int number = 0;
    // a UTF-8 byte order mark, as Notepad may save one
    if (text.size() >= 3 && (unsigned char)text[0] == 0xef && (unsigned char)text[1] == 0xbb &&
        (unsigned char)text[2] == 0xbf)
        start = 3;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        Line line;
        line.text = text.substr(start, end - start);
        if (!line.text.empty() && line.text[line.text.size() - 1] == '\r')
            line.text.erase(line.text.size() - 1);
        line.header = false;
        number++;
        std::string trimmed = Trim(line.text);
        if (!trimmed.empty() && trimmed[0] == '[' && trimmed.find(']') != std::string::npos)
        {
            section = Trim(trimmed.substr(1, trimmed.find(']') - 1));
            line.header = true;
        }
        else if (!trimmed.empty() && trimmed[0] != ';' && trimmed[0] != '#')
        {
            size_t equals = trimmed.find('=');
            if (equals != std::string::npos && equals > 0)
            {
                line.key = Trim(trimmed.substr(0, equals));
                line.value = Trim(trimmed.substr(equals + 1));
            }
            else
            {
                unread.push_back(number);
            }
        }
        line.section = section;
        lines.push_back(line);
        start = end + 1;
    }
}

std::string CIniDocument::Write() const
{
#ifdef _WIN32
    const char *newline = "\r\n";  // Notepad's
#else
    const char *newline = "\n";
#endif
    std::string text;
    for (size_t i = 0; i < lines.size(); i++)
    {
        text += lines[i].text;
        text += newline;
    }
    return text;
}

int CIniDocument::FindKey(const char *section, const char *key) const
{
    for (size_t i = 0; i < lines.size(); i++)
    {
        if (!lines[i].key.empty() && SameText(lines[i].section, section) && SameText(lines[i].key, key))
            return (int)i;
    }
    return -1;
}

int CIniDocument::FindSection(const char *section) const
{
    for (size_t i = 0; i < lines.size(); i++)
    {
        if (lines[i].header && SameText(lines[i].section, section))
            return (int)i;
    }
    return -1;
}

bool CIniDocument::Get(const char *section, const char *key, std::string *value) const
{
    int i = FindKey(section, key);
    if (i < 0)
        return false;
    *value = lines[i].value;
    return true;
}

bool CIniDocument::Has(const char *section, const char *key) const { return FindKey(section, key) >= 0; }

void CIniDocument::Set(const char *section, const char *key, const std::string &value)
{
    int i = FindKey(section, key);
    if (i >= 0)
    {
        if (lines[i].value == value)
            return;
        lines[i].value = value;
        lines[i].text = lines[i].key + "=" + value;
        return;
    }

    int header = FindSection(section);
    if (header < 0)
    {
        // a section the file doesn't have: at the end, after a blank line
        if (!lines.empty() && !Trim(lines[lines.size() - 1].text).empty())
        {
            Line blank;
            blank.header = false;
            blank.section = lines[lines.size() - 1].section;
            lines.push_back(blank);
        }
        Line line;
        line.text = std::string("[") + section + "]";
        line.section = section;
        line.header = true;
        lines.push_back(line);
        header = (int)lines.size() - 1;
    }

    // after the last key of the section that comes before it in UserSettingsKeys (a key the game doesn't write comes
    // after them all), else right after the header
    int mine = KeyIndex(section, key);
    size_t at = header + 1;
    for (size_t j = header + 1; j < lines.size() && !lines[j].header; j++)
    {
        if (!lines[j].key.empty() && KeyIndex(lines[j].section, lines[j].key) <= mine)
            at = j + 1;
    }

    std::vector<Line> added;
    const UserSettingsKey *schema = FindSchemaKey(section, key);
    if (schema && schema->comment)
    {
        Line comment;
        comment.text = std::string("; ") + schema->comment;
        comment.section = lines[header].section;
        comment.header = false;
        added.push_back(comment);
    }
    Line line;
    line.text = std::string(key) + "=" + value;
    line.section = lines[header].section;
    line.key = key;
    line.value = value;
    line.header = false;
    added.push_back(line);
    lines.insert(lines.begin() + at, added.begin(), added.end());
}

void CIniDocument::Remove(const char *section, const char *key)
{
    int i = FindKey(section, key);
    if (i < 0)
        return;
    lines.erase(lines.begin() + i);
    // its comment, if it's the one the game puts there
    const UserSettingsKey *schema = FindSchemaKey(section, key);
    if (i > 0 && schema && schema->comment && lines[i - 1].text == std::string("; ") + schema->comment)
        lines.erase(lines.begin() + i - 1);
}

// ---- the keys ----

const char *const UserSettingsSections[] = {"Display", "Audio", "Controls", "Bindings", "Game", "Port"};
const int NUM_USER_SETTINGS_SECTIONS = sizeof(UserSettingsSections) / sizeof(UserSettingsSections[0]);

// each section's description, above its header in a new file
static const char *const SectionDescriptions[] = {
    // Display
    NULL,
    // Audio
    NULL,
    // Controls
    NULL,
    // Bindings
    "; Each action's controls, in the order the menu lists them, separated by commas: Key:<key> and Key2:<key> (the\n"
    "; two keyboard keys an action can have), Mouse:<button> and Pad:<button>; nothing after the = for none.\n"
    "; Keys: A to Z, 0 to 9, the other characters as they are (Space and Comma by name), Esc, F1 to F12, Ins, Del,\n"
    "; Home, End, PgUp, PgDn, Up, Down, Left, Right, Num0 to Num9, Num/, Num*, Num-, Num+, Num., NumEnter, NumLock,\n"
    "; ScrollLock, Pause, Backspace, Tab, CapsLock, Enter, LShift, RShift, Shift, LCtrl, RCtrl, LAlt, RAlt, LWin,\n"
    "; RWin, Menu, or #<code> for any other. Mouse: Left, Middle, Right, WheelUp, WheelDown, X1, X2.\n"
    "; Pad (a game controller, as an Xbox pad names its buttons): B, A, X, Y, LT, RT, LB, RB, Back, LS, RS, Start,\n"
    "; DpadUp, DpadRight, DpadDown, DpadLeft, or 1 to 16 (another joypad's button numbers, PC's JOY1 to JOY16).",
    // Game
    NULL,
    // Port
    "; What the game keeps for itself between starts (not settings).",
};

void CIniDocument::AddSkeleton()
{
    static const char *const top =
        "; GTA: San Andreas's settings (sa_modern): the menu's settings, the controls and the builds' own settings.\n"
        "; The game reads this file when it starts and writes it again when a setting changes, so edit it while the\n"
        "; game isn't running. A value the game can't read is replaced by its default, with a line on its output.\n"
        "; docs/settings.md lists every key. Made from gta_sa.set and the registry (settings.ini on Linux and macOS)\n"
        "; when there was no sa.ini; those are no longer read.";
    std::string text = top;
    for (int i = 0; i < NUM_USER_SETTINGS_SECTIONS; i++)
    {
        text += "\n\n";
        if (SectionDescriptions[i])
        {
            text += SectionDescriptions[i];
            text += "\n";
        }
        text += std::string("[") + UserSettingsSections[i] + "]";
    }
    text += "\n";
    Parse(text);
}

const UserSettingsKey UserSettingsKeys[] = {
    {"Display", "Renderer", "The renderer: d3d9, opengl or vulkan on Windows; gles2 or vulkan on Linux; metal on macOS"},
    {"Display", "Display", "The display (adapter) the game opens on: 0 the first, 1 the second..."},
    {"Display", "Resolution", "The screen's size and colour depth: <width>x<height>x<depth>, one the display has"},
    {"Display", "SkipDeviceWindow",
     "1 starts without the device selection window (its \"Don't ask again\"), 0 shows it at every start"},
    {"Display", "FrameLimit", "Frames a second at most: 25, 30, 60, 90, 120, 140, 300, or 0 for no limit"},
    {"Display", "VerticalSync", "1 waits for the display's refresh (no tearing), 0 doesn't (the least latency)"},
    {"Display", "FramePacing", "1 starts a frame once the last one is shown (Vulkan), 0 doesn't"},
    {"Display", "Brightness", "0 to 384"},
    {"Display", "DrawDistance", "0.925 to 4.0 (PC's most was 1.8)"},
    {"Display", "DrawDistanceToFog",
     "1 (the default) draws the map out into the fog, each thing as far as it can still be seen through it, so"
     " nothing pops in in clear air; 0 is PC's: each model's own range times DrawDistance"},
    {"Display", "VisualFXQuality", "0 low, 1 medium, 2 high, 3 very high"},
    {"Display", "Antialiasing", "1 none, 2 to 4 (PC's levels), 8 or 16 samples, as far as the graphics card has them"},
    {"Display", "FXAA", "1 for FXAA (with any Antialiasing), 0 for none"},
    {"Display", "SmoothGradients", "1 smooths the colour bands in gradients, 0 is PC's 8-bit frame"},
    {"Display", "MenuStyle", "1 the PlayStation 2's menu (tabs, the default), 0 PC's menu"},
    {"Display", "MipMapping", "0 or 1"},
    {"Display", "Subtitles", "0 or 1"},
    {"Display", "HUD", "0 or 1"},
    {"Display", "RadarMode", "0 the map and blips, 1 the blips only, 2 off"},
    {"Display", "MapLegend", "0 or 1"},
    {"Display", "Widescreen", "PC's Widescreen row: kept, not used (the game is always widescreen)"},
    {"Display", "HudAspect", "0 the HUD in a 4:3 box in the middle (the default), 1 at the screen's edges (Widescreen)"},
    {"Display", "HudScale", "The HUD's size in percent, 50 to 150 (100 the default); not the menus"},
    {"Display", "SubtitleSize", "The subtitles' size in percent, 50 to 200 (100 the default)"},
    {"Display", "SubtitleColour", "0 white (the default), 1 yellow, 2 cyan, 3 green, 4 orange, 5 pink"},
    {"Display", "SubtitleBackground", "0 none (the default), 1 black, 2 grey, 3 dark blue"},
    {"Display", "SubtitleOpacity", "The subtitles' background's opacity in percent: 25, 50, 75 (the default) or 100"},
    {"Audio", "SfxVolume", "0 to 64"},
    {"Audio", "RadioVolume", "0 to 64"},
    {"Audio", "RadioStation",
     "0 police, 1 Playback FM, 2 K-Rose, 3 K-DST, 4 Bounce FM, 5 SF-UR, 6 Radio Los Santos, 7 Radio X, 8 CSR 103.9,"
     " 9 K-Jah West, 10 Master Sounds 98.3, 11 WCTR, 12 User Track Player, 13 off"},
    {"Audio", "RadioAutoTune", "0 or 1"},
    {"Audio", "RadioEQ", "0 or 1"},
    {"Audio", "UserTrackAutoScan", "0 or 1"},
    {"Audio", "UserTrackPlayMode", "0 radio, 1 random, 2 sequential"},
    {"Audio", "LastUserTrack", "The user track the User Track Player played last"},
    {"Controls", "ControlMethod", "0 the mouse and keyboard, 1 a joypad"},
    {"Controls", "MouseSensitivity", "Above 0, up to 0.005"},
    {"Controls", "InvertMouse", "The menu's Invert Mouse row: 1 on, 0 off"},
    {"Controls", "SteerWithMouse", "0 or 1"},
    {"Controls", "FlyWithMouse", "0 or 1"},
    {"Controls", "MouseSmoothing", "Milliseconds the mouse's movement is spread over (no menu row): 0 (none) to 50"},
    {"Controls", "InvertPadLeftX", "0 or 1"},
    {"Controls", "InvertPadLeftY", "0 or 1"},
    {"Controls", "InvertPadRightX", "0 or 1"},
    {"Controls", "InvertPadRightY", "0 or 1"},
    {"Controls", "InvertPadLeftAxis", "0 or 1"},
    {"Controls", "InvertPadRightAxis", "0 or 1"},
    {"Controls", "Vibration", "1 the pad shakes, 0 it doesn't"},
#ifdef PLATFORM_3DS
    {"Controls", "CirclePadSensitivity", "Circle Pad movement sensitivity in percent, 25 to 200 (100 the default)"},
    {"Controls", "CStickSensitivity", "C-Stick camera sensitivity in percent, 25 to 200 (100 the default)"},
    {"Controls", "CStickDeadzone", "C-Stick radial deadzone in percent, 5 to 40 (15 the default)"},
    {"Controls", "StickCurve", "Stick response curve: 0 linear, 1 smooth (the default), 2 fine"},
    {"Controls", "GyroAim", "0 off (the default), 1 active while aiming"},
    {"Controls", "GyroSensitivity", "Gyroscope aiming sensitivity, 1 to 10 (5 the default)"},
    {"Controls", "GyroLockBreak", "Turn that releases a lock-on: 0 off, 1 small, 2 medium (the default), 3 large"},
    {"Controls", "GyroBias", "Learned gyroscope rate at rest, x,y,z in hundredths of a degree per second"},
    {"Controls", "ControlMap", "Button and stick mapping, written by the Controls menu (none: the default layout)"},
#endif
#define BINDING(name) {"Bindings", #name, NULL}
    BINDING(PED_FIREWEAPON),
    BINDING(PED_FIREWEAPON_ALT),
    BINDING(PED_CYCLE_WEAPON_RIGHT),
    BINDING(PED_CYCLE_WEAPON_LEFT),
    BINDING(GO_FORWARD),
    BINDING(GO_BACK),
    BINDING(GO_LEFT),
    BINDING(GO_RIGHT),
    BINDING(PED_SNIPER_ZOOM_IN),
    BINDING(PED_SNIPER_ZOOM_OUT),
    BINDING(VEHICLE_ENTER_EXIT),
    BINDING(CAMERA_CHANGE_VIEW_ALL_SITUATIONS),
    BINDING(PED_JUMPING),
    BINDING(PED_SPRINT),
    BINDING(PED_LOOKBEHIND),
    BINDING(PED_DUCK),
    BINDING(PED_ANSWER_PHONE),
    BINDING(PED_WALK),
    BINDING(VEHICLE_FIREWEAPON),
    BINDING(VEHICLE_FIREWEAPON_ALT),
    BINDING(VEHICLE_STEER_LEFT),
    BINDING(VEHICLE_STEER_RIGHT),
    BINDING(VEHICLE_STEER_UP),
    BINDING(VEHICLE_STEER_DOWN),
    BINDING(VEHICLE_ACCELERATE),
    BINDING(VEHICLE_BRAKE),
    BINDING(VEHICLE_RADIO_STATION_UP),
    BINDING(VEHICLE_RADIO_STATION_DOWN),
    BINDING(VEHICLE_RADIO_TRACK_SKIP),
    BINDING(VEHICLE_HORN),
    BINDING(TOGGLE_SUBMISSIONS),
    BINDING(VEHICLE_HANDBRAKE),
    BINDING(PED_1RST_PERSON_LOOK_LEFT),
    BINDING(PED_1RST_PERSON_LOOK_RIGHT),
    BINDING(VEHICLE_LOOKLEFT),
    BINDING(VEHICLE_LOOKRIGHT),
    BINDING(VEHICLE_LOOKBEHIND),
    BINDING(VEHICLE_MOUSELOOK),
    BINDING(VEHICLE_TURRETLEFT),
    BINDING(VEHICLE_TURRETRIGHT),
    BINDING(VEHICLE_TURRETUP),
    BINDING(VEHICLE_TURRETDOWN),
    BINDING(PED_CYCLE_TARGET_LEFT),
    BINDING(PED_CYCLE_TARGET_RIGHT),
    BINDING(PED_CENTER_CAMERA_BEHIND_PLAYER),
    BINDING(PED_LOCK_TARGET),
    BINDING(NETWORK_TALK),
    BINDING(CONVERSATION_YES),
    BINDING(CONVERSATION_NO),
    BINDING(GROUP_CONTROL_FWD),
    BINDING(GROUP_CONTROL_BWD),
    BINDING(PED_1RST_PERSON_LOOK_UP),
    BINDING(PED_1RST_PERSON_LOOK_DOWN),
    BINDING(NUM_OF_1STPERSON_ACTIONS),
    BINDING(TOGGLE_DPAD),
    BINDING(SWITCH_DEBUG_CAM_ON),
    BINDING(TAKE_SCREEN_SHOT),
    BINDING(SHOW_MOUSE_POINTER_TOGGLE),
    BINDING(SWITCH_CAM_DEBUG_MENU),
#undef BINDING
    {"Game", "Language", "English, French, German, Italian or Spanish"},
    {"Game", "SkipIntro", "1 skips the logos and the intro movie at the start, 0 shows them"},
    {"Game", "SavePhotosToGallery", "0 or 1: the camera's photos saved in the Gallery folder"},
    {"Game", "DiscordPresence", "1 shows what you're doing in Discord, 0 doesn't"},
    {"Game", "StreamingBudgetMs",
     "Milliseconds a frame may spend loading the world's models as they stream in, 0 to 50 (3 the default); 0 is PC's"
     " one batch a frame"},
    {"Game", "SkyStreaming",
     "1 (the default) streams in what's ahead when flying high, 0 is PC's: nothing on screen is asked for above 50 m"},
    {"Game", "StreamingMemoryMB",
     "Megabytes of the world's models kept loaded before the least used go, 50 (PC's) to 1024 (512 on 32-bit builds),"
     " 512 the default"},
    {"Game", "StreamingLookAheadMs",
     "Milliseconds ahead of a moving camera to stream in what will be in view, 0 to 5000 (2000 the default); 0 is"
     " PC's"},
    {"Game", "StreamingBigBuildingsInView",
     "1 (the default) streams in every big building and LOD on screen, 0 is PC's: only those ahead or close by"},
    {"Game", "ShowMissingAssets",
     "1 (the default) shows a checker for a texture and a MISSING box for a model the game couldn't load, 0 is PC's:"
     " nothing is drawn"},
    {"Game", "StreamingBufferKB",
     "Kilobytes of the buffer the world's models are read into, 0 (the default: PC's, as big as the largest file) to"
     " 65536; never less than the largest file"},
    {"Port", "RendererNote", NULL},
    {"Port", "RendererStarting", NULL},
    {"Port", "CrashReportShown", NULL},
    {"Port", "ImportedVideoMode", NULL},
};
const int NUM_USER_SETTINGS_KEYS = sizeof(UserSettingsKeys) / sizeof(UserSettingsKeys[0]);

// the [Bindings] keys: the action names, from UserSettingsKeys
const char *const UserSettingsActionNames[USER_SETTINGS_NUM_ACTIONS] = {
    "PED_FIREWEAPON", "PED_FIREWEAPON_ALT", "PED_CYCLE_WEAPON_RIGHT", "PED_CYCLE_WEAPON_LEFT", "GO_FORWARD",
    "GO_BACK", "GO_LEFT", "GO_RIGHT", "PED_SNIPER_ZOOM_IN", "PED_SNIPER_ZOOM_OUT", "VEHICLE_ENTER_EXIT",
    "CAMERA_CHANGE_VIEW_ALL_SITUATIONS", "PED_JUMPING", "PED_SPRINT", "PED_LOOKBEHIND", "PED_DUCK",
    "PED_ANSWER_PHONE", "PED_WALK", "VEHICLE_FIREWEAPON", "VEHICLE_FIREWEAPON_ALT", "VEHICLE_STEER_LEFT",
    "VEHICLE_STEER_RIGHT", "VEHICLE_STEER_UP", "VEHICLE_STEER_DOWN", "VEHICLE_ACCELERATE", "VEHICLE_BRAKE",
    "VEHICLE_RADIO_STATION_UP", "VEHICLE_RADIO_STATION_DOWN", "VEHICLE_RADIO_TRACK_SKIP", "VEHICLE_HORN",
    "TOGGLE_SUBMISSIONS", "VEHICLE_HANDBRAKE", "PED_1RST_PERSON_LOOK_LEFT", "PED_1RST_PERSON_LOOK_RIGHT",
    "VEHICLE_LOOKLEFT", "VEHICLE_LOOKRIGHT", "VEHICLE_LOOKBEHIND", "VEHICLE_MOUSELOOK", "VEHICLE_TURRETLEFT",
    "VEHICLE_TURRETRIGHT", "VEHICLE_TURRETUP", "VEHICLE_TURRETDOWN", "PED_CYCLE_TARGET_LEFT",
    "PED_CYCLE_TARGET_RIGHT", "PED_CENTER_CAMERA_BEHIND_PLAYER", "PED_LOCK_TARGET", "NETWORK_TALK",
    "CONVERSATION_YES", "CONVERSATION_NO", "GROUP_CONTROL_FWD", "GROUP_CONTROL_BWD", "PED_1RST_PERSON_LOOK_UP",
    "PED_1RST_PERSON_LOOK_DOWN", "NUM_OF_1STPERSON_ACTIONS", "TOGGLE_DPAD", "SWITCH_DEBUG_CAM_ON",
    "TAKE_SCREEN_SHOT", "SHOW_MOUSE_POINTER_TOGGLE", "SWITCH_CAM_DEBUG_MENU",
};

#ifdef PLATFORM_3DS
const int UserSettingsFrameLimits[] = {30, 20};
#else
const int UserSettingsFrameLimits[] = {25, 30, 60, 90, 120, 140, 300, 0};
#endif
const int NUM_USER_SETTINGS_FRAME_LIMITS = sizeof(UserSettingsFrameLimits) / sizeof(UserSettingsFrameLimits[0]);

bool IsUserSettingsFrameLimit(int limit)
{
    for (int i = 0; i < NUM_USER_SETTINGS_FRAME_LIMITS; i++)
    {
        if (UserSettingsFrameLimits[i] == limit)
            return true;
    }
    return false;
}

// ---- values as text ----

namespace {

const char *const LanguageNames[USER_SETTINGS_NUM_LANGUAGES] = {"English", "French", "German", "Italian", "Spanish"};

std::string IntText(long value)
{
    char text[32];
    sprintf(text, "%ld", value);
    return text;
}

// the shortest text that reads back as the same float
std::string FloatText(float value)
{
    char text[64];
    for (int digits = 6; digits <= 9; digits++)
    {
        sprintf(text, "%.*g", digits, (double)value);
        if ((float)strtod(text, NULL) == value)
            break;
    }
    return text;
}

bool ParseInt(const std::string &text, long *value)
{
    if (text.empty())
        return false;
    char *end;
    errno = 0;
    long number = strtol(text.c_str(), &end, 10);
    if (*end != '\0' || errno != 0)
        return false;
    *value = number;
    return true;
}

bool ParseFloat(const std::string &text, float *value)
{
    if (text.empty())
        return false;
    char *end;
    double number = strtod(text.c_str(), &end);
    // a number, not NaN or an infinity
    if (*end != '\0' || number - number != 0.0)
        return false;
    *value = (float)number;
    return true;
}

void SayUnread(const char *section, const char *key, const std::string &value, const char *what)
{
    fprintf(stderr, "sa.ini: [%s] %s=%s isn't %s; the default is used\n", section, key, value.c_str(), what);
}

// A key of the menu's: an integer from lowest to highest, a bool (0 or 1), a float in a range, or a name
bool ReadInt(const CIniDocument &document, const char *section, const char *key, long lowest, long highest,
             int *value, bool *present)
{
    std::string text;
    if (!document.Get(section, key, &text))
        return false;
    *present = true;
    long number;
    if (!ParseInt(text, &number) || number < lowest || number > highest)
    {
        char what[64];
        sprintf(what, "a number from %ld to %ld", lowest, highest);
        SayUnread(section, key, text, what);
        return false;
    }
    *value = (int)number;
    return true;
}

void ReadBool(const CIniDocument &document, const char *section, const char *key, bool *value, bool *present)
{
    int number;
    if (ReadInt(document, section, key, 0, 1, &number, present))
        *value = number != 0;
}

void ReadFloat(const CIniDocument &document, const char *section, const char *key, float lowest, float highest,
               float *value, bool *present)
{
    std::string text;
    if (!document.Get(section, key, &text))
        return;
    *present = true;
    float number;
    // a little room for the text's rounding at the ends
    if (!ParseFloat(text, &number) || !(number >= lowest - 0.0001f) || !(number <= highest + 0.0001f))
    {
        char what[64];
        sprintf(what, "a number from %g to %g", (double)lowest, (double)highest);
        SayUnread(section, key, text, what);
        return;
    }
    *value = number;
}

const char *const JoyInvertKeys[6] = {"InvertPadLeftX",  "InvertPadLeftY",    "InvertPadRightX",
                                      "InvertPadRightY", "InvertPadLeftAxis", "InvertPadRightAxis"};

}  // namespace

void MenuSettingsWrite(const CMenuSettings &settings, CIniDocument &document)
{
    document.Set("Display", "Brightness", IntText(settings.brightness));
    document.Set("Display", "DrawDistance", FloatText(settings.lod));
    document.Set("Display", "VisualFXQuality", IntText(settings.fxQuality));
    document.Set("Display", "Antialiasing", IntText(settings.antiAliasing));
    document.Set("Display", "MipMapping", IntText(settings.mipMap));
    document.Set("Display", "Subtitles", IntText(settings.subtitles));
    document.Set("Display", "HUD", IntText(settings.hud));
    document.Set("Display", "RadarMode", IntText(settings.radarMode));
    document.Set("Display", "MapLegend", IntText(settings.legend));
    document.Set("Display", "Widescreen", IntText(settings.wideScreen));
    document.Set("Audio", "SfxVolume", IntText(settings.sfxVolume));
    document.Set("Audio", "RadioVolume", IntText(settings.musicVolume));
    document.Set("Audio", "RadioStation", IntText(settings.radioStation));
    document.Set("Audio", "RadioAutoTune", IntText(settings.autoRetune));
    document.Set("Audio", "RadioEQ", IntText(settings.bass));
    document.Set("Audio", "UserTrackAutoScan", IntText(settings.autoMediaScan));
    document.Set("Audio", "UserTrackPlayMode", IntText(settings.playMode));
    document.Set("Audio", "LastUserTrack", IntText((long)settings.lastUserTrack));
    document.Set("Controls", "ControlMethod", IntText(settings.controlMethod));
    document.Set("Controls", "MouseSensitivity", FloatText(settings.mouseAccel));
    document.Set("Controls", "InvertMouse", IntText(!settings.upAndDownInverted));
    document.Set("Controls", "SteerWithMouse", IntText(settings.mouseSteering));
    document.Set("Controls", "FlyWithMouse", IntText(settings.mouseFlying));
    for (int i = 0; i < 6; i++)
        document.Set("Controls", JoyInvertKeys[i], IntText(settings.joyInvert[i]));
    document.Set("Game", "Language",
                 settings.language >= 0 && settings.language < USER_SETTINGS_NUM_LANGUAGES
                     ? std::string(LanguageNames[settings.language])
                     : IntText(settings.language));
    document.Set("Game", "SavePhotosToGallery", IntText(settings.savePhotos));
}

bool MenuSettingsRead(const CIniDocument &document, CMenuSettings *settings)
{
    bool present = false;
    int number;

    if (ReadInt(document, "Display", "Brightness", 0, USER_SETTINGS_BRIGHTNESS_MAX, &number, &present))
        settings->brightness = number;
    ReadFloat(document, "Display", "DrawDistance", USER_SETTINGS_LOD_MIN, USER_SETTINGS_LOD_MAX, &settings->lod,
              &present);
    if (ReadInt(document, "Display", "VisualFXQuality", 0, USER_SETTINGS_NUM_FX_QUALITIES - 1, &number, &present))
        settings->fxQuality = number;
    if (ReadInt(document, "Display", "Antialiasing", 1, 16, &number, &present))
        settings->antiAliasing = number;
    ReadBool(document, "Display", "MipMapping", &settings->mipMap, &present);
    ReadBool(document, "Display", "Subtitles", &settings->subtitles, &present);
    ReadBool(document, "Display", "HUD", &settings->hud, &present);
    if (ReadInt(document, "Display", "RadarMode", 0, 2, &number, &present))
        settings->radarMode = number;
    ReadBool(document, "Display", "MapLegend", &settings->legend, &present);
    ReadBool(document, "Display", "Widescreen", &settings->wideScreen, &present);
    if (ReadInt(document, "Audio", "SfxVolume", 0, USER_SETTINGS_VOLUME_MAX, &number, &present))
        settings->sfxVolume = number;
    if (ReadInt(document, "Audio", "RadioVolume", 0, USER_SETTINGS_VOLUME_MAX, &number, &present))
        settings->musicVolume = number;
    if (ReadInt(document, "Audio", "RadioStation", 0, USER_SETTINGS_NUM_RADIO_STATIONS - 1, &number, &present))
        settings->radioStation = number;
    ReadBool(document, "Audio", "RadioAutoTune", &settings->autoRetune, &present);
    ReadBool(document, "Audio", "RadioEQ", &settings->bass, &present);
    ReadBool(document, "Audio", "UserTrackAutoScan", &settings->autoMediaScan, &present);
    if (ReadInt(document, "Audio", "UserTrackPlayMode", 0, 2, &number, &present))
        settings->playMode = number;
    {
        std::string text;
        if (document.Get("Audio", "LastUserTrack", &text))
        {
            present = true;
            char *end;
            unsigned long track = strtoul(text.c_str(), &end, 10);
            if (text.empty() || *end != '\0' || track > 0xffffffffUL)
                SayUnread("Audio", "LastUserTrack", text, "a number");
            else
                settings->lastUserTrack = (unsigned)track;
        }
    }
    if (ReadInt(document, "Controls", "ControlMethod", 0, 1, &number, &present))
        settings->controlMethod = number;
    {
        // above 0: the camera divides by nothing, but a 0 leaves the mouse dead
        float accel = settings->mouseAccel;
        ReadFloat(document, "Controls", "MouseSensitivity", 0.0f, USER_SETTINGS_MOUSE_ACCEL_MAX, &accel, &present);
        if (accel > 0.0f)
            settings->mouseAccel = accel;
        else
            SayUnread("Controls", "MouseSensitivity", "0", "above 0");
    }
    bool invertMouse = !settings->upAndDownInverted;
    ReadBool(document, "Controls", "InvertMouse", &invertMouse, &present);
    settings->upAndDownInverted = !invertMouse;
    ReadBool(document, "Controls", "SteerWithMouse", &settings->mouseSteering, &present);
    ReadBool(document, "Controls", "FlyWithMouse", &settings->mouseFlying, &present);
    for (int i = 0; i < 6; i++)
        ReadBool(document, "Controls", JoyInvertKeys[i], &settings->joyInvert[i], &present);
    {
        std::string text;
        if (document.Get("Game", "Language", &text))
        {
            present = true;
            long language;
            bool found = false;
            for (int i = 0; i < USER_SETTINGS_NUM_LANGUAGES; i++)
            {
                if (SameText(text, LanguageNames[i]))
                {
                    settings->language = i;
                    found = true;
                }
            }
            if (!found && ParseInt(text, &language) && language >= 0 && language < USER_SETTINGS_NUM_LANGUAGES)
            {
                settings->language = (int)language;
                found = true;
            }
            if (!found)
                SayUnread("Game", "Language", text, "English, French, German, Italian or Spanish");
        }
    }
    ReadBool(document, "Game", "SavePhotosToGallery", &settings->savePhotos, &present);
    return present;
}

// ---- the controls ----

namespace {

enum
{
    WAY_KEYBOARD,
    WAY_KEYBOARD2,
    WAY_MOUSE,
    WAY_PAD,
};

const char *const WayPrefixes[USER_SETTINGS_NUM_WAYS] = {"Key", "Key2", "Mouse", "Pad"};

// RsKeyCodes from rsESC, in order
const char *const SpecialKeyNames[USER_SETTINGS_KEY_NONE - USER_SETTINGS_KEY_FIRST] = {
    "Esc",      "F1",       "F2",        "F3",         "F4",        "F5",        "F6",
    "F7",       "F8",       "F9",        "F10",        "F11",       "F12",       "Ins",
    "Del",      "Home",     "End",       "PgUp",       "PgDn",      "Up",        "Down",
    "Left",     "Right",    "Num/",      "Num*",       "Num+",      "Num-",      "Num.",
    "Num1",     "Num2",     "Num3",      "Num4",       "Num5",      "NumLock",   "Num6",
    "Num7",     "Num8",     "Num9",      "Num0",       "NumEnter",  "ScrollLock", "Pause",
    "Backspace", "Tab",     "CapsLock",  "Enter",      "LShift",    "RShift",    "Shift",
    "LCtrl",    "RCtrl",    "LAlt",      "RAlt",       "LWin",      "RWin",      "Menu",
};

const char *const MouseNames[USER_SETTINGS_MOUSE_HIGHEST] = {"Left", "Middle", "Right", "WheelUp",
                                                             "WheelDown", "X1", "X2"};

// JOYBUTTON_ONE on: a game controller's buttons as SDL's pads give them (port/linux/platform/pads_sdl2.cpp's
// controllerButtons, the Windows exes' too), named as an Xbox pad names them
const char *const PadNames[USER_SETTINGS_JOY_HIGHEST] = {"B",  "A",  "X",    "Y",       "LT",         "RT",
                                                         "LB", "RB", "Back", "LS",      "RS",         "Start",
                                                         "DpadUp", "DpadRight", "DpadDown", "DpadLeft"};

bool IsBound(int way, unsigned initiator)
{
    switch (way)
    {
    case WAY_KEYBOARD:
    case WAY_KEYBOARD2:
        return initiator != USER_SETTINGS_KEY_NONE;
    default:
        return initiator != 0;
    }
}

unsigned Unbound(int way) { return way == WAY_KEYBOARD || way == WAY_KEYBOARD2 ? USER_SETTINGS_KEY_NONE : 0; }

std::string KeyName(unsigned key)
{
    char text[16];
    if (key == ' ')
        return "Space";
    if (key == ',')
        return "Comma";
    // a character as it is, but for the lower case letters, which a hand-written letter isn't taken as (ParseKey
    // takes one as the game's capital)
    if (key > ' ' && key < 127 && !(key >= 'a' && key <= 'z'))
    {
        text[0] = (char)key;
        text[1] = '\0';
        return text;
    }
    if (key >= USER_SETTINGS_KEY_FIRST && key < USER_SETTINGS_KEY_NONE)
        return SpecialKeyNames[key - USER_SETTINGS_KEY_FIRST];
    sprintf(text, "#%u", key);
    return text;
}

std::string BindingName(int way, unsigned initiator)
{
    char text[16];
    switch (way)
    {
    case WAY_KEYBOARD:
    case WAY_KEYBOARD2:
        return KeyName(initiator);
    case WAY_MOUSE:
        if (initiator >= 1 && initiator <= USER_SETTINGS_MOUSE_HIGHEST)
            return MouseNames[initiator - 1];
        break;
    case WAY_PAD:
        if (initiator >= 1 && initiator <= USER_SETTINGS_JOY_HIGHEST)
            return PadNames[initiator - 1];
        break;
    }
    sprintf(text, "#%u", initiator);
    return text;
}

bool ParseKey(const std::string &name, unsigned *key)
{
    if (name.size() == 1 && (unsigned char)name[0] > ' ' && (unsigned char)name[0] < 127)
    {
        // a letter as the game keeps it, in capitals
        *key = (unsigned)toupper((unsigned char)name[0]);
        return true;
    }
    if (SameText(name, "Space"))
    {
        *key = ' ';
        return true;
    }
    if (SameText(name, "Comma"))
    {
        *key = ',';
        return true;
    }
    for (int i = 0; i < USER_SETTINGS_KEY_NONE - USER_SETTINGS_KEY_FIRST; i++)
    {
        if (SameText(name, SpecialKeyNames[i]))
        {
            *key = USER_SETTINGS_KEY_FIRST + i;
            return true;
        }
    }
    if (name.size() > 1 && name[0] == '#')
    {
        long code;
        if (ParseInt(name.substr(1), &code) && code >= 0 && code < USER_SETTINGS_KEY_NONE)
        {
            *key = (unsigned)code;
            return true;
        }
    }
    return false;
}

bool ParseButton(const std::string &name, const char *const *names, unsigned highest, unsigned *button)
{
    for (unsigned i = 0; i < highest; i++)
    {
        if (SameText(name, names[i]))
        {
            *button = i + 1;
            return true;
        }
    }
    long number;
    std::string digits = name.size() > 1 && name[0] == '#' ? name.substr(1) : name;
    if (ParseInt(digits, &number) && number >= 1 && number <= (long)highest)
    {
        *button = (unsigned)number;
        return true;
    }
    return false;
}

}  // namespace

std::string FormatBindings(const unsigned initiator[USER_SETTINGS_NUM_WAYS],
                           const unsigned order[USER_SETTINGS_NUM_WAYS])
{
    // the bindings by their order (one with none, which the game never makes, after them)
    std::string text;
    for (unsigned place = 1; place <= USER_SETTINGS_ORDER_HIGHEST + 1; place++)
    {
        for (int way = 0; way < USER_SETTINGS_NUM_WAYS; way++)
        {
            unsigned its = order[way] >= 1 && order[way] <= USER_SETTINGS_ORDER_HIGHEST ? order[way]
                                                                                       : USER_SETTINGS_ORDER_HIGHEST + 1;
            if (its != place || !IsBound(way, initiator[way]))
                continue;
            if (!text.empty())
                text += ", ";
            text += WayPrefixes[way];
            text += ":";
            text += BindingName(way, initiator[way]);
        }
    }
    return text;
}

bool ParseBindings(const char *text, unsigned initiator[USER_SETTINGS_NUM_WAYS], unsigned order[USER_SETTINGS_NUM_WAYS],
                   std::string *error)
{
    unsigned newInitiator[USER_SETTINGS_NUM_WAYS];
    unsigned newOrder[USER_SETTINGS_NUM_WAYS];
    for (int way = 0; way < USER_SETTINGS_NUM_WAYS; way++)
    {
        newInitiator[way] = Unbound(way);
        newOrder[way] = 0;
    }

    std::string line = text;
    unsigned place = 0;
    size_t start = 0;
    while (start <= line.size())
    {
        size_t end = line.find(',', start);
        if (end == std::string::npos)
            end = line.size();
        std::string part = Trim(line.substr(start, end - start));
        start = end + 1;
        if (part.empty())
        {
            if (end == line.size())
                break;
            continue;
        }

        // "<way>:<name>"; a name alone is a keyboard key (the first key, else the second)
        int way = -1;
        std::string name = part;
        size_t colon = part.find(':');
        if (colon != std::string::npos && colon > 0 && colon + 1 < part.size())
        {
            std::string prefix = Trim(part.substr(0, colon));
            for (int i = 0; i < USER_SETTINGS_NUM_WAYS; i++)
            {
                if (SameText(prefix, WayPrefixes[i]))
                    way = i;
            }
            if (way < 0)
            {
                *error = "\"" + prefix + "\" isn't Key, Key2, Mouse or Pad";
                return false;
            }
            name = Trim(part.substr(colon + 1));
        }
        else
        {
            way = IsBound(WAY_KEYBOARD, newInitiator[WAY_KEYBOARD]) ? WAY_KEYBOARD2 : WAY_KEYBOARD;
        }

        unsigned value;
        bool known = way == WAY_MOUSE ? ParseButton(name, MouseNames, USER_SETTINGS_MOUSE_HIGHEST, &value)
                     : way == WAY_PAD ? ParseButton(name, PadNames, USER_SETTINGS_JOY_HIGHEST, &value)
                                      : ParseKey(name, &value);
        if (!known)
        {
            *error = "\"" + name + "\" isn't a " +
                     (way == WAY_MOUSE ? "mouse button" : way == WAY_PAD ? "pad button" : "key");
            return false;
        }
        if (IsBound(way, newInitiator[way]))
        {
            *error = std::string(WayPrefixes[way]) + " is there twice (an action has one of each)";
            return false;
        }
        newInitiator[way] = value;
        newOrder[way] = ++place;
    }

    for (int way = 0; way < USER_SETTINGS_NUM_WAYS; way++)
    {
        initiator[way] = newInitiator[way];
        order[way] = newOrder[way];
    }
    return true;
}

// ---- gta_sa.set ----

namespace {

// a reader of the file's fields in order, as CFileMgr::Read reads them; past the end, `whole` is false
struct SetFileReader
{
    const unsigned char *data;
    size_t size, at;
    bool whole;

    void Read(void *value, size_t length)
    {
        if (at + length > size)
        {
            whole = false;
            memset(value, 0, length);
            at = size;
            return;
        }
        memcpy(value, data + at, length);
        at += length;
    }
    int Int32()
    {
        int value;  // the file's int32s are little-endian, as every platform the game builds for has them
        Read(&value, 4);
        return value;
    }
    unsigned UInt32()
    {
        unsigned value;
        Read(&value, 4);
        return value;
    }
    float Float()
    {
        float value;
        Read(&value, 4);
        return value;
    }
    unsigned Byte()
    {
        unsigned char value;
        Read(&value, 1);
        return value;
    }
    int SignedByte()
    {
        signed char value;
        Read(&value, 1);
        return value;
    }
};

// Frontend.h's SETTINGS_CHECK1 to 3, and SETTINGS_FILE_VERSION
const unsigned SET_FILE_CHECK1 = 0x54, SET_FILE_CHECK2 = 0x1d, SET_FILE_CHECK3 = 0x5f;
const int SET_FILE_VERSION = 6;
// PCSave.cpp's TopLineEmptyFile
const char SET_FILE_EMPTY[] = "THIS FILE IS NOT VALID YET";

bool IsFiniteNumber(float value) { return value - value == 0.0f; }

}  // namespace

void ReadSetFile(const unsigned char *data, size_t size, CSetFile *file)
{
    memset(file, 0, sizeof(*file));
    file->exists = true;
    if (size >= sizeof(SET_FILE_EMPTY) - 1 && memcmp(data, SET_FILE_EMPTY, sizeof(SET_FILE_EMPTY) - 1) == 0)
        return;

    SetFileReader reader;
    reader.data = data;
    reader.size = size;
    reader.at = 0;
    reader.whole = true;
    int version = reader.Int32();
    if (version < SET_FILE_VERSION || !reader.whole)
        return;  // ControlsManager.LoadSettings takes nothing from it (and the menu its defaults)

    // ControlsManager.LoadSettings: every record's action number first, then the bindings
    for (int way = 0; way < USER_SETTINGS_NUM_WAYS; way++)
    {
        for (int action = 0; action < USER_SETTINGS_NUM_ACTIONS; action++)
        {
            if (reader.Int32() != action || !reader.whole)
                return;
            file->initiator[action][way] = reader.UInt32();
            file->order[action][way] = reader.UInt32();
        }
    }
    // #4427's fix in LoadSettings: a key, button or order its way of control can't have is left unbound
    for (int way = 0; way < USER_SETTINGS_NUM_WAYS; way++)
    {
        const unsigned highest = way == WAY_MOUSE ? USER_SETTINGS_MOUSE_HIGHEST
                                 : way == WAY_PAD ? USER_SETTINGS_JOY_HIGHEST
                                                  : USER_SETTINGS_KEY_NONE;
        for (int action = 0; action < USER_SETTINGS_NUM_ACTIONS; action++)
        {
            if (file->initiator[action][way] > highest || file->order[action][way] > USER_SETTINGS_ORDER_HIGHEST)
            {
                file->initiator[action][way] = Unbound(way);
                file->order[action][way] = 0;
            }
        }
    }
    file->controlsValid = true;

    CMenuSettings &menu = file->menu;
    unsigned bytes[16];
    menu.mouseAccel = reader.Float();
    bytes[0] = reader.Byte();  // upAndDownInverted
    bytes[1] = reader.Byte();  // mouseSteering
    bytes[2] = reader.Byte();  // mouseFlying
    menu.sfxVolume = reader.SignedByte();
    menu.musicVolume = reader.SignedByte();
    menu.radioStation = reader.SignedByte();
    menu.autoRetune = reader.Byte() != 0;
    menu.bass = reader.Byte() != 0;
    menu.brightness = reader.Int32();
    bytes[3] = reader.Byte();  // mipMap
    bytes[4] = reader.Byte();  // autoMediaScan
    menu.antiAliasing = reader.Int32();
    menu.fxQuality = reader.Int32();
    unsigned check1 = reader.Byte();
    menu.lod = reader.Float();
    menu.subtitles = reader.Byte() != 0;
    menu.wideScreen = reader.Byte() != 0;
    file->frameLimiter = reader.Byte() != 0;
    file->resolution = reader.Int32();
    menu.controlMethod = reader.SignedByte();
    menu.language = reader.SignedByte();
    menu.hud = reader.Byte() != 0;
    menu.radarMode = reader.Int32();
    menu.playMode = reader.SignedByte();
    bytes[5] = reader.Byte();  // savePhotos
    unsigned check2 = reader.Byte();
    for (int i = 0; i < 6; i++)
        bytes[6 + i] = reader.Byte();  // the joypad's inversions
    menu.legend = reader.Byte() != 0;
    menu.lastUserTrack = reader.UInt32();
    file->subSystem = reader.Int32();
    unsigned check3 = reader.Byte();

    menu.upAndDownInverted = bytes[0] != 0;
    menu.mouseSteering = bytes[1] != 0;
    menu.mouseFlying = bytes[2] != 0;
    menu.mipMap = bytes[3] != 0;
    menu.autoMediaScan = bytes[4] != 0;
    menu.savePhotos = bytes[5] != 0;
    for (int i = 0; i < 6; i++)
        menu.joyInvert[i] = bytes[6 + i] != 0;

    // LoadSettings's checks (the check bytes, and #4427's: values PC can write)
    bool savedBools = true;
    for (int i = 0; i < 12; i++)
        savedBools = savedBools && bytes[i] <= 1;
    file->menuValid = reader.whole && check1 == SET_FILE_CHECK1 && check2 == SET_FILE_CHECK2 &&
                      check3 == SET_FILE_CHECK3 && menu.radioStation >= 0 &&
                      menu.radioStation < USER_SETTINGS_NUM_RADIO_STATIONS && menu.fxQuality >= 0 &&
                      menu.fxQuality < USER_SETTINGS_NUM_FX_QUALITIES && IsFiniteNumber(menu.mouseAccel) &&
                      IsFiniteNumber(menu.lod) && savedBools;
}

// ---- the import ----

namespace {

struct NamedKey
{
    const char *name;  // the registry's (settings.ini's) name
    const char *section;
    const char *key;
    bool inverted;  // a 0/1 kept as its opposite
    // what the setting takes: a string, a bool (0 or 1) or a number from lowest to highest
    enum
    {
        TEXT,
        BOOL,
        NUMBER,
#ifdef PLATFORM_3DS
        CLAMPED,
#endif
    } kind;
    long lowest, highest;
    // the value in sa.ini (VerticalSync's, not AllowTearing's) the game takes when there's none, as its reader's
    // default (Frontend_PC.cpp, Pad.cpp...); NULL where there's no default to write (the selection window's choices)
    const char *byDefault;
};

const NamedKey NamedKeys[] = {
    {"Renderer", "Display", "Renderer", false, NamedKey::TEXT, 0, 0, NULL},
    {"Adapter", "Display", "Display", false, NamedKey::NUMBER, 0, 63, NULL},  // the Windows exes'
    {"Display", "Display", "Display", false, NamedKey::NUMBER, 0, 63, NULL},  // the ports'
    {"VideoMode", "Display", "Resolution", false, NamedKey::TEXT, 0, 0, NULL},
    {"SkipDeviceWindow", "Display", "SkipDeviceWindow", false, NamedKey::BOOL, 0, 1, "0"},
    {"FrameLimit", "Display", "FrameLimit", false, NamedKey::NUMBER, 0, 1000, NULL},
    {"AllowTearing", "Display", "VerticalSync", true, NamedKey::BOOL, 0, 1, "1"},
    {"FramePacing", "Display", "FramePacing", false, NamedKey::BOOL, 0, 1, "0"},
    {"FXAA", "Display", "FXAA", false, NamedKey::BOOL, 0, 1, "0"},
    {"SmoothGradients", "Display", "SmoothGradients", false, NamedKey::BOOL, 0, 1, "1"},
#ifdef PLATFORM_3DS
    {"DrawDistanceToFog", "Display", "DrawDistanceToFog", false, NamedKey::BOOL, 0, 1, "0"},
    {"MenuStyle", "Display", "MenuStyle", false, NamedKey::BOOL, 0, 1, "0"},
#else
    {"DrawDistanceToFog", "Display", "DrawDistanceToFog", false, NamedKey::BOOL, 0, 1, "1"},  // #5729
    {"MenuStyle", "Display", "MenuStyle", false, NamedKey::BOOL, 0, 1, "1"},  // #5680
#endif
    {"HudAspect", "Display", "HudAspect", false, NamedKey::BOOL, 0, 1, "0"},  // Display's HUD page
    {"HudScale", "Display", "HudScale", false, NamedKey::NUMBER, 50, 150, "100"},
    {"SubtitleSize", "Display", "SubtitleSize", false, NamedKey::NUMBER, 50, 200, "100"},
    {"SubtitleColour", "Display", "SubtitleColour", false, NamedKey::NUMBER, 0, 5, "0"},
    {"SubtitleBackground", "Display", "SubtitleBackground", false, NamedKey::NUMBER, 0, 3, "0"},
    {"SubtitleOpacity", "Display", "SubtitleOpacity", false, NamedKey::NUMBER, 25, 100, "75"},
    {"MouseSmoothing", "Controls", "MouseSmoothing", false, NamedKey::NUMBER, 0, 50, "0"},
    {"Vibration", "Controls", "Vibration", false, NamedKey::BOOL, 0, 1, "1"},
#ifdef PLATFORM_3DS
    {"CirclePadSensitivity", "Controls", "CirclePadSensitivity", false, NamedKey::CLAMPED, 25, 200, "100"},
    {"CStickSensitivity", "Controls", "CStickSensitivity", false, NamedKey::CLAMPED, 25, 200, "100"},
    {"CStickDeadzone", "Controls", "CStickDeadzone", false, NamedKey::CLAMPED, 5, 40, "15"},
    {"StickCurve", "Controls", "StickCurve", false, NamedKey::CLAMPED, 0, 2, "1"},
    {"GyroAim", "Controls", "GyroAim", false, NamedKey::BOOL, 0, 1, "0"},
    {"GyroSensitivity", "Controls", "GyroSensitivity", false, NamedKey::CLAMPED, 1, 10, "5"},
    {"GyroLockBreak", "Controls", "GyroLockBreak", false, NamedKey::CLAMPED, 0, 3, "2"},
    {"GyroBias", "Controls", "GyroBias", false, NamedKey::TEXT, 0, 0, NULL},
    {"ControlMap", "Controls", "ControlMap", false, NamedKey::TEXT, 0, 0, NULL},
#endif
#ifdef PLATFORM_3DS
    {"SkipIntro", "Game", "SkipIntro", false, NamedKey::BOOL, 0, 1, "0"},
#else
    {"SkipIntro", "Game", "SkipIntro", false, NamedKey::BOOL, 0, 1, "1"},  // on by default since #5683
#endif
    {"DiscordPresence", "Game", "DiscordPresence", false, NamedKey::BOOL, 0, 1, "1"},
    {"StreamingBudgetMs", "Game", "StreamingBudgetMs", false, NamedKey::NUMBER, 0, 50, "3"},  // #5706
#ifdef PLATFORM_3DS
    {"SkyStreaming", "Game", "SkyStreaming", false, NamedKey::BOOL, 0, 1, "0"},
    {"StreamingMemoryMB", "Game", "StreamingMemoryMB", false, NamedKey::NUMBER, 50, 512, "50"},
    {"StreamingLookAheadMs", "Game", "StreamingLookAheadMs", false, NamedKey::NUMBER, 0, 5000, "0"},
    {"StreamingBigBuildingsInView", "Game", "StreamingBigBuildingsInView", false, NamedKey::BOOL, 0, 1, "0"},
#else
    {"SkyStreaming", "Game", "SkyStreaming", false, NamedKey::BOOL, 0, 1, "1"},  // #5704
    // #5708: streaming.cpp's STREAMING_MEMORY_* (the most: 64-bit, 32-bit)
    {"StreamingMemoryMB", "Game", "StreamingMemoryMB", false, NamedKey::NUMBER, 50, sizeof(void *) == 8 ? 1024 : 512,
     "512"},
    // #5721: Renderer.cpp's STREAMING_LOOK_AHEAD_MS
    {"StreamingLookAheadMs", "Game", "StreamingLookAheadMs", false, NamedKey::NUMBER, 0, 5000, "2000"},
    {"StreamingBigBuildingsInView", "Game", "StreamingBigBuildingsInView", false, NamedKey::BOOL, 0, 1, "1"},  // #5721
#endif
    // #5712: streaming.cpp's STREAMING_BUFFER_MOST_KB; 0 is PC's size, from the largest file
    {"ShowMissingAssets", "Game", "ShowMissingAssets", false, NamedKey::BOOL, 0, 1, "1"},  // #5711, #5712
    {"StreamingBufferKB", "Game", "StreamingBufferKB", false, NamedKey::NUMBER, 0, 65536, "0"},
    {"RendererNote", "Port", "RendererNote", false, NamedKey::TEXT, 0, 0, NULL},
    {"RendererStarting", "Port", "RendererStarting", false, NamedKey::TEXT, 0, 0, NULL},
    {"CrashReportShown", "Port", "CrashReportShown", false, NamedKey::TEXT, 0, 0, NULL},
};

const NamedKey *FindNamed(const char *name)
{
    for (size_t i = 0; i < sizeof(NamedKeys) / sizeof(NamedKeys[0]); i++)
    {
        if (strcmp(NamedKeys[i].name, name) == 0)
            return &NamedKeys[i];
    }
    return NULL;
}

// a 0/1 value's opposite, as the registry's AllowTearing is VerticalSync's: "1" for "0", "0" for anything else (both
// ways, a value that isn't 1 is the default: AllowTearing's "anything else is vertical sync on")
std::string Inverted(const std::string &value) { return value == "1" ? "0" : value == "0" ? "1" : value; }

}  // namespace

void UserSettingsNamedKey(const char *name, const char **section, const char **key, bool *inverted)
{
    const NamedKey *named = FindNamed(name);
    *section = named ? named->section : "Port";
    *key = named ? named->key : name;
    *inverted = named ? named->inverted : false;
}

void UserSettingsImport(const std::vector<CLegacySetting> &legacy, const CSetFile &setFile, CIniDocument *document)
{
    document->AddSkeleton();

    std::string legacyFrameLimit;
    for (size_t i = 0; i < legacy.size(); i++)
    {
        const char *section, *key;
        bool inverted;
        UserSettingsNamedKey(legacy[i].name.c_str(), &section, &key, &inverted);
        if (legacy[i].name == "FrameLimit")
            legacyFrameLimit = legacy[i].value;
        // AllowTearing: "1" allows tearing (VerticalSync 0); anything else was vertical sync on
        document->Set(section, key,
                      inverted ? std::string(legacy[i].value == "1" ? "0" : "1") : legacy[i].value);
    }

    if (setFile.controlsValid)
    {
        for (int action = 0; action < USER_SETTINGS_NUM_ACTIONS; action++)
            document->Set("Bindings", UserSettingsActionNames[action],
                          FormatBindings(setFile.initiator[action], setFile.order[action]));
    }

    if (setFile.menuValid)
    {
        MenuSettingsWrite(setFile.menu, *document);
        // the frame limit as GetFrameLimit gave it: gta_sa.set's Frame Limiter on is 30, off the registry's limit
        long limit = 0;
        if (setFile.frameLimiter)
            limit = 30;
        else if (ParseInt(legacyFrameLimit, &limit) && (!IsUserSettingsFrameLimit((int)limit) || limit == 30))
            limit = 0;
        document->Set("Display", "FrameLimit", IntText(limit));
        // the menu's resolution, a number in the mode list: its size is known once the list is (the first start's
        // psSelectDevice), unless settings.ini kept it (the ports' VideoMode)
        if (setFile.resolution > 0 && !document->Has("Display", "Resolution"))
            document->Set("Port", "ImportedVideoMode", IntText(setFile.resolution));
    }
    else
    {
        // PC's defaults (the Frame Limiter on), as the game has them with no gta_sa.set or a damaged one, whatever
        // limit the registry kept
        document->Remove("Display", "FrameLimit");
        // a damaged one's: LoadSettings's defaults take the radio station Playback FM, where a first start's is random
        if (setFile.exists)
            document->Set("Audio", "RadioStation", "1");
    }
}

// ---- sa.ini itself ----

namespace {

bool loaded;
bool changed;
bool saidUnwritable;
#ifdef PLATFORM_3DS
// the document as the card has it, empty while that is not known
std::string &SavedText()
{
    static std::string text;
    return text;
}
#endif
// as functions' statics, so that a use from another unit's static initialisation finds them made
std::string &FolderForTests()
{
    static std::string folder;
    return folder;
}

CIniDocument &TheDocument()
{
    static CIniDocument document;
    return document;
}

std::string FolderPath(const char *name)
{
    std::string folder = FolderForTests().empty() ? std::string(InitUserDirectories()) : FolderForTests();
#ifdef _WIN32
    return folder + "\\" + name;
#else
    return folder + "/" + name;
#endif
}

bool ReadWholeFile(const std::string &path, std::string *text, bool *missing)
{
    *missing = false;
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
    {
        *missing = errno == ENOENT;
        return false;
    }
    char buffer[4096];
    size_t length;
    text->clear();
    while ((length = fread(buffer, 1, sizeof(buffer), file)) > 0)
        text->append(buffer, length);
    fclose(file);
    return true;
}

void Load()
{
    if (loaded)
        return;
    loaded = true;

    std::string path = UserSettingsPath();
    std::string text;
    bool missing;
    if (ReadWholeFile(path, &text, &missing))
    {
        if (memchr(text.data(), 0, text.size()))
        {
            // not a text file (a disk's damage, another program's file): kept aside as sa.ini.bad, and the defaults
            std::string aside = path + ".bad";
#ifdef PLATFORM_3DS
            bool kept = MoveFileExA(path.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
            remove(aside.c_str());
            bool kept = rename(path.c_str(), aside.c_str()) == 0;
#endif
            fprintf(stderr, "sa.ini: the user folder's sa.ini isn't a text file; %s, and the defaults are used\n",
                    kept ? "it's kept as sa.ini.bad" : "it's left as it is");
            TheDocument().AddSkeleton();
            changed = true;
            return;
        }
        TheDocument().Parse(text);
#ifdef PLATFORM_3DS
        SavedText() = TheDocument().Write();
#endif
        const std::vector<int> &unread = TheDocument().UnreadLines();
        for (size_t i = 0; i < unread.size(); i++)
            fprintf(stderr, "sa.ini: line %d isn't a setting (key=value), a section or a comment; it's kept as it is\n",
                    unread[i]);
        return;
    }
    if (!missing)
    {
        // there, but not readable: the defaults, and nothing imported over it
        fprintf(stderr, "sa.ini: the user folder's sa.ini can't be read (%s); the defaults are used\n", strerror(errno));
        TheDocument().AddSkeleton();
        return;
    }

    // the first start with sa.ini: what gta_sa.set and the registry (settings.ini) kept
    std::vector<CLegacySetting> legacy;
    LegacySettingsRead(&legacy);
    CSetFile setFile;
    std::string setText;
    memset(&setFile, 0, sizeof(setFile));
    if (ReadWholeFile(FolderPath("gta_sa.set"), &setText, &missing))
        ReadSetFile((const unsigned char *)setText.data(), setText.size(), &setFile);
    UserSettingsImport(legacy, setFile, &TheDocument());
    changed = true;
    fprintf(stderr, "sa.ini: none in the user folder; made from %s and %u values of the %s\n",
            !setFile.exists        ? "no gta_sa.set"
            : setFile.menuValid    ? "gta_sa.set"
            : setFile.controlsValid ? "gta_sa.set's controls (its settings were damaged)"
                                    : "no readable gta_sa.set",
            (unsigned)legacy.size(),
#ifdef _WIN32
            "registry"
#else
            "old settings.ini"
#endif
    );
}

}  // namespace

std::string UserSettingsPath() { return FolderPath("sa.ini"); }

void UserSettingsSetFolder(const char *folder)
{
    FolderForTests() = folder ? folder : "";
    loaded = false;
    changed = false;
    TheDocument() = CIniDocument();
#ifdef PLATFORM_3DS
    SavedText().clear();
#endif
}

CIniDocument &UserSettings()
{
    Load();
    return TheDocument();
}

bool UserSettingsGet(const char *section, const char *key, std::string *value)
{
    return UserSettings().Get(section, key, value);
}

void UserSettingsSet(const char *section, const char *key, const std::string &value)
{
    std::string now;
    if (UserSettings().Get(section, key, &now) && now == value)
        return;
    TheDocument().Set(section, key, value);
    changed = true;
}

void UserSettingsRemove(const char *section, const char *key)
{
    if (!UserSettings().Has(section, key))
        return;
    TheDocument().Remove(section, key);
    changed = true;
}

void UserSettingsMarkChanged()
{
    Load();
    changed = true;
}

bool UserSettingsSave()
{
    Load();
    if (!changed)
        return true;

    // to sa.ini.new, then over sa.ini: a crash or a full disk while writing leaves the old file whole
    std::string path = UserSettingsPath();
#ifdef PLATFORM_3DS
    std::string temporary = path + ".tmp";
#else
    std::string temporary = path + ".new";
#endif
    std::string text = TheDocument().Write();
#ifdef PLATFORM_3DS
    // SaveSettings marks a change even when every value is the same, so the text decides
    if (text == SavedText())
    {
        changed = false;
        return true;
    }
#endif
    FILE *file = fopen(temporary.c_str(), "wb");
    bool written = file && fwrite(text.data(), 1, text.size(), file) == text.size() && fflush(file) == 0;
    if (file)
    {
#ifdef _WIN32
        written = written && _commit(_fileno(file)) == 0;
#elif !defined(PLATFORM_3DS)
        written = written && fsync(fileno(file)) == 0;
#endif
        written = fclose(file) == 0 && written;
    }
#if defined(_WIN32) || defined(PLATFORM_3DS)
    written = written && MoveFileExA(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    written = written && rename(temporary.c_str(), path.c_str()) == 0;
#endif
    if (!written)
    {
        if (file)
            remove(temporary.c_str());
        if (!saidUnwritable)
            fprintf(stderr, "sa.ini: the user folder's sa.ini can't be written; the settings aren't kept\n");
        saidUnwritable = true;
        return false;
    }
#ifdef PLATFORM_3DS
    SavedText().swap(text);
#endif
    changed = false;
    return true;
}

bool UserSettingsHasMenuAndControls()
{
    CIniDocument &settings = UserSettings();
    for (int i = 0; i < NUM_USER_SETTINGS_KEYS; i++)
    {
        const char *section = UserSettingsKeys[i].section;
        if ((strcmp(section, "Audio") == 0 || strcmp(section, "Bindings") == 0) &&
            !settings.Has(section, UserSettingsKeys[i].key))
            return false;
    }
    return true;
}

bool UserSettingsGetNamed(const char *name, char *value, unsigned size)
{
    const char *section, *key;
    bool inverted;
    UserSettingsNamedKey(name, &section, &key, &inverted);
    std::string text;
    if (size == 0 || !UserSettingsGet(section, key, &text))
        return false;

    // a value the setting doesn't take is said (once a start) and taken as missing: the caller's default
    const NamedKey *named = FindNamed(name);
    if (named && named->kind != NamedKey::TEXT)
    {
        long number;
#ifdef PLATFORM_3DS
        if (named->kind == NamedKey::CLAMPED)
        {
            if (!ParseInt(text, &number))
            {
                static std::vector<std::string> saidClamped;
                bool before = false;
                for (size_t i = 0; i < saidClamped.size(); i++)
                    before = before || saidClamped[i] == name;
                if (!before)
                {
                    char what[64];
                    sprintf(what, "a number from %ld to %ld", named->lowest, named->highest);
                    SayUnread(section, key, text, what);
                    saidClamped.push_back(name);
                }
                return false;
            }
            if (number < named->lowest)
                number = named->lowest;
            else if (number > named->highest)
                number = named->highest;
            text = IntText(number);
        }
        else
#endif
        if (!ParseInt(text, &number) || number < named->lowest || number > named->highest)
        {
            static std::vector<std::string> said;
            bool before = false;
            for (size_t i = 0; i < said.size(); i++)
                before = before || said[i] == name;
            if (!before)
            {
                char what[64];
                if (named->kind == NamedKey::BOOL)
                    sprintf(what, "0 or 1");
                else
                    sprintf(what, "a number from %ld to %ld", named->lowest, named->highest);
                SayUnread(section, key, text, what);
                said.push_back(name);
            }
            return false;
        }
    }
    if (inverted)
        text = Inverted(text);
    strncpy(value, text.c_str(), size - 1);
    value[size - 1] = '\0';
    return true;
}

void UserSettingsFillDefaults()
{
    for (size_t i = 0; i < sizeof(NamedKeys) / sizeof(NamedKeys[0]); i++)
    {
        if (NamedKeys[i].byDefault && !UserSettings().Has(NamedKeys[i].section, NamedKeys[i].key))
            UserSettingsSet(NamedKeys[i].section, NamedKeys[i].key, NamedKeys[i].byDefault);
    }
}

void UserSettingsSetNamed(const char *name, const char *value)
{
    const char *section, *key;
    bool inverted;
    UserSettingsNamedKey(name, &section, &key, &inverted);
    // AllowTearing's "1" is VerticalSync 0, anything else 1
    UserSettingsSet(section, key, inverted ? std::string(strcmp(value, "1") == 0 ? "0" : "1") : std::string(value));
#ifdef PLATFORM_3DS
    if (UserSettingsHeld())
        return;
#endif
    UserSettingsSave();
}
