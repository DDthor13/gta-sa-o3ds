#include "lookup_3ds.h"

#include <stdlib.h>

namespace {

// Linear probing; no entry is ever deleted
// - a removed slot empties the whole table
const uint16_t EMPTY_SLOT = 0xffff;

struct LookupState {
    bool open;
    bool ready;
    uint32_t mask;
    uint32_t *keys;
    uint16_t *slots;
};

LookupState tables[PORT_LOOKUP_TABLES];

uint32_t Bucket(const LookupState &state, uint32_t key)
{
    // Keys are hashes; mixed for the low bits
    return (key * 2654435761u >> 7) & state.mask;
}

void Release(LookupState &state)
{
    free(state.keys);
    free(state.slots);
    state.keys = NULL;
    state.slots = NULL;
    state.ready = false;
}

bool Valid(int table)
{
    return table >= 0 && table < PORT_LOOKUP_TABLES;
}

}  // namespace

void PortLookupOpen(int table)
{
    if (!Valid(table))
        return;
    Release(tables[table]);
    tables[table].open = true;
}

void PortLookupClose(int table)
{
    if (!Valid(table))
        return;
    Release(tables[table]);
    tables[table].open = false;
}

bool PortLookupWanted(int table)
{
    return Valid(table) && tables[table].open && !tables[table].ready;
}

bool PortLookupReady(int table)
{
    return Valid(table) && tables[table].ready;
}

bool PortLookupStart(int table, int slots)
{
    if (!PortLookupWanted(table) || slots <= 0 || slots >= EMPTY_SLOT)
        return false;
    LookupState &state = tables[table];
    // At most three quarters full
    uint32_t capacity = 16;
    while (capacity < (uint32_t)slots + (uint32_t)slots / 3 + 1)
        capacity *= 2;
    state.keys = static_cast<uint32_t *>(malloc(capacity * sizeof(uint32_t)));
    state.slots = static_cast<uint16_t *>(malloc(capacity * sizeof(uint16_t)));
    if (!state.keys || !state.slots) {
        // Scans from here to the close
        Release(state);
        state.open = false;
        return false;
    }
    for (uint32_t i = 0; i < capacity; i++)
        state.slots[i] = EMPTY_SLOT;
    state.mask = capacity - 1;
    state.ready = true;
    return true;
}

void PortLookupAdd(int table, uint32_t key, int slot)
{
    if (!PortLookupReady(table) || slot < 0 || slot >= EMPTY_SLOT)
        return;
    LookupState &state = tables[table];
    uint32_t i = Bucket(state, key);
    while (state.slots[i] != EMPTY_SLOT)
        i = (i + 1) & state.mask;
    state.keys[i] = key;
    state.slots[i] = (uint16_t)slot;
}

void PortLookupFind(int table, uint32_t key, int from, int *below, int *above)
{
    *below = -1;
    *above = -1;
    if (!PortLookupReady(table))
        return;
    const LookupState &state = tables[table];
    for (uint32_t i = Bucket(state, key); state.slots[i] != EMPTY_SLOT; i = (i + 1) & state.mask) {
        if (state.keys[i] != key)
            continue;
        int slot = state.slots[i];
        if (slot <= from && slot > *below)
            *below = slot;
        if (slot >= from && (*above < 0 || slot < *above))
            *above = slot;
    }
}

void PortLookupDrop(int table)
{
    if (!Valid(table) || !tables[table].ready)
        return;
    Release(tables[table]);
}
