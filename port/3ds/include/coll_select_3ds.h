#ifndef GTASA_3DS_COLL_SELECT_H
#define GTASA_3DS_COLL_SELECT_H

#include <stddef.h>

// Short lists of the triangles a moving bound sphere can touch in one collision model:
// - a list is taken for a wider sphere, in the order of the full scan
// - it serves every sphere that lies inside the wider one
// - each use runs the full scan's own tests on the listed triangles
// - a triangle left out fails those tests for every sphere served

// Entries are kept in pairs, 128 of them; the table takes 14912 bytes.
const int PORT_COLL_SELECT_SETS = 64;
const int PORT_COLL_SELECT_WAYS = 2;
const int PORT_COLL_SELECT_TRIANGLES = 32;
const int PORT_COLL_SELECT_SECTIONS = 6;
// Models with fewer triangles are always scanned.
const int PORT_COLL_SELECT_MIN_TRIANGLES = 24;
// Widening of the sphere in metres.
const float PORT_COLL_SELECT_MARGIN = 1.0f;
// More widening for the scan alone, far above the rounding of its tests.
const float PORT_COLL_SELECT_SLACK = 0.02f;
// Radii in metres past which the full scan is used.
const float PORT_COLL_SELECT_MAX_RADIUS = 64.0f;
// Uses that make taking the next list at once worth its scan.
const int PORT_COLL_SELECT_WORTH = 2;

enum PortCollSelectUse {
    // Run the full scan
    PORT_COLL_SELECT_SCAN,
    // Take a new list, then use it
    PORT_COLL_SELECT_FILL,
    // Use the list
    PORT_COLL_SELECT_REUSE
};

enum PortCollSelectState {
    // Only the place is known, from one full scan
    PORT_COLL_SELECT_SEEN,
    PORT_COLL_SELECT_LISTED,
    // More triangles or sections than fit
    PORT_COLL_SELECT_FULL
};

struct PortCollSelectEntry {
    // The mover is a hint for the search and proves nothing.
    const void *mover;
    const void *model;
    const void *planes;
    float x, y, z;
    // Radius of the wider sphere
    float reach;
    unsigned char state;
    unsigned char uses;
    unsigned char sections;
    unsigned char triangles;
    unsigned short section[PORT_COLL_SELECT_SECTIONS];
    // End of each section's triangles in the list
    unsigned char end[PORT_COLL_SELECT_SECTIONS];
    unsigned short triangle[PORT_COLL_SELECT_TRIANGLES];
};

struct PortCollSelectTable {
    PortCollSelectEntry entries[PORT_COLL_SELECT_SETS][PORT_COLL_SELECT_WAYS];
    // The way used last in each pair
    unsigned char recent[PORT_COLL_SELECT_SETS];
};

inline int PortCollSelectSet(const void *mover, const void *model)
{
    unsigned hash = (unsigned)((size_t)mover >> 4) * 2654435761u;
    hash = (hash ^ (unsigned)((size_t)model >> 4)) * 2654435761u;
    return (int)(hash >> 16) & (PORT_COLL_SELECT_SETS - 1);
}

inline bool PortCollSelectHolds(const PortCollSelectEntry &entry, float x, float y, float z, float radius)
{
    const float spare = entry.reach - radius;
    const float dx = x - entry.x, dy = y - entry.y, dz = z - entry.z;
    // A value that is not a number fails here.
    return radius >= 0.0f && spare >= 0.0f && dx * dx + dy * dy + dz * dz <= spare * spare;
}

// Finds what to do for a sphere, and the entry to do it with.
inline PortCollSelectUse PortCollSelectFind(PortCollSelectTable *table, const void *mover, const void *model,
                                            const void *planes, float x, float y, float z, float radius,
                                            PortCollSelectEntry **found)
{
    *found = NULL;
    if (!(radius >= 0.0f && radius <= PORT_COLL_SELECT_MAX_RADIUS))
        return PORT_COLL_SELECT_SCAN;
    const int set = PortCollSelectSet(mover, model);
    PortCollSelectEntry *entry = NULL;
    for (int way = 0; way < PORT_COLL_SELECT_WAYS && !entry; way++) {
        PortCollSelectEntry *kept = &table->entries[set][way];
        if (kept->mover == mover && kept->model == model && kept->planes == planes) {
            entry = kept;
            table->recent[set] = (unsigned char)way;
        }
    }
    bool fill = false;
    if (!entry) {
        const int way = table->recent[set] ? 0 : 1;
        table->recent[set] = (unsigned char)way;
        entry = &table->entries[set][way];
    } else if (PortCollSelectHolds(*entry, x, y, z, radius)) {
        *found = entry;
        if (entry->state == PORT_COLL_SELECT_FULL)
            return PORT_COLL_SELECT_SCAN;
        if (entry->state == PORT_COLL_SELECT_LISTED) {
            if (entry->uses < 255)
                entry->uses++;
            return PORT_COLL_SELECT_REUSE;
        }
        fill = true;
    } else {
        fill = entry->state == PORT_COLL_SELECT_LISTED && entry->uses >= PORT_COLL_SELECT_WORTH;
    }
    *found = entry;
    entry->mover = mover;
    entry->model = model;
    entry->planes = planes;
    entry->x = x;
    entry->y = y;
    entry->z = z;
    entry->reach = radius + PORT_COLL_SELECT_MARGIN;
    entry->state = fill ? PORT_COLL_SELECT_LISTED : PORT_COLL_SELECT_SEEN;
    entry->uses = 0;
    entry->sections = 0;
    entry->triangles = 0;
    return fill ? PORT_COLL_SELECT_FILL : PORT_COLL_SELECT_SCAN;
}

// Adds a triangle of the scan; false when the list cannot hold it, which ends the list.
inline bool PortCollSelectAdd(PortCollSelectEntry *entry, int section, int triangle)
{
    const bool open = entry->sections && entry->section[entry->sections - 1] == section;
    if (entry->triangles >= PORT_COLL_SELECT_TRIANGLES || triangle > 0xffff || section > 0xffff ||
        (!open && entry->sections >= PORT_COLL_SELECT_SECTIONS)) {
        entry->state = PORT_COLL_SELECT_FULL;
        return false;
    }
    if (!open)
        entry->section[entry->sections++] = (unsigned short)section;
    entry->triangle[entry->triangles++] = (unsigned short)triangle;
    entry->end[entry->sections - 1] = entry->triangles;
    return true;
}

// Drops the lists of a model whose triangles or planes change or go.
inline void PortCollSelectForget(PortCollSelectTable *table, const void *model)
{
    for (int set = 0; set < PORT_COLL_SELECT_SETS; set++)
        for (int way = 0; way < PORT_COLL_SELECT_WAYS; way++)
            if (table->entries[set][way].model == model)
                table->entries[set][way].model = NULL;
}

#ifdef GTASA_3DS_COLL_SELECT
void PortCollSelectModelChanged(const void *model);
#define PORT_COLL_SELECT_CHANGED(model) PortCollSelectModelChanged(model)
#else
#define PORT_COLL_SELECT_CHANGED(model)
#endif

#ifdef GTASA_3DS_COLL_SELECT_CHECK
// Check builds run both selections every time, use the full one and count where they differ.
void PortCollSelectCheckCount(PortCollSelectUse use, int scanned, int looked, int picked, bool differ);
// Logs the counts since the start of the run.
void PortCollSelectCheckWrite(const char *label);
#endif

#endif
