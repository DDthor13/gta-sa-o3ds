// The next start's notice of a crash report (#5619): a crash writes crash-<date>-<time>.txt in the user folder
// (crash_report.cpp), and the next start says once where it is and where to send it, in a message box before the
// selection window and the game's window, with "Open folder" (xdg-open, macOS's open) and "OK".
//
// sa.ini's CrashReportShown keeps the newest report's name the player was told about; a report is new if its name
// is after it. The names are the crash's local date and time, fixed width, so their order is their time's. Several new
// ones are said as the newest and a count. A start that shows no box (the headless build, $GTASA_PORT_NO_MESSAGE_BOX,
// $GTASA_HEADLESS_FRAMES, a test pad file) says it on stderr only and doesn't record it, so the player's next real
// start still shows it.
#include "platform.h"

#include <dirent.h>
#include <pthread.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>

extern char **environ;

namespace {

const char SETTINGS_SECTION[] = "GTA:San Andreas";
const char SHOWN_SETTING[] = "CrashReportShown";

// crash_report.cpp's names: crash-YYYYMMDD-HHMMSS.txt (not the watchdog's crash-*.txt.part on its way)
bool IsReportName(const char *name)
{
    static const char pattern[] = "crash-########-######.txt";
    if (strlen(name) != sizeof(pattern) - 1)
        return false;
    for (unsigned i = 0; i < sizeof(pattern) - 1; i++)
        if (pattern[i] == '#' ? name[i] < '0' || name[i] > '9' : name[i] != pattern[i])
            return false;
    return true;
}

// the home folder as ~, as the report itself writes it (hang_watchdog.cpp's Private)
std::string Shortened(const std::string &path)
{
    const char *home = getenv("HOME");
    size_t length = home ? strlen(home) : 0;
    if (length >= 2 && path.compare(0, length, home) == 0 && (path.size() == length || path[length] == '/'))
        return "~" + path.substr(length);
    return path;
}

void *Reap(void *child)
{
    waitpid((pid_t)(intptr_t)child, NULL, 0);
    return NULL;
}

// the folder in the system's file manager; not waited for (a file manager may stay), the child reaped on a thread
void OpenFolder(const char *folder)
{
#if defined(__APPLE__)
    const char *program = "open";
#else
    const char *program = "xdg-open";
#endif
    char *const argv[] = {(char *)program, (char *)folder, NULL};
    pid_t child;
    int error = posix_spawnp(&child, program, NULL, NULL, argv, environ);
    if (error != 0) {
        fprintf(stderr, "crash notice: can't run %s: %s\n", program, strerror(error));
        return;
    }
    pthread_t reaper;
    if (pthread_create(&reaper, NULL, Reap, (void *)(intptr_t)child) == 0)
        pthread_detach(reaper);
}

bool Quiet()
{
    return PortWindowIsHeadless() || getenv("GTASA_PORT_NO_MESSAGE_BOX") || getenv("GTASA_HEADLESS_FRAMES") ||
           getenv("GTASA_PORT_TEST_PAD");
}

}  // namespace

int PortCrashReportsNewerThan(const char *folder, const char *shown, std::string *newest)
{
    newest->clear();
    DIR *directory = opendir(folder);
    if (!directory)
        return 0;
    int count = 0;
    while (struct dirent *entry = readdir(directory)) {
        if (!IsReportName(entry->d_name) || strcmp(entry->d_name, shown) <= 0)
            continue;
        count++;
        if (*newest < entry->d_name)
            *newest = entry->d_name;
    }
    closedir(directory);
    return count;
}

bool PortCrashNotice()
{
    const char *folder = PortUserDirectory();
    char shown[64] = "";
    PortSettingsGetString(SETTINGS_SECTION, SHOWN_SETTING, shown, sizeof(shown));
    std::string newest;
    int count = PortCrashReportsNewerThan(folder, shown, &newest);
    if (count == 0)
        return false;

    std::string path = Shortened(std::string(folder) + "/" + newest);
    char others[160] = "";
    if (count > 1)
        snprintf(others, sizeof(others), "\n\nThere %s %d more new report%s in the same folder, from earlier crashes.",
                 count > 2 ? "are" : "is", count - 1, count > 2 ? "s" : "");
    char text[2048];
    snprintf(text, sizeof(text),
             "The game crashed last time, and wrote a report:\n\n%s\n\nPlease send it to us: open a \"Crash report\" "
             "issue at\nhttps://github.com/Almamu/sa_modern/issues/new?template=crash_report.md\nattach the file, and "
             "say what you were doing. It has nothing personal (your home folder is written ~).%s",
             path.c_str(), others);

    if (Quiet()) {
        fprintf(stderr, "crash notice (not shown, so it will be again): %s\n", text);
        return true;
    }
    // once: recorded before the box, so a box closed by ending the game isn't shown again either
    PortSettingsSetString(SETTINGS_SECTION, SHOWN_SETTING, newest.c_str());
    fprintf(stderr, "crash notice: %s\n", text);
    const char *buttons[] = {"Open folder", "OK"};
    if (PortWindowAsk("GTA: San Andreas", text, buttons, 2) == 0)
        OpenFolder(folder);
    return true;
}
