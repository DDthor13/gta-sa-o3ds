#ifndef GTASA_3DS_HOST_STUB_3DS_H
#define GTASA_3DS_HOST_STUB_3DS_H

#include <stdint.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
enum MemRegion { MEMREGION_APPLICATION = 1 };

struct PrintConsole { int unused; };
typedef int LightLock;
enum gfxScreen_t { GFX_BOTTOM = 1 };

extern "C" void LightLock_Init(LightLock *lock);
extern "C" void LightLock_Lock(LightLock *lock);
extern "C" void LightLock_Unlock(LightLock *lock);
extern "C" u32 osGetMemRegionFree(MemRegion region);
extern "C" u32 envGetHeapSize();
extern "C" u32 envGetLinearHeapSize();
extern "C" u32 linearSpaceFree();
extern "C" u32 vramSpaceFree();
extern "C" u64 osGetTime();
extern "C" void gfxInitDefault();
extern "C" PrintConsole *consoleInit(gfxScreen_t screen, PrintConsole *console);
extern "C" int consoleClear();
extern "C" int iprintf(const char *format, ...);

#endif
