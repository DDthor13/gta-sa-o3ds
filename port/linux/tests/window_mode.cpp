// Windowed mode's default, persistence and environment override. Run by ctest; no window is created.
#include "../platform/platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>

static int failures;
static const char *userDirectory;

const char *PortUserDirectory() { return userDirectory; }

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckReload(const char *program, const char *directory, bool expected)
{
    pid_t child = fork();
    if (child == 0) {
        execl(program, program, "--reload", directory, expected ? "1" : "0", (char *)NULL);
        _exit(127);
    }
    CHECK(child > 0);
    if (child <= 0)
        return;
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--reload") == 0) {
        userDirectory = argv[2];
        return PortWindowedMode() == (atoi(argv[3]) != 0) ? 0 : 1;
    }

    char directory[] = "/tmp/gtasa-window-mode-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);
    userDirectory = directory;
    unsetenv("GTASA_PORT_WINDOWED");
    CHECK(!PortWindowedMode());

    PortSettingsSetInt("GTA:San Andreas", "Windowed", 1);
#if defined(__APPLE__)
    CHECK(PortWindowedMode());
    CheckReload(argv[0], directory, true);

    PortSettingsSetInt("GTA:San Andreas", "Display", 2);
    CheckReload(argv[0], directory, true);

    PortSettingsSetInt("GTA:San Andreas", "Windowed", 0);
    CHECK(!PortWindowedMode());
    CheckReload(argv[0], directory, false);
#else
    CHECK(!PortWindowedMode());
#endif

    setenv("GTASA_PORT_WINDOWED", "0", 1);
    CHECK(PortWindowedMode());
    unsetenv("GTASA_PORT_WINDOWED");
#if defined(__APPLE__)
    CheckReload(argv[0], directory, false);
#endif

    std::string path = std::string(directory) + "/settings.ini";
    CHECK(unlink(path.c_str()) == 0);
    CHECK(rmdir(directory) == 0);
    return failures ? 1 : 0;
}
