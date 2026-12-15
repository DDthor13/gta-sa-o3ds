#ifndef GTASA_3DS_VRAM_TEX_CACHE_H
#define GTASA_3DS_VRAM_TEX_CACHE_H

#include <stddef.h>
#include <stdint.h>

// Reserve 2.0 MiB free VRAM for wide targets, bloom, shadows, and camera copies.
const size_t PORT_VRAM_TEX_RESERVE_BYTES = 2048u * 1024u;
const size_t PORT_VRAM_TEX_CAP_BYTES = 2560u * 1024u;
// Skip small textures so linear memory avoids fine-grained fragmentation churn.
const size_t PORT_VRAM_TEX_MIN_SINGLE_BYTES = 16384u;
const size_t PORT_VRAM_TEX_MAX_SINGLE_BYTES = 131072u;
const uint32_t PORT_VRAM_TEX_PROMOTE_HITS = 90u;
const uint32_t PORT_VRAM_TEX_PROMOTE_PER_FRAME = 4u;
const uint32_t PORT_VRAM_TEX_STALE_FRAMES = 600u;
const uint32_t PORT_VRAM_TEX_EVICT_PER_FRAME = 2u;
const size_t PORT_VRAM_TEX_PENDING_MAX = 16u;

struct PortVramTexEntry {
    uint32_t lastUsedFrame;
    size_t bytes;
    bool eligible;
};

// Return true when texture storage size meets alignment and VRAM promotion bounds.
inline bool PortVramTexCandidateEligible(size_t bytes)
{
    return bytes >= PORT_VRAM_TEX_MIN_SINGLE_BYTES && (bytes & 15u) == 0u &&
           bytes <= PORT_VRAM_TEX_MAX_SINGLE_BYTES;
}

// Return updated distinct-frame hit count without re-counting calls in the same frame.
inline uint32_t PortVramTexNextFrameHits(uint32_t lastUsedFrame, uint32_t useHits, uint32_t frameSerial)
{
    if (lastUsedFrame == frameSerial)
        return useHits;
    return useHits < 0xffffffffu ? useHits + 1u : useHits;
}

// Return true when a linear texture meets size, residency, hit, and VRAM reserve rules.
inline bool PortVramTexShouldPromote(bool enabled, bool allocated, bool alreadyVram, bool cameraCopy,
                                     bool offscreenTarget, bool substituted, bool locked, size_t bytes,
                                     uint32_t useHits, size_t vramFreeBytes, size_t currentVramTexBytes)
{
    if (!enabled || !allocated || alreadyVram || cameraCopy || offscreenTarget || substituted || locked)
        return false;
    if (!PortVramTexCandidateEligible(bytes))
        return false;
    if (useHits < PORT_VRAM_TEX_PROMOTE_HITS)
        return false;
    if (currentVramTexBytes > PORT_VRAM_TEX_CAP_BYTES || bytes > PORT_VRAM_TEX_CAP_BYTES - currentVramTexBytes)
        return false;
    if (vramFreeBytes < PORT_VRAM_TEX_RESERVE_BYTES || bytes > vramFreeBytes - PORT_VRAM_TEX_RESERVE_BYTES)
        return false;
    return true;
}

// Return byte deficit needed to raise free VRAM to the target requirement.
inline size_t PortVramTexNeedDemoteBytes(size_t vramFreeBytes, size_t requiredFreeBytes)
{
    return vramFreeBytes < requiredFreeBytes ? requiredFreeBytes - vramFreeBytes : 0u;
}

// Return true when an entry stayed unused beyond the stale frame threshold.
inline bool PortVramTexIsStale(uint32_t currentFrame, uint32_t lastUsedFrame, uint32_t staleFrames)
{
    return currentFrame > lastUsedFrame && (currentFrame - lastUsedFrame) > staleFrames;
}

// Select the eligible entry with the lowest lastUsedFrame, or -1 if none qualify.
inline int PortVramTexLruVictim(const PortVramTexEntry *entries, size_t count, uint32_t currentFrame,
                                uint32_t minAgeFrames = 0u)
{
    if (!entries || count == 0u)
        return -1;
    int victim = -1;
    uint32_t oldestFrame = 0u;
    for (size_t i = 0u; i < count; i++) {
        if (!entries[i].eligible || entries[i].bytes == 0u)
            continue;
        uint32_t frame = entries[i].lastUsedFrame;
        uint32_t age = currentFrame >= frame ? currentFrame - frame : 0u;
        if (age < minAgeFrames)
            continue;
        if (victim < 0 || frame < oldestFrame) {
            victim = (int)i;
            oldestFrame = frame;
        }
    }
    return victim;
}

// Fixed-capacity FIFO queue of promotion candidates with deduplicated push and destroy removal.
struct PortVramTexPendingRing {
    void *items[PORT_VRAM_TEX_PENDING_MAX];
    size_t head;
    size_t count;

    void Clear()
    {
        for (size_t i = 0u; i < PORT_VRAM_TEX_PENDING_MAX; i++)
            items[i] = NULL;
        head = 0u;
        count = 0u;
    }

    bool Contains(const void *item) const
    {
        if (!item)
            return false;
        for (size_t i = 0u; i < count; i++) {
            size_t idx = (head + i) % PORT_VRAM_TEX_PENDING_MAX;
            if (items[idx] == item)
                return true;
        }
        return false;
    }

    bool Push(void *item)
    {
        if (!item || count >= PORT_VRAM_TEX_PENDING_MAX || Contains(item))
            return false;
        size_t tail = (head + count) % PORT_VRAM_TEX_PENDING_MAX;
        items[tail] = item;
        count++;
        return true;
    }

    void *Pop()
    {
        if (count == 0u)
            return NULL;
        void *item = items[head];
        items[head] = NULL;
        head = (head + 1u) % PORT_VRAM_TEX_PENDING_MAX;
        count--;
        return item;
    }

    bool Remove(const void *item)
    {
        if (!item || count == 0u)
            return false;
        for (size_t i = 0u; i < count; i++) {
            size_t idx = (head + i) % PORT_VRAM_TEX_PENDING_MAX;
            if (items[idx] != item)
                continue;
            // Shift trailing entries left so remaining candidates preserve FIFO order.
            for (size_t j = i; j + 1u < count; j++) {
                size_t dst = (head + j) % PORT_VRAM_TEX_PENDING_MAX;
                size_t src = (head + j + 1u) % PORT_VRAM_TEX_PENDING_MAX;
                items[dst] = items[src];
            }
            size_t last = (head + count - 1u) % PORT_VRAM_TEX_PENDING_MAX;
            items[last] = NULL;
            count--;
            return true;
        }
        return false;
    }
};

#endif
