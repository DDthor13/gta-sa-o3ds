// sa.ini's test (#5664; src/Game/Core/UserSettings.cpp as it is): the text file keeps what it doesn't know and puts new
// keys in their place, the controls' lines read back as they were written, gta_sa.set is read as PC's LoadSettings
// reads it (its checks too), the menu's settings read back from their keys, the import takes the old settings as they
// were (AllowTearing as VerticalSync, the frame limit, the resolution's number), and sa.ini itself is written whole
// through a temporary file and read again, with a value it can't read taken as missing.
#include "../../../src/Game/Core/UserSettings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>
#include <vector>

#undef fopen

// ---- what UserSettings.cpp takes from the game ----

static std::string userFolder;
char *InitUserDirectories() { return (char *)userFolder.c_str(); }

static std::vector<CLegacySetting> legacySettings;
void LegacySettingsRead(std::vector<CLegacySetting> *settings) { *settings = legacySettings; }

// ---- checks ----

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static std::string Value(const CIniDocument &document, const char *section, const char *key)
{
    std::string value;
    return document.Get(section, key, &value) ? value : std::string("<none>");
}

static void TestDocument()
{
    CIniDocument document;
    document.Parse("; a comment\n"
                   "\n"
                   "[Audio]\n"
                   "Unknown = kept \n"
                   "SfxVolume=10\r\n"
                   "this line is junk\n"
                   "[Display]\n"
                   "Brightness=100\n");
    CHECK(Value(document, "audio", "sfxvolume") == "10");  // any case
    CHECK(Value(document, "Audio", "Unknown") == "kept");
    CHECK(document.UnreadLines().size() == 1 && document.UnreadLines()[0] == 6);

    // a known key goes before the unknown one and after the keys before it in UserSettingsKeys; a value changed in
    // place keeps its line
    document.Set("Audio", "RadioVolume", "20");
    document.Set("Audio", "SfxVolume", "11");
    document.Set("Display", "Resolution", "800x600x32");
    document.Set("Newsection", "Thing", "1");
    std::string text = document.Write();
    const char *expected = "; a comment\n"
                           "\n"
                           "[Audio]\n"
                           "Unknown = kept \n"
                           "SfxVolume=11\n"
                           "; 0 to 64\n"
                           "RadioVolume=20\n"
                           "this line is junk\n"
                           "[Display]\n"
                           "; The screen's size and colour depth: <width>x<height>x<depth>, one the display has\n"
                           "Resolution=800x600x32\n"
                           "Brightness=100\n"
                           "\n"
                           "[Newsection]\n"
                           "Thing=1\n";
    CHECK(text == expected);
    if (text != expected)
        fprintf(stderr, "got:\n%s", text.c_str());

    // a key taken out goes with the comment the game put above it
    document.Remove("Audio", "RadioVolume");
    CHECK(document.Write().find("RadioVolume") == std::string::npos);
    CHECK(document.Write().find("; 0 to 64\n") == std::string::npos);
}

static void TestBindings()
{
    unsigned initiator[4], order[4];
    std::string error;

    // the order kept, the second keyboard key apart from the first
    const unsigned keys[4] = {'Z', 1049 /* rsLCTRL */, 1 /* left */, 2 /* JOYBUTTON_TWO, A */};
    const unsigned places[4] = {2, 1, 4, 3};
    std::string line = FormatBindings(keys, places);
    CHECK(line == "Key2:LCtrl, Key:Z, Pad:A, Mouse:Left");
    CHECK(ParseBindings(line.c_str(), initiator, order, &error));
    for (int i = 0; i < 4; i++)
        CHECK(initiator[i] == keys[i] && order[i] == places[i]);

    // none
    const unsigned none[4] = {USER_SETTINGS_KEY_NONE, USER_SETTINGS_KEY_NONE, 0, 0};
    const unsigned noPlaces[4] = {0, 0, 0, 0};
    CHECK(FormatBindings(none, noPlaces) == "");
    CHECK(ParseBindings("", initiator, order, &error));
    CHECK(initiator[0] == USER_SETTINGS_KEY_NONE && initiator[1] == USER_SETTINGS_KEY_NONE && initiator[2] == 0 &&
          initiator[3] == 0 && order[0] == 0 && order[3] == 0);

    // every key, mouse button and pad button by its name, and characters
    for (unsigned key = 0; key < USER_SETTINGS_KEY_NONE; key++) {
        const unsigned one[4] = {key, USER_SETTINGS_KEY_NONE, 0, 0};
        const unsigned first[4] = {1, 0, 0, 0};
        std::string text = FormatBindings(one, first);
        if (!ParseBindings(text.c_str(), initiator, order, &error) || initiator[0] != key || order[0] != 1) {
            fprintf(stderr, "key %u: \"%s\" (%s)\n", key, text.c_str(), error.c_str());
            failures++;
        }
    }
    for (unsigned button = 1; button <= USER_SETTINGS_JOY_HIGHEST; button++) {
        const unsigned one[4] = {USER_SETTINGS_KEY_NONE, USER_SETTINGS_KEY_NONE,
                                 button <= USER_SETTINGS_MOUSE_HIGHEST ? button : 0, button};
        const unsigned first[4] = {0, 0, button <= USER_SETTINGS_MOUSE_HIGHEST ? 1u : 0u,
                                   button <= USER_SETTINGS_MOUSE_HIGHEST ? 2u : 1u};
        std::string text = FormatBindings(one, first);
        CHECK(ParseBindings(text.c_str(), initiator, order, &error));
        CHECK(initiator[3] == button && initiator[2] == one[2] && order[2] == first[2] && order[3] == first[3]);
    }

    // hand-written forms: a bare key (the first key, then the second), lower case, numbers, spaces
    CHECK(ParseBindings(" w ,Up,  pad:3 , mouse:#2", initiator, order, &error));
    CHECK(initiator[0] == 'W' && order[0] == 1 && initiator[1] == 1019 /* rsUP */ && order[1] == 2 &&
          initiator[3] == 3 && order[3] == 3 && initiator[2] == 2 && order[2] == 4);
    CHECK(ParseBindings("Key:#233", initiator, order, &error) && initiator[0] == 233);

    // what isn't one leaves the arrays as they were
    initiator[0] = 77;
    CHECK(!ParseBindings("Key:Nope", initiator, order, &error) && initiator[0] == 77);
    CHECK(!ParseBindings("Key:A, Key:B", initiator, order, &error));
    CHECK(!ParseBindings("Mouse:Left, Mouse:Right", initiator, order, &error));
    CHECK(!ParseBindings("A, B, C", initiator, order, &error));  // a third key
    CHECK(!ParseBindings("Joy:1", initiator, order, &error));
    CHECK(!ParseBindings("Pad:17", initiator, order, &error));
    CHECK(!ParseBindings("Mouse:8", initiator, order, &error));
}

// ---- a gta_sa.set as PC's SaveSettings writes one ----

struct SetWriter
{
    std::vector<unsigned char> bytes;
    void Raw(const void *data, size_t size)
    {
        bytes.insert(bytes.end(), (const unsigned char *)data, (const unsigned char *)data + size);
    }
    void Int32(int value) { Raw(&value, 4); }
    void Float(float value) { Raw(&value, 4); }
    void Byte(unsigned value)
    {
        unsigned char byte = (unsigned char)value;
        Raw(&byte, 1);
    }
};

static CMenuSettings SampleMenu()
{
    CMenuSettings menu;
    memset(&menu, 0, sizeof(menu));
    menu.mouseAccel = 0.0031f;
    menu.upAndDownInverted = true;
    menu.mouseSteering = true;
    menu.mouseFlying = false;
    menu.sfxVolume = 40;
    menu.musicVolume = 24;
    menu.radioStation = 7;
    menu.autoRetune = false;
    menu.bass = true;
    menu.brightness = 312;
    menu.mipMap = false;
    menu.autoMediaScan = true;
    menu.antiAliasing = 3;
    menu.fxQuality = 3;
    menu.lod = 1.6375f;
    menu.subtitles = true;
    menu.wideScreen = true;
    menu.controlMethod = 1;
    menu.language = 4;
    menu.hud = false;
    menu.radarMode = 1;
    menu.playMode = 2;
    menu.savePhotos = false;
    for (int i = 0; i < 6; i++)
        menu.joyInvert[i] = i % 2 == 0;
    menu.legend = true;
    menu.lastUserTrack = 1234567;
    return menu;
}

static std::vector<unsigned char> SampleSetFile(const CMenuSettings &menu, bool frameLimiter, int resolution,
                                                unsigned check2, int badAction)
{
    SetWriter w;
    w.Int32(6);
    for (int way = 0; way < 4; way++) {
        for (int action = 0; action < USER_SETTINGS_NUM_ACTIONS; action++) {
            w.Int32(action == badAction ? 99 : action);
            unsigned initiator = way < 2 ? USER_SETTINGS_KEY_NONE : 0, order = 0;
            if (way == 0) {
                initiator = 'A' + action % 26;
                order = 1;
            } else if (way == 2 && action % 3 == 0) {
                initiator = 1 + action % 7;
                order = 2;
            } else if (way == 3 && action % 2 == 0) {
                initiator = 1 + action % 16;
                order = action % 3 == 0 ? 3 : 2;
            } else if (way == 1 && action == 5) {
                initiator = 0x7fffffffu + 2;  // a damaged one: left unbound
                order = 2;
            }
            w.Raw(&initiator, 4);
            w.Raw(&order, 4);
        }
    }
    w.Float(menu.mouseAccel);
    w.Byte(menu.upAndDownInverted);
    w.Byte(menu.mouseSteering);
    w.Byte(menu.mouseFlying);
    w.Byte(menu.sfxVolume);
    w.Byte(menu.musicVolume);
    w.Byte(menu.radioStation);
    w.Byte(menu.autoRetune);
    w.Byte(menu.bass);
    w.Int32(menu.brightness);
    w.Byte(menu.mipMap);
    w.Byte(menu.autoMediaScan);
    w.Int32(menu.antiAliasing);
    w.Int32(menu.fxQuality);
    w.Byte(0x54);
    w.Float(menu.lod);
    w.Byte(menu.subtitles);
    w.Byte(menu.wideScreen);
    w.Byte(frameLimiter);
    w.Int32(resolution);
    w.Byte(menu.controlMethod);
    w.Byte(menu.language);
    w.Byte(menu.hud);
    w.Int32(menu.radarMode);
    w.Byte(menu.playMode);
    w.Byte(menu.savePhotos);
    w.Byte(check2);
    for (int i = 0; i < 6; i++)
        w.Byte(menu.joyInvert[i]);
    w.Byte(menu.legend);
    w.Raw(&menu.lastUserTrack, 4);
    w.Int32(0);
    w.Byte(0x5f);
    return w.bytes;
}

static bool SameMenu(const CMenuSettings &a, const CMenuSettings &b)
{
    bool same = a.mouseAccel == b.mouseAccel && a.upAndDownInverted == b.upAndDownInverted &&
                a.mouseSteering == b.mouseSteering && a.mouseFlying == b.mouseFlying && a.sfxVolume == b.sfxVolume &&
                a.musicVolume == b.musicVolume && a.radioStation == b.radioStation && a.autoRetune == b.autoRetune &&
                a.bass == b.bass && a.brightness == b.brightness && a.mipMap == b.mipMap &&
                a.autoMediaScan == b.autoMediaScan && a.antiAliasing == b.antiAliasing && a.fxQuality == b.fxQuality &&
                a.lod == b.lod && a.subtitles == b.subtitles && a.wideScreen == b.wideScreen &&
                a.controlMethod == b.controlMethod && a.language == b.language && a.hud == b.hud &&
                a.radarMode == b.radarMode && a.playMode == b.playMode && a.savePhotos == b.savePhotos &&
                a.legend == b.legend && a.lastUserTrack == b.lastUserTrack;
    for (int i = 0; i < 6; i++)
        same = same && a.joyInvert[i] == b.joyInvert[i];
    return same;
}

static void TestSetFile()
{
    CMenuSettings menu = SampleMenu();
    std::vector<unsigned char> bytes = SampleSetFile(menu, false, 7, 0x1d, -1);
    CSetFile file;
    ReadSetFile(&bytes[0], bytes.size(), &file);
    CHECK(file.exists && file.controlsValid && file.menuValid);
    CHECK(SameMenu(file.menu, menu));
    CHECK(!file.frameLimiter && file.resolution == 7);
    CHECK(file.initiator[2][0] == 'C' && file.order[2][0] == 1);
    CHECK(file.initiator[3][2] == 4 && file.order[3][2] == 2);
    CHECK(file.initiator[5][1] == USER_SETTINGS_KEY_NONE && file.order[5][1] == 0);  // the damaged key, unbound

    // a wrong check byte: the controls are taken (ControlsManager.LoadSettings doesn't look at it), the settings not
    bytes = SampleSetFile(menu, false, 7, 0x1c, -1);
    ReadSetFile(&bytes[0], bytes.size(), &file);
    CHECK(file.controlsValid && !file.menuValid);
    // a value PC can't write (#4427): a bool of 2, a NaN
    bytes = SampleSetFile(menu, false, 7, 0x1d, -1);
    bytes[4 + 4 * USER_SETTINGS_NUM_ACTIONS * 12 + 4] = 2;
    ReadSetFile(&bytes[0], bytes.size(), &file);
    CHECK(file.controlsValid && !file.menuValid);
    // a wrong action number: nothing
    bytes = SampleSetFile(menu, false, 7, 0x1d, 30);
    ReadSetFile(&bytes[0], bytes.size(), &file);
    CHECK(!file.controlsValid && !file.menuValid);
    // short, or PC's empty file
    bytes = SampleSetFile(menu, false, 7, 0x1d, -1);
    ReadSetFile(&bytes[0], bytes.size() - 3, &file);
    CHECK(file.controlsValid && !file.menuValid);
    const char empty[] = "THIS FILE IS NOT VALID YET\0\0\0\0\0";
    ReadSetFile((const unsigned char *)empty, sizeof(empty), &file);
    CHECK(file.exists && !file.controlsValid && !file.menuValid);
}

static void TestMenuSettings()
{
    CMenuSettings menu = SampleMenu();
    CIniDocument document;
    document.AddSkeleton();
    MenuSettingsWrite(menu, document);
    CHECK(Value(document, "Controls", "InvertMouse") == "0");  // upAndDownInverted's opposite, as the menu shows it
    CHECK(Value(document, "Game", "Language") == "Spanish");
    CHECK(Value(document, "Controls", "MouseSensitivity") == "0.0031");
    CMenuSettings back;
    memset(&back, 0, sizeof(back));
    CHECK(MenuSettingsRead(document, &back));
    CHECK(SameMenu(back, menu));

    // nothing there: nothing changed
    CIniDocument none;
    none.AddSkeleton();
    CMenuSettings kept = SampleMenu();
    CHECK(!MenuSettingsRead(none, &kept));
    CHECK(SameMenu(kept, menu));

    // what can't be read keeps the value it had; the rest is read
    document.Set("Audio", "SfxVolume", "loud");
    document.Set("Audio", "RadioVolume", "65");
    document.Set("Display", "DrawDistance", "nan");
    document.Set("Display", "HUD", "2");
    document.Set("Game", "Language", "Klingon");
    document.Set("Audio", "RadioStation", "3");
    document.Set("Game", "Language", "french");
    CMenuSettings partly = SampleMenu();
    partly.sfxVolume = 1;
    partly.musicVolume = 2;
    partly.lod = 1.0f;
    partly.hud = true;
    CHECK(MenuSettingsRead(document, &partly));
    CHECK(partly.sfxVolume == 1 && partly.musicVolume == 2 && partly.lod == 1.0f && partly.hud);
    CHECK(partly.radioStation == 3 && partly.language == 1);
}

static void TestImport()
{
    CMenuSettings menu = SampleMenu();
    std::vector<CLegacySetting> legacy;
    const char *pairs[][2] = {{"Renderer", "vulkan"}, {"Display", "1"},       {"FrameLimit", "60"},
                              {"AllowTearing", "1"},  {"FXAA", "1"},          {"SmoothGradients", "0"},
                              {"SkipIntro", "1"},     {"MouseSmoothing", "20"}, {"CrashReportShown", "crash-x.txt"},
                              {"MenuStyle", "0"},     {"SomeOldSetting", "2"}};
    for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
        CLegacySetting setting;
        setting.name = pairs[i][0];
        setting.value = pairs[i][1];
        legacy.push_back(setting);
    }

    // the Frame Limiter off: the registry's limit; no VideoMode: the mode's number kept for psSelectDevice
    std::vector<unsigned char> bytes = SampleSetFile(menu, false, 7, 0x1d, -1);
    CSetFile file;
    ReadSetFile(&bytes[0], bytes.size(), &file);
    CIniDocument document;
    UserSettingsImport(legacy, file, &document);
    CHECK(Value(document, "Display", "Renderer") == "vulkan");
    CHECK(Value(document, "Display", "Display") == "1");
    CHECK(Value(document, "Display", "FrameLimit") == "60");
    CHECK(Value(document, "Display", "VerticalSync") == "0");
    CHECK(Value(document, "Display", "FXAA") == "1");
    CHECK(Value(document, "Display", "SmoothGradients") == "0");
    CHECK(Value(document, "Game", "SkipIntro") == "1");
    CHECK(Value(document, "Controls", "MouseSmoothing") == "20");
    CHECK(Value(document, "Port", "CrashReportShown") == "crash-x.txt");
    CHECK(Value(document, "Display", "MenuStyle") == "0");  // #5680's
    CHECK(Value(document, "Port", "SomeOldSetting") == "2");  // a name it doesn't know, as it is
    CHECK(Value(document, "Port", "ImportedVideoMode") == "7");
    CHECK(Value(document, "Audio", "RadioStation") == "7");
    CHECK(Value(document, "Bindings", "PED_FIREWEAPON") == "Key:A, Mouse:Left, Pad:B");
    CHECK(Value(document, "Bindings", "PED_CYCLE_WEAPON_LEFT") == "Key:D, Mouse:WheelUp");
    CMenuSettings back;
    memset(&back, 0, sizeof(back));
    CHECK(MenuSettingsRead(document, &back) && SameMenu(back, menu));

    // the Frame Limiter on is 30, whatever the registry's; a saved size (the ports' VideoMode) instead of the number
    CLegacySetting size;
    size.name = "VideoMode";
    size.value = "1024x768x32";
    legacy.push_back(size);
    bytes = SampleSetFile(menu, true, 7, 0x1d, -1);
    ReadSetFile(&bytes[0], bytes.size(), &file);
    UserSettingsImport(legacy, file, &document);
    CHECK(Value(document, "Display", "FrameLimit") == "30");
    CHECK(Value(document, "Display", "Resolution") == "1024x768x32");
    CHECK(!document.Has("Port", "ImportedVideoMode"));

    // the Frame Limiter off with a limit that isn't one: none
    legacy[2].value = "45";
    bytes = SampleSetFile(menu, false, 7, 0x1d, -1);
    ReadSetFile(&bytes[0], bytes.size(), &file);
    UserSettingsImport(legacy, file, &document);
    CHECK(Value(document, "Display", "FrameLimit") == "0");

    // damaged settings: the controls, the defaults (no frame limit, so the Frame Limiter's default) and Playback FM
    bytes = SampleSetFile(menu, false, 7, 0x1c, -1);
    ReadSetFile(&bytes[0], bytes.size(), &file);
    UserSettingsImport(legacy, file, &document);
    CHECK(document.Has("Bindings", "PED_FIREWEAPON") && !document.Has("Display", "Brightness"));
    CHECK(!document.Has("Display", "FrameLimit") && Value(document, "Audio", "RadioStation") == "1");

    // no gta_sa.set at all: the registry's settings only
    memset(&file, 0, sizeof(file));
    UserSettingsImport(legacy, file, &document);
    CHECK(!document.Has("Bindings", "PED_FIREWEAPON") && !document.Has("Audio", "RadioStation"));
    CHECK(Value(document, "Display", "Renderer") == "vulkan");
}

static std::string ReadFile(const std::string &path)
{
    std::string text;
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return "<none>";
    char buffer[4096];
    size_t length;
    while ((length = fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, length);
    fclose(file);
    return text;
}

static void WriteFile(const std::string &path, const std::string &text)
{
    FILE *file = fopen(path.c_str(), "wb");
    fwrite(text.data(), 1, text.size(), file);
    fclose(file);
}

static void TestFile()
{
    char folder[] = "/tmp/gtasa-user-settings-XXXXXX";
    if (!mkdtemp(folder)) {
        perror("mkdtemp");
        failures++;
        return;
    }
    userFolder = folder;
    std::string path = userFolder + "/sa.ini";

    // the first use with no sa.ini imports (gta_sa.set and the legacy settings), and the first change writes it
    CLegacySetting setting;
    setting.name = "SkipIntro";
    setting.value = "1";
    legacySettings.push_back(setting);
    std::vector<unsigned char> bytes = SampleSetFile(SampleMenu(), false, 7, 0x1d, -1);
    WriteFile(userFolder + "/gta_sa.set", std::string((const char *)&bytes[0], bytes.size()));
    UserSettingsSetFolder(NULL);
    char value[64];
    CHECK(UserSettingsGetNamed("SkipIntro", value, sizeof(value)) && strcmp(value, "1") == 0);
    CHECK(ReadFile(path) == "<none>");  // a read alone writes nothing
    UserSettingsSetNamed("AllowTearing", "1");
    std::string written = ReadFile(path);
    CHECK(written.find("VerticalSync=0\n") != std::string::npos);
    CHECK(written.find("SkipIntro=1\n") != std::string::npos);
    CHECK(written.find("RadioStation=7\n") != std::string::npos);
    CHECK(ReadFile(path + ".new") == "<none>");
    CHECK(UserSettingsGetNamed("AllowTearing", value, sizeof(value)) && strcmp(value, "1") == 0);

    // the next start reads sa.ini only: the old files' changes aren't seen
    legacySettings[0].value = "0";
    UserSettingsSetFolder(NULL);
    CHECK(UserSettingsGetNamed("SkipIntro", value, sizeof(value)) && strcmp(value, "1") == 0);

    // hand edits: a comment, a key of the user's, a value the setting doesn't take, junk
    WriteFile(path, "; mine\n[Game]\nSkipIntro = 0\nMine=yes\n[Display]\nFXAA=maybe\nVerticalSync=1\ngarbage\x01\x02\n");
    UserSettingsSetFolder(NULL);
    CHECK(UserSettingsGetNamed("SkipIntro", value, sizeof(value)) && strcmp(value, "0") == 0);
    CHECK(!UserSettingsGetNamed("FXAA", value, sizeof(value)));  // taken as missing: the caller's default
    CHECK(UserSettingsGetNamed("AllowTearing", value, sizeof(value)) && strcmp(value, "0") == 0);
    UserSettingsSetNamed("FramePacing", "1");
    written = ReadFile(path);
    CHECK(written.find("; mine\n[Game]\nSkipIntro = 0\nMine=yes\n") == 0);
    CHECK(written.find("garbage\x01\x02\n") != std::string::npos);
    CHECK(written.find("FramePacing=1\n") != std::string::npos);

    // a binary file in sa.ini's place: kept aside as sa.ini.bad, and the defaults
    WriteFile(path, std::string("\x00\xff\xfe[\x01=\n\x7f", 8));
    UserSettingsSetFolder(NULL);
    CHECK(!UserSettingsGetNamed("SkipIntro", value, sizeof(value)));
    CHECK(ReadFile(path + ".bad") == std::string("\x00\xff\xfe[\x01=\n\x7f", 8));
    UserSettingsSetNamed("SkipIntro", "1");
    UserSettingsSetFolder(NULL);
    CHECK(UserSettingsGetNamed("SkipIntro", value, sizeof(value)) && strcmp(value, "1") == 0);

    // a folder that can't be written: false, and the old file as it was
    std::string before = ReadFile(path);
    chmod(folder, 0555);
    UserSettingsSetFolder(NULL);
    UserSettingsSet("Game", "SkipIntro", "0");
    bool saved = UserSettingsSave();
    chmod(folder, 0755);
    if (geteuid() != 0) {
        CHECK(!saved);
        CHECK(ReadFile(path) == before);
    }

    unlink(path.c_str());
    unlink((path + ".bad").c_str());
    unlink((userFolder + "/gta_sa.set").c_str());
    rmdir(folder);
}

int main()
{
    TestDocument();
    TestBindings();
    TestSetFile();
    TestMenuSettings();
    TestImport();
    TestFile();
    if (failures) {
        fprintf(stderr, "user_settings: %d failed\n", failures);
        return 1;
    }
    printf("user_settings: ok\n");
    return 0;
}
