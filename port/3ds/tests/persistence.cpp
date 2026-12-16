#include "../source/persistence_3ds.h"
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

void PortDiagEvent(const char *, const char *) {}

void PortDiagFailure(const char *operation, const char *path, int error)
{
    fprintf(stderr, "diagnostic: %s failed errno=%d path=%s\n", operation, error, path);
}

extern "C" BOOL WINAPI MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags)
{
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && access(to, F_OK) == 0)
        return FALSE;
    return PortPersistReplace(from, to, (flags & MOVEFILE_WRITE_THROUGH) != 0) ? TRUE : FALSE;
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
    CheckSaves();
    CleanUp();

    if (failures) {
        fprintf(stderr, "persistence_test: %d failed\n", failures);
        return 1;
    }
    printf("persistence_test: ok\n");
    return 0;
}
