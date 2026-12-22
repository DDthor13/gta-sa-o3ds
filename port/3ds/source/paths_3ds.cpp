#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "paths_3ds.h"

#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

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
// Static arena backing cached directory paths, entries, and matched folder prefixes.
const size_t PATH_ARENA_BYTES = 48u * 1024u;

struct CachedEntry {
    uint32_t hash;
    uint32_t nameOffset;
};

struct DirectoryCache {
    uint32_t pathHash;
    uint32_t pathOffset;
    uint16_t firstEntry;
    uint16_t entryCount;
};

struct MatchedFolder {
    uint32_t keyHash;
    uint32_t keyOffset;
    uint32_t resolvedOffset;
};

char pathArena[PATH_ARENA_BYTES];
size_t pathArenaUsed;
CachedEntry cachedEntries[MAX_CACHED_DIRECTORY_ENTRIES];
DirectoryCache directoryCache[MAX_CACHED_DIRECTORIES];
size_t directoryCacheSize;
size_t directoryEntryCount;
bool directoryCacheSaturated;
// Folders matched by case walk so missing files skip repeated directory checks.
MatchedFolder matchedFolders[MAX_CACHED_DIRECTORIES];
size_t matchedFolderCount;
// Last absolute folder entered via chdir; empty forces the next chdir to run.
char currentFolder[MAX_CACHED_PATH_LENGTH];

uint32_t CaseFoldHash(const char *text)
{
    uint32_t hash = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        unsigned char c = *p;
        if (c >= 'A' && c <= 'Z')
            c = (unsigned char)(c + ('a' - 'A'));
        hash ^= c;
        hash *= 16777619u;
    }
    return hash;
}

void CopyStringBounded(char *dst, size_t dstSize, const char *src, size_t srcLen)
{
    if (!dst || dstSize == 0)
        return;
    size_t copyLen = srcLen < dstSize - 1u ? srcLen : dstSize - 1u;
    if (copyLen > 0)
        memcpy(dst, src, copyLen);
    dst[copyLen] = '\0';
}

bool ArenaAllocString(const char *text, uint32_t *outOffset)
{
    size_t len = strlen(text) + 1u;
    if (len > PATH_ARENA_BYTES - pathArenaUsed)
        return false;
    *outOffset = (uint32_t)pathArenaUsed;
    memcpy(pathArena + pathArenaUsed, text, len);
    pathArenaUsed += len;
    return true;
}

void AppendPathComponent(char *dst, size_t dstSize, const char *name, size_t nameLen)
{
    if (!dst || dstSize == 0 || nameLen == 0)
        return;
    size_t curLen = strlen(dst);
    if (curLen > 0 && dst[curLen - 1u] != '/') {
        if (curLen + 1u >= dstSize)
            return;
        dst[curLen++] = '/';
        dst[curLen] = '\0';
    }
    size_t room = curLen < dstSize - 1u ? dstSize - 1u - curLen : 0u;
    size_t copyLen = nameLen < room ? nameLen : room;
    if (copyLen > 0) {
        memcpy(dst + curLen, name, copyLen);
        dst[curLen + copyLen] = '\0';
    }
}

void NormalizePathTo(const char *path, char *out, size_t outSize)
{
    if (!out || outSize == 0)
        return;
    out[0] = '\0';
    if (!path || !path[0])
        return;

    const char *p = path;
    if (p[0] == '/' || p[0] == '\\') {
        CopyStringBounded(out, outSize, "/", 1u);
        p++;
    } else {
        const char *colon = strchr(p, ':');
        if (colon) {
            size_t prefixLen = (size_t)(colon - p) + 1u;
            size_t copyLen = prefixLen < outSize - 1u ? prefixLen : outSize - 1u;
            for (size_t i = 0; i < copyLen; i++)
                out[i] = p[i] == '\\' ? '/' : p[i];
            out[copyLen] = '\0';
            if (copyLen + 1u < outSize) {
                out[copyLen] = '/';
                out[copyLen + 1u] = '\0';
            }
            p = colon + 1;
            if (*p == '/' || *p == '\\')
                p++;
        }
    }

    while (*p) {
        const char *sep = p;
        while (*sep && *sep != '/' && *sep != '\\')
            sep++;
        size_t partLen = (size_t)(sep - p);
        bool isDot = (partLen == 1u && p[0] == '.');
        bool isDotDot = (partLen == 2u && p[0] == '.' && p[1] == '.');
        if (!isDot && !isDotDot) {
            while (partLen > 0u && (p[partLen - 1u] == ' ' || p[partLen - 1u] == '.'))
                partLen--;
        }
        if (partLen > 0u && !(partLen == 1u && p[0] == '.'))
            AppendPathComponent(out, outSize, p, partLen);
        if (!*sep)
            break;
        p = sep + 1;
    }
}

bool AbsolutePath(const char *path)
{
    return path && path[0] != '\0' && (path[0] == '/' || strchr(path, ':') != NULL);
}

// Resolve current working directory to an absolute key for relative cache lookups.
bool ActiveWorkingDirectory(char *out, size_t outSize)
{
    if (currentFolder[0] != '\0') {
        CopyStringBounded(out, outSize, currentFolder, strlen(currentFolder));
        return true;
    }
    char buffer[MAX_CACHED_PATH_LENGTH];
    if (getcwd(buffer, sizeof(buffer))) {
        NormalizePathTo(buffer, out, outSize);
        if (AbsolutePath(out)) {
            CopyStringBounded(currentFolder, sizeof(currentFolder), out, strlen(out));
            return true;
        }
    }
    if (out && outSize > 0)
        out[0] = '\0';
    return false;
}

void BuildCacheKey(const char *folder, char *out, size_t outSize)
{
    if (AbsolutePath(folder)) {
        CopyStringBounded(out, outSize, folder, strlen(folder));
        return;
    }
    char cwd[MAX_CACHED_PATH_LENGTH];
    if (!ActiveWorkingDirectory(cwd, sizeof(cwd))) {
        CopyStringBounded(out, outSize, folder, strlen(folder));
        return;
    }
    CopyStringBounded(out, outSize, cwd, strlen(cwd));
    if (folder[0] != '\0')
        AppendPathComponent(out, outSize, folder, strlen(folder));
}

DirectoryCache *FindDirectoryCache(const char *key, uint32_t keyHash)
{
    for (size_t i = 0; i < directoryCacheSize; i++) {
        if (directoryCache[i].pathHash == keyHash &&
            strcasecmp(pathArena + directoryCache[i].pathOffset, key) == 0)
            return &directoryCache[i];
    }
    return NULL;
}

DirectoryCache *CacheDirectory(const char *folder)
{
    char key[MAX_CACHED_PATH_LENGTH];
    BuildCacheKey(folder, key, sizeof(key));
    uint32_t keyHash = CaseFoldHash(key);
    DirectoryCache *cached = FindDirectoryCache(key, keyHash);
    if (cached)
        return cached;
    if (directoryCacheSaturated || directoryCacheSize == MAX_CACHED_DIRECTORIES ||
        strlen(key) >= MAX_CACHED_PATH_LENGTH)
        return NULL;

    const char *nativeFolder = folder[0] ? folder : ".";
    DIR *dir = opendir(nativeFolder);
    size_t savedArena = pathArenaUsed;
    uint32_t pathOffset = 0;
    if (!ArenaAllocString(key, &pathOffset)) {
        if (dir)
            closedir(dir);
        directoryCacheSaturated = true;
        return NULL;
    }
    if (!dir) {
        cached = &directoryCache[directoryCacheSize++];
        cached->pathHash = keyHash;
        cached->pathOffset = pathOffset;
        cached->firstEntry = (uint16_t)directoryEntryCount;
        cached->entryCount = 0;
        return cached;
    }

    size_t first = directoryEntryCount;
    size_t newEntries = 0;
    while (struct dirent *entry = readdir(dir)) {
        uint32_t nameOffset = 0;
        if (first + newEntries >= MAX_CACHED_DIRECTORY_ENTRIES || !ArenaAllocString(entry->d_name, &nameOffset)) {
            closedir(dir);
            pathArenaUsed = savedArena;
            directoryCacheSaturated = true;
            return NULL;
        }
        cachedEntries[first + newEntries].hash = CaseFoldHash(entry->d_name);
        cachedEntries[first + newEntries].nameOffset = nameOffset;
        newEntries++;
    }
    closedir(dir);

    cached = &directoryCache[directoryCacheSize++];
    cached->pathHash = keyHash;
    cached->pathOffset = pathOffset;
    cached->firstEntry = (uint16_t)first;
    cached->entryCount = (uint16_t)newEntries;
    directoryEntryCount += newEntries;
    return cached;
}

const char *FindEntryInCache(const DirectoryCache *cached, const char *name)
{
    uint32_t hash = CaseFoldHash(name);
    size_t end = (size_t)cached->firstEntry + (size_t)cached->entryCount;
    for (size_t i = cached->firstEntry; i < end; i++) {
        if (cachedEntries[i].hash == hash && strcasecmp(pathArena + cachedEntries[i].nameOffset, name) == 0)
            return pathArena + cachedEntries[i].nameOffset;
    }
    return NULL;
}

const char *MatchComponent(const char *folder, const char *name, bool checkDirect = true)
{
    if (strcmp(name, "..") == 0)
        return name;
    if (checkDirect) {
        char direct[MAX_CACHED_PATH_LENGTH];
        CopyStringBounded(direct, sizeof(direct), folder, strlen(folder));
        AppendPathComponent(direct, sizeof(direct), name, strlen(name));
        if (access(direct, F_OK) == 0)
            return name;
    }

    DirectoryCache *cached = CacheDirectory(folder);
    if (!cached)
        return name;
    const char *found = FindEntryInCache(cached, name);
    return found ? found : name;
}

const char *FindMatchedFolder(const char *key, uint32_t keyHash)
{
    for (size_t i = 0; i < matchedFolderCount; i++) {
        if (matchedFolders[i].keyHash == keyHash &&
            strcasecmp(pathArena + matchedFolders[i].keyOffset, key) == 0)
            return pathArena + matchedFolders[i].resolvedOffset;
    }
    return NULL;
}

void StoreMatchedFolder(const char *key, uint32_t keyHash, const char *resolved)
{
    if (matchedFolderCount >= MAX_CACHED_DIRECTORIES)
        return;
    size_t savedArena = pathArenaUsed;
    uint32_t keyOffset = 0;
    uint32_t resolvedOffset = 0;
    if (!ArenaAllocString(key, &keyOffset) || !ArenaAllocString(resolved, &resolvedOffset)) {
        pathArenaUsed = savedArena;
        return;
    }
    MatchedFolder &slot = matchedFolders[matchedFolderCount++];
    slot.keyHash = keyHash;
    slot.keyOffset = keyOffset;
    slot.resolvedOffset = resolvedOffset;
}

void MakeDirectory(const char *path)
{
    char native[MAX_CACHED_PATH_LENGTH];
    NormalizePathTo(path, native, sizeof(native));
    mkdir(native, 0755);
}

// A normalized path's components matched by case
// - callers have found the path as given missing
void ResolveComponentsTo(const char *text, char *out, size_t outSize)
{
    out[0] = '\0';
    size_t textLen = strlen(text);
    size_t start = 0;
    if (text[0] == '/') {
        CopyStringBounded(out, outSize, "/", 1u);
        start = 1;
    } else {
        const char *colon = strchr(text, ':');
        if (colon) {
            size_t prefixLen = (size_t)(colon - text) + 1u;
            if (prefixLen < textLen && text[prefixLen] == '/')
                prefixLen++;
            CopyStringBounded(out, outSize, text, prefixLen);
            start = prefixLen;
        }
    }
    char part[MAX_CACHED_PATH_LENGTH];
    char scratch[MAX_CACHED_PATH_LENGTH];
    while (start <= textLen) {
        const char *slash = strchr(text + start, '/');
        size_t end = slash ? (size_t)(slash - text) : textLen;
        size_t partLen = end - start;
        if (partLen > 0u) {
            CopyStringBounded(part, sizeof(part), text + start, partLen);
            if (end < textLen) {
                // Match each directory prefix once per run using an absolute cache key.
                CopyStringBounded(scratch, sizeof(scratch), text, end);
                char folderKey[MAX_CACHED_PATH_LENGTH];
                BuildCacheKey(scratch, folderKey, sizeof(folderKey));
                uint32_t keyHash = CaseFoldHash(folderKey);
                const char *known = FindMatchedFolder(folderKey, keyHash);
                if (known) {
                    CopyStringBounded(out, outSize, known, strlen(known));
                } else {
                    const char *matched = MatchComponent(out, part, true);
                    AppendPathComponent(out, outSize, matched, strlen(matched));
                    StoreMatchedFolder(folderKey, keyHash, out);
                }
            } else {
                // Folders as given: no second check
                CopyStringBounded(scratch, sizeof(scratch), out, strlen(out));
                AppendPathComponent(scratch, sizeof(scratch), part, strlen(part));
                bool asGiven = (strcmp(scratch, text) == 0);
                const char *matched = MatchComponent(out, part, !asGiven);
                AppendPathComponent(out, outSize, matched, strlen(matched));
            }
        }
        if (!slash)
            break;
        start = end + 1;
    }
}

void ResolvePathTo(const char *path, char *out, size_t outSize)
{
    char text[MAX_CACHED_PATH_LENGTH];
    NormalizePathTo(path, text, sizeof(text));
    if (text[0] == '\0' || access(text, F_OK) == 0) {
        CopyStringBounded(out, outSize, text, strlen(text));
        return;
    }
    ResolveComponentsTo(text, out, outSize);
}

// Plain reads; writes keep the existence check
bool ReadOnlyMode(const char *mode)
{
    return mode && mode[0] == 'r' && !strchr(mode, '+');
}

#ifdef GTASA_3DS_TEST_HARNESS
// Case-insensitive cache of user directory entries populated once to avoid failed card opens.
const size_t MAX_USER_FILE_ENTRIES = 128;
const size_t USER_FILE_ARENA_BYTES = 4u * 1024u;
CachedEntry userFileEntries[MAX_USER_FILE_ENTRIES];
size_t userFileCount;
char userFileArena[USER_FILE_ARENA_BYTES];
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
            size_t count = 0;
            size_t arenaUsed = 0;
            bool overflow = false;
            while (struct dirent *entry = readdir(dir)) {
                size_t len = strlen(entry->d_name) + 1u;
                if (count >= MAX_USER_FILE_ENTRIES || len > USER_FILE_ARENA_BYTES - arenaUsed) {
                    overflow = true;
                    break;
                }
                userFileEntries[count].hash = CaseFoldHash(entry->d_name);
                userFileEntries[count].nameOffset = (uint32_t)arenaUsed;
                memcpy(userFileArena + arenaUsed, entry->d_name, len);
                arenaUsed += len;
                count++;
            }
            closedir(dir);
            if (!overflow) {
                userFileCount = count;
                userListing = 1;
            }
        }
    }
    if (userListing != 1)
        return true;
    uint32_t hash = CaseFoldHash(name);
    for (size_t i = 0; i < userFileCount; i++) {
        if (userFileEntries[i].hash == hash && strcasecmp(userFileArena + userFileEntries[i].nameOffset, name) == 0)
            return true;
    }
    return false;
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
    char text[MAX_CACHED_PATH_LENGTH];
    NormalizePathTo(path, text, sizeof(text));
    if (text[0] == '\0')
        return false;
    if (access(text, R_OK) == 0)
        return true;
    char resolved[MAX_CACHED_PATH_LENGTH];
    ResolveComponentsTo(text, resolved, sizeof(resolved));
    return access(resolved, R_OK) == 0;
}

}  // namespace

std::string ResolvePath(const char *path)
{
    char resolved[MAX_CACHED_PATH_LENGTH];
    ResolvePathTo(path, resolved, sizeof(resolved));
    return std::string(resolved);
}

// Open read-only paths directly first, falling back to case-matched resolution only on failure.
FILE *PortOpenPath(const char *path, const char *mode)
{
    if (!ReadOnlyMode(mode)) {
        char resolved[MAX_CACHED_PATH_LENGTH];
        ResolvePathTo(path, resolved, sizeof(resolved));
        return fopen(resolved, mode);
    }
    char text[MAX_CACHED_PATH_LENGTH];
    NormalizePathTo(path, text, sizeof(text));
    FILE *file = fopen(text, mode);
    if (file || text[0] == '\0')
        return file;
    int error = errno;
    char resolved[MAX_CACHED_PATH_LENGTH];
    ResolveComponentsTo(text, resolved, sizeof(resolved));
    if (strcmp(resolved, text) == 0) {
        errno = error;
        return NULL;
    }
    return fopen(resolved, mode);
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
    currentFolder[0] = '\0';
    if (chdir(DATA_DIRECTORY) != 0) {
        PortDiagFailure("data chdir", DATA_DIRECTORY, errno);
        return false;
    }
    CopyStringBounded(currentFolder, sizeof(currentFolder), DATA_DIRECTORY, strlen(DATA_DIRECTORY));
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
    char text[MAX_CACHED_PATH_LENGTH];
    NormalizePathTo(path, text, sizeof(text));
    if (text[0] == '\0')
        return false;
    if (stat(text, info) == 0)
        return true;
    char resolved[MAX_CACHED_PATH_LENGTH];
    ResolveComponentsTo(text, resolved, sizeof(resolved));
    return stat(resolved, info) == 0;
}

bool PortFindBrokenAudioFile(char *name, size_t nameSize)
{
    // Sizes in bytes: a table holds whole records after its header.
    struct AudioTable {
        const char *name;
        long header;
        long record;
    };
    static const AudioTable TABLES[] = {
        {"BANKSLOT.DAT", 2, 4820}, {"BANKLKUP.DAT", 0, 12}, {"PAKFILES.DAT", 0, 52},
        {"TRAKLKUP.DAT", 0, 12},   {"STRMPAKS.DAT", 0, 16},
        // The game reads 45401 event volumes and leaves out any later byte.
        {"EVENTVOL.DAT", 45400, 1},
    };
    for (size_t i = 0; i < sizeof(TABLES) / sizeof(TABLES[0]); i++) {
        snprintf(name, nameSize, "AUDIO\\CONFIG\\%s", TABLES[i].name);
        struct stat info;
        if (!PortStatPath(name, &info))
            return true;
        const long bytes = (long)info.st_size - TABLES[i].header;
        if (bytes <= 0 || bytes % TABLES[i].record != 0)
            return true;
    }

    // The game starts only with its first track pack; later ones may be absent.
    char packName[17] = "";  // The first record opens with this name.
    FILE *packs = PortOpenPath("AUDIO\\CONFIG\\STRMPAKS.DAT", "rb");
    if (packs) {
        packName[fread(packName, 1, sizeof(packName) - 1, packs)] = '\0';
        fclose(packs);
    }
    snprintf(name, nameSize, "AUDIO\\STREAMS\\%s", packName);
    return !FoundReadable(name);
}

extern "C" int gtasa_chdir(const char *path)
{
    char folder[MAX_CACHED_PATH_LENGTH];
    NormalizePathTo(path, folder, sizeof(folder));
    if (AbsolutePath(folder) && strcmp(folder, currentFolder) == 0)
        return 0;
    currentFolder[0] = '\0';
    if (chdir(folder) == 0) {
        if (AbsolutePath(folder))
            CopyStringBounded(currentFolder, sizeof(currentFolder), folder, strlen(folder));
        return 0;
    }
    char resolved[MAX_CACHED_PATH_LENGTH];
    ResolvePathTo(path, resolved, sizeof(resolved));
    currentFolder[0] = '\0';
    if (chdir(resolved) == 0) {
        if (AbsolutePath(resolved))
            CopyStringBounded(currentFolder, sizeof(currentFolder), resolved, strlen(resolved));
        return 0;
    }
    return -1;
}

extern "C" int gtasa_mkdir(const char *path, mode_t mode)
{
    char resolved[MAX_CACHED_PATH_LENGTH];
    ResolvePathTo(path, resolved, sizeof(resolved));
    return mkdir(resolved, mode);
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
