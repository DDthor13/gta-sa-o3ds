// Binary cache container for assembled player models built by CClothesBuilder:
// - payload stores the full outfit key, texture records, geometry, and packed texels

#include "playercache_3ds.h"

#include "colcache_3ds.h"
#include "suspend_3ds.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __3DS__
#include <3ds.h>

#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "platform/platform.h"
#include "threads_3ds.h"
#endif

// libc's own calls for absolute paths
#undef fopen
#undef mkdir

namespace {

const uint64_t FNV64_SEED = 14695981039346656037ull;
const uint64_t FNV64_PRIME = 1099511628211ull;
// Bounds a damaged count cannot pass
const uint32_t MAX_GEOMETRY_BYTES = 4u << 20;
const int32_t MAX_SIDE = 2048;
const size_t MAX_KEY_BYTES = 1024;
const unsigned MAX_LISTED = 64;

struct StoredModel {
    uint32_t geometryBytes, textureCount;
};

struct StoredTexture {
    char name[32];
    char mask[32];
    int32_t width, height, depth, format;
    uint32_t filterAddressing, texels, packedBytes;
};

struct PendingSave {
    char *parent;
    char *dir;
    uint8_t *key;
    size_t keyBytes;
    uint64_t hash;
    PortPlayerModel model;
    unsigned limit;
    uint32_t buildMs;
};

uint32_t Layout()
{
    uint32_t words[4] = {GTASA_3DS_PLAYERCACHE_FORMAT, (uint32_t)sizeof(StoredModel), (uint32_t)sizeof(StoredTexture),
                         0x504c4159u};
    return PortColCacheHash(GTASA_3DS_COLCACHE_HASH_SEED, words, sizeof(words));
}

bool FiveBit(uint8_t value)
{
    return (uint8_t)(((value >> 3) << 3) | (value >> 5)) == value;
}

bool SixBit(uint8_t value)
{
    return (uint8_t)(((value >> 2) << 2) | (value >> 6)) == value;
}

uint8_t Expand5(uint32_t value)
{
    return (uint8_t)((value << 3) | (value >> 2));
}

uint8_t Expand6(uint32_t value)
{
    return (uint8_t)((value << 2) | (value >> 4));
}

bool ValidTexture(const StoredTexture &stored)
{
    if (stored.width <= 0 || stored.height <= 0 || stored.width > MAX_SIDE || stored.height > MAX_SIDE)
        return false;
    if (stored.texels > PORT_PLAYER_TEXELS_RGB565)
        return false;
    size_t count = (size_t)stored.width * (size_t)stored.height;
    return stored.packedBytes == PortPlayerTexelsBytes((PortPlayerTexels)stored.texels, count);
}

bool CanSaveModel(const char *parent, const char *dir, const void *key, size_t keyBytes, const PortPlayerModel *model)
{
    if (!parent || !dir || (!key && keyBytes) || !model)
        return false;
    if (keyBytes > MAX_KEY_BYTES || !model->geometryBytes || model->geometryBytes > MAX_GEOMETRY_BYTES ||
        !model->geometry || model->textureCount > GTASA_3DS_PLAYERCACHE_TEXTURES)
        return false;
    for (uint32_t i = 0; i < model->textureCount; i++) {
        const PortPlayerTexture &texture = model->textures[i];
        StoredTexture out;
        memset(&out, 0, sizeof(out));
        memcpy(out.name, texture.name, sizeof(out.name));
        memcpy(out.mask, texture.mask, sizeof(out.mask));
        out.width = texture.width;
        out.height = texture.height;
        out.depth = texture.depth;
        out.format = texture.format;
        out.filterAddressing = texture.filterAddressing;
        out.texels = texture.texels;
        out.packedBytes = texture.packedBytes;
        if (!ValidTexture(out) || !texture.packed)
            return false;
    }
    return true;
}

PendingSave *AllocPendingSave(const char *parent, const char *dir, const void *key, size_t keyBytes,
                              PortPlayerModel *model, unsigned limit, uint32_t buildMs)
{
    PendingSave *job = (PendingSave *)calloc(1, sizeof(PendingSave));
    if (!job)
        return NULL;
    size_t parentLen = strlen(parent) + 1;
    size_t dirLen = strlen(dir) + 1;
    job->parent = (char *)malloc(parentLen);
    job->dir = (char *)malloc(dirLen);
    job->key = keyBytes ? (uint8_t *)malloc(keyBytes) : NULL;
    if (!job->parent || !job->dir || (keyBytes && !job->key)) {
        free(job->parent);
        free(job->dir);
        free(job->key);
        free(job);
        return NULL;
    }
    memcpy(job->parent, parent, parentLen);
    memcpy(job->dir, dir, dirLen);
    if (keyBytes)
        memcpy(job->key, key, keyBytes);
    job->keyBytes = keyBytes;
    job->hash = PortPlayerCacheKeyHash(key, keyBytes);
    job->limit = limit;
    job->buildMs = buildMs;

    // Transfer buffer ownership and clear caller pointers so the caller frees nothing.
    job->model = *model;
    model->geometry = NULL;
    model->geometryBytes = 0;
    model->textureCount = 0;
    for (uint32_t i = 0; i < GTASA_3DS_PLAYERCACHE_TEXTURES; i++) {
        if (i >= job->model.textureCount)
            job->model.textures[i].packed = NULL;
        model->textures[i].packed = NULL;
        model->textures[i].packedBytes = 0;
    }
    return job;
}

void FreePendingSave(PendingSave *job)
{
    if (!job)
        return;
    free(job->model.geometry);
    for (uint32_t i = 0; i < job->model.textureCount; i++)
        free(job->model.textures[i].packed);
    free(job->key);
    free(job->dir);
    free(job->parent);
    free(job);
}

void Add(PortColCacheChunk *chunks, unsigned *count, const void *data, size_t bytes)
{
    chunks[*count].data = data;
    chunks[*count].bytes = bytes;
    (*count)++;
}

bool EndsWith(const char *name, const char *suffix)
{
    size_t length = strlen(name), tail = strlen(suffix);
    return length >= tail && strcmp(name + length - tail, suffix) == 0;
}

struct DeferredEvict {
    bool pending;
    char dir[256];
    char keep[64];
    unsigned limit;
};

DeferredEvict deferredEvict;
#ifdef __3DS__
volatile bool deferEvict;
#endif

bool ShouldDeferEvict()
{
#ifdef __3DS__
    return __atomic_load_n(&deferEvict, __ATOMIC_ACQUIRE) || PortSuspendActive() || PortSuspendExiting();
#else
    return PortSuspendActive() || PortSuspendExiting();
#endif
}

void RecordDeferredEvict(const char *dir, const char *keep, unsigned limit)
{
    snprintf(deferredEvict.dir, sizeof(deferredEvict.dir), "%s", dir);
    snprintf(deferredEvict.keep, sizeof(deferredEvict.keep), "%s", keep);
    deferredEvict.limit = limit;
    deferredEvict.pending = true;
}

// Oldest first beyond the limit, never keep; returns false when deferred for suspend.
bool Evict(const char *dir, const char *keep, unsigned limit)
{
    if (ShouldDeferEvict())
        return false;
    DIR *listing = opendir(dir);
    if (!listing)
        return true;
    char names[MAX_LISTED][32];
    unsigned count = 0;
    struct dirent *entry;
    while ((entry = readdir(listing)) != NULL && count < MAX_LISTED) {
        if (ShouldDeferEvict()) {
            closedir(listing);
            return false;
        }
        size_t nameLen = strlen(entry->d_name);
        if (!EndsWith(entry->d_name, ".cache") || nameLen >= sizeof(names[0]))
            continue;
        memcpy(names[count], entry->d_name, nameLen + 1);
        count++;
    }
    closedir(listing);
    if (count <= limit)
        return true;
    long times[MAX_LISTED];
    unsigned valid = 0;
    for (unsigned i = 0; i < count; i++) {
        if (ShouldDeferEvict())
            return false;
        char path[256];
        snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        struct stat info;
        if (stat(path, &info) != 0)
            continue;
        if (valid != i)
            memmove(names[valid], names[i], sizeof(names[0]));
        times[valid] = (long)info.st_mtime;
        valid++;
    }
    count = valid;
    while (count > limit) {
        if (ShouldDeferEvict())
            return false;
        int oldest = -1;
        for (unsigned i = 0; i < count; i++) {
            if (strcmp(names[i], keep) == 0)
                continue;
            if (oldest < 0 || times[i] < times[oldest])
                oldest = (int)i;
        }
        if (oldest < 0)
            return true;
        char path[256];
        snprintf(path, sizeof(path), "%s/%s", dir, names[oldest]);
        remove(path);
        count--;
        memmove(names[oldest], names[count], sizeof(names[0]));
        times[oldest] = times[count];
    }
    return true;
}

// Entries not on the card yet, guarded by saveGate on the console:
// - activeSave is being written, queuedSave follows it
// - a newer entry replaces the queued one, so two models at most stay in memory
PendingSave *activeSave;
PendingSave *queuedSave;

#ifdef __3DS__
const size_t SAVE_STACK_BYTES = 32 * 1024;
// Run below audio, streaming, main, skinning, and log rotation priorities.
const int SAVE_PRIORITY = 0x34;

bool saveInit;
LightLock saveGate;
LightEvent saveDoneEvent;
Thread saveThread;
u32 saveThreadHandle;
bool saveStackReserved;
PortWorkerStackWatermark saveWatermark;
volatile bool saveRetired;
volatile bool saveDone;
volatile bool suppressWorkerReport;

void EnsureSaveState()
{
    if (saveInit)
        return;
    LightLock_Init(&saveGate);
    LightEvent_Init(&saveDoneEvent, RESET_ONESHOT);
    __atomic_store_n(&saveDone, true, __ATOMIC_RELEASE);
    saveInit = true;
}
#endif

struct SaveGuard {
#ifdef __3DS__
    SaveGuard() { LightLock_Lock(&saveGate); }
    ~SaveGuard() { LightLock_Unlock(&saveGate); }
#else
    SaveGuard() {}
#endif
};

bool SaveHolds(uint64_t hash)
{
    SaveGuard guard;
    return (activeSave && activeSave->hash == hash) || (queuedSave && queuedSave->hash == hash);
}

// Leave the entry to a write already running, or return false when none is.
bool QueueSave(PendingSave *job)
{
    PendingSave *replaced;
    {
        SaveGuard guard;
        if (!activeSave)
            return false;
        replaced = queuedSave;
        queuedSave = job;
    }
    FreePendingSave(replaced);
    return true;
}

// Release the entry just written and return the queued one, now active.
PendingSave *NextSave()
{
    PendingSave *written, *next;
    {
        SaveGuard guard;
        written = activeSave;
        next = activeSave = queuedSave;
        queuedSave = NULL;
    }
    FreePendingSave(written);
    return next;
}

#ifdef __3DS__
void DropQueuedSave()
{
    PendingSave *dropped;
    {
        SaveGuard guard;
        dropped = queuedSave;
        queuedSave = NULL;
    }
    FreePendingSave(dropped);
}

bool RunSaveJob(PendingSave *job, bool async)
{
    if (async) {
        // Defer background player cache writes briefly while radio stream reads hold SDMC.
        for (int waits = 0; waits < 20 && PortAudioStreamReading() &&
                            !__atomic_load_n(&deferEvict, __ATOMIC_ACQUIRE) && !PortSuspendActive() &&
                            !PortSuspendExiting();
             waits++)
            svcSleepThread(2000000LL);
    }
    uint32_t buildMs = job->buildMs;
    uint32_t writeStart = PortPlayerCacheMicroseconds();
    uint32_t fileBytes = 0;
    bool saved = PortPlayerCacheSave(job->parent, job->dir, job->key, job->keyBytes, &job->model, job->limit,
                                     &fileBytes);
    uint32_t writeMs = (PortPlayerCacheMicroseconds() - writeStart) / 1000u;
    if (!async || (!__atomic_load_n(&suppressWorkerReport, __ATOMIC_ACQUIRE) && !PortSuspendActive() &&
                   !PortSuspendExiting())) {
        char detail[128];
        if (saved)
            snprintf(detail, sizeof(detail), "miss build=%ums write=%ums async=%u bytes=%u", (unsigned)buildMs,
                     (unsigned)writeMs, async ? 1u : 0u, (unsigned)fileBytes);
        else
            snprintf(detail, sizeof(detail), "miss build=%ums write=fail async=%u", (unsigned)buildMs,
                     async ? 1u : 0u);
        PortPlayerCacheReport(detail);
    }
    return saved;
}

void SaveMain(void *arg)
{
    PendingSave *job = (PendingSave *)arg;
    while (job) {
        RunSaveJob(job, true);
        // The creator holds the gate until saveThread and saveThreadHandle are stored.
        job = NextSave();
        LightEvent_Signal(&saveDoneEvent);
    }
    PortMemoryWorkerStackLeave(&saveWatermark);
    bool retired = PortThreadRetire(threadGetCurrent());
    __atomic_store_n(&saveRetired, retired, __ATOMIC_RELEASE);
    __atomic_store_n(&saveDone, true, __ATOMIC_RELEASE);
    LightEvent_Signal(&saveDoneEvent);
}

bool SaveOnCaller(PendingSave *job)
{
    bool saved = RunSaveJob(job, false);
    FreePendingSave(job);
    return saved;
}
#else
void WriteActiveSave()
{
    const PendingSave *job = activeSave;
    PortPlayerCacheSave(job->parent, job->dir, job->key, job->keyBytes, &job->model, job->limit, NULL);
    NextSave();
}
#endif

// Return once the file of that key hash is complete, or its write has failed.
void WaitForSave(uint64_t hash)
{
    while (SaveHolds(hash)) {
#ifdef __3DS__
        LightEvent_Wait(&saveDoneEvent);
#else
        WriteActiveSave();
#endif
    }
}

}  // namespace

PortPlayerTexels PortPlayerTexelsChoose(const uint8_t *pixels, size_t count)
{
    bool rgba4 = true, rgb565 = true;
    for (size_t i = 0; i < count && (rgba4 || rgb565); i++) {
        const uint8_t *pixel = pixels + i * 4;
        for (int channel = 0; channel < 4 && rgba4; channel++)
            rgba4 = (uint8_t)((pixel[channel] >> 4) * 17) == pixel[channel];
        rgb565 = rgb565 && pixel[3] == 255 && FiveBit(pixel[0]) && SixBit(pixel[1]) && FiveBit(pixel[2]);
    }
    if (rgba4)
        return PORT_PLAYER_TEXELS_RGBA4;
    return rgb565 ? PORT_PLAYER_TEXELS_RGB565 : PORT_PLAYER_TEXELS_RGBA8;
}

size_t PortPlayerTexelsBytes(PortPlayerTexels texels, size_t count)
{
    return count * (texels == PORT_PLAYER_TEXELS_RGBA8 ? 4 : 2);
}

void PortPlayerTexelsPack(PortPlayerTexels texels, const uint8_t *pixels, size_t count, uint8_t *out)
{
    if (texels == PORT_PLAYER_TEXELS_RGBA8) {
        memcpy(out, pixels, count * 4);
        return;
    }
    for (size_t i = 0; i < count; i++) {
        const uint8_t *pixel = pixels + i * 4;
        uint32_t value;
        if (texels == PORT_PLAYER_TEXELS_RGBA4)
            value = (pixel[0] >> 4) | ((pixel[1] >> 4) << 4) | ((pixel[2] >> 4) << 8) | ((uint32_t)(pixel[3] >> 4) << 12);
        else
            value = (pixel[0] >> 3) | ((pixel[1] >> 2) << 5) | ((uint32_t)(pixel[2] >> 3) << 11);
        out[i * 2] = (uint8_t)value;
        out[i * 2 + 1] = (uint8_t)(value >> 8);
    }
}

void PortPlayerTexelsUnpack(PortPlayerTexels texels, const uint8_t *packed, size_t count, uint8_t *pixels)
{
    if (texels == PORT_PLAYER_TEXELS_RGBA8) {
        memmove(pixels, packed, count * 4);
        return;
    }
    for (size_t i = 0; i < count; i++) {
        uint32_t value = packed[i * 2] | ((uint32_t)packed[i * 2 + 1] << 8);
        uint8_t *pixel = pixels + i * 4;
        if (texels == PORT_PLAYER_TEXELS_RGBA4) {
            pixel[0] = (uint8_t)((value & 15) * 17);
            pixel[1] = (uint8_t)(((value >> 4) & 15) * 17);
            pixel[2] = (uint8_t)(((value >> 8) & 15) * 17);
            pixel[3] = (uint8_t)(((value >> 12) & 15) * 17);
        } else {
            pixel[0] = Expand5(value & 31);
            pixel[1] = Expand6((value >> 5) & 63);
            pixel[2] = Expand5((value >> 11) & 31);
            pixel[3] = 255;
        }
    }
}

uint64_t PortPlayerCacheKeyHash(const void *key, size_t bytes)
{
    uint64_t hash = FNV64_SEED;
    const uint8_t *data = (const uint8_t *)key;
    for (size_t i = 0; i < bytes; i++) {
        hash ^= data[i];
        hash *= FNV64_PRIME;
    }
    return hash;
}

void PortPlayerCachePath(char *path, size_t size, const char *dir, const void *key, size_t bytes)
{
    uint64_t hash = PortPlayerCacheKeyHash(key, bytes);
    snprintf(path, size, "%s/%08lx%08lx.cache", dir, (unsigned long)(hash >> 32), (unsigned long)(hash & 0xffffffffu));
}

PortPlayerModel *PortPlayerCacheLoad(const char *dir, const void *key, size_t keyBytes)
{
    if (!dir || (!key && keyBytes) || keyBytes > MAX_KEY_BYTES)
        return NULL;
#ifdef __3DS__
    EnsureSaveState();
#endif
    // Another entry's write goes on in the background while this one is read.
    WaitForSave(PortPlayerCacheKeyHash(key, keyBytes));
    // With no write left this only frees the finished worker.
    if (!PortPlayerCacheHasPendingSave())
        PortPlayerCacheFlush();
    char path[256];
    PortPlayerCachePath(path, sizeof(path), dir, key, keyBytes);
    PortColCacheReader reader;
    if (PortColCacheOpen(&reader, path, Layout()) != PORT_COLCACHE_OK)
        return NULL;

    // The full key: the name is only its hash
    uint32_t storedKeyBytes = 0;
    uint8_t storedKey[MAX_KEY_BYTES];
    StoredModel stored;
    StoredTexture textures[GTASA_3DS_PLAYERCACHE_TEXTURES];
    bool read = PortColCacheRead(&reader, &storedKeyBytes, sizeof(storedKeyBytes)) && storedKeyBytes == keyBytes &&
                PortColCacheRead(&reader, storedKey, keyBytes) && memcmp(storedKey, key, keyBytes) == 0 &&
                PortColCacheRead(&reader, &stored, sizeof(stored)) && stored.geometryBytes &&
                stored.geometryBytes <= MAX_GEOMETRY_BYTES && stored.textureCount <= GTASA_3DS_PLAYERCACHE_TEXTURES;
    size_t total = read ? stored.geometryBytes : 0;
    for (uint32_t i = 0; read && i < stored.textureCount; i++) {
        read = PortColCacheRead(&reader, &textures[i], sizeof(textures[i])) && ValidTexture(textures[i]);
        total += read ? textures[i].packedBytes : 0;
    }
    PortPlayerModel *model = read ? (PortPlayerModel *)calloc(1, sizeof(PortPlayerModel) + total) : NULL;
    if (!model) {
        PortColCacheAbandon(&reader);
        return NULL;
    }

    uint8_t *cursor = (uint8_t *)(model + 1);
    model->geometryBytes = stored.geometryBytes;
    model->geometry = cursor;
    cursor += stored.geometryBytes;
    model->textureCount = stored.textureCount;
    for (uint32_t i = 0; i < stored.textureCount; i++) {
        PortPlayerTexture &out = model->textures[i];
        memcpy(out.name, textures[i].name, sizeof(out.name));
        memcpy(out.mask, textures[i].mask, sizeof(out.mask));
        out.name[sizeof(out.name) - 1] = out.mask[sizeof(out.mask) - 1] = '\0';
        out.width = textures[i].width;
        out.height = textures[i].height;
        out.depth = textures[i].depth;
        out.format = textures[i].format;
        out.filterAddressing = textures[i].filterAddressing;
        out.texels = textures[i].texels;
        out.packedBytes = textures[i].packedBytes;
        out.packed = cursor;
        cursor += out.packedBytes;
    }
    // Geometry and texels are contiguous
    if (!PortColCacheRead(&reader, model->geometry, total)) {
        PortPlayerCacheFree(model);
        return NULL;
    }
    if (PortColCacheClose(&reader) != PORT_COLCACHE_OK) {
        PortPlayerCacheFree(model);
        return NULL;
    }
    return model;
}

void PortPlayerCacheFree(PortPlayerModel *model)
{
    free(model);
}

bool PortPlayerCacheSave(const char *parent, const char *dir, const void *key, size_t keyBytes,
                         const PortPlayerModel *model, unsigned limit, uint32_t *fileBytes)
{
    if (!parent || !dir || (!key && keyBytes) || !model || keyBytes > MAX_KEY_BYTES || !model->geometryBytes ||
        model->geometryBytes > MAX_GEOMETRY_BYTES || !model->geometry ||
        model->textureCount > GTASA_3DS_PLAYERCACHE_TEXTURES)
        return false;
    uint32_t storedKeyBytes = (uint32_t)keyBytes;
    StoredModel stored = {model->geometryBytes, model->textureCount};
    StoredTexture textures[GTASA_3DS_PLAYERCACHE_TEXTURES];
    PortColCacheChunk chunks[4 + 2 * GTASA_3DS_PLAYERCACHE_TEXTURES];
    unsigned count = 0;
    Add(chunks, &count, &storedKeyBytes, sizeof(storedKeyBytes));
    Add(chunks, &count, key, keyBytes);
    Add(chunks, &count, &stored, sizeof(stored));
    for (uint32_t i = 0; i < model->textureCount; i++) {
        const PortPlayerTexture &texture = model->textures[i];
        StoredTexture &out = textures[i];
        memset(&out, 0, sizeof(out));
        memcpy(out.name, texture.name, sizeof(out.name));
        memcpy(out.mask, texture.mask, sizeof(out.mask));
        out.width = texture.width;
        out.height = texture.height;
        out.depth = texture.depth;
        out.format = texture.format;
        out.filterAddressing = texture.filterAddressing;
        out.texels = texture.texels;
        out.packedBytes = texture.packedBytes;
        if (!ValidTexture(out) || !texture.packed)
            return false;
        Add(chunks, &count, &out, sizeof(out));
    }
    Add(chunks, &count, model->geometry, model->geometryBytes);
    for (uint32_t i = 0; i < model->textureCount; i++)
        Add(chunks, &count, model->textures[i].packed, model->textures[i].packedBytes);

    char path[256];
    PortPlayerCachePath(path, sizeof(path), dir, key, keyBytes);
    mkdir(parent, 0755);
    if (PortColCacheWrite(dir, path, Layout(), chunks, count, fileBytes) != PORT_COLCACHE_OK)
        return false;
    const char *keep = strrchr(path, '/') + 1;
    if (!Evict(dir, keep, limit)) {
        RecordDeferredEvict(dir, keep, limit);
    } else if (deferredEvict.pending) {
        if (strcmp(deferredEvict.dir, dir) == 0 ||
            Evict(deferredEvict.dir, deferredEvict.keep, deferredEvict.limit))
            deferredEvict.pending = false;
    }
    return true;
}

bool PortPlayerCacheSaveAsync(const char *parent, const char *dir, const void *key, size_t keyBytes,
                              PortPlayerModel *model, unsigned limit, uint32_t buildMs)
{
    if (!CanSaveModel(parent, dir, key, keyBytes, model))
        return false;
    PendingSave *job = AllocPendingSave(parent, dir, key, keyBytes, model, limit, buildMs);
    if (!job)
        return false;
#ifdef __3DS__
    EnsureSaveState();
    if (QueueSave(job))
        return true;
    // The last worker has nothing left to write, so this only waits for its exit.
    PortPlayerCacheFlush();
    if (!PortMemoryWorkerStackAlloc(SAVE_STACK_BYTES))
        return SaveOnCaller(job);
    saveStackReserved = true;
    LightEvent_Init(&saveDoneEvent, RESET_ONESHOT);
    __atomic_store_n(&saveRetired, false, __ATOMIC_RELEASE);
    __atomic_store_n(&saveDone, false, __ATOMIC_RELEASE);
    int readerCore = PortThreadCore(PORT_THREAD_READER);
    int core = (readerCore == 1 || readerCore == 2) ? readerCore : -2;
    LightLock_Lock(&saveGate);
    activeSave = job;
    PortMemoryWorkerStackPrepare(&saveWatermark, SAVE_STACK_BYTES);
    saveThread = threadCreate(SaveMain, job, SAVE_STACK_BYTES, SAVE_PRIORITY, core, false);
    if (!saveThread && core == 1) {
        PortMemoryWorkerStackPrepare(&saveWatermark, SAVE_STACK_BYTES);
        saveThread = threadCreate(SaveMain, job, SAVE_STACK_BYTES, SAVE_PRIORITY, 2, false);
    }
    if (!saveThread && core != -2) {
        PortMemoryWorkerStackPrepare(&saveWatermark, SAVE_STACK_BYTES);
        saveThread = threadCreate(SaveMain, job, SAVE_STACK_BYTES, SAVE_PRIORITY, -2, false);
    }
    saveThreadHandle = saveThread ? (u32)threadGetHandle(saveThread) : 0;
    if (!saveThread)
        activeSave = NULL;
    LightLock_Unlock(&saveGate);
    if (saveThread)
        return true;
    PortMemoryWorkerStackCancel(&saveWatermark);
    PortMemoryWorkerStackFree(SAVE_STACK_BYTES);
    saveStackReserved = false;
    __atomic_store_n(&saveDone, true, __ATOMIC_RELEASE);
    return SaveOnCaller(job);
#else
    if (!QueueSave(job))
        activeSave = job;
    return true;
#endif
}

void PortPlayerCacheFlush()
{
#ifdef __3DS__
    EnsureSaveState();
    Thread thread = saveThread;
    if (!thread) {
        __atomic_store_n(&deferEvict, false, __ATOMIC_RELEASE);
        __atomic_store_n(&suppressWorkerReport, false, __ATOMIC_RELEASE);
        return;
    }
    while (!__atomic_load_n(&saveDone, __ATOMIC_ACQUIRE))
        LightEvent_Wait(&saveDoneEvent);
    __sync_synchronize();
    if (__atomic_load_n(&saveRetired, __ATOMIC_ACQUIRE))
        PortThreadReap(thread);
    else
        PortThreadFreeEnded(thread, saveThreadHandle);
    saveThread = NULL;
    saveThreadHandle = 0;
    if (saveStackReserved) {
        PortMemoryWorkerStackFree(SAVE_STACK_BYTES);
        saveStackReserved = false;
    }
    __atomic_store_n(&deferEvict, false, __ATOMIC_RELEASE);
    __atomic_store_n(&suppressWorkerReport, false, __ATOMIC_RELEASE);
#else
    while (activeSave)
        WriteActiveSave();
#endif
}

// Finish any in-flight asynchronous player cache write before suspend or sleep.
void PortPlayerCacheSuspend()
{
#ifdef __3DS__
    __atomic_store_n(&suppressWorkerReport, true, __ATOMIC_RELEASE);
    __atomic_store_n(&deferEvict, true, __ATOMIC_RELEASE);
    EnsureSaveState();
    // The wait below allows for one write; the queued outfit is rebuilt when next worn.
    DropQueuedSave();
    Thread thread = saveThread;
    if (thread) {
        const u64 startedMs = osGetTime();
        while (!__atomic_load_n(&saveDone, __ATOMIC_ACQUIRE)) {
            u64 elapsedMs = osGetTime() - startedMs;
            if (elapsedMs >= 1500u)
                break;
            LightEvent_WaitTimeout(&saveDoneEvent, (s64)((1500u - elapsedMs) * 1000000ULL));
        }
        if (__atomic_load_n(&saveDone, __ATOMIC_ACQUIRE))
            PortPlayerCacheFlush();
    }
    if (__atomic_load_n(&saveDone, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&deferEvict, false, __ATOMIC_RELEASE);
        __atomic_store_n(&suppressWorkerReport, false, __ATOMIC_RELEASE);
    }
#else
    PortPlayerCacheFlush();
#endif
}

bool PortPlayerCacheHasPendingSave()
{
#ifdef __3DS__
    if (!saveInit)
        return false;
    return saveThread != NULL && !__atomic_load_n(&saveDone, __ATOMIC_ACQUIRE);
#else
    return activeSave != NULL;
#endif
}

uint32_t PortPlayerCacheSourceBytes(const char *path)
{
    struct stat info;
#ifdef __3DS__
    if (stat(ResolvePath(path).c_str(), &info) != 0)
#else
    if (stat(path, &info) != 0)
#endif
        return 0;
    return (uint32_t)info.st_size;
}

void PortPlayerCacheReport(const char *detail)
{
#ifdef __3DS__
    PortDiagEvent("player cache", detail);
#else
    (void)detail;
#endif
}

uint32_t PortPlayerCacheMicroseconds()
{
#ifdef __3DS__
    return (uint32_t)(svcGetSystemTick() * 1000000ull / SYSCLOCK_ARM11);
#else
    return 0;
#endif
}
