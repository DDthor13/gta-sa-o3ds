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

// False when the queue cannot grow
bool PortGpuReleaseDefer(PortGpuReleaseFunction release, void *storage, size_t bytes);
// Call once no submitted frame can read the queue
void PortGpuReleaseFrameBegin();
void PortGpuReleaseStatsGet(PortGpuReleaseStats *stats);
// True when deferred frees should flush synchronously between frames
bool PortGpuReleaseShouldReclaim(size_t pendingBytes, size_t linearFreeBytes, size_t linearSpareBytes,
                                 size_t softThresholdBytes);

#endif
