#ifndef GTASA_3DS_LOOKUP_H
#define GTASA_3DS_LOOKUP_H

#include <stdint.h>

// task-6.103: name lookups of the level load by key
// - the scans' results: a key's slots nearest a position
// - a window opens it; the next lookup fills it
// - main thread; filled from the table it stands for
enum PortLookupTable {
    // CModelInfo's table, while no model is added or renamed
    PORT_LOOKUP_MODELS,
    // CTxdStore's pool; its adds and removes keep it current
    PORT_LOOKUP_TXDS,
    PORT_LOOKUP_TABLES
};

void PortLookupOpen(int table);
// Frees it; lookups scan again
void PortLookupClose(int table);
// Open and not filled
bool PortLookupWanted(int table);
// Open and filled
bool PortLookupReady(int table);
// Before the adds of a fill; false: lookups scan
bool PortLookupStart(int table, int slots);
// A slot's key; ignored when not ready
void PortLookupAdd(int table, uint32_t key, int slot);
// The key's slots nearest from
// - below: the largest at or under from, or -1
// - above: the smallest at or over from, or -1
void PortLookupFind(int table, uint32_t key, int from, int *below, int *above);
// A slot removed: filled again at the next lookup
void PortLookupDrop(int table);

#endif
