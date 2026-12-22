// Host unit tests for relative directory cache across chdir calls
#include "platform/platform.h"
#include "diagnostics_3ds.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

FILE *PortOpenPath(const char *path, const char *mode);
bool PortStatPath(const char *path, struct stat *info);
bool PortFindBrokenAudioFile(char *name, size_t nameSize);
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

void WriteBytes(const std::string &path, size_t size)
{
    WriteText(path, std::string(size, 'x').c_str());
}

// Name each audio file that is absent or cut short, as the start does before it stops.
void CheckBrokenAudioFiles(const std::string &audioDir)
{
    static const struct {
        const char *file;
        size_t size;
        const char *reported;
    } TABLES[] = {
        {"BankSlot.dat", 2 + 45 * 4820, "AUDIO\\CONFIG\\BANKSLOT.DAT"},
        {"BankLkup.dat", 710 * 12, "AUDIO\\CONFIG\\BANKLKUP.DAT"},
        {"PakFiles.dat", 9 * 52, "AUDIO\\CONFIG\\PAKFILES.DAT"},
        {"TrakLkup.dat", 1922 * 12, "AUDIO\\CONFIG\\TRAKLKUP.DAT"},
        {"StrmPaks.dat", 17 * 16, "AUDIO\\CONFIG\\STRMPAKS.DAT"},
        {"EventVol.dat", 45402, "AUDIO\\CONFIG\\EVENTVOL.DAT"},
    };
    const size_t COUNT = sizeof(TABLES) / sizeof(TABLES[0]);
    const std::string configDir = audioDir + "/CONFIG/";
    const std::string streamsDir = audioDir + "/streams";
    char name[64];

    for (size_t i = 0; i < COUNT; i++)
        WriteBytes(configDir + TABLES[i].file, TABLES[i].size);
    FILE *packs = fopen((configDir + "StrmPaks.dat").c_str(), "r+b");
    CHECK(packs != NULL);
    if (packs) {
        fwrite("AA\0", 1, 3, packs);
        fclose(packs);
    }

    CHECK(PortFindBrokenAudioFile(name, sizeof(name)));
    CHECK(strcmp(name, "AUDIO\\STREAMS\\AA") == 0);
    CHECK(mkdir(streamsDir.c_str(), 0755) == 0);
    WriteText(streamsDir + "/AA", "pack");
    CHECK(!PortFindBrokenAudioFile(name, sizeof(name)));

    for (size_t i = 0; i < COUNT; i++) {
        const std::string path = configDir + TABLES[i].file;
        const std::string aside = path + ".aside";
        CHECK(rename(path.c_str(), aside.c_str()) == 0);
        CHECK(PortFindBrokenAudioFile(name, sizeof(name)));
        CHECK(strcmp(name, TABLES[i].reported) == 0);
        WriteBytes(path, TABLES[i].size / 2 + 1);
        CHECK(PortFindBrokenAudioFile(name, sizeof(name)));
        CHECK(strcmp(name, TABLES[i].reported) == 0);
        CHECK(rename(aside.c_str(), path.c_str()) == 0);
        CHECK(!PortFindBrokenAudioFile(name, sizeof(name)));
    }

    for (size_t i = 0; i < COUNT; i++)
        unlink((configDir + TABLES[i].file).c_str());
    unlink((streamsDir + "/AA").c_str());
    rmdir(streamsDir.c_str());
}

int diagEvents;
int diagFailures;
int diagReports;

}  // namespace

void PortDiagEvent(const char *, const char *) { diagEvents++; }
void PortDiagFailure(const char *, const char *, int) { diagFailures++; }
void PortDiagReport(const char *, const char *) { diagReports++; }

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
    std::string galleryDir = userDir + "/Gallery";
    std::string dataDir = rootDir + "/data";
    std::string audioDir = rootDir + "/audio";
    std::string configDir = audioDir + "/CONFIG";

    CHECK(mkdir(userDir.c_str(), 0755) == 0);
    CHECK(mkdir(galleryDir.c_str(), 0755) == 0);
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

    // Repeated case-mismatched opens hit cached matched folders and directory entries.
    CheckRead("AUDIO\\CONFIG\\bankslot.dat", "rb", "bankslot-ok");
    CheckRead(".\\DATA\\FONTS.DAT. ", "r", "fonts-ok");

    // Parent traversal and PortStatPath resolve case-mismatched paths cleanly.
    CHECK(gtasa_chdir(dataDir.c_str()) == 0);
    CheckRead("..\\AUDIO\\config\\BANKSLOT.DAT", "rb", "bankslot-ok");
    struct stat info;
    memset(&info, 0, sizeof(info));
    CHECK(PortStatPath("HANDLING.CFG", &info));
    CHECK(info.st_size == (off_t)strlen("handling-ok"));
    CHECK(!PortStatPath("MISSING.DAT", &info));

    // Device-prefix normalization strips trailing dots/spaces and preserves root slash.
    CHECK(ResolvePath("sdmc:\\3ds\\gtasa\\DATA\\.\\FONTS.DAT .") == "sdmc:/3ds/gtasa/DATA/FONTS.DAT");
    CHECK(ResolvePath("") == "");

    // Write mode resolves parent folder case and creates file cleanly.
    CHECK(gtasa_chdir(rootDir.c_str()) == 0);
    FILE *created = PortOpenPath("USER\\created.bin", "wb");
    CHECK(created != NULL);
    if (created) {
        fwrite("ok", 1, 2, created);
        fclose(created);
    }
    CheckRead("user\\CREATED.BIN", "rb", "ok");

    // Gallery photo probing normalizes backslashes without diagnostic error side effects.
    CHECK(gtasa_chdir(userDir.c_str()) == 0);
    CHECK(ResolvePath("Gallery\\gallery1.jpg") == "Gallery/gallery1.jpg");
    int beforeEvents = diagEvents;
    int beforeFailures = diagFailures;
    int beforeReports = diagReports;
    errno = 0;
    CHECK(!PortStatPath("Gallery\\gallery1.jpg", &info));
    CHECK(errno == ENOENT);
    CHECK(diagEvents == beforeEvents && diagFailures == beforeFailures && diagReports == beforeReports);

    // Sequential gallery photo creation advances cleanly from gallery1.jpg to gallery2.jpg.
    FILE *photo1 = PortOpenPath("Gallery\\gallery1.jpg", "wb");
    CHECK(photo1 != NULL);
    if (photo1) {
        fwrite("jpg1", 1, 4, photo1);
        fclose(photo1);
    }
    memset(&info, 0, sizeof(info));
    CHECK(PortStatPath("Gallery\\gallery1.jpg", &info));
    CHECK(info.st_size == 4);
    CHECK(stat((galleryDir + "/gallery1.jpg").c_str(), &info) == 0);

    int photoIndex = 1;
    char photoPath[64];
    snprintf(photoPath, sizeof(photoPath), "Gallery\\gallery%d.jpg", photoIndex);
    errno = 0;
    while (PortStatPath(photoPath, &info)) {
        photoIndex++;
        snprintf(photoPath, sizeof(photoPath), "Gallery\\gallery%d.jpg", photoIndex);
        errno = 0;
    }
    CHECK(photoIndex == 2);
    CHECK(strcmp(photoPath, "Gallery\\gallery2.jpg") == 0);
    CHECK(errno == ENOENT);
    CHECK(diagEvents == beforeEvents && diagFailures == beforeFailures && diagReports == beforeReports);

    FILE *photo2 = PortOpenPath(photoPath, "wb");
    CHECK(photo2 != NULL);
    if (photo2) {
        fwrite("jpg2", 1, 4, photo2);
        fclose(photo2);
    }
    memset(&info, 0, sizeof(info));
    CHECK(PortStatPath("Gallery\\gallery2.jpg", &info));
    CHECK(info.st_size == 4);
    CHECK(stat((galleryDir + "/gallery2.jpg").c_str(), &info) == 0);
    CheckRead("Gallery\\gallery1.jpg", "rb", "jpg1");
    CheckRead("Gallery\\gallery2.jpg", "rb", "jpg2");

    CHECK(gtasa_chdir(rootDir.c_str()) == 0);
    CheckBrokenAudioFiles(audioDir);

    CHECK(chdir(originalCwd) == 0);
    unlink((galleryDir + "/gallery1.jpg").c_str());
    unlink((galleryDir + "/gallery2.jpg").c_str());
    unlink((userDir + "/created.bin").c_str());
    unlink((dataDir + "/fonts.dat").c_str());
    unlink((dataDir + "/handling.cfg").c_str());
    unlink((configDir + "/BankSlot.dat").c_str());
    rmdir(galleryDir.c_str());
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
