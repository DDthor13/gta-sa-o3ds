#ifndef GTASA_3DS_TEXREFILL_H
#define GTASA_3DS_TEXREFILL_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Capacity and batching limits for in-place texture refill.
const uint32_t GTASA_3DS_TEXREFILL_MAX = 1024u;
const uint32_t GTASA_3DS_TEXREFILL_SECTOR_BYTES = 2048u;
const uint32_t GTASA_3DS_TEXREFILL_BATCH_MAX_SECTORS = 128u;
const uint32_t GTASA_3DS_TEXREFILL_BATCH_MAX_ITEMS = 256u;
const size_t GTASA_3DS_TEXREFILL_STAGING_BYTES =
    (size_t)GTASA_3DS_TEXREFILL_BATCH_MAX_SECTORS * GTASA_3DS_TEXREFILL_SECTOR_BYTES;
const uint64_t GTASA_3DS_TEXREFILL_COOLDOWN_US = 1000000ULL;
const size_t GTASA_3DS_TEXREFILL_HEAP_RESERVE = 5u * 1024u * 1024u;

const uint8_t PORT_TEXREFILL_FLAG_ALPHA = 1u;
const uint8_t PORT_TEXREFILL_FLAG_ETC1A4 = 2u;
const uint32_t PORT_TEXREFILL_IMAGE_SHIFT = 24u;
const uint32_t PORT_TEXREFILL_SECTOR_MASK = 0xffffffu;

enum PortTexRefillState {
    PORT_TEXREFILL_IDLE = 0,
    PORT_TEXREFILL_READING = 1,
    PORT_TEXREFILL_APPLYING = 2,
};

struct PortTexRefillEntry {
    void *raster;
    uint32_t cdPosn;
    uint32_t bytes;
    uint32_t seq;
    uint16_t width;
    uint16_t height;
    uint16_t skip;
    uint8_t levels;
    uint8_t flags;
};

typedef void (*PortTexRefillSlotMoveFn)(void *raster, int32_t slot, void *user);

// Compute sector-packed cache position and intra-sector byte skip without overflowing 24-bit sectors.
inline bool PortTexRefillComputeLocation(uint32_t baseCdPosn, uint32_t payloadOffset, uint32_t payloadBytes,
                                         uint32_t *outCdPosn, uint16_t *outSkip)
{
    if (baseCdPosn == 0 || payloadBytes == 0 || !outCdPosn || !outSkip)
        return false;
    uint32_t image = baseCdPosn >> PORT_TEXREFILL_IMAGE_SHIFT;
    uint32_t baseSector = baseCdPosn & PORT_TEXREFILL_SECTOR_MASK;
    uint32_t sectorDelta = payloadOffset >> 11;
    if (sectorDelta > PORT_TEXREFILL_SECTOR_MASK - baseSector)
        return false;
    uint32_t entrySector = baseSector + sectorDelta;
    uint16_t skip = (uint16_t)(payloadOffset & (GTASA_3DS_TEXREFILL_SECTOR_BYTES - 1u));
    if (payloadBytes > 0xffffffffu - (GTASA_3DS_TEXREFILL_SECTOR_BYTES - 1u) - (uint32_t)skip)
        return false;
    uint32_t spanSectors = ((uint32_t)skip + payloadBytes + GTASA_3DS_TEXREFILL_SECTOR_BYTES - 1u) >> 11;
    if (spanSectors == 0 || spanSectors > (PORT_TEXREFILL_SECTOR_MASK + 1u) - entrySector)
        return false;
    *outCdPosn = (image << PORT_TEXREFILL_IMAGE_SHIFT) | entrySector;
    *outSkip = skip;
    return true;
}

inline uint32_t PortTexRefillEntrySectors(const PortTexRefillEntry &entry)
{
    if (entry.bytes == 0 || entry.skip >= GTASA_3DS_TEXREFILL_SECTOR_BYTES)
        return 0;
    if (entry.bytes > 0xffffffffu - (GTASA_3DS_TEXREFILL_SECTOR_BYTES - 1u) - (uint32_t)entry.skip)
        return 0;
    return ((uint32_t)entry.skip + entry.bytes + GTASA_3DS_TEXREFILL_SECTOR_BYTES - 1u) >> 11;
}

// Bounded queue supporting O(1) swap-removal and monotonic sequence guards against pointer reuse.
struct PortTexRefillQueue {
    PortTexRefillEntry entries[GTASA_3DS_TEXREFILL_MAX];
    uint32_t count;
    uint32_t nextSeq;
    uint32_t droppedFull;
    uint32_t unrefillable;

    void Init()
    {
        count = 0;
        nextSeq = 1;
        droppedFull = 0;
        unrefillable = 0;
    }

    int32_t Enqueue(const PortTexRefillEntry &item)
    {
        if (!item.raster || !item.cdPosn || !item.width || !item.height || !item.levels ||
            PortTexRefillEntrySectors(item) == 0)
            return -1;
        if (count >= GTASA_3DS_TEXREFILL_MAX) {
            droppedFull++;
            return -1;
        }
        uint32_t slot = count++;
        entries[slot] = item;
        entries[slot].seq = nextSeq;
        if (++nextSeq == 0)
            nextSeq = 1;
        return (int32_t)slot;
    }

    bool RemoveSlot(uint32_t slot, PortTexRefillSlotMoveFn onMove, void *user)
    {
        if (slot >= count)
            return false;
        count--;
        if (slot < count) {
            entries[slot] = entries[count];
            if (onMove)
                onMove(entries[slot].raster, (int32_t)slot, user);
        }
        return true;
    }

    int32_t FindSlot(const void *raster, uint32_t seq, uint32_t hintSlot) const
    {
        if (!raster || !seq)
            return -1;
        if (hintSlot < count && entries[hintSlot].raster == raster && entries[hintSlot].seq == seq)
            return (int32_t)hintSlot;
        for (uint32_t i = 0; i < count; i++) {
            if (entries[i].raster == raster && entries[i].seq == seq)
                return (int32_t)i;
        }
        return -1;
    }

    int32_t FindByRaster(const void *raster) const
    {
        if (!raster)
            return -1;
        for (uint32_t i = 0; i < count; i++) {
            if (entries[i].raster == raster)
                return (int32_t)i;
        }
        return -1;
    }
};

struct PortTexRefillBatch {
    PortTexRefillEntry items[GTASA_3DS_TEXREFILL_BATCH_MAX_ITEMS];
    uint32_t itemSlots[GTASA_3DS_TEXREFILL_BATCH_MAX_ITEMS];
    uint32_t count;
    uint32_t cursor;
    uint32_t startCdPosn;
    uint32_t sectorCount;
    uint32_t readBytes;
};

inline bool PortTexRefillTimeLeft(uint32_t deadlineUs, uint32_t nowUs)
{
    return deadlineUs != 0 && (int32_t)(deadlineUs - nowUs) > 0;
}

inline bool PortTexRefillPressureCooldownActive(bool havePressure, uint64_t lastPressureUs, uint64_t nowUs)
{
    return havePressure && (nowUs < lastPressureUs || (nowUs - lastPressureUs) < GTASA_3DS_TEXREFILL_COOLDOWN_US);
}

inline size_t PortTexRefillPoolAvailable(size_t poolFree, size_t reserveBytes)
{
    return poolFree > reserveBytes ? poolFree - reserveBytes : 0;
}

inline size_t PortTexRefillHeapAvailable(size_t freeHeap)
{
    return freeHeap > GTASA_3DS_TEXREFILL_HEAP_RESERVE ? freeHeap - GTASA_3DS_TEXREFILL_HEAP_RESERVE : 0;
}

inline bool PortTexRefillCanApply(size_t poolFree, size_t reserveBytes, size_t itemBytes, bool refusingEtc,
                                  bool havePressure, uint64_t lastPressureUs, uint64_t nowUs)
{
    if (refusingEtc || itemBytes == 0 || PortTexRefillPressureCooldownActive(havePressure, lastPressureUs, nowUs))
        return false;
    return PortTexRefillPoolAvailable(poolFree, reserveBytes) >= itemBytes;
}

inline bool PortTexRefillCanStartRead(int cdStatus, size_t freeHeap, size_t readBytes, bool refusingEtc,
                                      bool havePressure, uint64_t lastPressureUs, uint64_t nowUs)
{
    if (cdStatus != 0 || refusingEtc || readBytes == 0 ||
        PortTexRefillPressureCooldownActive(havePressure, lastPressureUs, nowUs))
        return false;
    return PortTexRefillHeapAvailable(freeHeap) >= readBytes;
}

// Select the lowest-sector eligible entry and coalesce nearby same-image entries up to 256 KiB.
inline bool PortTexRefillBuildBatch(const PortTexRefillQueue &queue, size_t poolAvail, size_t heapAvail,
                                    PortTexRefillBatch *batch)
{
    if (!batch)
        return false;
    batch->count = 0;
    batch->cursor = 0;
    batch->startCdPosn = 0;
    batch->sectorCount = 0;
    batch->readBytes = 0;
    if (queue.count == 0 || poolAvail == 0 || heapAvail < GTASA_3DS_TEXREFILL_SECTOR_BYTES)
        return false;

    uint32_t seedIdx = queue.count;
    for (uint32_t i = 0; i < queue.count; i++) {
        const PortTexRefillEntry &e = queue.entries[i];
        if (e.bytes > poolAvail)
            continue;
        uint32_t sectors = PortTexRefillEntrySectors(e);
        if (sectors == 0)
            continue;
        uint32_t sector = e.cdPosn & PORT_TEXREFILL_SECTOR_MASK;
        if (sectors > (PORT_TEXREFILL_SECTOR_MASK + 1u) - sector)
            continue;
        if ((size_t)sectors * GTASA_3DS_TEXREFILL_SECTOR_BYTES > heapAvail)
            continue;
        if (seedIdx == queue.count || e.cdPosn < queue.entries[seedIdx].cdPosn)
            seedIdx = i;
    }
    if (seedIdx == queue.count)
        return false;

    const PortTexRefillEntry &seed = queue.entries[seedIdx];
    uint32_t seedImage = seed.cdPosn >> PORT_TEXREFILL_IMAGE_SHIFT;
    uint32_t seedSector = seed.cdPosn & PORT_TEXREFILL_SECTOR_MASK;
    uint32_t seedSectors = PortTexRefillEntrySectors(seed);
    uint32_t endSector = seedSector + seedSectors;

    batch->startCdPosn = seed.cdPosn;
    batch->items[0] = seed;
    batch->itemSlots[0] = seedIdx;
    batch->count = 1;

    uint32_t heapSectors = (uint32_t)(heapAvail / GTASA_3DS_TEXREFILL_SECTOR_BYTES);
    uint32_t maxSpan = heapSectors < GTASA_3DS_TEXREFILL_BATCH_MAX_SECTORS ? heapSectors
                                                                           : GTASA_3DS_TEXREFILL_BATCH_MAX_SECTORS;
    if (seedSectors < maxSpan) {
        for (uint32_t i = 0; i < queue.count && batch->count < GTASA_3DS_TEXREFILL_BATCH_MAX_ITEMS; i++) {
            if (i == seedIdx)
                continue;
            const PortTexRefillEntry &e = queue.entries[i];
            if ((e.cdPosn >> PORT_TEXREFILL_IMAGE_SHIFT) != seedImage || e.bytes > poolAvail)
                continue;
            uint32_t eSector = e.cdPosn & PORT_TEXREFILL_SECTOR_MASK;
            uint32_t eSectors = PortTexRefillEntrySectors(e);
            if (eSectors == 0 || eSector < seedSector)
                continue;
            if (eSectors > (PORT_TEXREFILL_SECTOR_MASK + 1u) - eSector)
                continue;
            uint32_t eEnd = eSector + eSectors;
            if (eEnd - seedSector > maxSpan)
                continue;
            batch->items[batch->count] = e;
            batch->itemSlots[batch->count] = i;
            batch->count++;
            if (eEnd > endSector)
                endSector = eEnd;
        }
    }

    batch->sectorCount = endSector - seedSector;
    batch->readBytes = batch->sectorCount * GTASA_3DS_TEXREFILL_SECTOR_BYTES;
    return true;
}

inline bool PortTexRefillItemOffset(const PortTexRefillBatch &batch, const PortTexRefillEntry &item, size_t *outOffset)
{
    if (!outOffset || item.bytes == 0 || item.skip >= GTASA_3DS_TEXREFILL_SECTOR_BYTES)
        return false;
    if ((item.cdPosn >> PORT_TEXREFILL_IMAGE_SHIFT) != (batch.startCdPosn >> PORT_TEXREFILL_IMAGE_SHIFT))
        return false;
    uint32_t itemSector = item.cdPosn & PORT_TEXREFILL_SECTOR_MASK;
    uint32_t startSector = batch.startCdPosn & PORT_TEXREFILL_SECTOR_MASK;
    if (itemSector < startSector)
        return false;
    uint32_t sectorDiff = itemSector - startSector;
    if (sectorDiff >= batch.sectorCount)
        return false;
    size_t offset = (size_t)sectorDiff * GTASA_3DS_TEXREFILL_SECTOR_BYTES + (size_t)item.skip;
    if (offset > batch.readBytes || item.bytes > batch.readBytes - offset)
        return false;
    *outOffset = offset;
    return true;
}

// Return target pool headroom to evict when poolAvail fits no eligible entry, or 0 otherwise.
inline size_t PortTexRefillPoolTargetBytes(const PortTexRefillQueue &queue, size_t poolAvail, size_t heapAvail)
{
    const size_t batchTarget = (size_t)GTASA_3DS_TEXREFILL_BATCH_MAX_SECTORS * GTASA_3DS_TEXREFILL_SECTOR_BYTES;
    size_t minBytes = 0;
    size_t totalBytes = 0;
    for (uint32_t i = 0; i < queue.count; i++) {
        const PortTexRefillEntry &e = queue.entries[i];
        uint32_t sectors = PortTexRefillEntrySectors(e);
        if (sectors == 0)
            continue;
        uint32_t sector = e.cdPosn & PORT_TEXREFILL_SECTOR_MASK;
        if (sectors > (PORT_TEXREFILL_SECTOR_MASK + 1u) - sector)
            continue;
        if ((size_t)sectors * GTASA_3DS_TEXREFILL_SECTOR_BYTES > heapAvail)
            continue;
        if (minBytes == 0 || e.bytes < minBytes)
            minBytes = e.bytes;
        if (totalBytes < batchTarget)
            totalBytes += e.bytes;
    }
    if (minBytes == 0 || poolAvail >= minBytes)
        return 0;
    size_t target = totalBytes < batchTarget ? totalBytes : batchTarget;
    return target > minBytes ? target : minBytes;
}

// Return the largest single texture payload in a built refill batch.
inline size_t PortTexRefillBatchProbeBytes(const PortTexRefillBatch &batch)
{
    size_t largest = 0;
    for (uint32_t i = 0; i < batch.count; i++) {
        if (batch.items[i].bytes > largest)
            largest = batch.items[i].bytes;
    }
    return largest;
}

// Return whether the batch fits inside the preallocated reusable staging buffer.
inline bool PortTexRefillFitsReusableStaging(const PortTexRefillBatch &batch, size_t stagingCap)
{
    return batch.readBytes > 0 && batch.readBytes <= stagingCap;
}

// Verify contiguous linear space exists for the batch before issuing SD reads.
inline bool PortTexRefillLinearReady(const PortTexRefillBatch &batch, bool (*canAlloc)(size_t),
                                     bool (*releaseDeferred)(), size_t *outShortfall)
{
    if (outShortfall)
        *outShortfall = 0;
    size_t probeBytes = PortTexRefillBatchProbeBytes(batch);
    if (probeBytes == 0 || !canAlloc)
        return true;
    if (canAlloc(probeBytes))
        return true;
    if (releaseDeferred && releaseDeferred() && canAlloc(probeBytes))
        return true;
    if (outShortfall)
        *outShortfall = probeBytes;
    return false;
}

// Streaming and texture-cache lifecycle hooks shared between streaming.cpp and texcache_reader_3ds.cpp.
void PortTexCacheBeginTxdBuffer(const void *buffer, uint32_t cdPosn);
void PortTexCacheEndTxdBuffer();
void PortTexCacheNotePressure();
void PortTexCacheNoteEvictStall();
size_t PortTexCacheRefillPoolTarget();
void PortTexCacheRefillStep(uint32_t deadlineUs);
void PortTexCacheShutdown();

#endif
