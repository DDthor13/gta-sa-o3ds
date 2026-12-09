#ifndef GTASA_3DS_HOST_STUB_3DS_H
#define GTASA_3DS_HOST_STUB_3DS_H

#include <stdint.h>

typedef uint8_t u8;
typedef uint32_t u32;
enum MemRegion { MEMREGION_APPLICATION = 1 };

extern "C" u32 osGetMemRegionFree(MemRegion region);
extern "C" u32 linearSpaceFree();
extern "C" u32 vramSpaceFree();

#endif
