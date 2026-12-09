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

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

bool Contains(const char *value)
{
    return strstr(text, value) != NULL;
}

}  // namespace

extern "C" u64 osGetTime() { return hostNow; }
unsigned long long PortNanoseconds() { return hostNow * 1000000; }
extern "C" void LightLock_Init(LightLock *) {}
extern "C" void LightLock_Lock(LightLock *) {}
extern "C" void LightLock_Unlock(LightLock *) {}

extern "C" void gfxInitDefault() { gfxReady = true; }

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

    PortDiagScreenState("GS_INIT_ONCE");
    hostNow = 500;
    PortDiagScreenFrame(hostNow * 1000000);
    CHECK(Contains("state: startup"));

    hostNow = 1100;
    PortDiagScreenFrame(1000000000);
    CHECK(Contains("state: GS_INIT_ONCE"));
    CHECK(Contains("frame: 100.000 ms #2"));
    CHECK(Contains("heap free: 4 KiB, 0 failed"));
    CHECK(Contains("linear free: 8 KiB"));
    CHECK(Contains("VRAM free: 16 KiB"));
    CHECK(Contains("stream: 2 + 1 KiB"));
    CHECK(Contains("degraded: 3 tex, 5 KiB"));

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

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all bottom-screen diagnostics checks passed\n");
    return 0;
}
