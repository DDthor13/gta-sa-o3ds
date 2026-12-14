#ifndef GTASA_3DS_GEOCACHE_3DS_H
#define GTASA_3DS_GEOCACHE_3DS_H

#include <stddef.h>
#include <stdint.h>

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
// Return true on the main thread when a model is eligible for first capture.
bool PortGeoCacheShouldCapture(int modelIndex);

// Allocate and destroy a TexCache buffer without exceptions or copies.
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
