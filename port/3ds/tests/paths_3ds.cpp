// Host unit tests for relative directory cache across chdir calls
#include "platform/platform.h"
#include "diagnostics_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

FILE *PortOpenPath(const char *path, const char *mode);
extern "C" int gtasa_chdir(const char *path);

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void WriteText(const std::string &path, const char *content)
{
    FILE *file = fopen(path.c_str(), "wb");
    CHECK(file != NULL);
    if (file) {
        fwrite(content, 1, strlen(content), file);
        fclose(file);
    }
}

void CheckRead(const char *path, const char *mode, const char *expected)
{
    FILE *file = PortOpenPath(path, mode);
    if (!file)
        printf("PortOpenPath failed for %s (resolved=%s)\n", path, ResolvePath(path).c_str());
    CHECK(file != NULL);
    if (!file)
        return;
    char buffer[64];
    memset(buffer, 0, sizeof(buffer));
    size_t got = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    CHECK(got == strlen(expected));
    CHECK(strcmp(buffer, expected) == 0);
}

}  // namespace

void PortDiagEvent(const char *, const char *) {}
void PortDiagFailure(const char *, const char *, int) {}
void PortDiagReport(const char *, const char *) {}

int main()
{
    char originalCwd[1024];
    CHECK(getcwd(originalCwd, sizeof(originalCwd)) != NULL);

    char tmpl[] = "/tmp/paths_3ds_test_XXXXXX";
    char *root = mkdtemp(tmpl);
    CHECK(root != NULL);
    if (!root)
        return 1;

    std::string rootDir(root);
    std::string userDir = rootDir + "/user";
    std::string dataDir = rootDir + "/data";
    std::string audioDir = rootDir + "/audio";
    std::string configDir = audioDir + "/CONFIG";

    CHECK(mkdir(userDir.c_str(), 0755) == 0);
    CHECK(mkdir(dataDir.c_str(), 0755) == 0);
    CHECK(mkdir(audioDir.c_str(), 0755) == 0);
    CHECK(mkdir(configDir.c_str(), 0755) == 0);

    WriteText(dataDir + "/fonts.dat", "fonts-ok");
    WriteText(dataDir + "/handling.cfg", "handling-ok");
    WriteText(configDir + "/BankSlot.dat", "bankslot-ok");

    // Missing lookup in user/ must not poison root lookup
    CHECK(gtasa_chdir(userDir.c_str()) == 0);
    CHECK(PortOpenPath("gta_sa.set", "rb") == NULL);

    CHECK(gtasa_chdir(rootDir.c_str()) == 0);
    CheckRead("DATA\\FONTS.DAT", "r", "fonts-ok");
    CheckRead("AUDIO\\CONFIG\\BANKSLOT.DAT", "rb", "bankslot-ok");

    // Relative case-mismatched chdir followed by relative uppercase open
    CHECK(gtasa_chdir("DATA") == 0);
    CheckRead("HANDLING.CFG", "r", "handling-ok");

    CHECK(gtasa_chdir(rootDir.c_str()) == 0);
    CheckRead("DATA\\FONTS.DAT", "r", "fonts-ok");

    CHECK(chdir(originalCwd) == 0);
    unlink((dataDir + "/fonts.dat").c_str());
    unlink((dataDir + "/handling.cfg").c_str());
    unlink((configDir + "/BankSlot.dat").c_str());
    rmdir(configDir.c_str());
    rmdir(audioDir.c_str());
    rmdir(dataDir.c_str());
    rmdir(userDir.c_str());
    rmdir(rootDir.c_str());

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return 0;
}
