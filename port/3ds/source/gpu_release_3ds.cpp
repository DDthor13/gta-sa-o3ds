#include "gpu_release_3ds.h"

#include <stdlib.h>
#include <string.h>

namespace {

struct Release {
    PortGpuReleaseFunction release;
    void *storage;
    size_t bytes;
};

// Double-buffered queue storage prevents mid-session reallocations and supports re-entrant defers.
Release *releases;
size_t capacity;
unsigned int activeHalf;
bool draining;
PortGpuReleaseStats stats;

Release *ActiveQueue()
{
    return releases + (activeHalf ? capacity : 0);
}

}  // namespace

bool PortGpuReleaseReserve(size_t initialCapacity)
{
    if (initialCapacity <= capacity)
        return true;
    if (draining)
        return false;
    if (initialCapacity > ((size_t)-1) / (2 * sizeof(Release)))
        return false;
    Release *resized = (Release *)malloc(initialCapacity * 2 * sizeof(Release));
    if (!resized)
        return false;
    if (stats.pending > 0)
        memcpy(resized, ActiveQueue(), stats.pending * sizeof(Release));
    free(releases);
    releases = resized;
    capacity = initialCapacity;
    activeHalf = 0;
    return true;
}

size_t PortGpuReleaseCapacity()
{
    return capacity;
}

void PortGpuReleaseShutdown()
{
    if (draining)
        return;
    while (stats.pending > 0)
        PortGpuReleaseFrameBegin();
    free(releases);
    releases = NULL;
    capacity = 0;
    activeHalf = 0;
    draining = false;
    stats.pending = 0;
    stats.pendingBytes = 0;
    stats.peak = 0;
    stats.peakBytes = 0;
    stats.released = 0;
}

bool PortGpuReleaseDefer(PortGpuReleaseFunction release, void *storage, size_t bytes)
{
    if (!release)
        return true;
    if (!capacity && !PortGpuReleaseReserve(PORT_GPU_RELEASE_INITIAL_CAPACITY))
        return false;
    if (stats.pending >= capacity)
        return false;
    Release &entry = ActiveQueue()[stats.pending++];
    entry.release = release;
    entry.storage = storage;
    entry.bytes = bytes;
    stats.pendingBytes += bytes;
    if (stats.pending > stats.peak)
        stats.peak = stats.pending;
    if (stats.pendingBytes > stats.peakBytes)
        stats.peakBytes = stats.pendingBytes;
    return true;
}

void PortGpuReleaseFrameBegin()
{
    if (draining || stats.pending == 0)
        return;

    // Flip buffer halves and zero pending counters before running callbacks safely.
    Release *batch = ActiveQueue();
    size_t count = stats.pending;
    activeHalf ^= 1u;
    stats.pending = 0;
    stats.pendingBytes = 0;

    draining = true;
    for (size_t i = 0; i < count; i++) {
        batch[i].release(batch[i].storage, batch[i].bytes);
        stats.released++;
    }
    draining = false;
}

void PortGpuReleaseStatsGet(PortGpuReleaseStats *out)
{
    if (out)
        *out = stats;
}

bool PortGpuReleaseShouldReclaim(size_t pendingBytes, size_t linearFreeBytes, size_t linearSpareBytes,
                                 size_t softThresholdBytes)
{
    if (pendingBytes <= softThresholdBytes)
        return false;
    // Enforce a hard ceiling twice the soft threshold
    if (softThresholdBytes <= ((size_t)-1) / 2 && pendingBytes > softThresholdBytes * 2)
        return true;
    // Wait between frames only when free linear headroom gets tight
    return linearFreeBytes <= linearSpareBytes || linearFreeBytes - linearSpareBytes <= softThresholdBytes;
}
