#ifndef GTASA_3DS_STREAM_FAILURE_H
#define GTASA_3DS_STREAM_FAILURE_H

#include <string.h>

// Sparse failure tracker that logs repeated conversion errors at power-of-two counts.
#define PORT_STREAM_FAILURE_SLOTS 16

struct PortStreamFailures {
    int index[PORT_STREAM_FAILURE_SLOTS];
    unsigned int count[PORT_STREAM_FAILURE_SLOTS];
    unsigned int used;   // slots filled so far
    unsigned int next;   // slot replaced next when full
    unsigned int total;  // every failure since the start
};

// Start state: no resource remembered
static inline void PortStreamFailuresReset(PortStreamFailures *table)
{
    memset(table, 0, sizeof(*table));
}

// One failure of this resource
// - returns its count so far, from 1
// - *write: true at counts 1, 2, 4, 8, 16, ...
static inline unsigned int PortStreamFailureNote(PortStreamFailures *table, int index, bool *write)
{
    table->total++;
    unsigned int slot;
    for (slot = 0; slot < table->used; slot++)
        if (table->index[slot] == index)
            break;

    if (slot == table->used) {
        if (table->used < PORT_STREAM_FAILURE_SLOTS)
            table->used++;
        else {
            slot = table->next;
            table->next = (table->next + 1) % PORT_STREAM_FAILURE_SLOTS;
        }
        table->index[slot] = index;
        table->count[slot] = 0;
    }

    unsigned int count = ++table->count[slot];
    *write = count != 0 && (count & (count - 1)) == 0;
    return count;
}

#endif
