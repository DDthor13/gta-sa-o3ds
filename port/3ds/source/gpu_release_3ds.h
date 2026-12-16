#ifndef GTASA_3DS_GPU_RELEASE_H
#define GTASA_3DS_GPU_RELEASE_H

#include <stddef.h>

// Storage the GPU may still read
// - queued while a frame can reference it
// - released when the next frame begins
// - its bytes stay accounted until then
typedef void (*PortGpuReleaseFunction)(void *storage, size_t bytes);

struct PortGpuReleaseStats {
    size_t pending;
    size_t pendingBytes;
    size_t peak;
    size_t peakBytes;
    unsigned long released;
};

const size_t PORT_GPU_RELEASE_INITIAL_CAPACITY = 4096;

// Pre-allocate fixed double-buffered queue slots to prevent mid-session heap reallocation.
bool PortGpuReleaseReserve(size_t initialCapacity);
// Return the currently allocated slot capacity of the deferred-release queue.
size_t PortGpuReleaseCapacity();
// Drain remaining entries, free queue storage, and reset deferred-release tracking state.
void PortGpuReleaseShutdown();
// False when the fixed-capacity deferred-release queue cannot accept another entry.
bool PortGpuReleaseDefer(PortGpuReleaseFunction release, void *storage, size_t bytes);
// Call once no submitted frame can read the queue
void PortGpuReleaseFrameBegin();
void PortGpuReleaseStatsGet(PortGpuReleaseStats *stats);
// True when deferred frees should flush synchronously between frames
bool PortGpuReleaseShouldReclaim(size_t pendingBytes, size_t linearFreeBytes, size_t linearSpareBytes,
                                 size_t softThresholdBytes);

#endif
