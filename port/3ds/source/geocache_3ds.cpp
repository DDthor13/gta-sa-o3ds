// Background geometry cache writer and runtime model registry:
// - captures eligible map models once onto the SD geometry cache
// - performs all SD card I/O off the main thread without blocking

#include "geocache_3ds.h"

#include "geocache.h"
#include "suspend_3ds.h"
#include "texcache.h"

#include <errno.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __3DS__
#include <3ds.h>

#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "render_3ds.h"
#include "stream_counters_3ds.h"
#include "threads_3ds.h"
#endif

#undef fopen
#undef mkdir

namespace {

const int MAX_ARCHIVES = 8;
const int MAX_MODELS = 20000;
const uint32_t SCAN_CHUNK = 2048;
const uint32_t SCAN_FALLBACK_CHUNK = 64;
const size_t WORKER_STACK_BYTES = 32 * 1024;
const int WORKER_PRIORITY = 0x34;
const uint64_t PROGRESS_INTERVAL_MS = 5000;
const uint32_t READ_CHUNK_BYTES = 64u * 1024u;
#ifdef __3DS__
const int AUDIO_WRITE_YIELD_MAX_WAITS = 20;
const s64 AUDIO_WRITE_YIELD_STEP_NS = 2000000LL;
const int AUDIO_READ_YIELD_MAX_WAITS = 30;
const s64 AUDIO_READ_YIELD_STEP_NS = 1000000LL;
#endif
#ifdef __3DS__
const uint32_t MAX_REMAP_SECTORS = GTASA_3DS_STREAMING_BUFFER_SECTORS / 2;
#else
const uint32_t MAX_REMAP_SECTORS = 768;
#endif

const char DATA_DIR[] = "sdmc:/3ds/gtasa";
const char CACHE_DIR[] = "sdmc:/3ds/gtasa/cache";
const char CACHE_PATH[] = "sdmc:/3ds/gtasa/cache/geometry.cache";

enum ModelState {
    MODEL_NONE = 0,
    MODEL_ELIGIBLE = 1,
    MODEL_EXCLUDED = 2,
    MODEL_CACHED = 3,
    MODEL_QUEUED = 4,
    MODEL_DROPPED = 5,
};

struct RegisteredArchive {
    bool valid;
    char path[64];
    uint8_t *directory;
    uint32_t directoryBytes;
    int section;
};

// Compact 32-byte model record aligned to one ARM11 cache line.
struct ModelEntry {
    uint32_t dirEntryIndex;
    uint32_t origSector;
    uint32_t nativeSector;
    uint32_t nativeBytes;
    uint32_t nativeCrc;
    uint32_t cachedChargeBytes;
    uint32_t requestUs;
    uint16_t origSectors;
    uint8_t imgIndex;
    uint8_t stateFlags;
};

typedef char ModelEntrySizeCheck[sizeof(ModelEntry) == 32 ? 1 : -1] __attribute__((unused));

const uint8_t MODEL_STATE_MASK = 0x7fu;
const uint8_t MODEL_FLAG_REMAPPED = 0x80u;

uint8_t ModelStateOf(const ModelEntry &entry)
{
    return (uint8_t)(entry.stateFlags & MODEL_STATE_MASK);
}

bool ModelRemappedOf(const ModelEntry &entry)
{
    return (entry.stateFlags & MODEL_FLAG_REMAPPED) != 0u;
}

void SetModelState(ModelEntry &entry, uint8_t state)
{
    entry.stateFlags = (uint8_t)((entry.stateFlags & MODEL_FLAG_REMAPPED) | (state & MODEL_STATE_MASK));
}

void SetModelRemapped(ModelEntry &entry, bool remapped)
{
    entry.stateFlags =
        remapped ? (uint8_t)(entry.stateFlags | MODEL_FLAG_REMAPPED) : (uint8_t)(entry.stateFlags & MODEL_STATE_MASK);
}

uint32_t NativeSectorsOf(const ModelEntry &entry)
{
    return entry.nativeBytes ? (entry.nativeBytes + TexCache::SECTOR_BYTES - 1u) / TexCache::SECTOR_BYTES : 0u;
}

RegisteredArchive archives[MAX_ARCHIVES];
ModelEntry models[MAX_MODELS];

bool DirectoryEntryName(int imgIndex, uint32_t dirEntryIndex, char outName[24])
{
    if (imgIndex < 0 || imgIndex >= MAX_ARCHIVES || !archives[imgIndex].directory)
        return false;
    uint64_t offset = 8ull + (uint64_t)dirEntryIndex * 32ull;
    if (offset + 32ull > archives[imgIndex].directoryBytes)
        return false;
    memcpy(outName, archives[imgIndex].directory + offset + 8, 24);
    outName[23] = '\0';
    return true;
}

GeoCache::Cache geoCache;
FILE *cacheFile;
FILE *readFile;
bool sharedFileHandle;
bool cacheInit;
bool initialized;
volatile bool cacheReady;
bool cacheRebuilt;
uint32_t startupAppendSector;
volatile uint32_t publishedSector;
int geoCacheImageIndex = -1;

uint8_t *ringStorage;
PortGeoCacheWriteRing writeRing;
TexCache::Buffer scratchBuffer;
uint8_t *scratchBase;
bool scratchInUse;
bool capturePaused;

bool workerBusy;
bool suspendRequested;
volatile bool stopRequested;
volatile bool writeFailed;

uint32_t writtenCount;
uint32_t alreadyCachedCount;
uint32_t excludedCount;
uint32_t droppedCount;
uint32_t failedCount;
uint32_t fallbackCount;
uint64_t writtenBytes;

uint32_t loadedCachedCount;
uint64_t loadCachedUsTotal;
uint64_t loadedCachedHeapBytes;
uint64_t loadedCachedBlockBytes;
uint64_t reqConvCachedUsTotal;
uint32_t reqConvCachedCount;

uint32_t loadedUncachedCount;
uint64_t loadUncachedUsTotal;
uint64_t reqConvUncachedUsTotal;
uint32_t reqConvUncachedCount;

uint64_t mainUsTotal;
uint32_t mainUsMaxFrame;
uint32_t framesWithWork;
bool hasActiveFrame;
uint32_t activeFrameSerial;
uint32_t activeFrameUs;
uint64_t lastProgressMs;

#ifdef __3DS__
LightLock queueLock;
LightLock cacheFileLock;
LightLock readFileLock;
LightLock workerGate;
CondVar queueSignal;
CondVar idleSignal;
bool syncReady;
Thread workerThread;
Handle workerHandle;
bool workerStackReserved;
PortWorkerStackWatermark workerWatermark;

void EnsureSync()
{
    if (syncReady)
        return;
    LightLock_Init(&queueLock);
    LightLock_Init(&cacheFileLock);
    LightLock_Init(&readFileLock);
    LightLock_Init(&workerGate);
    CondVar_Init(&queueSignal);
    CondVar_Init(&idleSignal);
    syncReady = true;
}

void WorkerMain(void *)
{
    // Wait until the creator stores workerHandle before this thread can exit.
    LightLock_Lock(&workerGate);
    LightLock_Unlock(&workerGate);
    LightLock_Lock(&queueLock);
    for (;;) {
        while (writeRing.Count() == 0 && !__atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE))
            CondVar_Wait(&queueSignal, &queueLock);
        bool stopping = __atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE);
        bool failed = __atomic_load_n(&writeFailed, __ATOMIC_ACQUIRE);
        if (stopping && (writeRing.Count() == 0 || suspendRequested || failed))
            break;
        while (suspendRequested && !__atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE))
            CondVar_Wait(&queueSignal, &queueLock);
        stopping = __atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE);
        failed = __atomic_load_n(&writeFailed, __ATOMIC_ACQUIRE);
        if (stopping && (writeRing.Count() == 0 || suspendRequested || failed))
            break;
        if (writeRing.Count() == 0)
            continue;
        PortGeoCacheWriteEntry item;
        const uint8_t *payload = NULL;
        if (!writeRing.BeginConsume(&item, &payload))
            continue;
        if (__atomic_load_n(&writeFailed, __ATOMIC_ACQUIRE)) {
            writeRing.FinishConsume();
            continue;
        }
        workerBusy = true;
        LightLock_Unlock(&queueLock);

        // Defer non-urgent cache writes briefly while radio stream reads hold SDMC.
        for (int waits = 0; waits < AUDIO_WRITE_YIELD_MAX_WAITS && PortAudioStreamReading() &&
                            !__atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE) && !PortSuspendActive() &&
                            !PortSuspendExiting();
             waits++)
            svcSleepThread(AUDIO_WRITE_YIELD_STEP_NS);

        // Writer owns cacheFile exclusively unless read handle open fell back to sharing.
        if (sharedFileHandle)
            LightLock_Lock(&cacheFileLock);
        char nameBuf[24];
        nameBuf[0] = '\0';
        int status = GeoCache::REASON_OK;
        if (item.name[0]) {
            memcpy(nameBuf, item.name, sizeof(nameBuf));
            nameBuf[sizeof(nameBuf) - 1] = '\0';
        } else {
            TexCache::PackSlot existingSlot;
            status = GeoCache::ReadSlot(cacheFile, geoCache, item.section, item.dirEntryIndex, &existingSlot);
            if (status == GeoCache::REASON_OK) {
                memcpy(nameBuf, existingSlot.name, sizeof(nameBuf));
                nameBuf[sizeof(nameBuf) - 1] = '\0';
            }
        }
        if (status == GeoCache::REASON_OK) {
            status = GeoCache::AppendEntry(cacheFile, &geoCache, item.section, item.dirEntryIndex, nameBuf,
                                           item.sector, item.sectors, payload, item.length);
        }
        if (status == GeoCache::REASON_OK)
            __atomic_store_n(&publishedSector, (uint32_t)geoCache.appendSector, __ATOMIC_RELEASE);
        if (sharedFileHandle)
            LightLock_Unlock(&cacheFileLock);

        LightLock_Lock(&queueLock);
        writeRing.FinishConsume();
        workerBusy = false;
        if (status == GeoCache::REASON_OK) {
            writtenCount++;
            writtenBytes += item.length;
        } else {
            failedCount++;
            __atomic_store_n(&writeFailed, true, __ATOMIC_RELEASE);
        }
        CondVar_Broadcast(&idleSignal);
    }
    LightLock_Unlock(&queueLock);
    PortMemoryWorkerStackLeave(&workerWatermark);
}
#endif

bool EnsureDirectory(const char *path)
{
    return mkdir(path, 0755) == 0 || errno == EEXIST;
}

void FreeRegisteredArchives()
{
    for (int i = 0; i < MAX_ARCHIVES; i++) {
        free(archives[i].directory);
        archives[i].directory = NULL;
        archives[i].directoryBytes = 0;
    }
}

void ReleaseBuffers()
{
    writeRing.Init(NULL, 0u);
    free(ringStorage);
    ringStorage = NULL;
    scratchBuffer.Release();
    scratchBase = NULL;
    scratchInUse = false;
}

bool AllocateBuffers()
{
    ReleaseBuffers();
    ringStorage = (uint8_t *)malloc(PORT_GEOCACHE_RING_BYTES);
    if (!ringStorage)
        return false;
    if (!scratchBuffer.Reserve(PORT_GEOCACHE_SCRATCH_BYTES)) {
        free(ringStorage);
        ringStorage = NULL;
        return false;
    }
    scratchBase = scratchBuffer.Data();
    scratchInUse = false;
    writeRing.Init(ringStorage, PORT_GEOCACHE_RING_BYTES);
    return true;
}

void ResetQueueAndStats()
{
    writeRing.Reset();
    workerBusy = false;
    suspendRequested = false;
    __atomic_store_n(&stopRequested, false, __ATOMIC_RELEASE);
    __atomic_store_n(&writeFailed, false, __ATOMIC_RELEASE);
    startupAppendSector = 0;
    __atomic_store_n(&publishedSector, 0u, __ATOMIC_RELEASE);
    geoCacheImageIndex = -1;
    writtenCount = 0;
    alreadyCachedCount = 0;
    excludedCount = 0;
    droppedCount = 0;
    failedCount = 0;
    fallbackCount = 0;
    writtenBytes = 0;
    loadedCachedCount = 0;
    loadCachedUsTotal = 0;
    loadedCachedHeapBytes = 0;
    loadedCachedBlockBytes = 0;
    reqConvCachedUsTotal = 0;
    reqConvCachedCount = 0;
    loadedUncachedCount = 0;
    loadUncachedUsTotal = 0;
    reqConvUncachedUsTotal = 0;
    reqConvUncachedCount = 0;
    mainUsTotal = 0;
    mainUsMaxFrame = 0;
    framesWithWork = 0;
    hasActiveFrame = false;
    activeFrameSerial = 0;
    activeFrameUs = 0;
    lastProgressMs = 0;
}

bool SlotRangeValid(const TexCache::PackSlot &slot)
{
    return slot.nativeSector >= geoCache.header.dataSector &&
           (uint64_t)slot.nativeSector + slot.nativeSectors <= startupAppendSector;
}

bool SlotRemappable(const TexCache::PackSlot &slot)
{
    return slot.nativeSectors > 0 && slot.nativeSectors <= MAX_REMAP_SECTORS &&
           slot.nativeBytes >= GeoCache::ENTRY_HEADER_BYTES &&
           slot.nativeBytes <= (uint64_t)slot.nativeSectors * TexCache::SECTOR_BYTES;
}

void RecordScannedSlot(int m, const TexCache::PackSlot &slot)
{
    if (!SlotRangeValid(slot))
        return;
    if (!SlotRemappable(slot)) {
        SetModelState(models[m], MODEL_EXCLUDED);
        excludedCount++;
        return;
    }
    SetModelState(models[m], MODEL_CACHED);
    models[m].nativeSector = slot.nativeSector;
    models[m].nativeBytes = slot.nativeBytes;
    models[m].nativeCrc = slot.nativeCrc;
    alreadyCachedCount++;
}

void ScanCachedSlots()
{
    uint32_t totalSlots = geoCache.header.slotCount;
    if (totalSlots == 0)
        return;
    int *slotToModel = (int *)malloc((size_t)totalSlots * sizeof(int));
    if (slotToModel) {
        for (uint32_t i = 0; i < totalSlots; i++)
            slotToModel[i] = -1;
        for (int m = 0; m < MAX_MODELS; m++) {
            if (ModelStateOf(models[m]) != MODEL_ELIGIBLE)
                continue;
            int sec = archives[models[m].imgIndex].section;
            if (sec < 0 || (uint32_t)sec >= geoCache.sectionCount)
                continue;
            const TexCache::PackSection &section = geoCache.sections[sec];
            if (models[m].dirEntryIndex >= section.slotCount)
                continue;
            uint32_t globalSlot = section.firstSlot + models[m].dirEntryIndex;
            if (globalSlot < totalSlots)
                slotToModel[globalSlot] = m;
        }
        uint32_t maxSectionSlots = 0;
        for (uint32_t s = 0; s < geoCache.sectionCount; s++) {
            if (geoCache.sections[s].slotCount > maxSectionSlots)
                maxSectionSlots = geoCache.sections[s].slotCount;
        }
        uint32_t wantChunk = maxSectionSlots < SCAN_CHUNK ? maxSectionSlots : SCAN_CHUNK;
        TexCache::PackSlot *heapSlots = NULL;
        int *heapStatuses = NULL;
        if (wantChunk > SCAN_FALLBACK_CHUNK) {
            heapSlots = (TexCache::PackSlot *)malloc((size_t)wantChunk * sizeof(TexCache::PackSlot));
            heapStatuses = (int *)malloc((size_t)wantChunk * sizeof(int));
            if (!heapSlots || !heapStatuses) {
                free(heapSlots);
                free(heapStatuses);
                heapSlots = NULL;
                heapStatuses = NULL;
            }
        }
        TexCache::PackSlot fallbackSlots[SCAN_FALLBACK_CHUNK];
        int fallbackStatuses[SCAN_FALLBACK_CHUNK];
        TexCache::PackSlot *packSlots = heapSlots ? heapSlots : fallbackSlots;
        int *statuses = heapStatuses ? heapStatuses : fallbackStatuses;
        uint32_t chunkSize = heapSlots ? wantChunk : SCAN_FALLBACK_CHUNK;
        for (uint32_t s = 0; s < geoCache.sectionCount; s++) {
            const TexCache::PackSection &section = geoCache.sections[s];
            for (uint32_t first = 0; first < section.slotCount; first += chunkSize) {
                uint32_t n = section.slotCount - first < chunkSize ? section.slotCount - first : chunkSize;
                if (GeoCache::ReadSlots(cacheFile, geoCache, (int)s, first, n, packSlots, statuses) !=
                    GeoCache::REASON_OK)
                    break;
                for (uint32_t k = 0; k < n; k++) {
                    uint32_t globalSlot = section.firstSlot + first + k;
                    if (globalSlot >= totalSlots)
                        continue;
                    int m = slotToModel[globalSlot];
                    if (m < 0 || statuses[k] != GeoCache::REASON_OK)
                        continue;
                    char nameBuf[24];
                    if (DirectoryEntryName(models[m].imgIndex, models[m].dirEntryIndex, nameBuf) &&
                        GeoCache::CheckSlot(packSlots[k], nameBuf, models[m].origSector, models[m].origSectors) ==
                            GeoCache::REASON_OK)
                        RecordScannedSlot(m, packSlots[k]);
                }
            }
        }
        free(heapSlots);
        free(heapStatuses);
        free(slotToModel);
        return;
    }

    for (int m = 0; m < MAX_MODELS; m++) {
        if (ModelStateOf(models[m]) != MODEL_ELIGIBLE)
            continue;
        int sec = archives[models[m].imgIndex].section;
        if (sec < 0)
            continue;
        char nameBuf[24];
        TexCache::PackSlot slot;
        if (DirectoryEntryName(models[m].imgIndex, models[m].dirEntryIndex, nameBuf) &&
            GeoCache::ReadSlot(cacheFile, geoCache, sec, models[m].dirEntryIndex, &slot) == GeoCache::REASON_OK &&
            GeoCache::CheckSlot(slot, nameBuf, models[m].origSector, models[m].origSectors) == GeoCache::REASON_OK)
            RecordScannedSlot(m, slot);
    }
}

}  // namespace

const char *PortGeoCachePath()
{
    return CACHE_PATH;
}

void PortGeoCacheRegisterArchive(const char *path, int imgIndex, const void *directory, uint32_t directoryBytes)
{
    if (!path || imgIndex < 0 || imgIndex >= MAX_ARCHIVES || !directory || directoryBytes < 8)
        return;
    RegisteredArchive &rec = archives[imgIndex];
    free(rec.directory);
    rec.directory = (uint8_t *)malloc(directoryBytes);
    if (!rec.directory) {
        rec.valid = false;
        rec.directoryBytes = 0;
        rec.section = -1;
        return;
    }
    memcpy(rec.directory, directory, directoryBytes);
    TexCache::NormalizePath(path, rec.path, sizeof(rec.path));
    rec.directoryBytes = directoryBytes;
    rec.valid = true;
    rec.section = -1;
}

void PortGeoCacheRegisterModel(int modelIndex, int imgIndex, uint32_t dirEntryIndex, const char *name,
                               uint32_t sector, uint32_t sectors)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS || imgIndex < 0 || imgIndex >= MAX_ARCHIVES || !name || !name[0] ||
        sectors > 0xffffu)
        return;
    ModelEntry &entry = models[modelIndex];
    if (ModelStateOf(entry) != MODEL_NONE)
        return;
    entry.dirEntryIndex = dirEntryIndex;
    entry.origSector = sector;
    entry.nativeSector = 0;
    entry.nativeBytes = 0;
    entry.nativeCrc = 0;
    entry.cachedChargeBytes = 0;
    entry.requestUs = 0;
    entry.origSectors = (uint16_t)sectors;
    entry.imgIndex = (uint8_t)imgIndex;
    entry.stateFlags = MODEL_ELIGIBLE;
}

void PortGeoCacheDirectoriesLoaded()
{
    if (!cacheInit) {
        GeoCache::Init(&geoCache);
        cacheInit = true;
    }
    ResetQueueAndStats();
    __atomic_store_n(&cacheReady, false, __ATOMIC_RELEASE);
    cacheRebuilt = false;

    GeoCache::Archive archiveList[MAX_ARCHIVES];
    uint32_t archiveCount = 0;
    for (int i = 0; i < MAX_ARCHIVES; i++) {
        if (!archives[i].valid || !archives[i].directory)
            continue;
        archives[i].section = (int)archiveCount;
        archiveList[archiveCount].path = archives[i].path;
        archiveList[archiveCount].directory = archives[i].directory;
        archiveList[archiveCount].directoryBytes = archives[i].directoryBytes;
        archiveCount++;
    }
    if (archiveCount == 0) {
        FreeRegisteredArchives();
        return;
    }
    if (!EnsureDirectory(DATA_DIR) || !EnsureDirectory(CACHE_DIR)) {
#ifdef __3DS__
        PortDiagFailure("mkdir geometry cache", CACHE_DIR, errno);
#endif
        FreeRegisteredArchives();
        initialized = true;
        return;
    }

    int status = GeoCache::OpenOrCreate(CACHE_PATH, archiveList, archiveCount, TexCache::GENERATOR_CONSOLE, &geoCache,
                                        &cacheFile, &cacheRebuilt);
    initialized = true;
    if (status != GeoCache::REASON_OK) {
        FreeRegisteredArchives();
#ifdef __3DS__
        PortDiagFailure("open geometry cache", CACHE_PATH, status);
#endif
        cacheFile = NULL;
        GeoCache::Release(&geoCache);
        return;
    }

    // Publish valid initial payload sectors before starting concurrent appends.
    startupAppendSector = cacheRebuilt ? geoCache.header.dataSector : (uint32_t)geoCache.appendSector;
    __atomic_store_n(&publishedSector, startupAppendSector, __ATOMIC_RELEASE);
    if (!cacheRebuilt)
        ScanCachedSlots();
    FreeRegisteredArchives();

    if (!AllocateBuffers()) {
#ifdef __3DS__
        PortDiagFailure("geometry cache buffers", CACHE_PATH, ENOMEM);
#endif
        fclose(cacheFile);
        cacheFile = NULL;
        GeoCache::Release(&geoCache);
        return;
    }

    // Open a dedicated unbuffered read handle so streaming reads never wait on the writer.
    readFile = fopen(CACHE_PATH, "rb");
    if (readFile) {
        setvbuf(readFile, NULL, _IONBF, 0);
        sharedFileHandle = false;
    } else {
        sharedFileHandle = true;
#ifdef __3DS__
        PortDiagEvent("geometry cache", "shared handle fallback");
#endif
    }

#ifdef __3DS__
    EnsureSync();
    if (!PortMemoryWorkerStackAlloc(WORKER_STACK_BYTES)) {
        PortDiagFailure("geometry cache stack", CACHE_PATH, ENOMEM);
        ReleaseBuffers();
        if (readFile) {
            fclose(readFile);
            readFile = NULL;
        }
        sharedFileHandle = false;
        fclose(cacheFile);
        cacheFile = NULL;
        GeoCache::Release(&geoCache);
        return;
    }
    workerStackReserved = true;
    int readerCore = PortThreadCore(PORT_THREAD_READER);
    int core = (readerCore == 1 || readerCore == 2) ? readerCore : -2;
    LightLock_Lock(&workerGate);
    PortMemoryWorkerStackPrepare(&workerWatermark, WORKER_STACK_BYTES);
    workerThread = threadCreate(WorkerMain, NULL, WORKER_STACK_BYTES, WORKER_PRIORITY, core, false);
    if (!workerThread && core == 1) {
        PortMemoryWorkerStackPrepare(&workerWatermark, WORKER_STACK_BYTES);
        workerThread = threadCreate(WorkerMain, NULL, WORKER_STACK_BYTES, WORKER_PRIORITY, 2, false);
    }
    if (!workerThread && core != -2) {
        PortMemoryWorkerStackPrepare(&workerWatermark, WORKER_STACK_BYTES);
        workerThread = threadCreate(WorkerMain, NULL, WORKER_STACK_BYTES, WORKER_PRIORITY, -2, false);
    }
    workerHandle = workerThread ? threadGetHandle(workerThread) : 0;
    LightLock_Unlock(&workerGate);
    if (!workerThread) {
        PortMemoryWorkerStackCancel(&workerWatermark);
        PortMemoryWorkerStackFree(WORKER_STACK_BYTES);
        workerStackReserved = false;
        PortDiagFailure("geometry cache thread", CACHE_PATH, -1);
        ReleaseBuffers();
        if (readFile) {
            fclose(readFile);
            readFile = NULL;
        }
        sharedFileHandle = false;
        fclose(cacheFile);
        cacheFile = NULL;
        GeoCache::Release(&geoCache);
        return;
    }
    char detail[160];
    snprintf(detail, sizeof(detail), "opened rebuilt=%u sections=%u slots=%u alreadyCached=%u",
             cacheRebuilt ? 1u : 0u, (unsigned)geoCache.sectionCount, (unsigned)geoCache.header.slotCount,
             alreadyCachedCount);
    PortDiagEvent("geometry cache", detail);
#endif
    PortCdStreamRegisterDelegate(CACHE_PATH, PortGeoCacheReadSectors);
    __atomic_store_n(&cacheReady, true, __ATOMIC_RELEASE);
}

void PortGeoCacheExcludeModel(int modelIndex)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    ModelEntry &entry = models[modelIndex];
    uint8_t state = ModelStateOf(entry);
    if (state == MODEL_ELIGIBLE)
        excludedCount++;
    if (state == MODEL_NONE || state == MODEL_ELIGIBLE)
        SetModelState(entry, MODEL_EXCLUDED);
}

void PortGeoCacheSetCapturePaused(bool paused)
{
    capturePaused = paused;
}

bool PortGeoCacheIsCapturePaused()
{
    return capturePaused;
}

bool PortGeoCacheShouldCapture(int modelIndex)
{
    if (!PortGeoCacheCaptureAllowed(initialized, __atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE), capturePaused,
                                    __atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE),
                                    __atomic_load_n(&writeFailed, __ATOMIC_ACQUIRE)))
        return false;
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return false;
    return ModelStateOf(models[modelIndex]) == MODEL_ELIGIBLE;
}

TexCache::Buffer *PortGeoCacheAllocBuffer()
{
    if (!scratchInUse) {
        if (!scratchBuffer.Data() && __atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE)) {
            if (scratchBuffer.Reserve(PORT_GEOCACHE_SCRATCH_BYTES))
                scratchBase = scratchBuffer.Data();
        }
        if (scratchBuffer.Data()) {
            scratchBuffer.Clear();
            scratchInUse = true;
            return &scratchBuffer;
        }
    }
    void *mem = malloc(sizeof(TexCache::Buffer));
    if (!mem)
        return NULL;
    return new (mem) TexCache::Buffer();
}

void PortGeoCacheFreeBuffer(TexCache::Buffer *buffer)
{
    if (!buffer)
        return;
    if (buffer == &scratchBuffer) {
        // Release oversized growth immediately so a huge model cannot pin high heap space.
        if (scratchBuffer.Size() > PORT_GEOCACHE_SCRATCH_BYTES || scratchBuffer.Data() != scratchBase) {
            scratchBuffer.Release();
            if (__atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE) &&
                scratchBuffer.Reserve(PORT_GEOCACHE_SCRATCH_BYTES))
                scratchBase = scratchBuffer.Data();
            else
                scratchBase = NULL;
        } else {
            scratchBuffer.Clear();
        }
        scratchInUse = false;
        return;
    }
    buffer->~Buffer();
    free(buffer);
}

void PortGeoCacheEnqueue(int modelIndex, TexCache::Buffer *buffer)
{
    if (!buffer)
        return;
    if (!PortGeoCacheCaptureAllowed(initialized, __atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE), capturePaused,
                                    __atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE),
                                    __atomic_load_n(&writeFailed, __ATOMIC_ACQUIRE)) ||
        modelIndex < 0 || modelIndex >= MAX_MODELS || ModelStateOf(models[modelIndex]) != MODEL_ELIGIBLE ||
        buffer->Size() == 0) {
        PortGeoCacheFreeBuffer(buffer);
        return;
    }
    uint32_t entrySectors = (uint32_t)((buffer->Size() + TexCache::SECTOR_BYTES - 1) / TexCache::SECTOR_BYTES);
    if (entrySectors > MAX_REMAP_SECTORS) {
        PortGeoCacheExcludeModel(modelIndex);
        PortGeoCacheFreeBuffer(buffer);
        return;
    }
    const ModelEntry &entry = models[modelIndex];
    int section = archives[entry.imgIndex].section;
    if (section < 0 || (uint32_t)section >= geoCache.sectionCount) {
        PortGeoCacheFreeBuffer(buffer);
        return;
    }
    if (buffer->Size() > PORT_GEOCACHE_RING_BYTES) {
        SetModelState(models[modelIndex], MODEL_DROPPED);
        droppedCount++;
        PortGeoCacheFreeBuffer(buffer);
        return;
    }

#ifdef __3DS__
    LightLock_Lock(&queueLock);
    bool pushed = false;
    if (!__atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE) && !__atomic_load_n(&writeFailed, __ATOMIC_ACQUIRE) &&
        !suspendRequested) {
        PortGeoCacheWriteEntry meta;
        meta.offset = 0u;
        meta.length = 0u;
        meta.modelIndex = modelIndex;
        meta.section = section;
        meta.dirEntryIndex = entry.dirEntryIndex;
        memset(meta.name, 0, sizeof(meta.name));
        meta.sector = entry.origSector;
        meta.sectors = entry.origSectors;
        pushed = writeRing.Push(meta, buffer->Data(), (uint32_t)buffer->Size());
    }
    if (!pushed) {
        LightLock_Unlock(&queueLock);
        SetModelState(models[modelIndex], MODEL_DROPPED);
        droppedCount++;
        PortGeoCacheFreeBuffer(buffer);
        return;
    }
    SetModelState(models[modelIndex], MODEL_QUEUED);
    CondVar_Signal(&queueSignal);
    LightLock_Unlock(&queueLock);
    PortGeoCacheFreeBuffer(buffer);
#else
    uint32_t entryBytes = (uint32_t)buffer->Size();
    TexCache::PackSlot existingSlot;
    int status = GeoCache::ReadSlot(cacheFile, geoCache, section, entry.dirEntryIndex, &existingSlot);
    if (status == GeoCache::REASON_OK) {
        char nameBuf[24];
        memcpy(nameBuf, existingSlot.name, sizeof(nameBuf));
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        status = GeoCache::AppendEntry(cacheFile, &geoCache, section, entry.dirEntryIndex, nameBuf, entry.origSector,
                                       entry.origSectors, buffer->Data(), entryBytes);
    }
    PortGeoCacheFreeBuffer(buffer);
    if (status == GeoCache::REASON_OK) {
        __atomic_store_n(&publishedSector, (uint32_t)geoCache.appendSector, __ATOMIC_RELEASE);
        SetModelState(models[modelIndex], MODEL_CACHED);
        writtenCount++;
        writtenBytes += entryBytes;
    } else {
        SetModelState(models[modelIndex], MODEL_DROPPED);
        failedCount++;
        __atomic_store_n(&writeFailed, true, __ATOMIC_RELEASE);
    }
#endif
}

uint32_t PortGeoCacheCachedCount()
{
    return __atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE) ? alreadyCachedCount : 0u;
}

void PortGeoCacheSetImageIndex(int imageIndex)
{
    geoCacheImageIndex = imageIndex;
}

int PortGeoCacheImageIndex()
{
    return geoCacheImageIndex;
}

bool PortGeoCacheGetRemap(int modelIndex, uint32_t *outSector, uint32_t *outSectors)
{
    if (!__atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE) || modelIndex < 0 || modelIndex >= MAX_MODELS)
        return false;
    const ModelEntry &entry = models[modelIndex];
    uint32_t nativeSectors = NativeSectorsOf(entry);
    if (ModelStateOf(entry) != MODEL_CACHED || nativeSectors == 0 || nativeSectors > MAX_REMAP_SECTORS)
        return false;
    if (outSector)
        *outSector = entry.nativeSector;
    if (outSectors)
        *outSectors = nativeSectors;
    return true;
}

void PortGeoCacheMarkRemapped(int modelIndex)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    SetModelRemapped(models[modelIndex], true);
}

bool PortGeoCacheIsRemapped(int modelIndex)
{
    if (!__atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE) || modelIndex < 0 || modelIndex >= MAX_MODELS)
        return false;
    const ModelEntry &entry = models[modelIndex];
    return ModelStateOf(entry) == MODEL_CACHED && ModelRemappedOf(entry);
}

bool PortGeoCacheGetEntryMeta(int modelIndex, uint32_t *outBytes, uint32_t *outCrc)
{
    if (!PortGeoCacheIsRemapped(modelIndex))
        return false;
    const ModelEntry &entry = models[modelIndex];
    if (outBytes)
        *outBytes = entry.nativeBytes;
    if (outCrc)
        *outCrc = entry.nativeCrc;
    return true;
}

bool PortGeoCacheReadSectors(uint32_t sector, void *buffer, uint32_t bytes)
{
    if (!buffer || bytes == 0 || (bytes % TexCache::SECTOR_BYTES) != 0)
        return false;
    uint32_t sectors = bytes / TexCache::SECTOR_BYTES;
    if (!__atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE))
        return false;
    uint32_t limitSector = __atomic_load_n(&publishedSector, __ATOMIC_ACQUIRE);
    if ((uint64_t)sector < geoCache.header.dataSector || (uint64_t)sector + sectors > limitSector)
        return false;
    uint64_t byteOffset = (uint64_t)sector * TexCache::SECTOR_BYTES;
    if (byteOffset > 0x7fffffffULL)
        return false;
#ifdef __3DS__
    LightLock *fileLock = sharedFileHandle ? &cacheFileLock : &readFileLock;
    if (syncReady)
        LightLock_Lock(fileLock);
#endif
    FILE *target = sharedFileHandle ? cacheFile : readFile;
    bool ok = false;
    if (target && __atomic_load_n(&cacheReady, __ATOMIC_ACQUIRE)) {
        clearerr(target);
        if (fseek(target, (long)byteOffset, SEEK_SET) == 0) {
            uint32_t total = 0;
            while (total < bytes) {
                uint32_t remaining = bytes - total;
                uint32_t chunk = remaining > READ_CHUNK_BYTES ? READ_CHUNK_BYTES : remaining;
                size_t got = fread((char *)buffer + total, 1, chunk, target);
                if (!got)
                    break;
                total += (uint32_t)got;
#ifdef __3DS__
                if (total < bytes && PortAudioStreamReading()) {
                    // Yield briefly between chunks so audio refills win the SD channel.
                    for (int waits = 0; waits < AUDIO_READ_YIELD_MAX_WAITS && PortAudioStreamReading(); waits++)
                        svcSleepThread(AUDIO_READ_YIELD_STEP_NS);
                }
#endif
            }
            if (total == bytes)
                ok = true;
            else
                clearerr(target);
        } else {
            clearerr(target);
        }
    }
#ifdef __3DS__
    if (syncReady)
        LightLock_Unlock(fileLock);
#endif
    return ok;
}

void PortGeoCacheSetLoadedCharge(int modelIndex, uint32_t chargeBytes)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    models[modelIndex].cachedChargeBytes = chargeBytes;
}

uint32_t PortGeoCacheTakeLoadedCharge(int modelIndex)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return 0;
    uint32_t charge = models[modelIndex].cachedChargeBytes;
    models[modelIndex].cachedChargeBytes = 0;
    return charge;
}

bool PortGeoCacheFallback(int modelIndex, int *outImgIndex, uint32_t *outSector, uint32_t *outSectors)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return false;
    ModelEntry &entry = models[modelIndex];
    if (!ModelRemappedOf(entry))
        return false;
    if (outImgIndex)
        *outImgIndex = entry.imgIndex;
    if (outSector)
        *outSector = entry.origSector;
    if (outSectors)
        *outSectors = entry.origSectors;
    entry.stateFlags = MODEL_EXCLUDED;
    entry.cachedChargeBytes = 0;
    entry.requestUs = 0;
    fallbackCount++;
    excludedCount++;
#ifdef __3DS__
    char detail[64];
    snprintf(detail, sizeof(detail), "fallback model=%d", modelIndex);
    PortDiagEvent("geometry cache", detail);
#endif
    return entry.origSectors > 0;
}

void PortGeoCacheNoteRequest(int modelIndex)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    if (models[modelIndex].requestUs != 0)
        return;
#ifdef __3DS__
    uint32_t now = PortStreamUs();
    models[modelIndex].requestUs = now ? now : 1u;
#else
    models[modelIndex].requestUs = 1u;
#endif
}

void PortGeoCacheNoteRemoved(int modelIndex)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    models[modelIndex].requestUs = 0;
}

#if defined(__3DS__) && defined(GTASA_3DS_RUN_REPORTS)
void ReportStats(bool periodic)
{
    uint32_t written = writtenCount;
    uint32_t failed = failedCount;
    uint64_t bytes = writtenBytes;
    if (periodic && syncReady) {
        LightLock_Lock(&queueLock);
        written = writtenCount;
        failed = failedCount;
        bytes = writtenBytes;
        LightLock_Unlock(&queueLock);
    }
    uint32_t maxFrame = mainUsMaxFrame;
    if (hasActiveFrame && activeFrameUs > maxFrame)
        maxFrame = activeFrameUs;
    uint32_t frames = framesWithWork + (hasActiveFrame ? 1u : 0u);
    uint32_t meanFrame = frames ? (uint32_t)(mainUsTotal / frames) : 0u;
    char detail[256];
    snprintf(detail, sizeof(detail),
             "written=%u alreadyCached=%u excluded=%u dropped=%u failed=%u fallbacks=%u bytes=%llu "
             "mainUsTotal=%llu mainUsMaxFrame=%u mainUsMeanFrame=%u framesWithWork=%u",
             written, alreadyCachedCount, excludedCount, droppedCount, failed, fallbackCount,
             (unsigned long long)bytes, (unsigned long long)mainUsTotal, maxFrame, meanFrame, frames);
    if (periodic)
        PortDiagReport("geometry cache", detail);
    else
        PortDiagEvent("geometry cache", detail);
    if (!periodic || loadedCachedCount > 0 || loadedUncachedCount > 0 || fallbackCount > 0) {
        char loadDetail[256];
        snprintf(loadDetail, sizeof(loadDetail),
                 "cached=%u loadUs=%llu heapB=%llu blockB=%llu reqConvUs=%llu reqConvN=%u "
                 "uncached=%u uLoadUs=%llu uReqConvUs=%llu uReqConvN=%u",
                 loadedCachedCount, (unsigned long long)loadCachedUsTotal,
                 (unsigned long long)loadedCachedHeapBytes, (unsigned long long)loadedCachedBlockBytes,
                 (unsigned long long)reqConvCachedUsTotal, reqConvCachedCount, loadedUncachedCount,
                 (unsigned long long)loadUncachedUsTotal, (unsigned long long)reqConvUncachedUsTotal,
                 reqConvUncachedCount);
        if (periodic)
            PortDiagReport("geometry cache load", loadDetail);
        else
            PortDiagEvent("geometry cache load", loadDetail);
    }
}
#endif

void MaybeReportStats()
{
#if defined(__3DS__) && defined(GTASA_3DS_RUN_REPORTS)
    if (!initialized)
        return;
    uint64_t now = osGetTime();
    if (!lastProgressMs || now - lastProgressMs >= PROGRESS_INTERVAL_MS) {
        lastProgressMs = now;
        ReportStats(true);
    }
#endif
}

void PortGeoCacheRecordUncachedAtomicLoad(int modelIndex, uint32_t loadUs)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    loadedUncachedCount++;
    loadUncachedUsTotal += loadUs;
    ModelEntry &entry = models[modelIndex];
    if (entry.requestUs > 0) {
#ifdef __3DS__
        uint32_t now = PortStreamUs();
        int32_t elapsed = (int32_t)(now - entry.requestUs);
        if (elapsed >= 0) {
            reqConvUncachedUsTotal += (uint32_t)elapsed;
            reqConvUncachedCount++;
        }
#endif
        entry.requestUs = 0;
    }
    MaybeReportStats();
}

void PortGeoCacheRecordCachedAtomicLoad(int modelIndex, uint32_t loadUs, uint32_t heapBytes, uint32_t blockBytes)
{
    if (modelIndex < 0 || modelIndex >= MAX_MODELS)
        return;
    loadedCachedCount++;
    loadCachedUsTotal += loadUs;
    loadedCachedHeapBytes += heapBytes;
    loadedCachedBlockBytes += blockBytes;
    ModelEntry &entry = models[modelIndex];
    if (entry.requestUs > 0) {
#ifdef __3DS__
        uint32_t now = PortStreamUs();
        int32_t elapsed = (int32_t)(now - entry.requestUs);
        if (elapsed >= 0) {
            reqConvCachedUsTotal += (uint32_t)elapsed;
            reqConvCachedCount++;
        }
#endif
        entry.requestUs = 0;
    }
    MaybeReportStats();
}

void PortGeoCacheRecordMainUs(uint32_t us)
{
    mainUsTotal += us;
#ifdef __3DS__
    uint32_t frame = PortRenderFrameSerial();
#else
    uint32_t frame = 0;
#endif
    if (hasActiveFrame && activeFrameSerial == frame) {
        activeFrameUs += us;
    } else {
        if (hasActiveFrame) {
            if (activeFrameUs > mainUsMaxFrame)
                mainUsMaxFrame = activeFrameUs;
            framesWithWork++;
        }
        hasActiveFrame = true;
        activeFrameSerial = frame;
        activeFrameUs = us;
    }
    MaybeReportStats();
}

void PortGeoCacheShutdown()
{
    FreeRegisteredArchives();
    if (!initialized) {
        ReleaseBuffers();
        capturePaused = false;
        memset(archives, 0, sizeof(archives));
        memset(models, 0, sizeof(models));
        return;
    }
    if (hasActiveFrame) {
        if (activeFrameUs > mainUsMaxFrame)
            mainUsMaxFrame = activeFrameUs;
        framesWithWork++;
        hasActiveFrame = false;
    }

#ifdef __3DS__
    if (workerThread) {
        LightLock_Lock(&queueLock);
        __atomic_store_n(&stopRequested, true, __ATOMIC_RELEASE);
        CondVar_Broadcast(&queueSignal);
        LightLock_Unlock(&queueLock);
        if (PortThreadFreeEnded(workerThread, workerHandle)) {
            workerThread = NULL;
            workerHandle = 0;
            if (workerStackReserved) {
                PortMemoryWorkerStackFree(WORKER_STACK_BYTES);
                workerStackReserved = false;
            }
        }
    }
#endif

    ReleaseBuffers();

    __atomic_store_n(&cacheReady, false, __ATOMIC_RELEASE);
#ifdef __3DS__
    if (syncReady)
        LightLock_Lock(&readFileLock);
#endif
    if (readFile) {
        fclose(readFile);
        readFile = NULL;
    }
#ifdef __3DS__
    if (syncReady)
        LightLock_Unlock(&readFileLock);
    if (syncReady)
        LightLock_Lock(&cacheFileLock);
#endif
    if (cacheFile) {
        fflush(cacheFile);
        fsync(fileno(cacheFile));
        fclose(cacheFile);
        cacheFile = NULL;
    }
#ifdef __3DS__
    if (syncReady)
        LightLock_Unlock(&cacheFileLock);
#endif
    sharedFileHandle = false;
    if (cacheInit)
        GeoCache::Release(&geoCache);

#if defined(__3DS__) && defined(GTASA_3DS_RUN_REPORTS)
    ReportStats(false);
#endif

    memset(archives, 0, sizeof(archives));
    memset(models, 0, sizeof(models));
    initialized = false;
    cacheRebuilt = false;
    capturePaused = false;
    ResetQueueAndStats();
}

// Quiesce the background geometry writer and flush the cache before suspend.
void PortGeoCacheSuspend()
{
#ifdef __3DS__
    if (!syncReady)
        return;
    LightLock_Lock(&queueLock);
    suspendRequested = true;
    CondVar_Broadcast(&queueSignal);
    const u64 startedMs = osGetTime();
    while (workerBusy) {
        u64 elapsedMs = osGetTime() - startedMs;
        if (elapsedMs >= 1000u)
            break;
        s64 remainingNs = (s64)((1000u - elapsedMs) * 1000000ULL);
        if (CondVar_WaitTimeout(&idleSignal, &queueLock, remainingNs) != 0)
            break;
    }
    const bool stillBusy = workerBusy;
    LightLock_Unlock(&queueLock);
    if (stillBusy)
        return;
    if (sharedFileHandle)
        LightLock_Lock(&cacheFileLock);
    if (cacheFile) {
        fflush(cacheFile);
        fsync(fileno(cacheFile));
    }
    if (sharedFileHandle)
        LightLock_Unlock(&cacheFileLock);
#endif
}

// Wake the geometry writer after resume, or stop it immediately on exit.
void PortGeoCacheResume()
{
#ifdef __3DS__
    if (!syncReady)
        return;
    LightLock_Lock(&queueLock);
    if (PortSuspendExiting()) {
        __atomic_store_n(&stopRequested, true, __ATOMIC_RELEASE);
        suspendRequested = true;
    } else {
        suspendRequested = false;
    }
    CondVar_Broadcast(&queueSignal);
    LightLock_Unlock(&queueLock);
#endif
}

namespace {

const int MAX_ALPHA_OVERRIDE_DEPTH = 4;

struct AlphaOverride {
    const void *geometry;
    uint32_t geometryFlags;
    const uint8_t *materialAlphas;
    int32_t materialCount;
};

AlphaOverride alphaOverrides[MAX_ALPHA_OVERRIDE_DEPTH];
int alphaOverrideDepth;

}  // namespace

void PortGeoCachePushAlphaOverride(const void *geometry, uint32_t geometryFlags, const uint8_t *materialAlphas,
                                   int32_t materialCount)
{
    if (!geometry || alphaOverrideDepth >= MAX_ALPHA_OVERRIDE_DEPTH) {
        if (alphaOverrideDepth < MAX_ALPHA_OVERRIDE_DEPTH)
            memset(&alphaOverrides[alphaOverrideDepth++], 0, sizeof(AlphaOverride));
        return;
    }
    AlphaOverride &slot = alphaOverrides[alphaOverrideDepth++];
    slot.geometry = geometry;
    slot.geometryFlags = geometryFlags;
    slot.materialAlphas = materialAlphas;
    slot.materialCount = materialCount > 0 ? materialCount : 0;
}

void PortGeoCachePopAlphaOverride()
{
    if (alphaOverrideDepth > 0)
        alphaOverrideDepth--;
}

bool PortGeoCacheHasAlphaOverride(const void *geometry)
{
    if (!geometry || alphaOverrideDepth <= 0)
        return false;
    return alphaOverrides[alphaOverrideDepth - 1].geometry == geometry;
}

uint32_t PortGeoCacheEffectiveGeometryFlags(const void *geometry, uint32_t currentFlags)
{
    if (PortGeoCacheHasAlphaOverride(geometry))
        return alphaOverrides[alphaOverrideDepth - 1].geometryFlags;
    return currentFlags;
}

uint8_t PortGeoCacheEffectiveMaterialAlpha(const void *geometry, int32_t materialIndex, uint8_t currentAlpha)
{
    if (!PortGeoCacheHasAlphaOverride(geometry))
        return currentAlpha;
    const AlphaOverride &slot = alphaOverrides[alphaOverrideDepth - 1];
    if (!slot.materialAlphas || materialIndex < 0 || materialIndex >= slot.materialCount)
        return currentAlpha;
    return slot.materialAlphas[materialIndex];
}
