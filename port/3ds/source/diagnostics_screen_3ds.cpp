#include "diagnostics_screen_3ds.h"

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN

#include <3ds.h>

#include "platform/platform.h"
#include "memory_3ds.h"

#include <stdio.h>
#include <string.h>

namespace {

const unsigned long long UPDATE_PERIOD_MS = 1000;

LightLock screenLock;
bool screenReady;
char currentState[48] = "startup";
char lastFailure[160];
char grantText[128];
// task-8.5: frame cost counters
char countersText[480];
unsigned long long countersTicks;
unsigned long long lastUpdate;
unsigned long long lastFrameNs;
// Stops when the main loop stops
unsigned long frameCount;

// task-5.10: libctru flushes only on newline.
// Flush the bottom framebuffer, then present it.
void PresentBottom()
{
    u16 width = 0, height = 0;
    u8 *frame = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
    GSPGPU_FlushDataCache(frame, (u32)width * height * gspGetBytesPerPixel(gfxGetScreenFormat(GFX_BOTTOM)));
    gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

void Render(bool force)
{
    if (!screenReady)
        return;
    unsigned long long now = osGetTime();
    if (!force && now - lastUpdate < UPDATE_PERIOD_MS)
        return;
    lastUpdate = now;

    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    consoleClear();
    iprintf("state: %s\n", currentState);
    iprintf("frame: %llu.%03llu ms #%lu\n", lastFrameNs / 1000000, (lastFrameNs % 1000000) / 1000, frameCount);
    iprintf("heap free: %lu KiB, %u failed\n", (unsigned long)(usage.freeHeap / 1024), usage.failedAllocations);
    iprintf("linear free: %lu KiB\n", (unsigned long)(usage.freeLinear / 1024));
    iprintf("VRAM free: %lu KiB\n", (unsigned long)(usage.freeVram / 1024));
    iprintf("stream: %lu + %lu KiB\n", (unsigned long)(usage.streamingResident / 1024),
            (unsigned long)(usage.streamingBuffers / 1024));
    iprintf("degraded: %u tex, %lu KiB\n", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
    if (countersText[0]) {
        unsigned long long start = svcGetSystemTick();
        iprintf("%s", countersText);
        countersTicks = svcGetSystemTick() - start;
    }
    if (grantText[0])
        iprintf("%s\n", grantText);
    if (lastFailure[0])
        iprintf("last failure:\n%s\n", lastFailure);
    PresentBottom();
}

void LockScreen()
{
    if (!screenReady) {
        LightLock_Init(&screenLock);
        screenReady = true;
    }
    LightLock_Lock(&screenLock);
}

}  // namespace

void PortDiagScreenInit()
{
    LockScreen();
    // task-5.7: console needs gfx allocators
    gfxInitDefault();
    consoleInit(GFX_BOTTOM, NULL);
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenReset()
{
    LockScreen();
    consoleInit(GFX_BOTTOM, NULL);
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenState(const char *state)
{
    LockScreen();
    snprintf(currentState, sizeof(currentState), "%s", state ? state : "unknown");
    Render(false);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenFailure(const char *operation, const char *path, int error)
{
    LockScreen();
    bool firstFailure = lastFailure[0] == '\0';
    snprintf(lastFailure, sizeof(lastFailure), "%s errno=%d %.96s", operation, error, path ? path : "<null>");
    Render(firstFailure);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenGrant(const char *text)
{
    LockScreen();
    snprintf(grantText, sizeof(grantText), "%s", text ? text : "");
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenCounters(const char *text)
{
    LockScreen();
    snprintf(countersText, sizeof(countersText), "%s", text ? text : "");
    LightLock_Unlock(&screenLock);
}

unsigned long long PortDiagScreenCountersTicks()
{
    LockScreen();
    unsigned long long ticks = countersTicks;
    countersTicks = 0;
    LightLock_Unlock(&screenLock);
    return ticks;
}

void PortDiagScreenFrame(unsigned long long frameStartNs)
{
    LockScreen();
    lastFrameNs = frameStartNs ? PortNanoseconds() - frameStartNs : 0;
    frameCount++;
    Render(false);
    LightLock_Unlock(&screenLock);
}

#endif
