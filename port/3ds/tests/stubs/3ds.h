#ifndef GTASA_3DS_HOST_STUB_3DS_H
#define GTASA_3DS_HOST_STUB_3DS_H

#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t Result;
typedef uint64_t u64;
enum MemRegion { MEMREGION_APPLICATION = 1 };
#define SYSCLOCK_ARM11 (16756991ULL * 16)
enum { GPU_TRIANGLES = 0 };

struct PrintConsole { int unused; };
typedef int LightLock;
enum gfxScreen_t { GFX_TOP = 0, GFX_BOTTOM = 1 };
enum gfx3dSide_t { GFX_LEFT = 0, GFX_RIGHT = 1 };
enum GSPGPU_FramebufferFormat { GSP_BGR8_OES = 1, GSP_RGB565_OES = 2 };

extern "C" void LightLock_Init(LightLock *lock);
extern "C" void LightLock_Lock(LightLock *lock);
extern "C" void LightLock_Unlock(LightLock *lock);
extern "C" u32 osGetMemRegionFree(MemRegion region);
extern "C" u32 envGetHeapSize();
extern "C" u32 envGetLinearHeapSize();
extern "C" u32 linearSpaceFree();
extern "C" u32 vramSpaceFree();
extern "C" u64 osGetTime();
extern "C" u64 svcGetSystemTick();
extern "C" void gfxInitDefault();
extern "C" u8 *gfxGetFramebuffer(gfxScreen_t screen, gfx3dSide_t side, u16 *width, u16 *height);
extern "C" GSPGPU_FramebufferFormat gfxGetScreenFormat(gfxScreen_t screen);
extern "C" u32 gspGetBytesPerPixel(GSPGPU_FramebufferFormat format);
extern "C" Result GSPGPU_FlushDataCache(const void *address, u32 size);
extern "C" void gfxScreenSwapBuffers(gfxScreen_t screen, bool hasStereo);
extern "C" PrintConsole *consoleInit(gfxScreen_t screen, PrintConsole *console);
extern "C" int consoleClear();
extern "C" int iprintf(const char *format, ...);

#endif
