#include "gpu_release_3ds.h"

#include <stdlib.h>

namespace {

struct Release {
    PortGpuReleaseFunction release;
    void *storage;
    size_t bytes;
};

const size_t INITIAL_CAPACITY = 256;

Release *releases;
size_t capacity;
PortGpuReleaseStats stats;

bool Grow()
{
    size_t grown = capacity ? capacity * 2 : INITIAL_CAPACITY;
    Release *resized = (Release *)realloc(releases, grown * sizeof(Release));
    if (!resized)
        return false;
    releases = resized;
    capacity = grown;
    return true;
}

}  // namespace

bool PortGpuReleaseDefer(PortGpuReleaseFunction release, void *storage, size_t bytes)
{
    if (!release)
        return true;
    if (stats.pending == capacity && !Grow())
        return false;
    Release &entry = releases[stats.pending++];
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
    // Release in queue order
    for (size_t i = 0; i < stats.pending; i++)
        releases[i].release(releases[i].storage, releases[i].bytes);
    stats.released += stats.pending;
    stats.pending = 0;
    stats.pendingBytes = 0;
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
