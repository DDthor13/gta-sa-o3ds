// The next start's crash notice's test (#5619; crash_notice.cpp as it is): a user folder in a scratch home, settings
// and the message box stood in for. Checks that a report is said once (settings.ini's CrashReportShown), that only
// crash-<date>-<time>.txt names count, that newer reports are said again as the newest and a count, that "Open folder"
// runs the system's opener (a stand-in xdg-open / open first on PATH) on the folder, and that a start with no box
// (GTASA_PORT_NO_MESSAGE_BOX) says it on stderr without recording it.
#include "../platform/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <map>
#include <string>

// the compat header's renames: this file works on real paths
#undef fopen
#undef mkdir

// ---- what crash_notice.cpp takes from the rest of the port ----

static std::string userFolder;
const char *PortUserDirectory() { return userFolder.c_str(); }

static std::map<std::string, std::string> settings;
bool PortSettingsGetString(const char *section, const char *name, char *value, unsigned size)
{
    std::map<std::string, std::string>::iterator found = settings.find(std::string(section) + "/" + name);
    if (found == settings.end())
        return false;
    snprintf(value, size, "%s", found->second.c_str());
    return true;
}
void PortSettingsSetString(const char *section, const char *name, const char *value)
{
    settings[std::string(section) + "/" + name] = value;
}

bool PortWindowIsHeadless() { return false; }

static int asked, answer;
static std::string askedText;
int PortWindowAsk(const char *, const char *text, const char *const *buttons, int count)
{
    asked++;
    askedText = text;
    if (count != 2 || strcmp(buttons[0], "Open folder") != 0 || strcmp(buttons[1], "OK") != 0)
        return -1;
    return answer;
}

// ---- the test ----

static int failures;

static void Check(bool ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok)
        failures++;
}

static void Touch(const char *name)
{
    FILE *file = fopen((userFolder + "/" + name).c_str(), "w");
    if (file) {
        fputs("crash report\n", file);
        fclose(file);
    }
}

static std::string Shown()
{
    std::map<std::string, std::string>::iterator found = settings.find("GTA:San Andreas/CrashReportShown");
    return found == settings.end() ? "" : found->second;
}

// the notice, with the box's answer given; how many boxes it showed
static int Notice(int pressed)
{
    asked = 0;
    askedText.clear();
    answer = pressed;
    PortCrashNotice();
    return asked;
}

int main()
{
    const char *temporary = getenv("TMPDIR");
    char root[1024];
    snprintf(root, sizeof(root), "%s/crash_notice_test.XXXXXX", temporary && *temporary ? temporary : "/tmp");
    if (!mkdtemp(root)) {
        perror("mkdtemp");
        return 1;
    }
    std::string home = root;
    setenv("HOME", root, 1);
    unsetenv("GTASA_PORT_NO_MESSAGE_BOX");
    unsetenv("GTASA_HEADLESS_FRAMES");
    unsetenv("GTASA_PORT_TEST_PAD");
    mkdir((home + "/.local").c_str(), 0755);
    mkdir((home + "/.local/share").c_str(), 0755);
    userFolder = home + "/.local/share/gtasa-pc";
    mkdir(userFolder.c_str(), 0755);

    // the opener's stand-in: writes the folder it was given
    std::string bin = home + "/bin";
    mkdir(bin.c_str(), 0755);
    std::string opened = home + "/opened";
    const char *openers[] = {"xdg-open", "open"};
    for (int i = 0; i < 2; i++) {
        std::string script = bin + "/" + openers[i];
        FILE *file = fopen(script.c_str(), "w");
        fprintf(file, "#!/bin/sh\nprintf '%%s' \"$1\" > '%s.tmp' && mv '%s.tmp' '%s'\n", opened.c_str(), opened.c_str(),
                opened.c_str());
        fclose(file);
        chmod(script.c_str(), 0755);
    }
    setenv("PATH", (bin + ":/bin:/usr/bin").c_str(), 1);

    Check(Notice(1) == 0, "an empty folder: no box");

    Touch("hang-20261210-120000.txt");
    Touch("crash-20261210-120000.txt.part");
    Touch("crash-latest.txt");
    Touch("crash-2026121-1200000.txt");
    Check(Notice(1) == 0, "no crash-<date>-<time>.txt (a hang report, a .part, other names): no box");

    std::string newest;
    Check(PortCrashReportsNewerThan(userFolder.c_str(), "", &newest) == 0 && newest.empty(), "none counted");

    Touch("crash-20261210-231500.txt");
    Check(Notice(1) == 1, "a report: one box");
    Check(askedText.find("~/.local/share/gtasa-pc/crash-20261210-231500.txt") != std::string::npos,
          "the box names the report, with the home folder as ~");
    Check(askedText.find(root) == std::string::npos, "the home folder's path isn't in it");
    Check(askedText.find("issues/new?template=crash_report.md") != std::string::npos, "it says where to send it");
    Check(askedText.find("more new report") == std::string::npos, "one report: no count");
    Check(Shown() == "crash-20261210-231500.txt", "CrashReportShown is the report");
    Check(access(opened.c_str(), F_OK) != 0, "OK opens nothing");

    Check(Notice(1) == 0, "the next start: no box");
    Check(Notice(0) == 0, "and the one after: no box");

    Touch("crash-20261211-080000.txt");
    Touch("crash-20261211-093000.txt");
    Touch("crash-20261209-235959.txt");  // older than the one shown
    Check(PortCrashReportsNewerThan(userFolder.c_str(), Shown().c_str(), &newest) == 2 &&
              newest == "crash-20261211-093000.txt",
          "two newer reports counted, the newest named");
    Check(Notice(0) == 1, "two newer reports: one box");
    Check(askedText.find("crash-20261211-093000.txt") != std::string::npos, "the box names the newest");
    Check(askedText.find("There is 1 more new report in the same folder") != std::string::npos, "and counts the other");
    Check(Shown() == "crash-20261211-093000.txt", "CrashReportShown is the newest");
    std::string folder;
    for (int i = 0; i < 100 && access(opened.c_str(), F_OK) != 0; i++) {
        struct timespec wait = {0, 50000000};
        nanosleep(&wait, NULL);
    }
    if (FILE *file = fopen(opened.c_str(), "r")) {
        char line[1024] = "";
        if (fgets(line, sizeof(line), file))
            folder = line;
        fclose(file);
    }
    Check(folder == userFolder, "Open folder ran the opener on the user folder");
    Check(Notice(1) == 0, "the next start: no box");

    Touch("crash-20261212-101010.txt");
    setenv("GTASA_PORT_NO_MESSAGE_BOX", "1", 1);
    Check(Notice(0) == 0, "GTASA_PORT_NO_MESSAGE_BOX: no box");
    Check(Shown() == "crash-20261211-093000.txt", "and nothing recorded");
    unsetenv("GTASA_PORT_NO_MESSAGE_BOX");
    setenv("GTASA_HEADLESS_FRAMES", "100", 1);
    Check(Notice(0) == 0, "GTASA_HEADLESS_FRAMES: no box");
    unsetenv("GTASA_HEADLESS_FRAMES");
    Check(Notice(1) == 1, "the next start with a box: shown");
    Check(Shown() == "crash-20261212-101010.txt", "and recorded");

    char remove[256];
    snprintf(remove, sizeof(remove), "rm -rf '%s'", root);
    if (system(remove) != 0)
        fprintf(stderr, "couldn't remove %s\n", root);
    printf("%s\n", failures ? "crash_notice_test: FAILED" : "crash_notice_test: ok");
    return failures ? 1 : 0;
}
