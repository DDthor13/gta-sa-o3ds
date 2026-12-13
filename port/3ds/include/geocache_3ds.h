#ifndef GTASA_3DS_GEOCACHE_3DS_H
#define GTASA_3DS_GEOCACHE_3DS_H

#include <stdint.h>

namespace TexCache {
class Buffer;
}

// Register one streaming IMG directory before opening the geometry cache.
void PortGeoCacheRegisterArchive(const char *path, int imgIndex, const void *directory, uint32_t directoryBytes);
// Register a DFF model identity discovered inside a registered IMG directory.
void PortGeoCacheRegisterModel(int modelIndex, int imgIndex, uint32_t dirEntryIndex, const char *name,
                               uint32_t sector, uint32_t sectors);
// Open or rebuild the geometry cache, mark existing entries, and start the writer.
void PortGeoCacheDirectoriesLoaded();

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

// Drain pending writes, stop the writer thread, close the file, and log stats.
void PortGeoCacheShutdown();

#endif
