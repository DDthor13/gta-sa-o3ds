#ifndef GTASA_3DS_GEOCACHE_3DS_H
#define GTASA_3DS_GEOCACHE_3DS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

const uint32_t PORT_GEOCACHE_RING_BYTES = 1u << 20;
const uint32_t PORT_GEOCACHE_SCRATCH_BYTES = 256u << 10;
const uint32_t PORT_GEOCACHE_QUEUE_CAPACITY = 256u;

struct PortGeoCacheWriteEntry {
    uint32_t offset;
    uint32_t length;
    int modelIndex;
    int section;
    uint32_t dirEntryIndex;
    char name[24];
    uint32_t sector;
    uint32_t sectors;
};

// Fixed-storage circular byte ring holding contiguous queued geometry cache payloads.
struct PortGeoCacheWriteRing {
    uint8_t *storage;
    uint32_t capacity;
    PortGeoCacheWriteEntry entries[PORT_GEOCACHE_QUEUE_CAPACITY];
    uint32_t head;
    uint32_t tail;
    uint32_t count;
    uint32_t writePos;
    uint32_t usedBytes;
    bool inFlight;

    void Init(uint8_t *buffer, uint32_t capacityBytes)
    {
        storage = buffer;
        capacity = buffer ? capacityBytes : 0u;
        Reset();
    }

    void Reset()
    {
        head = 0u;
        tail = 0u;
        count = 0u;
        writePos = 0u;
        usedBytes = 0u;
        inFlight = false;
    }

    uint32_t Count() const { return count; }
    uint32_t UsedBytes() const { return usedBytes; }
    uint32_t Capacity() const { return capacity; }
    bool InFlight() const { return inFlight; }

    bool Push(const PortGeoCacheWriteEntry &meta, const uint8_t *payload, uint32_t length)
    {
        if (!storage || !payload || length == 0u || length > capacity || count >= PORT_GEOCACHE_QUEUE_CAPACITY)
            return false;
        uint32_t offset = 0u;
        if (count == 0u) {
            offset = 0u;
        } else {
            uint32_t oldest = entries[head].offset;
            if (writePos > oldest) {
                if (length <= capacity - writePos) {
                    offset = writePos;
                } else if (length <= oldest) {
                    offset = 0u;
                } else {
                    return false;
                }
            } else {
                if (length <= oldest - writePos)
                    offset = writePos;
                else
                    return false;
            }
        }
        memcpy(storage + offset, payload, length);
        PortGeoCacheWriteEntry &slot = entries[tail];
        slot = meta;
        slot.offset = offset;
        slot.length = length;
        tail = (tail + 1u) % PORT_GEOCACHE_QUEUE_CAPACITY;
        count++;
        writePos = offset + length;
        usedBytes += length;
        return true;
    }

    // Expose the oldest payload while keeping its ring span reserved until FinishConsume.
    bool BeginConsume(PortGeoCacheWriteEntry *outEntry, const uint8_t **outPayload)
    {
        if (inFlight || count == 0u || !storage)
            return false;
        const PortGeoCacheWriteEntry &slot = entries[head];
        if (outEntry)
            *outEntry = slot;
        if (outPayload)
            *outPayload = storage + slot.offset;
        inFlight = true;
        return true;
    }

    bool FinishConsume()
    {
        if (!inFlight || count == 0u)
            return false;
        uint32_t length = entries[head].length;
        head = (head + 1u) % PORT_GEOCACHE_QUEUE_CAPACITY;
        count--;
        usedBytes = usedBytes >= length ? usedBytes - length : 0u;
        inFlight = false;
        if (count == 0u)
            writePos = 0u;
        return true;
    }
};

inline bool PortGeoCacheCaptureAllowed(bool initialized, bool cacheReady, bool paused, bool stopRequested,
                                       bool writeFailed)
{
    return initialized && cacheReady && !paused && !stopRequested && !writeFailed;
}

namespace TexCache {
class Buffer;
}

typedef bool (*PortCdStreamDelegateReadFn)(uint32_t sector, void *buffer, uint32_t bytes);

// Register a sector-read delegate path so CdStream bypasses file opens.
void PortCdStreamRegisterDelegate(const char *path, PortCdStreamDelegateReadFn readFn);
// Clear any registered CdStream delegates and bound slot callbacks.
void PortCdStreamClearDelegates();

// Return the SD card path for the persistent geometry cache file.
const char *PortGeoCachePath();

// Register one streaming IMG directory before opening the geometry cache.
void PortGeoCacheRegisterArchive(const char *path, int imgIndex, const void *directory, uint32_t directoryBytes);
// Register a DFF model identity discovered inside a registered IMG directory.
void PortGeoCacheRegisterModel(int modelIndex, int imgIndex, uint32_t dirEntryIndex, const char *name,
                               uint32_t sector, uint32_t sectors);
// Open or rebuild the geometry cache, mark existing entries, and start the writer.
void PortGeoCacheDirectoriesLoaded();

// Return the count of pre-existing models eligible for cache remapping.
uint32_t PortGeoCacheCachedCount();
// Record and query the streaming image slot assigned to geometry.cache.
void PortGeoCacheSetImageIndex(int imageIndex);
int PortGeoCacheImageIndex();
// Query cached location and mark a model as remapped to geometry.cache.
bool PortGeoCacheGetRemap(int modelIndex, uint32_t *outSector, uint32_t *outSectors);
void PortGeoCacheMarkRemapped(int modelIndex);
bool PortGeoCacheIsRemapped(int modelIndex);
// Query validated cached byte length and CRC32 for a remapped model.
bool PortGeoCacheGetEntryMeta(int modelIndex, uint32_t *outBytes, uint32_t *outCrc);

// Read contiguous 2048-byte sectors from the shared geometry cache file handle.
bool PortGeoCacheReadSectors(uint32_t sector, void *buffer, uint32_t bytes);

// Permanently exclude a model from geometry caching for the rest of the session.
void PortGeoCacheExcludeModel(int modelIndex);
// Pause or resume background geometry captures while heap headroom is constrained.
void PortGeoCacheSetCapturePaused(bool paused);
bool PortGeoCacheIsCapturePaused();
// Return true on the main thread when a model is eligible for first capture.
bool PortGeoCacheShouldCapture(int modelIndex);

// Borrow and return the reusable serialization buffer for geometry cache capture.
TexCache::Buffer *PortGeoCacheAllocBuffer();
void PortGeoCacheFreeBuffer(TexCache::Buffer *buffer);

// Hand a built cache entry buffer off to the background writer without blocking.
void PortGeoCacheEnqueue(int modelIndex, TexCache::Buffer *buffer);
// Record main-thread capture and enqueue duration in microseconds for the current frame.
void PortGeoCacheRecordMainUs(uint32_t us);

// Construct an RpAtomic directly from a cached entry buffer without DFF parsing.
bool PortGeoCacheBuildAtomic(int modelIndex, const uint8_t *buffer, uint32_t bufferBytes, uint32_t *outHeapBytes,
                             uint32_t *outBlockBytes);

// Track resident streaming charge (heap plus linear GPU block) per cached model.
void PortGeoCacheSetLoadedCharge(int modelIndex, uint32_t chargeBytes);
uint32_t PortGeoCacheTakeLoadedCharge(int modelIndex);

// Restore original IMG location and mark a failing cached model excluded.
bool PortGeoCacheFallback(int modelIndex, int *outImgIndex, uint32_t *outSector, uint32_t *outSectors);

// Track request-to-converted timing and cached vs uncached model load telemetry.
void PortGeoCacheNoteRequest(int modelIndex);
void PortGeoCacheNoteRemoved(int modelIndex);
void PortGeoCacheRecordUncachedAtomicLoad(int modelIndex, uint32_t loadUs);
void PortGeoCacheRecordCachedAtomicLoad(int modelIndex, uint32_t loadUs, uint32_t heapBytes, uint32_t blockBytes);

// Drain pending writes, stop the writer thread, close the file, and log stats.
void PortGeoCacheShutdown();

// Break next-on-CD links whenever predecessor and successor live in different archives.
template <typename InfoT> inline void PortGeoCacheUnlinkCrossArchiveChains(InfoT *infos, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        int next = infos[i].GetNextModelOnCd();
        if (next >= 0 && (size_t)next < count) {
            if (infos[next].GetCdImage() != infos[i].GetCdImage())
                infos[i].SetNextModelOnCd(-1);
        }
    }
}

// Preserve un-faded geometry flags and material alphas across fading alpha draws.
void PortGeoCachePushAlphaOverride(const void *geometry, uint32_t geometryFlags, const uint8_t *materialAlphas,
                                   int32_t materialCount);
void PortGeoCachePopAlphaOverride();
bool PortGeoCacheHasAlphaOverride(const void *geometry);
uint32_t PortGeoCacheEffectiveGeometryFlags(const void *geometry, uint32_t currentFlags);
uint8_t PortGeoCacheEffectiveMaterialAlpha(const void *geometry, int32_t materialIndex, uint8_t currentAlpha);

#endif
