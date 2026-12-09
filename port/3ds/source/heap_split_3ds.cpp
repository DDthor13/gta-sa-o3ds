#include "heap_split_3ds.h"

namespace {

const unsigned int PAGE_MASK = 0xFFF;

// What remains after the reserve, capped
unsigned int Pool(unsigned int size, unsigned int reserve, unsigned int cap)
{
    if (size <= reserve)
        return 0;
    return size - reserve < cap ? size - reserve : cap;
}

}  // namespace

PortHeapSplit PortHeapSplitForGrant(unsigned int granted)
{
    PortHeapSplit split;
    granted &= ~PAGE_MASK;
    split.granted = granted;
    split.required = GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_MIN;
    split.heap = 0;
    split.linear = 0;
    split.mode = PORT_HEAP_TOO_SMALL;

    if (granted >= GTASA_3DS_HEAP_MIN + GTASA_3DS_LINEAR_HEAP_SIZE) {
        // full: fixed linear, heap takes the rest
        split.mode = PORT_HEAP_FULL;
        split.linear = GTASA_3DS_LINEAR_HEAP_SIZE;
        split.heap = granted - split.linear;
    } else if (granted >= split.required) {
        // reduced: heap minimum, linear takes the rest
        split.mode = PORT_HEAP_REDUCED;
        split.heap = GTASA_3DS_HEAP_MIN;
        split.linear = granted - split.heap;
    } else if (granted >= GTASA_3DS_SCREEN_HEAP + GTASA_3DS_SCREEN_LINEAR) {
        split.mode = PORT_HEAP_INSUFFICIENT;
        split.heap = GTASA_3DS_SCREEN_HEAP;
        split.linear = GTASA_3DS_SCREEN_LINEAR;
    }
    // task-6.28: the game runs only full or reduced
    // task-6.49: superseded inline pool sizing
    // split.texture = 0;
    // split.streaming = 0;
    // if (split.mode == PORT_HEAP_FULL || split.mode == PORT_HEAP_REDUCED) {
    //     split.texture = Pool(split.linear, GTASA_3DS_LINEAR_RESERVE, GTASA_3DS_TEXTURE_BUDGET);
    //     split.streaming = Pool(split.heap, GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_RESERVE,
    //                            GTASA_3DS_STREAMING_MEMORY_BUDGET);
    // }
    PortHeapSplitSetCaps(&split, GTASA_3DS_TEXTURE_BUDGET, GTASA_3DS_STREAMING_MEMORY_BUDGET);
    return split;
}

void PortHeapSplitSetCaps(PortHeapSplit *split, unsigned int textureCap, unsigned int streamingCap)
{
    split->texture = 0;
    split->streaming = 0;
    if (split->mode == PORT_HEAP_FULL || split->mode == PORT_HEAP_REDUCED) {
        split->texture = Pool(split->linear, GTASA_3DS_LINEAR_RESERVE, textureCap);
        split->streaming = Pool(split->heap, GTASA_3DS_MAIN_STACK_SIZE + GTASA_3DS_HEAP_RESERVE, streamingCap);
    }
}

const char *PortHeapModeName(PortHeapMode mode)
{
    switch (mode) {
    case PORT_HEAP_FULL:
        return "full";
    case PORT_HEAP_REDUCED:
        return "reduced";
    case PORT_HEAP_INSUFFICIENT:
        return "insufficient";
    default:
        return "too small";
    }
}
