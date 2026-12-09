#include "diagnostics_screen_3ds.h"

#include <3ds.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "memory_3ds.h"

namespace {

int failures;
int initCount;
bool gfxReady;
u64 hostNow;
char text[8192];
PrintConsole console;
u8 bottomFrame[240 * 320 * 2];
int flushCount;
int presentCount;
int presentWithoutFlush;
int topCalls;
int hasStereoCalls;
bool flushPending;
u32 lastFlushSize;
const void *lastFlushAddress;
char textAtFlush[8192];

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

bool Contains(const char *value)
{
    return strstr(text, value) != NULL;
}

}  // namespace

extern "C" u64 osGetTime() { return hostNow; }
extern "C" u64 svcGetSystemTick() { return hostNow; }
unsigned long long PortNanoseconds() { return hostNow * 1000000; }
extern "C" void LightLock_Init(LightLock *) {}
extern "C" void LightLock_Lock(LightLock *) {}
extern "C" void LightLock_Unlock(LightLock *) {}

extern "C" void gfxInitDefault() { gfxReady = true; }

extern "C" u8 *gfxGetFramebuffer(gfxScreen_t screen, gfx3dSide_t, u16 *width, u16 *height)
{
    CHECK(screen == GFX_BOTTOM);
    *width = 240;
    *height = 320;
    return bottomFrame;
}

extern "C" GSPGPU_FramebufferFormat gfxGetScreenFormat(gfxScreen_t screen)
{
    CHECK(screen == GFX_BOTTOM);
    return GSP_RGB565_OES;
}

extern "C" u32 gspGetBytesPerPixel(GSPGPU_FramebufferFormat format) { return format == GSP_RGB565_OES ? 2 : 3; }

extern "C" Result GSPGPU_FlushDataCache(const void *address, u32 size)
{
    flushCount++;
    flushPending = true;
    lastFlushAddress = address;
    lastFlushSize = size;
    memcpy(textAtFlush, text, sizeof(text));
    return 0;
}

extern "C" void gfxScreenSwapBuffers(gfxScreen_t screen, bool hasStereo)
{
    presentCount++;
    if (screen != GFX_BOTTOM)
        topCalls++;
    if (hasStereo)
        hasStereoCalls++;
    if (!flushPending)
        presentWithoutFlush++;
    flushPending = false;
}

extern "C" PrintConsole *consoleInit(gfxScreen_t, PrintConsole *)
{
    CHECK(gfxReady);
    initCount++;
    return &console;
}

extern "C" int consoleClear()
{
    text[0] = '\0';
    return 0;
}

extern "C" int iprintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    size_t used = strlen(text);
    int result = vsnprintf(text + used, sizeof(text) - used, format, args);
    va_end(args);
    return result;
}

extern "C" void PortMemoryGetUsage(PortMemoryUsage *usage)
{
    usage->freeHeap = 4096;
    usage->freeLinear = 8192;
    usage->freeVram = 16384;
    usage->streamingResident = 2048;
    usage->streamingBuffers = 1024;
    usage->failedAllocations = 0;
    usage->degradedTextures = 3;
    usage->degradedBytes = 5120;
}

int main()
{
    PortDiagScreenInit();
    CHECK(initCount == 1);
    CHECK(Contains("state: startup"));
    // One refresh: bottom-only flush of the finished text, then present.
    CHECK(flushCount == 1 && presentCount == 1);
    CHECK(lastFlushAddress == bottomFrame && lastFlushSize == 240 * 320 * 2);
    CHECK(strcmp(textAtFlush, text) == 0);
    CHECK(topCalls == 0 && hasStereoCalls == 0 && presentWithoutFlush == 0);

    PortDiagScreenState("GS_INIT_ONCE");
    hostNow = 500;
    PortDiagScreenFrame(hostNow * 1000000);
    CHECK(Contains("state: startup"));
    // A throttled call neither flushes nor presents.
    CHECK(flushCount == 1 && presentCount == 1);

    hostNow = 1100;
    PortDiagScreenFrame(1000000000);
    CHECK(Contains("state: GS_INIT_ONCE"));
    CHECK(Contains("frame: 100.000 ms #2"));
    CHECK(Contains("heap free: 4 KiB, 0 failed"));
    CHECK(Contains("linear free: 8 KiB"));
    CHECK(Contains("VRAM free: 16 KiB"));
    CHECK(Contains("stream: 2 + 1 KiB"));
    CHECK(Contains("degraded: 3 tex, 5 KiB"));
    CHECK(flushCount == 2 && presentCount == 2);
    CHECK(strcmp(textAtFlush, text) == 0);

    hostNow = 1200;
    PortDiagScreenFailure("asset open", "models/gta3.img", 2);
    CHECK(Contains("last failure:"));
    CHECK(Contains("asset open errno=2 models/gta3.img"));

    hostNow = 1300;
    PortDiagScreenFailure("second failure", "data/gta.dat", 3);
    CHECK(Contains("asset open errno=2 models/gta3.img"));
    CHECK(!Contains("second failure"));

    hostNow = 2200;
    PortDiagScreenState("GS_FRONTEND");
    CHECK(Contains("state: GS_FRONTEND"));
    CHECK(Contains("second failure errno=3 data/gta.dat"));

    hostNow = 3000;
    PortDiagScreenReset();
    CHECK(initCount == 2);
    CHECK(Contains("state: GS_FRONTEND"));
    CHECK(Contains("second failure errno=3 data/gta.dat"));

    hostNow = 4000;
    PortDiagScreenGrant("grant 98304 of 126976 KiB (full)\nheap 36864 KiB, linear 61440 KiB");
    CHECK(Contains("grant 98304 of 126976 KiB (full)"));
    CHECK(Contains("heap 36864 KiB, linear 61440 KiB"));
    hostNow = 5200;
    PortDiagScreenState("GS_PLAYING_GAME");
    CHECK(Contains("state: GS_PLAYING_GAME"));
    CHECK(Contains("grant 98304 of 126976 KiB (full)"));
    CHECK(Contains("second failure errno=3 data/gta.dat"));

    CHECK(flushCount == presentCount);
    CHECK(topCalls == 0 && hasStereoCalls == 0 && presentWithoutFlush == 0);
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all bottom-screen diagnostics checks passed\n");
    return 0;
}
