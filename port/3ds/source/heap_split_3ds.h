#ifndef GTASA_3DS_HEAP_SPLIT_H
#define GTASA_3DS_HEAP_SPLIT_H

#include "memory_3ds.h"

// Heap minimum: logical budget plus main stack.
// task-6.62: superseded, no margin above the budget
// #define GTASA_3DS_HEAP_MIN (GTASA_3DS_HEAP_BUDGET + GTASA_3DS_MAIN_STACK_SIZE)
// task-6.62: 1 MiB more keeps 5 MiB free
// - reduced grant, laps: 4,993 KiB free at 49 MiB
#define GTASA_3DS_HEAP_MARGIN (1024 * 1024)
#define GTASA_3DS_HEAP_MIN (GTASA_3DS_HEAP_BUDGET + GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_MARGIN)

// Linear minimum from measured use:
// - texture cap 16 MiB
// - gfx framebuffers 1,612,800 bytes
// - citro3d command buffer 262,144 bytes
// - audio output 8,192 bytes
// - headroom 256 KiB, 18.1 MiB total, rounded up
// - task-6.28: now an 11 MiB pool plus the reserve
#define GTASA_3DS_LINEAR_MIN (19 * 1024 * 1024)

// task-6.28: pools sized from the split
// - linear reserve: everything but textures, 6.2 MB measured
// - heap reserve: everything but streaming, 27-28 MB measured
#define GTASA_3DS_LINEAR_RESERVE (8 * 1024 * 1024)
#define GTASA_3DS_HEAP_RESERVE (28 * 1024 * 1024)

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
    // task-6.28: texture pool and streaming counter
    unsigned int texture;
    unsigned int streaming;
};

// granted: memory left after the image is committed.
PortHeapSplit PortHeapSplitForGrant(unsigned int granted);
// task-6.49: both pools again under other caps
// - same reserves; a cap above the room is cut
void PortHeapSplitSetCaps(PortHeapSplit *split, unsigned int textureCap, unsigned int streamingCap);
const char *PortHeapModeName(PortHeapMode mode);

// Defined in heap_grant_3ds.cpp.
// Report returns false when the grant is below the minimum.
bool PortHeapGrantReport();
void PortHeapGrantHalt();

#endif
