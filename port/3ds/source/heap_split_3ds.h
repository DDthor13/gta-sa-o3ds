#ifndef GTASA_3DS_HEAP_SPLIT_H
#define GTASA_3DS_HEAP_SPLIT_H

#include "memory_3ds.h"

// Heap minimum: logical budget plus main stack.
#define GTASA_3DS_HEAP_MIN (GTASA_3DS_HEAP_BUDGET + GTASA_3DS_MAIN_STACK_SIZE)

// Linear minimum from measured use:
// - texture cap 16 MiB
// - gfx framebuffers 1,612,800 bytes
// - citro3d command buffer 262,144 bytes
// - audio output 8,192 bytes
// - headroom 256 KiB, 18.1 MiB total, rounded up
#define GTASA_3DS_LINEAR_MIN (19 * 1024 * 1024)

// Message-only start: gfx, bottom console, main stack.
#define GTASA_3DS_SCREEN_HEAP (4 * 1024 * 1024)
#define GTASA_3DS_SCREEN_LINEAR (2 * 1024 * 1024)

enum PortHeapMode {
    PORT_HEAP_FULL,
    PORT_HEAP_REDUCED,
    PORT_HEAP_INSUFFICIENT,
    PORT_HEAP_TOO_SMALL
};

struct PortHeapSplit {
    unsigned int granted;
    unsigned int required;
    unsigned int heap;
    unsigned int linear;
    PortHeapMode mode;
};

// granted: memory left after the image is committed.
PortHeapSplit PortHeapSplitForGrant(unsigned int granted);
const char *PortHeapModeName(PortHeapMode mode);

// Defined in heap_grant_3ds.cpp.
// Report returns false when the grant is below the minimum.
bool PortHeapGrantReport();
void PortHeapGrantHalt();

#endif
