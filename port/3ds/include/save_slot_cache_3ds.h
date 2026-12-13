#ifndef GTASA_3DS_SAVE_SLOT_CACHE_H
#define GTASA_3DS_SAVE_SLOT_CACHE_H

#include <stddef.h>
#include <string.h>

enum {
    PORT_SAVE_SLOT_MAX_SLOTS = 8,
    PORT_SAVE_SLOT_MAX_NAME_LEN = 260,
    PORT_SAVE_SLOT_MAX_DATE_LEN = 70
};

// Cached metadata and display fields for a single save slot file.
struct PortSaveSlotCacheEntry {
    bool valid;
    bool exists;
    unsigned long long sizeBytes;
    long long mtimeSec;
    int slotState;
    char name[PORT_SAVE_SLOT_MAX_NAME_LEN];
    char date[PORT_SAVE_SLOT_MAX_DATE_LEN];
};

// Fixed-capacity cache of save slot metadata keyed by slot index.
struct PortSaveSlotCache {
    PortSaveSlotCacheEntry entries[PORT_SAVE_SLOT_MAX_SLOTS];
};

// Clears all cached save slot entries to an unpopulated state.
inline void PortSaveSlotCacheInit(PortSaveSlotCache *cache)
{
    if (!cache)
        return;
    memset(cache, 0, sizeof(*cache));
}

// Invalidates a single save slot entry while ignoring out-of-range indices.
inline void PortSaveSlotCacheInvalidate(PortSaveSlotCache *cache, int slot)
{
    if (!cache || slot < 0 || slot >= PORT_SAVE_SLOT_MAX_SLOTS)
        return;
    memset(&cache->entries[slot], 0, sizeof(cache->entries[slot]));
}

// Invalidates every cached save slot entry.
inline void PortSaveSlotCacheInvalidateAll(PortSaveSlotCache *cache)
{
    PortSaveSlotCacheInit(cache);
}

// Returns true when cached metadata for slot matches the current file stat values.
inline bool PortSaveSlotCacheMatches(const PortSaveSlotCache *cache, int slot, bool exists,
                                     unsigned long long sizeBytes, long long mtimeSec)
{
    if (!cache || slot < 0 || slot >= PORT_SAVE_SLOT_MAX_SLOTS)
        return false;
    const PortSaveSlotCacheEntry &entry = cache->entries[slot];
    if (!entry.valid || entry.exists != exists)
        return false;
    if (!exists)
        return true;
    return entry.sizeBytes == sizeBytes && entry.mtimeSec == mtimeSec;
}

// Stores bounded slot metadata, state, mission name, and formatted save date.
inline void PortSaveSlotCacheStore(PortSaveSlotCache *cache, int slot, bool exists, unsigned long long sizeBytes,
                                   long long mtimeSec, int slotState, const char *slotName, const char *slotDate)
{
    if (!cache || slot < 0 || slot >= PORT_SAVE_SLOT_MAX_SLOTS)
        return;
    PortSaveSlotCacheEntry &entry = cache->entries[slot];
    memset(&entry, 0, sizeof(entry));
    entry.valid = true;
    entry.exists = exists;
    entry.sizeBytes = exists ? sizeBytes : 0;
    entry.mtimeSec = exists ? mtimeSec : 0;
    entry.slotState = slotState;
    if (slotName)
    {
        size_t len = 0;
        while (len + 1 < PORT_SAVE_SLOT_MAX_NAME_LEN && slotName[len] != '\0')
            len++;
        if (len > 0)
            memcpy(entry.name, slotName, len);
        entry.name[len] = '\0';
    }
    if (slotDate)
    {
        size_t len = 0;
        while (len + 1 < PORT_SAVE_SLOT_MAX_DATE_LEN && slotDate[len] != '\0')
            len++;
        if (len > 0)
            memcpy(entry.date, slotDate, len);
        entry.date[len] = '\0';
    }
}

// Copies cached slot state, name, and date into caller buffers when valid.
inline bool PortSaveSlotCacheLoad(const PortSaveSlotCache *cache, int slot, int *slotState, char *slotName,
                                  size_t slotNameCap, char *slotDate, size_t slotDateCap)
{
    if (!cache || slot < 0 || slot >= PORT_SAVE_SLOT_MAX_SLOTS)
        return false;
    const PortSaveSlotCacheEntry &entry = cache->entries[slot];
    if (!entry.valid)
        return false;
    if (slotState)
        *slotState = entry.slotState;
    if (slotName && slotNameCap > 0)
    {
        const size_t maxNameBytes = (size_t)PORT_SAVE_SLOT_MAX_NAME_LEN;
        size_t copyBytes = slotNameCap < maxNameBytes ? slotNameCap : maxNameBytes;
        memcpy(slotName, entry.name, copyBytes);
        slotName[copyBytes - 1] = '\0';
    }
    if (slotDate && slotDateCap > 0)
    {
        const size_t maxDateBytes = (size_t)PORT_SAVE_SLOT_MAX_DATE_LEN;
        size_t copyBytes = slotDateCap < maxDateBytes ? slotDateCap : maxDateBytes;
        memcpy(slotDate, entry.date, copyBytes);
        slotDate[copyBytes - 1] = '\0';
    }
    return true;
}

#endif
