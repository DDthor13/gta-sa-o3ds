#include "control_map_3ds.h"
#include "../source/persistence_3ds.h"
#include "../source/input_3ds.h"
#include "gyro_3ds.h"
#include "UserSettings.h"
#include "platform/platform.h"

#include <windows.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <vector>

namespace {

const size_t SAVE_SIZE = 0x31800;
int failures;
const char *userDirectory;
bool menuOpen;
int settingsWrites;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

std::string Path(const char *name)
{
    return std::string(userDirectory) + "/" + name;
}

bool WriteWholeFile(const std::string &path, const void *data, size_t size)
{
    FILE *file = fopen(path.c_str(), "wb");
    if (!file)
        return false;
    bool ok = fwrite(data, 1, size, file) == size;
    return fclose(file) == 0 && ok;
}

bool ReadWholeFile(const std::string &path, std::vector<unsigned char> *data)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    bool ok = fseek(file, 0, SEEK_END) == 0;
    long size = ok ? ftell(file) : -1;
    ok = size >= 0 && fseek(file, 0, SEEK_SET) == 0;
    if (ok) {
        data->resize((size_t)size);
        ok = fread(&(*data)[0], 1, (size_t)size, file) == (size_t)size;
    }
    return fclose(file) == 0 && ok;
}

std::vector<unsigned char> MakeSave(unsigned seed)
{
    std::vector<unsigned char> data(SAVE_SIZE);
    for (size_t i = 0; i < SAVE_SIZE; i++)
        data[i] = (unsigned char)(seed + i * 37 + i / 251);
    memcpy(&data[0], "BLOCK", 5);

    uint32_t checksum = 0;
    for (size_t i = 0; i < SAVE_SIZE - 4; i++)
        checksum += data[i];
    for (size_t i = 0; i < 4; i++)
        data[SAVE_SIZE - 4 + i] = (unsigned char)(checksum >> (i * 8));
    return data;
}

bool ValidSave(const std::vector<unsigned char> &data)
{
    if (data.size() != SAVE_SIZE || memcmp(&data[0], "BLOCK", 5) != 0)
        return false;
    uint32_t checksum = 0;
    for (size_t i = 0; i < SAVE_SIZE - 4; i++)
        checksum += data[i];
    uint32_t stored = 0;
    for (size_t i = 0; i < 4; i++)
        stored |= (uint32_t)data[SAVE_SIZE - 4 + i] << (i * 8);
    return checksum == stored;
}

void CheckSave(const std::string &path, const std::vector<unsigned char> &expected)
{
    std::vector<unsigned char> loaded;
    CHECK(ReadWholeFile(path, &loaded));
    CHECK(ValidSave(loaded));
    CHECK(loaded == expected);
}

bool RunChild(const char *program, const char *mode)
{
    pid_t child = fork();
    if (child == 0) {
        execl(program, program, mode, userDirectory, (char *)NULL);
        _exit(127);
    }
    if (child < 0)
        return false;
    int status = 0;
    return waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

Port3dsControlMap RemappedControls()
{
    Port3dsControlMap map = Port3dsDefaultControlMap();
    Port3dsAssignButton(&map, PORT3DS_MAP_SELECT_L, PORT3DS_MAP_SELECT);
    Port3dsSetStickPreset(&map, PORT3DS_STICKS_SWAPPED);
    map.inverted[PORT3DS_AXIS_CAMERA_Y] = 1;
    return map;
}

int SettingsChild(const char *mode)
{
    if (strcmp(mode, "--settings-legacy-import") == 0) {
        char fxaa[8] = {0};
        int bottomScreen = -1;
        int stereo = -1;
        bool ok = PortSettingsGetString("GTA:San Andreas", "FXAA", fxaa, sizeof(fxaa));
        ok = PortSettingsGetInt("GTA:San Andreas", "BottomScreen", &bottomScreen) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "Stereo3D", &stereo) && ok;
        if (!ok || strcmp(fxaa, "1") != 0 || bottomScreen != 2 || stereo != 1) {
            fprintf(stderr, "legacy import failed: FXAA=%s BottomScreen=%d Stereo3D=%d\n", fxaa, bottomScreen, stereo);
            return 1;
        }
        PortSettingsSetInt("GTA:San Andreas", "FrameLimit", 20);
        return 0;
    }

    if (strcmp(mode, "--settings-write") == 0) {
        PortSettingsSetString("GTA:San Andreas", "FXAA", "1");
        PortSettingsSetInt("GTA:San Andreas", "FrameLimit", 20);
        PortSettingsSetInt("GTA:San Andreas", "BottomScreen", 2);
        return 0;
    }

    if (strcmp(mode, "--settings-controls-write") == 0) {
        PortSettingsSetInt("GTA:San Andreas", "CirclePadSensitivity", 75);
        PortSettingsSetInt("GTA:San Andreas", "CStickSensitivity", 140);
        PortSettingsSetInt("GTA:San Andreas", "CStickDeadzone", 25);
        PortSettingsSetInt("GTA:San Andreas", "StickCurve", PORT_3DS_STICK_CURVE_FINE);
        PortSettingsSetInt("GTA:San Andreas", "GyroAim", PORT_GYRO_AIMING);
        PortSettingsSetInt("GTA:San Andreas", "GyroSensitivity", 8);
        PortSettingsSetInt("GTA:San Andreas", "GyroLockBreak", PORT_GYRO_LOCK_BREAK_LARGE);
        PortSettingsSetString("GTA:San Andreas", "GyroBias", "-167,-118,-237");
        char text[PORT3DS_CONTROL_MAP_TEXT];
        if (!Port3dsEncodeControlMap(RemappedControls(), text, sizeof(text)))
            return 1;
        PortSettingsSetString("GTA:San Andreas", "ControlMap", text);
        return 0;
    }

    if (strcmp(mode, "--settings-controls-read") == 0) {
        int cpadSens = 0;
        int cstickSens = 0;
        int cstickDeadzone = 0;
        int stickCurve = -1;
        int gyroAim = -1;
        int gyroSens = 0;
        bool ok = PortSettingsGetInt("GTA:San Andreas", "CirclePadSensitivity", &cpadSens);
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickSensitivity", &cstickSens) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickDeadzone", &cstickDeadzone) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "StickCurve", &stickCurve) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroAim", &gyroAim) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroSensitivity", &gyroSens) && ok;
        int lockBreak = -1;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroLockBreak", &lockBreak) && ok;
        char gyroBias[48] = {0};
        ok = PortSettingsGetString("GTA:San Andreas", "GyroBias", gyroBias, sizeof(gyroBias)) && ok;
        if (!ok || cpadSens != 75 || cstickSens != 140 || cstickDeadzone != 25 ||
            stickCurve != PORT_3DS_STICK_CURVE_FINE || gyroAim != PORT_GYRO_AIMING || gyroSens != 8 ||
            lockBreak != PORT_GYRO_LOCK_BREAK_LARGE || strcmp(gyroBias, "-167,-118,-237") != 0) {
            fprintf(stderr,
                    "controls reload failed: cpad=%d sens=%d dz=%d curve=%d gyro=%d gsens=%d lock=%d gbias=%s\n",
                    cpadSens, cstickSens, cstickDeadzone, stickCurve, gyroAim, gyroSens, lockBreak, gyroBias);
            return 1;
        }
        char text[64] = "";
        Port3dsControlMap map;
        const Port3dsControlMap expected = RemappedControls();
        if (!PortSettingsGetString("GTA:San Andreas", "ControlMap", text, sizeof(text)) ||
            !Port3dsDecodeControlMap(text, &map) || memcmp(&map, &expected, sizeof(map)) != 0) {
            fprintf(stderr, "control map reload failed: %s\n", text);
            return 1;
        }
        return 0;
    }

    if (strcmp(mode, "--settings-control-map-invalid") == 0) {
        char text[64] = "";
        Port3dsControlMap map;
        if (!PortSettingsGetString("GTA:San Andreas", "ControlMap", text, sizeof(text)) ||
            Port3dsDecodeControlMap(text, &map) ||
            memcmp(&map, &Port3dsDefaultControlMap(), sizeof(map)) != 0) {
            fprintf(stderr, "invalid control map accepted: %s\n", text);
            return 1;
        }
        return 0;
    }

    if (strcmp(mode, "--settings-controls-clamp-low") == 0) {
        int cpadSens = 0;
        int cstickSens = 0;
        int cstickDeadzone = 0;
        int stickCurve = 99;
        int gyroAim = PORT_GYRO_OFF;
        int gyroSens = 0;
        int lockBreak = -1;
        bool ok = PortSettingsGetInt("GTA:San Andreas", "CirclePadSensitivity", &cpadSens);
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickSensitivity", &cstickSens) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickDeadzone", &cstickDeadzone) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "StickCurve", &stickCurve) && ok;
        bool gyroRead = PortSettingsGetInt("GTA:San Andreas", "GyroAim", &gyroAim);
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroSensitivity", &gyroSens) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroLockBreak", &lockBreak) && ok;
        if (!ok || gyroRead || cpadSens != PORT_3DS_CPAD_SENS_MIN || cstickSens != PORT_3DS_CSTICK_SENS_MIN ||
            cstickDeadzone != PORT_3DS_CSTICK_DEADZONE_MIN || stickCurve != PORT_3DS_STICK_CURVE_LINEAR ||
            gyroAim != PORT_GYRO_OFF || gyroSens != PORT_GYRO_SENS_MIN ||
            lockBreak != PORT_GYRO_LOCK_BREAK_OFF) {
            fprintf(stderr, "controls low clamp failed: cpad=%d sens=%d dz=%d curve=%d gyroRead=%d gsens=%d lock=%d\n",
                    cpadSens, cstickSens, cstickDeadzone, stickCurve, gyroRead ? 1 : 0, gyroSens, lockBreak);
            return 1;
        }
        return 0;
    }

    if (strcmp(mode, "--settings-controls-clamp-high") == 0) {
        int cpadSens = 0;
        int cstickSens = 0;
        int cstickDeadzone = 0;
        int stickCurve = 0;
        int gyroSens = 0;
        int lockBreak = 0;
        bool ok = PortSettingsGetInt("GTA:San Andreas", "CirclePadSensitivity", &cpadSens);
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickSensitivity", &cstickSens) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickDeadzone", &cstickDeadzone) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "StickCurve", &stickCurve) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroSensitivity", &gyroSens) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroLockBreak", &lockBreak) && ok;
        if (!ok || cpadSens != PORT_3DS_CPAD_SENS_MAX || cstickSens != PORT_3DS_CSTICK_SENS_MAX ||
            cstickDeadzone != PORT_3DS_CSTICK_DEADZONE_MAX || stickCurve != PORT_3DS_STICK_CURVE_FINE ||
            gyroSens != PORT_GYRO_SENS_MAX || lockBreak != PORT_GYRO_LOCK_BREAK_LARGE) {
            fprintf(stderr, "controls high clamp failed: cpad=%d sens=%d dz=%d curve=%d gsens=%d lock=%d\n", cpadSens,
                    cstickSens, cstickDeadzone, stickCurve, gyroSens, lockBreak);
            return 1;
        }
        return 0;
    }

    if (strcmp(mode, "--settings-controls-defaults") == 0) {
        UserSettingsFillDefaults();
        UserSettingsSave();
        int cpadSens = 0;
        int cstickSens = 0;
        int cstickDeadzone = 0;
        int stickCurve = -1;
        int gyroAim = -1;
        int gyroSens = 0;
        bool ok = PortSettingsGetInt("GTA:San Andreas", "CirclePadSensitivity", &cpadSens);
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickSensitivity", &cstickSens) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "CStickDeadzone", &cstickDeadzone) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "StickCurve", &stickCurve) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroAim", &gyroAim) && ok;
        ok = PortSettingsGetInt("GTA:San Andreas", "GyroSensitivity", &gyroSens) && ok;
        if (!ok || cpadSens != PORT_3DS_CPAD_SENS_DEFAULT || cstickSens != PORT_3DS_CSTICK_SENS_DEFAULT ||
            cstickDeadzone != PORT_3DS_CSTICK_DEADZONE_DEFAULT || stickCurve != PORT_3DS_STICK_CURVE_DEFAULT ||
            gyroAim != PORT_GYRO_OFF || gyroSens != PORT_GYRO_SENS_DEFAULT) {
            fprintf(stderr, "controls defaults failed: cpad=%d sens=%d dz=%d curve=%d gyro=%d gsens=%d\n", cpadSens,
                    cstickSens, cstickDeadzone, stickCurve, gyroAim, gyroSens);
            return 1;
        }
        return 0;
    }

    if (strcmp(mode, "--settings-bad-recover") == 0) {
        char fxaa[8] = {0};
        if (PortSettingsGetString("GTA:San Andreas", "FXAA", fxaa, sizeof(fxaa))) {
            fprintf(stderr, "corrupt sa.ini should not return FXAA=%s\n", fxaa);
            return 1;
        }
        PortSettingsSetString("GTA:San Andreas", "FXAA", "1");
        PortSettingsSetInt("GTA:San Andreas", "FrameLimit", 20);
        PortSettingsSetInt("GTA:San Andreas", "BottomScreen", 2);
        return 0;
    }

    char fxaa[8] = {0};
    int frameLimit = 0;
    int bottomScreen = -1;
    bool ok = PortSettingsGetString("GTA:San Andreas", "FXAA", fxaa, sizeof(fxaa));
    ok = PortSettingsGetInt("GTA:San Andreas", "FrameLimit", &frameLimit) && ok;
    ok = PortSettingsGetInt("GTA:San Andreas", "BottomScreen", &bottomScreen) && ok;
    if (!ok || strcmp(fxaa, "1") != 0 || frameLimit != 20 || bottomScreen != 2) {
        fprintf(stderr, "settings reload failed: FXAA=%s FrameLimit=%d BottomScreen=%d\n", fxaa, frameLimit,
                bottomScreen);
        return 1;
    }
    return 0;
}

void CheckSettings(const char *program)
{
    CHECK(IsUserSettingsFrameLimit(30));
    CHECK(IsUserSettingsFrameLimit(20));
    {
        std::vector<CLegacySetting> legacy;
        CLegacySetting fl;
        fl.name = "FrameLimit";
        fl.value = "20";
        legacy.push_back(fl);
        CSetFile setFile;
        memset(&setFile, 0, sizeof(setFile));
        setFile.exists = true;
        setFile.menuValid = true;
        setFile.frameLimiter = false;
        CIniDocument doc;
        UserSettingsImport(legacy, setFile, &doc);
        std::string importedLimit;
        CHECK(doc.Get("Display", "FrameLimit", &importedLimit) && importedLimit == "20");
    }

    std::string target = Path("sa.ini");
    std::string temporary = target + ".tmp";
    std::string backup = target + ".bak";
    std::string legacyPath = Path("settings.ini");

    const char legacyText[] = "[GTA:San Andreas]\nFXAA=1\nBottomScreen=2\nStereo3D=1\n";
    CHECK(WriteWholeFile(legacyPath, legacyText, sizeof(legacyText) - 1));
    CHECK(RunChild(program, "--settings-legacy-import"));
    CHECK(access(target.c_str(), F_OK) == 0);
    CHECK(access(temporary.c_str(), F_OK) != 0);
    CHECK(access(backup.c_str(), F_OK) != 0);
    CHECK(access((target + ".new").c_str(), F_OK) != 0);

    const char ignoredLegacy[] = "[GTA:San Andreas]\nFXAA=0\nBottomScreen=0\n";
    CHECK(WriteWholeFile(legacyPath, ignoredLegacy, sizeof(ignoredLegacy) - 1));
    CHECK(RunChild(program, "--settings-read"));

    unlink(target.c_str());
    unlink(legacyPath.c_str());

    CHECK(RunChild(program, "--settings-write"));
    CHECK(RunChild(program, "--settings-read"));

    CHECK(access(temporary.c_str(), F_OK) != 0);
    CHECK(access(backup.c_str(), F_OK) != 0);
    CHECK(access((target + ".new").c_str(), F_OK) != 0);

    CHECK(WriteWholeFile(temporary, "partial", 7));
    CHECK(PortPersistRecover(target.c_str()));
    CHECK(RunChild(program, "--settings-read"));
    CHECK(access(temporary.c_str(), F_OK) != 0);

    CHECK(rename(target.c_str(), backup.c_str()) == 0);
    CHECK(WriteWholeFile(temporary, "partial", 7));
    PortPersistRecoverUserFiles();
    CHECK(RunChild(program, "--settings-read"));
    CHECK(access(backup.c_str(), F_OK) != 0);
    CHECK(access(temporary.c_str(), F_OK) != 0);

    const unsigned char badBytes[4] = {0x00, 0xff, 0xfe, 0x01};
    CHECK(WriteWholeFile(target, badBytes, sizeof(badBytes)));
    CHECK(RunChild(program, "--settings-bad-recover"));
    std::vector<unsigned char> savedBad;
    CHECK(ReadWholeFile(target + ".bad", &savedBad));
    CHECK(savedBad.size() == sizeof(badBytes) && memcmp(&savedBad[0], badBytes, sizeof(badBytes)) == 0);
    CHECK(access((target + ".bad.bak").c_str(), F_OK) != 0);
    CHECK(RunChild(program, "--settings-read"));
}

void CheckHeldSettings()
{
    std::string target = Path("sa.ini");
    std::string value;
    UserSettingsSetFolder(userDirectory);
    PortSettingsSetInt("GTA:San Andreas", "CirclePadSensitivity", 25);
    CHECK(UserSettingsSave());

    // A slider held for 35 steps in the menu is written once, when the menu closes.
    menuOpen = true;
    settingsWrites = 0;
    for (int step = 1; step <= 35; step++)
        PortSettingsSetInt("GTA:San Andreas", "CirclePadSensitivity", 25 + step);
    int level = 0;
    CHECK(PortSettingsGetInt("GTA:San Andreas", "CirclePadSensitivity", &level) && level == 60);
    menuOpen = false;
    CHECK(UserSettingsSave());
    printf("settings writes for 35 slider steps: %d\n", settingsWrites);
    CHECK(settingsWrites == 1);

    // A save that marks the settings changed writes nothing while every value is the same.
    settingsWrites = 0;
    UserSettingsMarkChanged();
    CHECK(UserSettingsSave());
    menuOpen = true;
    PortSettingsSetInt("GTA:San Andreas", "CStickDeadzone", 30);
    PortSettingsSetInt("GTA:San Andreas", "CStickDeadzone", 15);
    CHECK(UserSettingsSave());
    PortSettingsSetInt("GTA:San Andreas", "CStickDeadzone", 20);
    CHECK(settingsWrites == 1);

    // Leaving a page, a suspend and an exit save from inside the menu.
    settingsWrites = 0;
    CHECK(UserSettingsSave());
    CHECK(settingsWrites == 1);
    menuOpen = false;

    // Outside the menu a change is written at once.
    PortSettingsSetInt("GTA:San Andreas", "CStickDeadzone", 35);
    CHECK(settingsWrites == 2);

    std::vector<unsigned char> raw;
    CHECK(ReadWholeFile(target, &raw));
    CIniDocument written;
    written.Parse(std::string((const char *)&raw[0], raw.size()));
    CHECK(written.Get("Controls", "CirclePadSensitivity", &value) && value == "60");
    CHECK(written.Get("Controls", "CStickDeadzone", &value) && value == "35");

    // A failed write keeps the change for the next save.
    CHECK(mkdir((target + ".tmp").c_str(), 0755) == 0);
    PortSettingsSetInt("GTA:San Andreas", "CStickDeadzone", 40);
    CHECK(settingsWrites == 2);
    CHECK(rmdir((target + ".tmp").c_str()) == 0);
    CHECK(UserSettingsSave());
    CHECK(settingsWrites == 3);
    unlink(target.c_str());
}

void CheckGalleryAndControlsSettings(const char *program)
{
    // Verify gallery photo setting defaults to true and round-trips both states cleanly.
    {
        CIniDocument emptyDoc;
        emptyDoc.AddSkeleton();
        CMenuSettings defSettings;
        memset(&defSettings, 0, sizeof(defSettings));
        defSettings.savePhotos = true;
        CHECK(!MenuSettingsRead(emptyDoc, &defSettings));
        CHECK(defSettings.savePhotos);

        defSettings.mouseAccel = 0.000625f;
        defSettings.lod = 1.2f;
        defSettings.antiAliasing = 1;
        defSettings.savePhotos = false;
        CIniDocument docFalse;
        docFalse.AddSkeleton();
        MenuSettingsWrite(defSettings, docFalse);
        std::string serializedFalse = docFalse.Write();
        CIniDocument parsedFalse;
        parsedFalse.Parse(serializedFalse);
        CMenuSettings readFalse;
        memset(&readFalse, 0, sizeof(readFalse));
        readFalse.savePhotos = true;
        CHECK(MenuSettingsRead(parsedFalse, &readFalse));
        CHECK(!readFalse.savePhotos);

        defSettings.savePhotos = true;
        CIniDocument docTrue;
        docTrue.AddSkeleton();
        MenuSettingsWrite(defSettings, docTrue);
        std::string serializedTrue = docTrue.Write();
        CIniDocument parsedTrue;
        parsedTrue.Parse(serializedTrue);
        CMenuSettings readTrue;
        memset(&readTrue, 0, sizeof(readTrue));
        readTrue.savePhotos = false;
        CHECK(MenuSettingsRead(parsedTrue, &readTrue));
        CHECK(readTrue.savePhotos);

        // Out-of-range gallery flag preserves the caller default.
        CIniDocument docBad;
        docBad.Parse("[Game]\nSavePhotosToGallery=7\n");
        CMenuSettings readBad;
        memset(&readBad, 0, sizeof(readBad));
        readBad.savePhotos = true;
        CHECK(MenuSettingsRead(docBad, &readBad));
        CHECK(readBad.savePhotos);
    }

    // Verify all 3DS control settings map into the [Controls] section.
    const char *controlKeys[] = {
        "CirclePadSensitivity", "CStickSensitivity", "CStickDeadzone", "StickCurve", "GyroAim", "GyroSensitivity",
        "GyroLockBreak", "GyroBias",
        "ControlMap",
    };
    for (size_t i = 0; i < sizeof(controlKeys) / sizeof(controlKeys[0]); i++) {
        const char *section = NULL;
        const char *key = NULL;
        bool inverted = true;
        UserSettingsNamedKey(controlKeys[i], &section, &key, &inverted);
        CHECK(section != NULL && strcmp(section, "Controls") == 0);
        CHECK(key != NULL && strcmp(key, controlKeys[i]) == 0);
        CHECK(!inverted);
    }

    CHECK(PortGyroSanitizeMode(7) == PORT_GYRO_OFF);
    CHECK(PortGyroSanitizeMode(PORT_GYRO_AIMING) == PORT_GYRO_AIMING);
    CHECK(PortGyroSanitizeSensitivity(0) == PORT_GYRO_SENS_MIN);
    CHECK(PortGyroSanitizeSensitivity(99) == PORT_GYRO_SENS_MAX);

    std::string target = Path("sa.ini");
    unlink(target.c_str());

    // Verify default values are filled under [Controls] on first save.
    CHECK(RunChild(program, "--settings-controls-defaults"));
    {
        std::vector<unsigned char> raw;
        CHECK(ReadWholeFile(target, &raw));
        std::string text((const char *)&raw[0], raw.size());
        CIniDocument doc;
        doc.Parse(text);
        std::string val;
        CHECK(doc.Get("Controls", "CirclePadSensitivity", &val) && val == "100");
        CHECK(doc.Get("Controls", "CStickSensitivity", &val) && val == "100");
        CHECK(doc.Get("Controls", "CStickDeadzone", &val) && val == "15");
        CHECK(doc.Get("Controls", "StickCurve", &val) && val == "1");
        CHECK(doc.Get("Controls", "GyroAim", &val) && val == "0");
        CHECK(doc.Get("Controls", "GyroSensitivity", &val) && val == "5");
        CHECK(doc.Get("Controls", "GyroLockBreak", &val) && val == "2");
        // No bias is written until one has been learned.
        CHECK(!doc.Has("Controls", "GyroBias"));
        CHECK(!doc.Has("Controls", "ControlMap"));
    }

    // Verify round-trip write and reload across processes.
    CHECK(RunChild(program, "--settings-controls-write"));
    CHECK(RunChild(program, "--settings-controls-read"));

    // Verify a damaged control map falls back to the default layout.
    const char badMapIni[] = "[Controls]\nControlMap=1:AACDEFGHIJKLMNOPQ:0123:0000\n";
    CHECK(WriteWholeFile(target, badMapIni, sizeof(badMapIni) - 1));
    CHECK(RunChild(program, "--settings-control-map-invalid"));

    // Verify low out-of-range values clamp and invalid GyroAim falls back to default.
    const char lowIni[] =
        "[Controls]\nCirclePadSensitivity=5\nCStickSensitivity=10\nCStickDeadzone=0\n"
        "StickCurve=-3\nGyroAim=7\nGyroSensitivity=0\nGyroLockBreak=-1\n";
    CHECK(WriteWholeFile(target, lowIni, sizeof(lowIni) - 1));
    CHECK(RunChild(program, "--settings-controls-clamp-low"));

    // Verify high out-of-range values clamp cleanly to their maximum bounds.
    const char highIni[] =
        "[Controls]\nCirclePadSensitivity=999\nCStickSensitivity=999\nCStickDeadzone=80\n"
        "StickCurve=9\nGyroSensitivity=99\nGyroLockBreak=9\n";
    CHECK(WriteWholeFile(target, highIni, sizeof(highIni) - 1));
    CHECK(RunChild(program, "--settings-controls-clamp-high"));
}

void CheckSaves()
{
    std::string target = Path("GTASAsf1.b");
    std::string temporary = target + ".tmp";
    std::string backup = target + ".bak";
    std::vector<unsigned char> first = MakeSave(3);
    std::vector<unsigned char> second = MakeSave(79);
    std::vector<unsigned char> third = MakeSave(151);

    CHECK(WriteWholeFile(temporary, &first[0], first.size()));
    CHECK(PortPersistReplace(temporary.c_str(), target.c_str(), true));
    CheckSave(target, first);

    CHECK(WriteWholeFile(temporary, &second[0], second.size()));
    CHECK(PortPersistReplace(temporary.c_str(), target.c_str(), true));
    CheckSave(target, second);
    CHECK(access(temporary.c_str(), F_OK) != 0);
    CHECK(access(backup.c_str(), F_OK) != 0);

    CHECK(WriteWholeFile(temporary, &third[0], 4096));
    CHECK(PortPersistRecover(target.c_str()));
    CheckSave(target, second);
    CHECK(access(temporary.c_str(), F_OK) != 0);

    CHECK(rename(target.c_str(), backup.c_str()) == 0);
    CHECK(WriteWholeFile(temporary, &third[0], 4096));
    PortPersistRecoverUserFiles();
    CheckSave(target, second);
    CHECK(access(backup.c_str(), F_OK) != 0);
    CHECK(access(temporary.c_str(), F_OK) != 0);

    CHECK(WriteWholeFile(temporary, &third[0], third.size()));
    CHECK(rename(target.c_str(), backup.c_str()) == 0);
    CHECK(rename(temporary.c_str(), target.c_str()) == 0);
    CHECK(PortPersistRecover(target.c_str()));
    CheckSave(target, third);
    CHECK(access(backup.c_str(), F_OK) != 0);

    CHECK(!PortPersistReplace(temporary.c_str(), target.c_str(), true));
    CheckSave(target, third);

    std::string empty = Path("GTASAsf2.b");
    std::string emptyTemporary = empty + ".tmp";
    CHECK(WriteWholeFile(emptyTemporary, &first[0], 4096));
    CHECK(PortPersistRecover(empty.c_str()));
    CHECK(access(empty.c_str(), F_OK) != 0);
    CHECK(access(emptyTemporary.c_str(), F_OK) != 0);
}

void CleanUp()
{
    const char *names[] = {"sa.ini", "gta_sa.set", "settings.ini"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        std::string path = Path(names[i]);
        unlink(path.c_str());
        unlink((path + ".tmp").c_str());
        unlink((path + ".bak").c_str());
        unlink((path + ".new").c_str());
        unlink((path + ".bad").c_str());
        unlink((path + ".bad.bak").c_str());
    }
    for (int slot = 1; slot <= 8; slot++) {
        char name[32];
        snprintf(name, sizeof(name), "GTASAsf%d.b", slot);
        std::string path = Path(name);
        unlink(path.c_str());
        unlink((path + ".tmp").c_str());
        unlink((path + ".bak").c_str());
    }
    CHECK(rmdir(userDirectory) == 0);
}

}  // namespace

const char *PortUserDirectory()
{
    return userDirectory;
}

const char *PortGameUserDirectory()
{
    return userDirectory;
}

char *InitUserDirectories()
{
    return (char *)userDirectory;
}

bool UserSettingsHeld()
{
    return menuOpen;
}

void PortDiagEvent(const char *, const char *) {}

void PortDiagFailure(const char *operation, const char *path, int error)
{
    fprintf(stderr, "diagnostic: %s failed errno=%d path=%s\n", operation, error, path);
}

extern "C" BOOL WINAPI MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags)
{
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && access(to, F_OK) == 0)
        return FALSE;
    if (!PortPersistReplace(from, to, (flags & MOVEFILE_WRITE_THROUGH) != 0))
        return FALSE;
    settingsWrites++;
    return TRUE;
}

int main(int argc, char **argv)
{
    if (argc == 3) {
        userDirectory = argv[2];
        return SettingsChild(argv[1]);
    }

    char directory[] = "/tmp/gtasa-3ds-persistence-XXXXXX";
    if (!mkdtemp(directory)) {
        perror("persistence test directory");
        return 1;
    }
    userDirectory = directory;

    CheckSettings(argv[0]);
    CheckHeldSettings();
    CheckGalleryAndControlsSettings(argv[0]);
    CheckSaves();
    CleanUp();

    if (failures) {
        fprintf(stderr, "persistence_test: %d failed\n", failures);
        return 1;
    }
    printf("persistence_test: ok\n");
    return 0;
}
