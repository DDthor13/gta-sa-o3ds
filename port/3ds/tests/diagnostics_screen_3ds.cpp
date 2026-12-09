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
// Console model: 30 rows of 40 columns
char screen[30][41];
char screenAtFlush[30][41];
int cursorRow;
int cursorColumn;
int prints;
int clears;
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

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

bool Contains(const char *value)
{
    for (int row = 0; row < 30; row++)
        if (strstr(screen[row], value))
            return true;
    return false;
}

void ClearScreen()
{
    for (int row = 0; row < 30; row++) {
        memset(screen[row], ' ', 40);
        screen[row][40] = '\0';
    }
    cursorRow = cursorColumn = 0;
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
    memcpy(screenAtFlush, screen, sizeof(screen));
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
    ClearScreen();
    return &console;
}

extern "C" int consoleClear()
{
    clears++;
    ClearScreen();
    return 0;
}

// Cursor escapes, newlines and plain characters
extern "C" int iprintf(const char *format, ...)
{
    char output[512];
    va_list args;
    va_start(args, format);
    int result = vsnprintf(output, sizeof(output), format, args);
    va_end(args);
    prints++;
    for (const char *p = output; *p;) {
        int row, column, used = 0;
        if (*p == '\x1b' && sscanf(p, "\x1b[%d;%dH%n", &row, &column, &used) == 2 && used) {
            cursorRow = row - 1;
            cursorColumn = column - 1;
            p += used;
            continue;
        }
        if (*p == '\n') {
            cursorRow++;
            cursorColumn = 0;
        } else {
            CHECK(cursorRow >= 0 && cursorRow < 30 && cursorColumn < 40);
            if (cursorRow >= 0 && cursorRow < 30 && cursorColumn < 40)
                screen[cursorRow][cursorColumn] = *p;
            cursorColumn++;
        }
        p++;
    }
    return result;
}

extern "C" void PortMemoryGetUsage(PortMemoryUsage *usage)
{
    usage->freeHeap = 4096;
    usage->freeLinear = 8192;
    usage->freeVram = 16384;
    usage->streamingResident = 2048;
    usage->streamingBuffers = 1024;
    usage->streamingBudget = 20480 * 1024;
    usage->textureUsed = 7168;
    usage->textureQueued = 3072;
    usage->textureBudget = 32768 * 1024;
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
    CHECK(memcmp(screenAtFlush, screen, sizeof(screen)) == 0);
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
    // task-6.28: superseded single streaming figure
    // CHECK(Contains("stream: 2 + 1 KiB"));
    // CHECK(Contains("degraded: 3 tex, 5 KiB"));
    CHECK(Contains("tex pool: 7/32768 KiB, 3 queued"));
    CHECK(Contains("stream: 2/20480 KiB + 1 buf"));
    CHECK(Contains("substituted: 3 tex, 5 KiB"));
    CHECK(flushCount == 2 && presentCount == 2);
    CHECK(memcmp(screenAtFlush, screen, sizeof(screen)) == 0);

    hostNow = 1200;
    PortDiagScreenFailure("asset open", "models/gta3.img", 2);
    CHECK(Contains("last failure:"));
    CHECK(Contains("asset open errno=2 models/gta3.img"));

    hostNow = 1300;
    PortDiagScreenFailure("second failure", "data/gta.dat", 3);
    CHECK(Contains("asset open errno=2 models/gta3.img"));
    CHECK(!Contains("second failure"));

    hostNow = 2200;
    prints = 0;
    PortDiagScreenState("GS_FRONTEND");
    // Only the state and failure rows changed
    CHECK(prints == 2);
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

    // task-8.7: the active scale stays on screen with the other rows
    CHECK(!Contains("draw scale:"));
    PortDiagScreenDrawDistance("0.700 file");
    CHECK(Contains("draw scale: 0.700 file"));
    hostNow = 6400;
    PortDiagScreenState("GS_PLAYING_GAME");
    CHECK(Contains("draw scale: 0.700 file"));
    CHECK(Contains("second failure errno=3 data/gta.dat"));

    // task-8.8: the update split shows below the counter lines, three rows
    CHECK(!Contains("st 1.0"));
    PortDiagScreenUpdateSplit("st 1.0 sc 0.8 pd 3.1 vh 2.0 an 1.5\nco 0.1 wd 0.2 vs 0.3 pr 0.4 au 0.5\nfx 0.6 cm 0.7 ot 2.2");
    // task-8.9: thread rows show on the next refresh
    PortDiagScreenThreads("cores: mix 2 cd 2 ogg 2\nbusy %: mix 3.1 cd 0.4 ogg 9.9");
    CHECK(!Contains("cores: mix 2 cd 2 ogg 2"));
    hostNow = 7600;
    PortDiagScreenState("GS_PLAYING_GAME");
    CHECK(Contains("st 1.0 sc 0.8 pd 3.1 vh 2.0 an 1.5"));
    CHECK(Contains("co 0.1 wd 0.2 vs 0.3 pr 0.4 au 0.5"));
    CHECK(Contains("fx 0.6 cm 0.7 ot 2.2"));
    CHECK(Contains("cores: mix 2 cd 2 ogg 2"));
    CHECK(Contains("busy %: mix 3.1 cd 0.4 ogg 9.9"));
    CHECK(Contains("draw scale: 0.700 file"));
    CHECK(Contains("second failure errno=3 data/gta.dat"));

    // task-6.43: the skinning jobs row follows
    PortDiagScreenSkinJobs("sk jobs 3.2 inl 0.1 wait 0.2 wk 2.9");
    hostNow = 8800;
    PortDiagScreenState("GS_PLAYING_GAME");
    CHECK(Contains("sk jobs 3.2 inl 0.1 wait 0.2 wk 2.9"));
    CHECK(Contains("busy %: mix 3.1 cd 0.4 ogg 9.9"));
    CHECK(Contains("second failure errno=3 data/gta.dat"));

    CHECK(flushCount == presentCount);
    // Rows are overwritten, never cleared
    CHECK(clears == 0);
    CHECK(topCalls == 0 && hasStereoCalls == 0 && presentWithoutFlush == 0);
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all bottom-screen diagnostics checks passed\n");
    return 0;
}
