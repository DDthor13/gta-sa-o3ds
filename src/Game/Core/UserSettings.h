// sa.ini (#5664; the user's decision, 2026-12-13): every setting the game keeps, in one text file in the user folder
// (InitUserDirectories': Documents\GTA San Andreas User Files on Windows, the ports' PortUserDirectory), on every
// platform. PC kept its menu settings and controls in gta_sa.set (CMenuManager::SaveSettings and LoadSettings, a
// binary file) and the builds' own settings in the registry (osw.cpp's ReadRegistryValue and WriteRegistryString) or,
// on the ports, in settings.ini. A start with no sa.ini makes it once from those (gta_sa.set if it's there, and the
// registry's or settings.ini's values); after that only sa.ini is read and written, and the old files and registry
// values are left as they are. docs/settings.md lists every key.
//
// Nothing here is the game's: the file's sections and keys, the import and the text forms of PC's values. It uses the
// C++ library only (no game header), so port/linux/tests/user_settings.cpp tests it as it is; the game's units check
// the numbers below against their enums (ControllerConfig.cpp, Frontend_PC.cpp).
#pragma once

#include <stddef.h>
#include <string>
#include <vector>

// ---- the text file: sections of "key=value" lines, kept as they were read ----

// An ini file's lines as they are: comments, blank lines, lines that aren't settings and keys this build doesn't know
// are kept and written back as they were. Sections and keys are found whatever their case. A key the game sets that
// the file doesn't have is put in its section in the order of UserSettingsKeys (with its comment above it), so a file
// the game makes reads in that order
class CIniDocument
{
public:
    void Parse(const std::string &text);
    std::string Write() const;
    // the key's value (the first if it's there twice); false if it isn't there
    bool Get(const char *section, const char *key, std::string *value) const;
    bool Has(const char *section, const char *key) const;
    void Set(const char *section, const char *key, const std::string &value);
    void Remove(const char *section, const char *key);
    // the "[section]" headers of UserSettingsSections, in order, with their descriptions, for a new file
    void AddSkeleton();
    // what Parse found that isn't a section, a key, a comment or a blank line: its line numbers (1 on)
    const std::vector<int> &UnreadLines() const { return unread; }

private:
    struct Line
    {
        std::string text;     // as written
        std::string section;  // the section it's in
        std::string key;      // a key line's key, else empty
        std::string value;
        bool header;
    };
    std::vector<Line> lines;
    std::vector<int> unread;
    int FindKey(const char *section, const char *key) const;
    int FindSection(const char *section) const;
};

// ---- the keys ----

struct UserSettingsKey
{
    const char *section;
    const char *key;
    const char *comment;  // the line above it in a file the game writes; NULL for none
};
// every key the game writes, in the file's order
extern const UserSettingsKey UserSettingsKeys[];
extern const int NUM_USER_SETTINGS_KEYS;
// the sections in the file's order
extern const char *const UserSettingsSections[];
extern const int NUM_USER_SETTINGS_SECTIONS;

// ---- the menu's settings (gta_sa.set's, CMenuManager::SaveSettings's order): as values, in sa.ini's text ----

struct CMenuSettings
{
    float mouseAccel;           // CCamera::m_fMouseAccelHorzntl
    bool upAndDownInverted;     // MousePointerStateHelper.m_bUpAndDownInverted (the menu's Invert Mouse is its opposite)
    bool mouseSteering;         // CVehicle::m_bEnableMouseSteering
    bool mouseFlying;           // CVehicle::m_bEnableMouseFlying
    int sfxVolume;              // m_PrefsSfxVolume, 0 to 64
    int musicVolume;            // m_PrefsMusicVolume, 0 to 64
    int radioStation;           // m_PrefsRadioStation, eRadioStations
    bool autoRetune;            // m_PrefsAutoRetune
    bool bass;                  // m_PrefsUseBass
    int brightness;             // m_field3c, 0 to 384
    bool mipMap;                // m_PrefsMipMap
    bool autoMediaScan;         // m_PrefsAutoMediaScan
    int antiAliasing;           // m_PrefsAntiAliasing as gta_sa.set keeps it (1 none; FXAA is its own key)
    int fxQuality;              // g_fx's, FxQuality_e
    float lod;                  // m_PrefsLOD
    bool subtitles;             // m_PrefsShowSubtitles
    bool wideScreen;            // m_PrefsUseWideScreen (kept, ignored: #5554)
    int controlMethod;          // m_ControlMethod
    int language;               // m_PrefsLanguage, LANGUAGE
    bool hud;                   // m_PrefsDisplayHud
    int radarMode;              // m_field24
    int playMode;               // m_PrefsPlayMode
    bool savePhotos;            // m_PrefsSavePhotosToGallery
    bool joyInvert[6];          // m_PrefsJoyLeftXInvert to m_PrefsJoyRightAxisInvert, in that order
    bool legend;                // m_PrefsShowLegend
    unsigned lastUserTrack;     // m_PrefsLastUserTrackID
};

// The ranges sa.ini takes (the menu's own; a value outside one is taken as unreadable)
#define USER_SETTINGS_VOLUME_MAX 64
#define USER_SETTINGS_BRIGHTNESS_MAX 384
#define USER_SETTINGS_NUM_RADIO_STATIONS 14  // eRadioStations: RS_POLICE_BAND to RS_OFF
#define USER_SETTINGS_NUM_FX_QUALITIES 4
#define USER_SETTINGS_NUM_LANGUAGES 5
#define USER_SETTINGS_LOD_MIN 0.925f
#ifdef PLATFORM_3DS
#define USER_SETTINGS_LOD_MAX 1.8f
#else
#define USER_SETTINGS_LOD_MAX 4.0f  // #5729: PC's menu went to 1.8 (Frontend.h's LOD_PC_MAX)
#endif
#define USER_SETTINGS_MOUSE_ACCEL_MAX 0.005f  // Camera.h's MAX_HORIZ_MOUSE_ACCEL

// the settings into the document's keys
void MenuSettingsWrite(const CMenuSettings &settings, CIniDocument &document);
// the document's keys into the settings: each one that's there and readable; one that isn't readable is left as it
// was (the default), with a line on stderr. True if any of them was there (a file the menu saved)
bool MenuSettingsRead(const CIniDocument &document, CMenuSettings *settings);

// the frame limits Display Setup's Frame Limiter cycles through (Frontend_PC.cpp's FrameLimits), 0 for none
extern const int UserSettingsFrameLimits[];
extern const int NUM_USER_SETTINGS_FRAME_LIMITS;
bool IsUserSettingsFrameLimit(int limit);

// ---- the controls: each action's bindings on one line ----

// CControllerConfigManager's: its actions (e_ControllerAction), ways of control (eControllerType: the keyboard, the
// keyboard's second key, the mouse, the joypad) and the unbound values of each
#define USER_SETTINGS_NUM_ACTIONS 59
#define USER_SETTINGS_NUM_WAYS 4
#define USER_SETTINGS_KEY_FIRST 1000           // rsESC: RsKeyCodes from here; the keys below 256 are characters
#define USER_SETTINGS_KEY_NONE 1056            // rsNULL
#define USER_SETTINGS_MOUSE_HIGHEST 7          // SECOND_MS_X_BUTTON (NO_BUTTON, 0, is none)
#define USER_SETTINGS_JOY_HIGHEST 16           // JOYBUTTON_SIXTEEN (NO_JOYBUTTONS, 0, is none)
#define USER_SETTINGS_ORDER_HIGHEST 4          // FOURTH (NO_ORDER_SET, 0, is none)

// the actions' names, e_ControllerAction's own (PED_FIREWEAPON...), the [Bindings] keys
extern const char *const UserSettingsActionNames[USER_SETTINGS_NUM_ACTIONS];

// One action's bindings (ConfigurationForAction[action]: each way of control's key or button and its place in the
// action's list, m_uiSetOrder) as a line: the bindings in their order, each as "Key:<key>", "Key2:<key>" (the second
// keyboard key), "Mouse:<button>" or "Pad:<button>", separated by commas; "" for none
std::string FormatBindings(const unsigned initiator[USER_SETTINGS_NUM_WAYS],
                           const unsigned order[USER_SETTINGS_NUM_WAYS]);
// The line back: the bindings in the order they're written. False, with what's wrong in *error, if a part isn't one
// (an unknown name, a way of control given twice); the arrays are then left as they were
bool ParseBindings(const char *text, unsigned initiator[USER_SETTINGS_NUM_WAYS], unsigned order[USER_SETTINGS_NUM_WAYS],
                   std::string *error);

// ---- gta_sa.set, read for the import ----

// PC's file, read as CMenuManager::LoadSettings and CControllerConfigManager::LoadSettings read it, with the checks
// they make (and the fixes of #4427 on them)
struct CSetFile
{
    bool exists;
    // the bindings ControlsManager.LoadSettings takes (a version 6 file whose action numbers are right), with those a
    // way of control can't have unbound
    bool controlsValid;
    unsigned initiator[USER_SETTINGS_NUM_ACTIONS][USER_SETTINGS_NUM_WAYS];
    unsigned order[USER_SETTINGS_NUM_ACTIONS][USER_SETTINGS_NUM_WAYS];
    // the menu's settings LoadSettings takes (the check bytes right and every value one PC can write)
    bool menuValid;
    CMenuSettings menu;
    bool frameLimiter;  // m_PrefsFrameLimiter
    int resolution;     // m_PrefsResolution: a number in the mode list
    int subSystem;      // RwEngineGetCurrentSubSystem when it was saved (not used)
};
void ReadSetFile(const unsigned char *data, size_t size, CSetFile *file);

// ---- the import: a document made from gta_sa.set and the settings kept before sa.ini ----

// One setting kept before sa.ini (the registry's HKCU\SOFTWARE\Rockstar North Ltd\GTA:San Andreas, the ports'
// settings.ini [GTA:San Andreas]): its name there and its value as text
struct CLegacySetting
{
    std::string name;
    std::string value;
};
// The settings named as osw.cpp names them in the registry: where sa.ini keeps each one (a name it doesn't know goes
// in [Port] as it is). AllowTearing is kept as its opposite, VerticalSync
void UserSettingsNamedKey(const char *name, const char **section, const char **key, bool *inverted);
// a document with the old settings in it: what a start with no sa.ini begins with
void UserSettingsImport(const std::vector<CLegacySetting> &legacy, const CSetFile &setFile, CIniDocument *document);

// ---- sa.ini itself: the game's document, read once and written whole (to a temporary file, then renamed) ----

// The platforms': the settings kept before sa.ini, for the import (osw.cpp: the registry's; the ports' settings.cpp:
// settings.ini's)
void LegacySettingsRead(std::vector<CLegacySetting> *settings);

// sa.ini's path; the user folder's (InitUserDirectories), or the given folder's for the tests
std::string UserSettingsPath();
void UserSettingsSetFolder(const char *folder);
// the document, read (or imported) at the first use
CIniDocument &UserSettings();
// a value of the document, and its change (written by UserSettingsSave)
bool UserSettingsGet(const char *section, const char *key, std::string *value);
void UserSettingsSet(const char *section, const char *key, const std::string &value);
void UserSettingsRemove(const char *section, const char *key);
// for a change made through UserSettings() itself
void UserSettingsMarkChanged();
// writes the document if anything changed since it was read or written; false if it couldn't be written
bool UserSettingsSave();
#ifdef PLATFORM_3DS
// osw_3ds.cpp's: true while the menu is open, when a change waits in memory for the next save
bool UserSettingsHeld();
#endif
// whether every key in UserSettingsKeys of the menu's and the controls' sections is in the file
bool UserSettingsHasMenuAndControls();

// osw.cpp's registry values by their name there (ReadRegistryValue, WriteRegistryString): read, checked (a value that
// isn't one the setting takes is said once on stderr and taken as missing, so the caller's default is used), and
// written at once
bool UserSettingsGetNamed(const char *name, char *value, unsigned size);
// the builds' own settings that sa.ini doesn't have yet, with the value the game takes for none (so a file the game
// writes lists every setting): CMenuManager::SaveSettings's
void UserSettingsFillDefaults();
void UserSettingsSetNamed(const char *name, const char *value);
