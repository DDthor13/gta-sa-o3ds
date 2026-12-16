// The port's folders (docs/linux-port.md, phase 6): the game's data folder, which the game reads, and the user
// folder, the only one it writes to.
//
// - The data folder (the one with models\gta3.img and data\gta.dat, as the Windows game's install folder) is the
//   first of: `--data <folder>` (or `--data=<folder>`) on the command line, $GTASA_DATA, the working directory. The
//   port changes to it before anything else, because the game works relative to it: CFileMgr::Initialise takes the
//   working directory as its root and every CFileMgr::SetDir goes back there.
// - The user folder holds what the Windows game keeps in "My Documents\GTA San Andreas User Files" (the saves,
//   sa.ini, the settings (#5664; gta_sa.set and settings.ini before), Gallery, User Tracks, stats.html, replay.rep). It's
//   $GTASA_USER_DIR, or $XDG_DATA_HOME/gtasa-pc, or ~/.local/share/gtasa-pc (the XDG base directory spec's default;
//   a relative $XDG_DATA_HOME is ignored, as the spec says). On macOS it's $GTASA_USER_DIR, or
//   ~/Library/Application Support/gtasa-pc (docs/macos-port.md#folders).
// - A data folder that was given and checked is remembered (data-folder in the user folder), and taken when none is
//   given and the working directory isn't the game's: a .app started from the Finder starts in /. On macOS the folder
//   the .app is in is tried after it, for a .app put in the game's folder; then, for a start in / (the Finder's,
//   `open`'s), a folder chooser asks for it (data_folder_macos.mm, #4673), and the folder chosen is remembered.
//
// The game keeps these paths in fixed buffers: CFileMgr's root and current folder are 128 bytes with a folder name
// appended, and a save's name, the user folder's with "\GTASAsf8.b", is copied into 100 bytes
// (CGenericGameStorage::ms_LoadFileName). Windows' paths are short; a Linux one (a Steam library, a deep home) may
// not be. A folder whose path is longer than kGamePathLimit is given to the game as /proc/self/fd/<n> of the folder
// held open, which the kernel resolves to the folder itself. macOS has no /proc: there it's a symlink to the folder,
// /tmp/gtasa-<uid>-<hash>, made by and for the user.
#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include <map>
#include <string>

// the compat header's renames: this file works on real paths
#undef fopen
#undef chdir
#undef mkdir
#undef getcwd

namespace {

// the longest folder path the game is given as it is: room for CFileMgr's folder names (AUDIO\CONFIG\ ...) and the
// save names in their buffers
const size_t kGamePathLimit = 64;

std::string CurrentDirectory()
{
    char *text = getcwd(NULL, 0);  // glibc's: as long as it takes
    std::string folder = text ? text : ".";
    free(text);
    return folder;
}

std::string Absolute(const std::string &path)
{
    if (path.empty() || path[0] == '/')
        return path;
    return CurrentDirectory() + "/" + path;
}

void MakeFolders(const std::string &path)
{
    for (size_t i = 1; i <= path.size(); i++) {
        if (i == path.size() || path[i] == '/')
            mkdir(path.substr(0, i).c_str(), 0755);
    }
}

// A folder's path as the game may keep it: as it is when it's short enough, else /proc/self/fd/<n> of the folder
// opened once (and kept open: the game may chdir to it any time). A folder with a backslash in its path is given so
// too, whatever its length (#4427, pathA): the game joins names with backslashes, and ResolvePath takes every one as
// a separator, so "/home/me/a\\b" + "\\GTASAsf1.b" was looked for in /home/me/a/b
std::string GamePath(const std::string &folder)
{
    if (folder.size() <= kGamePathLimit && folder.find('\\') == std::string::npos)
        return folder;
    static std::map<std::string, std::string> aliases;
    std::map<std::string, std::string>::const_iterator found = aliases.find(folder);
    if (found != aliases.end())
        return found->second;
#if defined(__APPLE__)
    // the folder's name hashed (FNV-1a), so the same folder gets the same link each start
    unsigned hash = 2166136261u;
    for (size_t i = 0; i < folder.size(); i++)
        hash = (hash ^ (unsigned char)folder[i]) * 16777619u;
    char alias[64];
    snprintf(alias, sizeof(alias), "/tmp/gtasa-%u-%08x", (unsigned)getuid(), hash);
    char target[4096];
    ssize_t length = readlink(alias, target, sizeof(target) - 1);
    bool linked = false;
    struct stat link;
    if (length >= 0 && lstat(alias, &link) == 0 && link.st_uid == getuid()) {
        target[length] = '\0';
        linked = folder == target;
        if (!linked)
            unlink(alias);  // ours, to another folder of the same hash
    }
    if (!linked && symlink(folder.c_str(), alias) != 0)
        return folder;  // someone else's name: the game gets the long path, and may cut it
#else
    int fd = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return folder;
    char alias[32];
    snprintf(alias, sizeof(alias), "/proc/self/fd/%d", fd);
#endif
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "paths: %s is %s for the game\n", folder.c_str(), alias);
    return aliases[folder] = alias;
}

bool IsGameFolder()
{
    return access(ResolvePath("models\\gta3.img").c_str(), R_OK) == 0 &&
           access(ResolvePath("data\\gta.dat").c_str(), R_OK) == 0;
}

// the remembered data folder's file, in the user folder
std::string RememberedDataFile();

std::string Remembered()
{
    FILE *file = fopen(RememberedDataFile().c_str(), "r");
    if (!file)
        return std::string();
    char line[4096];
    std::string folder;
    if (fgets(line, sizeof(line), file)) {
        folder = line;
        while (!folder.empty() && (folder[folder.size() - 1] == '\n' || folder[folder.size() - 1] == '\r'))
            folder.erase(folder.size() - 1);
    }
    fclose(file);
    return folder;
}

void Remember(const std::string &folder)
{
    if (Remembered() == folder)
        return;
    FILE *file = fopen(RememberedDataFile().c_str(), "w");
    if (!file)
        return;
    fprintf(file, "%s\n", folder.c_str());
    fclose(file);
}

#if defined(__APPLE__) && defined(GTASA_PORT_SDL2)
}  // namespace
// data_folder_macos.mm's: the folder the player chose, or "" if they cancelled
std::string PortChooseDataFolder();
namespace {
#endif

// The folder the .app is in (macOS), or empty
std::string BundleFolder()
{
#if defined(__APPLE__)
    char path[4096];
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0)
        return std::string();
    std::string executable = path;
    // .../Name.app/Contents/MacOS/gta_sa
    size_t app = executable.rfind(".app/Contents/MacOS/");
    if (app == std::string::npos)
        return std::string();
    size_t slash = executable.rfind('/', app);
    return slash == std::string::npos || slash == 0 ? std::string("/") : executable.substr(0, slash);
#else
    return std::string();
#endif
}

}  // namespace

const char *PortUserDirectory()
{
    static std::string folder;
    if (folder.empty()) {
        const char *own = getenv("GTASA_USER_DIR");
        const char *data = getenv("XDG_DATA_HOME");
        const char *home = getenv("HOME");
        if (!home || !*home) {
            struct passwd *user = getpwuid(getuid());
            home = user && user->pw_dir && *user->pw_dir ? user->pw_dir : NULL;
        }
        if (own && *own)
            folder = Absolute(own);
#if defined(__APPLE__)
        else if (home)
            folder = std::string(home) + "/Library/Application Support/gtasa-pc";
#endif
        else if (data && data[0] == '/')
            folder = std::string(data) + "/gtasa-pc";
        else if (home)
            folder = std::string(home) + "/.local/share/gtasa-pc";
        else
            folder = Absolute("gtasa-pc");
        while (folder.size() > 1 && folder[folder.size() - 1] == '/')
            folder.erase(folder.size() - 1);
        MakeFolders(folder);
        // a user folder that couldn't be made or can't be written (#4427, roA): the game only fails its writes there
        // (CFileMgr::SetDirMyDocuments), never putting them in the data folder, so it's said once here
        if (access(folder.c_str(), W_OK | X_OK) != 0)
            fprintf(stderr,
                    "gta_sa: the user folder %s can't be used (%s): saves, settings and photos won't be kept.\n"
                    "        Give another with GTASA_USER_DIR=<folder>.\n",
                    folder.c_str(), strerror(errno));
    }
    return folder.c_str();
}

const char *PortCacheDirectory()
{
    static std::string folder;
    if (folder.empty()) {
        const char *own = getenv("GTASA_USER_DIR");
        const char *cache = getenv("XDG_CACHE_HOME");
        const char *home = getenv("HOME");
        if (!home || !*home) {
            struct passwd *user = getpwuid(getuid());
            home = user && user->pw_dir && *user->pw_dir ? user->pw_dir : NULL;
        }
        if (own && *own)
            folder = std::string(PortUserDirectory()) + "/cache";
#if defined(__APPLE__)
        else if (home)
            folder = std::string(home) + "/Library/Caches/gtasa-pc";
#endif
        else if (cache && cache[0] == '/')
            folder = std::string(cache) + "/gtasa-pc";
        else if (home)
            folder = std::string(home) + "/.cache/gtasa-pc";
        else
            folder = std::string(PortUserDirectory()) + "/cache";
        while (folder.size() > 1 && folder[folder.size() - 1] == '/')
            folder.erase(folder.size() - 1);
        MakeFolders(folder);
    }
    return folder.c_str();
}

const char *PortGameUserDirectory()
{
    static std::string folder;
    if (folder.empty())
        folder = GamePath(PortUserDirectory());
    return folder.c_str();
}

const char *PortStartDirectory()
{
    static std::string folder;
    if (folder.empty())
        folder = CurrentDirectory();
    return folder.c_str();
}

std::string PortStartPath(const char *name)
{
    if (name[0] == '/')
        return name;
    return std::string(PortStartDirectory()) + "/" + name;
}

bool PortSelectDataDirectory(int *argc, char **argv)
{
    // the starting folder, before the data folder is changed to (PortStartDirectory)
    PortStartDirectory();
    // the user folder first: a relative $GTASA_USER_DIR is the starting folder's
    PortUserDirectory();

    const char *given = NULL;
    int kept = 1;
    for (int i = 1; i < *argc; i++) {
#if defined(__APPLE__)
        if (!strncmp(argv[i], "-psn_", 5))
            continue;  // the Finder's process serial number, given to a .app by older macOS
#endif
        if (!strcmp(argv[i], "--data") && i + 1 < *argc)
            given = argv[++i];
        else if (!strncmp(argv[i], "--data=", 7))
            given = argv[i] + 7;
        else
            argv[kept++] = argv[i];
    }
    argv[kept] = NULL;
    *argc = kept;

    const char *source = "--data";
    if (!given || !*given) {
        given = getenv("GTASA_DATA");
        source = "GTASA_DATA";
    }
    if (given && *given) {
        // the folder as given first, a Linux path (a backslash in it is a name's), then as the game's paths are found
        if (chdir(given) != 0 && chdir(ResolvePath(given).c_str()) != 0) {
            fprintf(stderr, "gta_sa: can't open the data folder %s (%s): %s\n", given, source, strerror(errno));
            return false;
        }
    } else if (!IsGameFolder()) {
        // none given, and not started in it: the one remembered, else (macOS) the .app's folder
        std::string start = CurrentDirectory();
        std::string candidates[2] = {Remembered(), BundleFolder()};
        for (int i = 0; i < 2; i++) {
            if (candidates[i].empty() || chdir(candidates[i].c_str()) != 0)
                continue;
            if (IsGameFolder())
                break;
        }
        if (!IsGameFolder() && chdir(start.c_str()) != 0) {
        }
#if defined(__APPLE__) && defined(GTASA_PORT_SDL2)
        // a start from the Finder (in /, none of those the game's): the player chooses it (#4673)
        if (!IsGameFolder() && start == "/") {
            std::string chosen = PortChooseDataFolder();
            if (!chosen.empty() && chdir(chosen.c_str()) != 0)
                fprintf(stderr, "gta_sa: can't open the data folder %s: %s\n", chosen.c_str(), strerror(errno));
        }
#endif
    }
    if (!IsGameFolder()) {
        fprintf(stderr,
                "gta_sa: %s isn't the game's folder (no models/gta3.img or data/gta.dat). Give it with\n"
                "        --data <folder>, or GTASA_DATA=<folder>, or start the game from it.\n",
                CurrentDirectory().c_str());
        return false;
    }
    Remember(CurrentDirectory());
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "paths: data %s, user %s\n", CurrentDirectory().c_str(), PortUserDirectory());
    return true;
}

namespace {
std::string RememberedDataFile() { return std::string(PortUserDirectory()) + "/data-folder"; }
}  // namespace

extern "C" char *gtasa_getcwd(char *buffer, size_t size)
{
    std::string folder = GamePath(CurrentDirectory());
    if (!buffer || folder.size() + 1 > size) {
        errno = ERANGE;
        return NULL;
    }
    memcpy(buffer, folder.c_str(), folder.size() + 1);
    return buffer;
}
