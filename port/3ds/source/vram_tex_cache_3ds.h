#ifndef GTASA_3DS_VRAM_TEX_CACHE_H
#define GTASA_3DS_VRAM_TEX_CACHE_H

#include <stddef.h>
#include <stdint.h>

// Reserve 2.0 MiB free VRAM for wide targets, bloom, shadows, and camera copies.
const size_t PORT_VRAM_TEX_RESERVE_BYTES = 2048u * 1024u;
const size_t PORT_VRAM_TEX_CAP_BYTES = 2560u * 1024u;
// Skip small textures so linear memory avoids fine-grained fragmentation churn.
const size_t PORT_VRAM_TEX_MIN_SINGLE_BYTES = 8192u;
const size_t PORT_VRAM_TEX_MAX_SINGLE_BYTES = 131072u;
const uint32_t PORT_VRAM_TEX_PROMOTE_HITS = 30u;
const uint32_t PORT_VRAM_TEX_PROMOTE_PER_FRAME = 4u;
const uint32_t PORT_VRAM_TEX_STALE_FRAMES = 600u;
const uint32_t PORT_VRAM_TEX_EVICT_PER_FRAME = 2u;
const size_t PORT_VRAM_TEX_PENDING_MAX = 16u;
// Frames between promotion passes while the cache has no room and nothing stale.
const uint32_t PORT_VRAM_TEX_BLOCKED_RETRY_FRAMES = 16u;
const uintptr_t PORT_VRAM_BANK_A_BASE = 0x1F000000u;
const uintptr_t PORT_VRAM_BANK_B_BASE = 0x1F300000u;
const size_t PORT_VRAM_BANK_BYTES = 3072u * 1024u;
// Keep one contiguous 1 MiB bank block free for mode targets and camera copies.
const size_t PORT_VRAM_CONTIG_RESERVE_BYTES = 1024u * 1024u;

enum PortVramBank {
    PORT_VRAM_BANK_NONE = 0,
    PORT_VRAM_BANK_A = 1,
    PORT_VRAM_BANK_B = 2,
};

struct PortVramTexEntry {
    uint32_t lastUsedFrame;
    size_t bytes;
    bool eligible;
};

// Identify which 3 MiB VRAM bank contains a virtual address.
inline PortVramBank PortVramAddressBank(uintptr_t addr)
{
    if (addr >= PORT_VRAM_BANK_A_BASE && addr < PORT_VRAM_BANK_B_BASE)
        return PORT_VRAM_BANK_A;
    if (addr >= PORT_VRAM_BANK_B_BASE && addr < PORT_VRAM_BANK_B_BASE + PORT_VRAM_BANK_BYTES)
        return PORT_VRAM_BANK_B;
    return PORT_VRAM_BANK_NONE;
}

// Compute single-bank contiguous reserve covering the largest pending camera copy or target.
inline size_t PortVramTexRequiredContigBytes(size_t pendingCameraCopyBytes, size_t pendingTargetBytes)
{
    size_t need = PORT_VRAM_CONTIG_RESERVE_BYTES;
    if (pendingCameraCopyBytes > need)
        need = pendingCameraCopyBytes;
    if (pendingTargetBytes > need)
        need = pendingTargetBytes;
    return need > PORT_VRAM_BANK_BYTES ? PORT_VRAM_BANK_BYTES : need;
}

// Return true when at least one VRAM bank holds a contiguous block of needBytes.
inline bool PortVramTexBankFits(size_t bankAContigBytes, size_t bankBContigBytes, size_t needBytes)
{
    return bankAContigBytes >= needBytes || bankBContigBytes >= needBytes;
}

// Prefer Bank B for texture cache placement while keeping a contiguous single-bank reserve free.
inline PortVramBank PortVramTexPickBank(size_t bytes, size_t bankAContigBytes, size_t bankBContigBytes,
                                        size_t contigReserveBytes)
{
    if (bytes == 0u || bytes > PORT_VRAM_BANK_BYTES)
        return PORT_VRAM_BANK_NONE;
    if (bankBContigBytes >= bytes &&
        (bankAContigBytes >= contigReserveBytes || bankBContigBytes - bytes >= contigReserveBytes))
        return PORT_VRAM_BANK_B;
    if (bankAContigBytes >= bytes &&
        (bankBContigBytes >= contigReserveBytes || bankAContigBytes - bytes >= contigReserveBytes))
        return PORT_VRAM_BANK_A;
    return PORT_VRAM_BANK_NONE;
}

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

// Return true when a linear texture meets size, residency, hit, reserve, and contiguity rules.
inline bool PortVramTexShouldPromote(bool enabled, bool allocated, bool alreadyVram, bool cameraCopy,
                                     bool offscreenTarget, bool substituted, bool locked, size_t bytes,
                                     uint32_t useHits, size_t vramFreeBytes, size_t currentVramTexBytes,
                                     bool contigReserveOk = true)
{
    if (!enabled || !allocated || alreadyVram || cameraCopy || offscreenTarget || substituted || locked)
        return false;
    if (!contigReserveOk)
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

// Return true when free VRAM total or single-bank contiguity falls below requirements.
inline bool PortVramTexNeedDemote(size_t vramFreeBytes, size_t requiredFreeBytes, bool contigReady)
{
    return PortVramTexNeedDemoteBytes(vramFreeBytes, requiredFreeBytes) > 0u || !contigReady;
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

// Select the oldest eligible victim, preferring entries in preferredBank when available.
inline int PortVramTexBankLruVictim(const PortVramTexEntry *entries, const PortVramBank *banks, size_t count,
                                    uint32_t currentFrame, PortVramBank preferredBank, uint32_t minAgeFrames = 0u)
{
    if (!entries || count == 0u)
        return -1;
    if (banks && preferredBank != PORT_VRAM_BANK_NONE) {
        int victim = -1;
        uint32_t oldestFrame = 0u;
        for (size_t i = 0u; i < count; i++) {
            if (banks[i] != preferredBank || !entries[i].eligible || entries[i].bytes == 0u)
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
        if (victim >= 0)
            return victim;
    }
    return PortVramTexLruVictim(entries, count, currentFrame, minAgeFrames);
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

// Skips promotion passes after one that could neither promote nor evict anything.
struct PortVramTexBackoff {
    uint32_t blockedFrame;
    bool blocked;

    void Clear()
    {
        blockedFrame = 0u;
        blocked = false;
    }

    // Return true when the pass of this frame should inspect the queue.
    bool Due(uint32_t frame) const
    {
        return !blocked || frame - blockedFrame >= PORT_VRAM_TEX_BLOCKED_RETRY_FRAMES;
    }

    // Record a finished pass, blocked when it refused candidates and changed nothing.
    // - A pass stopped by a failed placement keeps its rest for the next frame.
    void NotePass(uint32_t frame, uint32_t promoted, uint32_t evicted, uint32_t refused, bool placementFailed)
    {
        blocked = promoted == 0u && evicted == 0u && refused > 0u && !placementFailed;
        blockedFrame = frame;
    }
};

// Byte total that is counted again only after a change forgot it.
struct PortVramTexByteCount {
    size_t bytes;
    bool known;

    void Forget()
    {
        known = false;
    }

    void Set(size_t value)
    {
        bytes = value;
        known = true;
    }
};

#endif
