#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "paths_3ds.h"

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
#ifdef GTASA_3DS_TEST_HARNESS
const char NEW_GAME_MARKER[] = "sdmc:/3ds/gtasa/user/test-new-game";
const char TEST_INPUT_SCRIPT[] = "sdmc:/3ds/gtasa/user/test-input";
const char FLUSH_EXPLICIT_MARKER[] = "sdmc:/3ds/gtasa/user/flush-explicit";
const char FLUSH_BLANKET_MARKER[] = "sdmc:/3ds/gtasa/user/flush-blanket";
const char DRAW_CITRO3D_MARKER[] = "sdmc:/3ds/gtasa/user/draw-citro3d";
const char DRAW_COMPARE_MARKER[] = "sdmc:/3ds/gtasa/user/draw-compare";
// Marker files enabling immediate-mode Im2D drawing and path comparison frames.
const char IM2D_IMMEDIATE_MARKER[] = "sdmc:/3ds/gtasa/user/im2d-immediate";
const char IM2D_COMPARE_MARKER[] = "sdmc:/3ds/gtasa/user/im2d-compare";
// Submit GPU command list as a single block instead of split parts.
const char COMMAND_WHOLE_MARKER[] = "sdmc:/3ds/gtasa/user/command-whole";
const char PARTS_COMPARE_MARKER[] = "sdmc:/3ds/gtasa/user/parts-compare";
// Pin all port worker threads to core 0 instead of core 2.
const char CORE0_ONLY_MARKER[] = "sdmc:/3ds/gtasa/user/core0-only";
// Run skinning inline on the main thread or verify async job results.
const char SKIN_INLINE_MARKER[] = "sdmc:/3ds/gtasa/user/skin-inline";
const char SKIN_VERIFY_MARKER[] = "sdmc:/3ds/gtasa/user/skin-verify";
// Join pending skinning jobs immediately before each draw call.
const char SKIN_JOIN_DRAW_MARKER[] = "sdmc:/3ds/gtasa/user/skin-join-draw";
// Draw grass blades individually per plant or flush runs on texture changes.
const char GRASS_PER_PLANT_MARKER[] = "sdmc:/3ds/gtasa/user/grass-per-plant";
const char GRASS_RUNS_MARKER[] = "sdmc:/3ds/gtasa/user/grass-runs";
// Keep converted grass vertex buffers cached across frames.
const char GRASS_KEPT_MARKER[] = "sdmc:/3ds/gtasa/user/grass-kept";
const char DRAW_DISTANCE_FILE[] = "sdmc:/3ds/gtasa/user/draw-distance";
// Override the vehicle low-detail LOD switch distance scale.
const char VEHICLE_LOD_FILE[] = "sdmc:/3ds/gtasa/user/vehicle-lod";
// Draw wheels on low-detail vehicles instead of omitting them.
const char VEHICLE_FAR_WHEELS_MARKER[] = "sdmc:/3ds/gtasa/user/vehicle-far-wheels";
// Emit individual draw calls for each vehicle wheel rather than batching.
const char VEHICLE_WHEELS_APART_MARKER[] = "sdmc:/3ds/gtasa/user/vehicle-wheels-apart";
// Override texture and streaming memory caps in MiB.
const char MEMORY_CAPS_FILE[] = "sdmc:/3ds/gtasa/user/memory-caps";
// Run the ETC1 texture encoder benchmark before launching the game.
const char ETC1_BENCH_MARKER[] = "sdmc:/3ds/gtasa/user/etc1-bench";
// Enable deterministic seeds, frame stepping, and synchronous streaming.
const char REPEATABLE_MARKER[] = "sdmc:/3ds/gtasa/user/repeatable";
// Show PC vendor logo fades before the title screen.
const char PC_LOGOS_MARKER[] = "sdmc:/3ds/gtasa/user/pc-logos";
// Use unbounded CD-order streaming instead of memory-capped streaming.
const char STREAM_LEGACY_MARKER[] = "sdmc:/3ds/gtasa/user/stream-legacy";
// Store and generate the texture cache inside the user directory.
const char TEXCACHE_TEST_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-test";
// Spawn a third texture-cache generation worker on core 1.
const char TEXCACHE_CORE1_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-core1";
// Time every scene-graph node for draw-cost profiling.
const char DRAW_COST_WHOLE_MARKER[] = "sdmc:/3ds/gtasa/user/draw-cost-whole";
// Bypass the prebuilt texture cache and decode every texture at runtime.
const char TEXCACHE_OFF_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-off";
// Update corona and city-noise 2D lines at half frame rate.
const char LINES_HALF_RATE_MARKER[] = "sdmc:/3ds/gtasa/user/lines-half-rate";
// Provide mock updater states for testing the in-game update menu.
const char TEST_UPDATE_MOCK[] = "sdmc:/3ds/gtasa/user/test-update-mock";
#endif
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
// Folders matched by case walk so missing files skip repeated directory checks.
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

// Last absolute folder entered via chdir; empty forces the next chdir to run.
std::string currentFolder;

bool Absolute(const std::string &path)
{
    return !path.empty() && (path[0] == '/' || path.find(':') != std::string::npos);
}

// Resolve current working directory to an absolute key for relative cache lookups.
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
    if (name == ".." || (checkDirect && access(direct.c_str(), F_OK) == 0))
        return name;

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
            // Match each directory prefix once per run using an absolute cache key.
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

#ifdef GTASA_3DS_TEST_HARNESS
// Case-insensitive cache of user directory entries populated once to avoid failed card opens.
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

// Check marker existence against the cached user directory listing before falling back to access.
bool UserFileExists(const char *path)
{
    if (!UserFileMayExist(path))
        return false;
    if (userListing == 1 && UserFileName(path))
        return true;
    return access(path, F_OK) == 0;
}
#endif

// Check file readability directly first, then resolve case components once on failure.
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

// Open read-only paths directly first, falling back to case-matched resolution only on failure.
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
    // Clear cached working folder so the next chdir refreshes it.
    currentFolder.clear();
    if (chdir(DATA_DIRECTORY) != 0) {
        PortDiagFailure("data chdir", DATA_DIRECTORY, errno);
        return false;
    }
    currentFolder = DATA_DIRECTORY;
    bool imageReady = FoundReadable("models\\gta3.img");
    if (!imageReady)
        PortDiagFailure("data access", "models\\gta3.img", errno);
    bool dataReady = FoundReadable("data\\gta.dat");
    if (!dataReady)
        PortDiagFailure("data access", "data\\gta.dat", errno);
    return imageReady && dataReady;
}

// Stat path directly first, falling back to component case resolution once on failure.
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
    std::string folder = NormalizePath(path);
    if (Absolute(folder) && folder == currentFolder)
        return 0;
    currentFolder.clear();
    if (chdir(folder.c_str()) == 0) {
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

#ifdef GTASA_3DS_TEST_HARNESS
bool PortTestNewGameRequested()
{
    return UserFileExists(NEW_GAME_MARKER);
}

// Read scripted input file into buffer, returning bytes read or -1 when absent.
int PortReadTestInputScript(char *text, unsigned size)
{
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

// Read mock updater configuration into buffer, returning bytes read or -1 when absent.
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

bool PortTestFlushBlanketRequested()
{
    return UserFileExists(FLUSH_BLANKET_MARKER);
}

bool PortTestDrawCitro3dRequested()
{
    return UserFileExists(DRAW_CITRO3D_MARKER);
}

bool PortTestDrawCompareRequested()
{
    return UserFileExists(DRAW_COMPARE_MARKER);
}

bool PortTestIm2DImmediateRequested()
{
    return UserFileExists(IM2D_IMMEDIATE_MARKER);
}

bool PortTestIm2DCompareRequested()
{
    return UserFileExists(IM2D_COMPARE_MARKER);
}

bool PortTestCommandWholeRequested()
{
    return access(COMMAND_WHOLE_MARKER, F_OK) == 0;
}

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

bool PortTestGrassRunsRequested()
{
    return UserFileExists(GRASS_RUNS_MARKER);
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

bool PortTestLinesHalfRateRequested()
{
    return UserFileExists(LINES_HALF_RATE_MARKER);
}

bool PortTestRepeatableRequested()
{
    return UserFileExists(REPEATABLE_MARKER);
}

bool PortPcLogosRequested()
{
    return UserFileExists(PC_LOGOS_MARKER);
}

// Read custom draw distance file into buffer, returning bytes read or -1 when absent.
int PortReadDrawDistanceFile(char *text, unsigned size)
{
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

// Read custom vehicle LOD scale file into buffer, returning bytes read or -1 when absent.
int PortReadVehicleLodFile(char *text, unsigned size)
{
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

// Read custom memory caps file into buffer, returning bytes read or -1 when absent.
int PortReadMemoryCapsFile(char *text, unsigned size)
{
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
#else
bool PortTestNewGameRequested() { return false; }
int PortReadTestInputScript(char *, unsigned) { return -1; }
int PortReadTestUpdateMock(char *, unsigned) { return -1; }
bool PortTestFlushExplicitRequested() { return false; }
bool PortTestFlushBlanketRequested() { return false; }
bool PortTestDrawCitro3dRequested() { return false; }
bool PortTestDrawCompareRequested() { return false; }
bool PortTestIm2DImmediateRequested() { return false; }
bool PortTestIm2DCompareRequested() { return false; }
bool PortTestCommandWholeRequested() { return false; }
bool PortTestPartsCompareRequested() { return false; }
bool PortTestStreamLegacyRequested() { return false; }
bool PortTestTexCacheRequested() { return false; }
bool PortTestTexCacheCore1Requested() { return false; }
bool PortTestDrawCostWholeRequested() { return false; }
bool PortTestTexCacheOffRequested() { return false; }
bool PortTestCore0Requested() { return false; }
bool PortTestSkinInlineRequested() { return false; }
bool PortTestSkinVerifyRequested() { return false; }
bool PortTestSkinJoinDrawRequested() { return false; }
bool PortTestGrassPerPlantRequested() { return false; }
bool PortTestGrassRunsRequested() { return false; }
bool PortTestEtc1BenchRequested() { return false; }
bool PortTestVehicleFarWheelsRequested() { return false; }
bool PortTestVehicleWheelsApartRequested() { return false; }
bool PortTestGrassKeptRequested() { return false; }
bool PortTestLinesHalfRateRequested() { return false; }
bool PortTestRepeatableRequested() { return false; }
bool PortPcLogosRequested() { return false; }
int PortReadDrawDistanceFile(char *, unsigned) { return -1; }
int PortReadVehicleLodFile(char *, unsigned) { return -1; }
int PortReadMemoryCapsFile(char *, unsigned) { return -1; }
#endif

void PortMakeUserDirectories()
{
    MakeDirectory(USER_DIRECTORY);
    MakeDirectory("sdmc:/3ds/gtasa/user/Gallery");
    MakeDirectory("sdmc:/3ds/gtasa/user/User Tracks");
}
