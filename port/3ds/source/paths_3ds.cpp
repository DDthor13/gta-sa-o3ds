#include "platform/platform.h"
#include "diagnostics_3ds.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <string>

#undef fopen
#undef chdir
#undef mkdir
#undef getcwd

namespace {

const char DATA_DIRECTORY[] = "sdmc:/3ds/gtasa";
const char USER_DIRECTORY[] = "sdmc:/3ds/gtasa/user";
const char NEW_GAME_MARKER[] = "sdmc:/3ds/gtasa/user/test-new-game";
const char TEST_INPUT_SCRIPT[] = "sdmc:/3ds/gtasa/user/test-input";
const char FLUSH_EXPLICIT_MARKER[] = "sdmc:/3ds/gtasa/user/flush-explicit";
const char DRAW_CITRO3D_MARKER[] = "sdmc:/3ds/gtasa/user/draw-citro3d";
const char DRAW_COMPARE_MARKER[] = "sdmc:/3ds/gtasa/user/draw-compare";
// task-6.69: Im2D through immediate mode; compares of both
const char IM2D_IMMEDIATE_MARKER[] = "sdmc:/3ds/gtasa/user/im2d-immediate";
const char IM2D_COMPARE_MARKER[] = "sdmc:/3ds/gtasa/user/im2d-compare";
// task-6.99: command list in parts; compares of both
// task-6.105: parts by default; this sends it whole
const char COMMAND_WHOLE_MARKER[] = "sdmc:/3ds/gtasa/user/command-whole";
const char PARTS_COMPARE_MARKER[] = "sdmc:/3ds/gtasa/user/parts-compare";
// task-8.9: port threads stay on core 0
const char CORE0_ONLY_MARKER[] = "sdmc:/3ds/gtasa/user/core0-only";
// task-6.43: skinning inline, or jobs checked
const char SKIN_INLINE_MARKER[] = "sdmc:/3ds/gtasa/user/skin-inline";
const char SKIN_VERIFY_MARKER[] = "sdmc:/3ds/gtasa/user/skin-verify";
// task-6.55: skin jobs joined at each draw
const char SKIN_JOIN_DRAW_MARKER[] = "sdmc:/3ds/gtasa/user/skin-join-draw";
// task-6.53: grass one draw per plant, or per texture
const char GRASS_PER_PLANT_MARKER[] = "sdmc:/3ds/gtasa/user/grass-per-plant";
const char GRASS_GROUPED_MARKER[] = "sdmc:/3ds/gtasa/user/grass-grouped";
// task-6.78: grass vertices kept across frames
const char GRASS_KEPT_MARKER[] = "sdmc:/3ds/gtasa/user/grass-kept";
const char DRAW_DISTANCE_FILE[] = "sdmc:/3ds/gtasa/user/draw-distance";
// task-6.40: vehicle low-detail switch scale
const char VEHICLE_LOD_FILE[] = "sdmc:/3ds/gtasa/user/vehicle-lod";
// task-6.79: low-detail vehicles draw their wheels
const char VEHICLE_FAR_WHEELS_MARKER[] = "sdmc:/3ds/gtasa/user/vehicle-far-wheels";
// task-6.83: each wheel its own draws
const char VEHICLE_WHEELS_APART_MARKER[] = "sdmc:/3ds/gtasa/user/vehicle-wheels-apart";
// task-6.49: texture and streaming caps, MiB
const char MEMORY_CAPS_FILE[] = "sdmc:/3ds/gtasa/user/memory-caps";
// task-6.86: ETC1 encoder benchmark before the game
const char ETC1_BENCH_MARKER[] = "sdmc:/3ds/gtasa/user/etc1-bench";
// task-8.16: fixed seeds and frame step
const char REPEATABLE_MARKER[] = "sdmc:/3ds/gtasa/user/repeatable";
// task-6.91: the PC's vendor logos before the title
const char PC_LOGOS_MARKER[] = "sdmc:/3ds/gtasa/user/pc-logos";
// task-6.34: CD-order, unbounded streaming for comparison
const char STREAM_LEGACY_MARKER[] = "sdmc:/3ds/gtasa/user/stream-legacy";
// task-6.12: texture cache in user/, generated there
const char TEXCACHE_TEST_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-test";
// task-6.12: a third generation worker on core 1
const char TEXCACHE_CORE1_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-core1";
// task-6.70: every node timed for the draw cost
const char DRAW_COST_WHOLE_MARKER[] = "sdmc:/3ds/gtasa/user/draw-cost-whole";
// task-6.84: start as if no texture cache
const char TEXCACHE_OFF_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-off";
// task-6.88: two callers' lines every second frame
const char LINES_HALF_RATE_MARKER[] = "sdmc:/3ds/gtasa/user/lines-half-rate";
// task-43: mock updater state for UI verification
const char TEST_UPDATE_MOCK[] = "sdmc:/3ds/gtasa/user/test-update-mock";
const size_t MAX_CACHED_DIRECTORIES = 64;
const size_t MAX_CACHED_DIRECTORY_ENTRIES = 2048;
const size_t MAX_CACHED_PATH_LENGTH = 1024;

struct CaseInsensitiveLess {
    bool operator()(const std::string &left, const std::string &right) const
    {
        return strcasecmp(left.c_str(), right.c_str()) < 0;
    }
};

typedef std::map<std::string, std::string, CaseInsensitiveLess> DirectoryEntries;

struct DirectoryCache {
    std::string path;
    DirectoryEntries entries;
};

DirectoryCache directoryCache[MAX_CACHED_DIRECTORIES];
size_t directoryCacheSize;
size_t directoryEntryCount;
bool directoryCacheSaturated;
// task-6.91: folders a walk matched, by path
// - missing files skip the per-folder existence checks
DirectoryEntries matchedFolders;

std::string JoinPath(const std::string &folder, const std::string &name)
{
    if (folder.empty())
        return name;
    return folder[folder.size() - 1] == '/' ? folder + name : folder + "/" + name;
}

std::string NormalizePath(const char *path)
{
    std::string text(path ? path : "");
    for (size_t i = 0; i < text.size(); i++)
        if (text[i] == '\\')
            text[i] = '/';

    std::string result;
    size_t start = 0;
    if (!text.empty() && text[0] == '/') {
        result = "/";
        start = 1;
    } else {
        size_t colon = text.find(':');
        if (colon != std::string::npos) {
            result = text.substr(0, colon + 1);
            start = colon + 1;
            if (start < text.size() && text[start] == '/')
                start++;
            result += '/';
        }
    }

    while (start <= text.size()) {
        size_t end = text.find('/', start);
        if (end == std::string::npos)
            end = text.size();
        std::string part = text.substr(start, end - start);
        if (part != "." && part != "..")
            while (!part.empty() && (part[part.size() - 1] == ' ' || part[part.size() - 1] == '.'))
                part.erase(part.size() - 1);
        if (!part.empty() && part != ".")
            result = JoinPath(result, part);
        start = end + 1;
    }
    return result;
}

// task-6.103: the folder chdir last entered, absolute
// - a chdir there again is skipped
// - empty: unknown, the next chdir runs
std::string currentFolder;

bool Absolute(const std::string &path)
{
    return !path.empty() && (path[0] == '/' || path.find(':') != std::string::npos);
}

// task-42: absolute working directory for relative cache keys
std::string ActiveWorkingDirectory()
{
    if (!currentFolder.empty())
        return currentFolder;
    char buffer[MAX_CACHED_PATH_LENGTH];
    if (getcwd(buffer, sizeof(buffer))) {
        std::string normalized = NormalizePath(buffer);
        if (Absolute(normalized)) {
            currentFolder = normalized;
            return currentFolder;
        }
    }
    return std::string();
}

std::string CacheKey(const std::string &folder)
{
    if (Absolute(folder))
        return folder;
    std::string cwd = ActiveWorkingDirectory();
    if (cwd.empty())
        return folder;
    return folder.empty() ? cwd : JoinPath(cwd, folder);
}

DirectoryCache *FindDirectoryCache(const std::string &folder)
{
    for (size_t i = 0; i < directoryCacheSize; i++)
        if (strcasecmp(directoryCache[i].path.c_str(), folder.c_str()) == 0)
            return &directoryCache[i];
    return NULL;
}

DirectoryCache *CacheDirectory(const std::string &folder)
{
    // task-42: superseded, relative keys poisoned cache after chdir
    // DirectoryCache *cached = FindDirectoryCache(folder);
    std::string key = CacheKey(folder);
    DirectoryCache *cached = FindDirectoryCache(key);
    if (cached)
        return cached;
    if (directoryCacheSaturated || directoryCacheSize == MAX_CACHED_DIRECTORIES ||
        key.size() > MAX_CACHED_PATH_LENGTH)
        return NULL;

    const char *nativeFolder = folder.empty() ? "." : folder.c_str();
    DIR *dir = opendir(nativeFolder);
    if (!dir) {
        cached = &directoryCache[directoryCacheSize++];
        cached->path = key;
        return cached;
    }

    DirectoryEntries entries;
    size_t newEntries = 0;
    while (struct dirent *entry = readdir(dir)) {
        if (directoryEntryCount + newEntries == MAX_CACHED_DIRECTORY_ENTRIES) {
            closedir(dir);
            directoryCacheSaturated = true;
            return NULL;
        }
        entries[entry->d_name] = entry->d_name;
        newEntries++;
    }
    closedir(dir);

    cached = &directoryCache[directoryCacheSize++];
    cached->path = key;
    cached->entries.swap(entries);
    directoryEntryCount += newEntries;
    return cached;
}

std::string MatchComponent(const std::string &folder, const std::string &name, bool checkDirect = true)
{
    std::string direct = JoinPath(folder, name);
    // task-6.91: superseded, checked when known missing
    // if (access(direct.c_str(), F_OK) == 0 || name == "..")
    if (name == ".." || (checkDirect && access(direct.c_str(), F_OK) == 0))
        return name;

    // task-6.2: superseded
    // const char *nativeFolder = folder.empty() ? "." : folder.c_str();
    // DIR *dir = opendir(nativeFolder);
    // if (!dir)
    //     return name;
    // std::string found = name;
    // while (struct dirent *entry = readdir(dir)) {
    //     if (strcasecmp(entry->d_name, name.c_str()) == 0) {
    //         found = entry->d_name;
    //         break;
    //     }
    // }
    // closedir(dir);
    // return found;
    DirectoryCache *cached = CacheDirectory(folder);
    if (!cached)
        return name;
    DirectoryEntries::const_iterator found = cached->entries.find(name);
    return found == cached->entries.end() ? name : found->second;
}

void MakeDirectory(const char *path)
{
    std::string native = NormalizePath(path);
    mkdir(native.c_str(), 0755);
}

// A normalized path's components matched by case
// - callers have found the path as given missing
std::string ResolveComponents(const std::string &text)
{
    std::string resolved;
    size_t start = 0;
    if (text[0] == '/') {
        resolved = "/";
        start = 1;
    } else {
        size_t colon = text.find(':');
        if (colon != std::string::npos) {
            resolved = text.substr(0, colon + 2);
            start = colon + 2;
        }
    }
    while (start <= text.size()) {
        size_t end = text.find('/', start);
        if (end == std::string::npos)
            end = text.size();
        std::string part = text.substr(start, end - start);
        if (!part.empty() && end < text.size()) {
            // A folder: matched once per run
            // task-42: superseded, relative key stale across chdir
            // std::string folder = text.substr(0, end);
            std::string folder = CacheKey(text.substr(0, end));
            DirectoryEntries::const_iterator known = matchedFolders.find(folder);
            if (known != matchedFolders.end())
                resolved = known->second;
            else {
                resolved = JoinPath(resolved, MatchComponent(resolved, part));
                if (matchedFolders.size() < MAX_CACHED_DIRECTORIES)
                    matchedFolders[folder] = resolved;
            }
        } else if (!part.empty()) {
            // Folders as given: no second check
            bool asGiven = JoinPath(resolved, part) == text;
            resolved = JoinPath(resolved, MatchComponent(resolved, part, !asGiven));
        }
        start = end + 1;
    }
    return resolved;
}

// Plain reads; writes keep the existence check
bool ReadOnlyMode(const char *mode)
{
    return mode && mode[0] == 'r' && !strchr(mode, '+');
}

// task-6.103: user/ listed once for the test switches
// - a missing switch costs no failed card open
// - names without case, as the card's file system
// - the game writes none of these files
DirectoryEntries userFiles;
// 0 not tried, 1 listed, -1 not listed
int userListing;

// A file's name in user/, or NULL
const char *UserFileName(const char *path)
{
    size_t folder = strlen(USER_DIRECTORY);
    if (strncmp(path, USER_DIRECTORY, folder) != 0 || path[folder] != '/')
        return NULL;
    return path + folder + 1;
}

// False only when the listing lacks it
bool UserFileMayExist(const char *path)
{
    const char *name = UserFileName(path);
    if (!name)
        return true;
    if (userListing == 0) {
        userListing = -1;
        if (DIR *dir = opendir(USER_DIRECTORY)) {
            while (struct dirent *entry = readdir(dir))
                userFiles[entry->d_name] = entry->d_name;
            closedir(dir);
            userListing = 1;
        }
    }
    return userListing != 1 || userFiles.find(name) != userFiles.end();
}

// Superseded per switch: access(path, F_OK) == 0
bool UserFileExists(const char *path)
{
    if (!UserFileMayExist(path))
        return false;
    if (userListing == 1 && UserFileName(path))
        return true;
    return access(path, F_OK) == 0;
}

// task-6.103: one check of a file found as given
// - ResolvePath's check, then access's, was two
bool FoundReadable(const char *path)
{
    std::string text = NormalizePath(path);
    if (text.empty())
        return false;
    if (access(text.c_str(), R_OK) == 0)
        return true;
    return access(ResolveComponents(text).c_str(), R_OK) == 0;
}

}  // namespace

std::string ResolvePath(const char *path)
{
    std::string text = NormalizePath(path);
    if (text.empty() || access(text.c_str(), F_OK) == 0)
        return text;
    return ResolveComponents(text);
}

// task-6.91: open as given, match case on failure
// - an existing file costs one card open, not two
// - a missing one skips the existence check and reopen
FILE *PortOpenPath(const char *path, const char *mode)
{
    if (!ReadOnlyMode(mode))
        return fopen(ResolvePath(path).c_str(), mode);
    std::string text = NormalizePath(path);
    FILE *file = fopen(text.c_str(), mode);
    if (file || text.empty())
        return file;
    int error = errno;
    std::string resolved = ResolveComponents(text);
    if (resolved == text) {
        errno = error;
        return NULL;
    }
    return fopen(resolved.c_str(), mode);
}

const char *PortGameUserDirectory()
{
    return USER_DIRECTORY;
}

const char *PortUserDirectory()
{
    return USER_DIRECTORY;
}

bool PortSelectDataDirectory(int *, char **)
{
    // task-6.103: the game's next chdir runs
    currentFolder.clear();
    if (chdir(DATA_DIRECTORY) != 0) {
        PortDiagFailure("data chdir", DATA_DIRECTORY, errno);
        return false;
    }
    currentFolder = DATA_DIRECTORY;
    // task-6.103: superseded, the file checked twice
    // bool imageReady = access(ResolvePath("models\\gta3.img").c_str(), R_OK) == 0;
    bool imageReady = FoundReadable("models\\gta3.img");
    if (!imageReady)
        PortDiagFailure("data access", "models\\gta3.img", errno);
    // bool dataReady = access(ResolvePath("data\\gta.dat").c_str(), R_OK) == 0;
    bool dataReady = FoundReadable("data\\gta.dat");
    if (!dataReady)
        PortDiagFailure("data access", "data\\gta.dat", errno);
    return imageReady && dataReady;
}

// task-6.103: stat(ResolvePath(path)) with one card check
// - ResolvePath checks the path as given, then stat
bool PortStatPath(const char *path, struct stat *info)
{
    std::string text = NormalizePath(path);
    if (text.empty())
        return false;
    if (stat(text.c_str(), info) == 0)
        return true;
    return stat(ResolveComponents(text).c_str(), info) == 0;
}

extern "C" int gtasa_chdir(const char *path)
{
    // task-6.91: superseded, existence check first
    // return chdir(ResolvePath(path).c_str());
    // As given first; the case walk on failure
    // task-6.103: superseded, every chdir on the card
    // if (chdir(NormalizePath(path).c_str()) == 0)
    //     return 0;
    // return chdir(ResolvePath(path).c_str());
    std::string folder = NormalizePath(path);
    if (Absolute(folder) && folder == currentFolder)
        return 0;
    currentFolder.clear();
    if (chdir(folder.c_str()) == 0) {
        // task-42: superseded, stored relative paths as currentFolder
        // currentFolder = folder;
        if (Absolute(folder))
            currentFolder = folder;
        return 0;
    }
    std::string resolved = ResolvePath(path);
    currentFolder.clear();
    if (chdir(resolved.c_str()) == 0) {
        if (Absolute(resolved))
            currentFolder = resolved;
        return 0;
    }
    return -1;
}

extern "C" int gtasa_mkdir(const char *path, mode_t mode)
{
    return mkdir(ResolvePath(path).c_str(), mode);
}

extern "C" char *gtasa_getcwd(char *buffer, size_t size)
{
    return getcwd(buffer, size);
}

bool PortTestNewGameRequested()
{
    return UserFileExists(NEW_GAME_MARKER);
}

// task-7.9: bytes read, -1 when absent
int PortReadTestInputScript(char *text, unsigned size)
{
    // task-6.103: no failed open when not listed
    if (!UserFileMayExist(TEST_INPUT_SCRIPT))
        return -1;
    FILE *file = fopen(TEST_INPUT_SCRIPT, "rb");
    if (!file)
        return -1;
    size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = '\0';
    return (int)length;
}

// task-43: mock updater state, -1 when absent
int PortReadTestUpdateMock(char *text, unsigned size)
{
    if (!UserFileMayExist(TEST_UPDATE_MOCK))
        return -1;
    FILE *file = fopen(TEST_UPDATE_MOCK, "rb");
    if (!file)
        return -1;
    size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = '\0';
    return (int)length;
}

bool PortTestFlushExplicitRequested()
{
    return UserFileExists(FLUSH_EXPLICIT_MARKER);
}

// task-6.46: world draws through citro3d
bool PortTestDrawCitro3dRequested()
{
    return UserFileExists(DRAW_CITRO3D_MARKER);
}

// task-6.46: frozen frames, both draw paths
bool PortTestDrawCompareRequested()
{
    return UserFileExists(DRAW_COMPARE_MARKER);
}

// task-6.69: Im2D as before the buffers
bool PortTestIm2DImmediateRequested()
{
    return UserFileExists(IM2D_IMMEDIATE_MARKER);
}

// task-6.69: frozen frames, both Im2D paths
bool PortTestIm2DCompareRequested()
{
    return UserFileExists(IM2D_COMPARE_MARKER);
}

// task-6.105: the command list whole, as before parts
bool PortTestCommandWholeRequested()
{
    return access(COMMAND_WHOLE_MARKER, F_OK) == 0;
}

// task-6.99: frozen frames, whole and in parts
bool PortTestPartsCompareRequested()
{
    return access(PARTS_COMPARE_MARKER, F_OK) == 0;
}

bool PortTestStreamLegacyRequested()
{
    return UserFileExists(STREAM_LEGACY_MARKER);
}

bool PortTestTexCacheRequested()
{
    return UserFileExists(TEXCACHE_TEST_MARKER);
}

bool PortTestTexCacheCore1Requested()
{
    return UserFileExists(TEXCACHE_CORE1_MARKER);
}

bool PortTestDrawCostWholeRequested()
{
    return UserFileExists(DRAW_COST_WHOLE_MARKER);
}

// task-6.84: every texture through the decoder
bool PortTestTexCacheOffRequested()
{
    return UserFileExists(TEXCACHE_OFF_MARKER);
}

bool PortTestCore0Requested()
{
    return UserFileExists(CORE0_ONLY_MARKER);
}

bool PortTestSkinInlineRequested()
{
    return UserFileExists(SKIN_INLINE_MARKER);
}

bool PortTestSkinVerifyRequested()
{
    return UserFileExists(SKIN_VERIFY_MARKER);
}

bool PortTestSkinJoinDrawRequested()
{
    return UserFileExists(SKIN_JOIN_DRAW_MARKER);
}

bool PortTestGrassPerPlantRequested()
{
    return UserFileExists(GRASS_PER_PLANT_MARKER);
}

bool PortTestGrassGroupedRequested()
{
    return UserFileExists(GRASS_GROUPED_MARKER);
}

bool PortTestEtc1BenchRequested()
{
    return UserFileExists(ETC1_BENCH_MARKER);
}

bool PortTestVehicleFarWheelsRequested()
{
    return UserFileExists(VEHICLE_FAR_WHEELS_MARKER);
}

bool PortTestVehicleWheelsApartRequested()
{
    return UserFileExists(VEHICLE_WHEELS_APART_MARKER);
}

bool PortTestGrassKeptRequested()
{
    return UserFileExists(GRASS_KEPT_MARKER);
}

// task-6.88: coronas and city noise at half rate
bool PortTestLinesHalfRateRequested()
{
    return UserFileExists(LINES_HALF_RATE_MARKER);
}

// task-8.16: fixed seeds and frame step
bool PortTestRepeatableRequested()
{
    return UserFileExists(REPEATABLE_MARKER);
}

// task-6.91: the PC's vendor logos before the title
bool PortPcLogosRequested()
{
    return UserFileExists(PC_LOGOS_MARKER);
}

// task-8.7: bytes read, -1 when absent
int PortReadDrawDistanceFile(char *text, unsigned size)
{
    // task-6.103: no failed open when not listed
    if (!UserFileMayExist(DRAW_DISTANCE_FILE))
        return -1;
    FILE *file = fopen(DRAW_DISTANCE_FILE, "rb");
    if (!file)
        return -1;
    size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = '\0';
    return (int)length;
}

// task-6.40: bytes read, -1 when absent
int PortReadVehicleLodFile(char *text, unsigned size)
{
    // task-6.103: no failed open when not listed
    if (!UserFileMayExist(VEHICLE_LOD_FILE))
        return -1;
    FILE *file = fopen(VEHICLE_LOD_FILE, "rb");
    if (!file)
        return -1;
    size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = '\0';
    return (int)length;
}

// task-6.49: bytes read, -1 when absent
int PortReadMemoryCapsFile(char *text, unsigned size)
{
    // task-6.103: no failed open when not listed
    if (!UserFileMayExist(MEMORY_CAPS_FILE))
        return -1;
    FILE *file = fopen(MEMORY_CAPS_FILE, "rb");
    if (!file)
        return -1;
    size_t length = fread(text, 1, size - 1, file);
    fclose(file);
    text[length] = '\0';
    return (int)length;
}

void PortMakeUserDirectories()
{
    MakeDirectory(USER_DIRECTORY);
    MakeDirectory("sdmc:/3ds/gtasa/user/Gallery");
    MakeDirectory("sdmc:/3ds/gtasa/user/User Tracks");
}
