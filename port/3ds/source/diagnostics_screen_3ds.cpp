#include "diagnostics_screen_3ds.h"

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN

#include <3ds.h>

#include "platform/platform.h"
#include "memory_3ds.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace {

const unsigned long long UPDATE_PERIOD_MS = 1000;
// Bottom console: 320x240 pixels, 8x8 font
const int SCREEN_COLUMNS = 40;
const int SCREEN_ROWS = 30;

LightLock screenLock;
bool screenReady;
char currentState[48] = "startup";
char lastFailure[160];
char grantText[128];
// task-8.7: draw distance scale text
char drawDistanceText[48];
// task-8.9: thread cores and busy rows
char threadsText[96];
// task-6.43: skinning jobs row
char skinJobsText[48];
// task-8.5: frame cost counters
char countersText[480];
// task-8.8: update time per stage, three rows
char updateSplitText[160];
// task-6.29: superseded block print time
// unsigned long long countersTicks;
unsigned long long refreshTicks;
// Rows built this refresh, and rows on screen
char rows[SCREEN_ROWS][SCREEN_COLUMNS + 1];
char shown[SCREEN_ROWS][SCREEN_COLUMNS + 1];
int rowCount;
// False after consoleInit clears the screen
bool shownValid;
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

// Split at newlines, wrap at the screen width
void AddRows(const char *text)
{
    while (*text && rowCount < SCREEN_ROWS) {
        int length = 0;
        while (text[length] && text[length] != '\n' && length < SCREEN_COLUMNS)
            length++;
        memcpy(rows[rowCount], text, length);
        rows[rowCount][length] = '\0';
        rowCount++;
        text += length;
        if (*text == '\n')
            text++;
    }
}

void AddLine(const char *format, ...)
{
    char text[96];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    AddRows(text);
}

// task-6.29: superseded clear-and-print refresh
// - libctru flushes both framebuffers per newline
// void Render(bool force)
// {
//     if (!screenReady)
//         return;
//     unsigned long long now = osGetTime();
//     if (!force && now - lastUpdate < UPDATE_PERIOD_MS)
//         return;
//     lastUpdate = now;
//
//     PortMemoryUsage usage;
//     PortMemoryGetUsage(&usage);
//     consoleClear();
//     iprintf("state: %s\n", currentState);
//     iprintf("frame: %llu.%03llu ms #%lu\n", lastFrameNs / 1000000, (lastFrameNs % 1000000) / 1000, frameCount);
//     iprintf("heap free: %lu KiB, %u failed\n", (unsigned long)(usage.freeHeap / 1024), usage.failedAllocations);
//     iprintf("linear free: %lu KiB\n", (unsigned long)(usage.freeLinear / 1024));
//     iprintf("VRAM free: %lu KiB\n", (unsigned long)(usage.freeVram / 1024));
//     iprintf("stream: %lu + %lu KiB\n", (unsigned long)(usage.streamingResident / 1024),
//             (unsigned long)(usage.streamingBuffers / 1024));
//     iprintf("degraded: %u tex, %lu KiB\n", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
//     if (countersText[0]) {
//         unsigned long long start = svcGetSystemTick();
//         iprintf("%s", countersText);
//         countersTicks = svcGetSystemTick() - start;
//     }
//     if (grantText[0])
//         iprintf("%s\n", grantText);
//     if (lastFailure[0])
//         iprintf("last failure:\n%s\n", lastFailure);
//     PresentBottom();
// }

// Rewrites changed rows only, without newlines
// - cursor escapes avoid the per-newline flushes
// - one bottom flush and present per refresh
void Render(bool force)
{
    if (!screenReady)
        return;
    unsigned long long now = osGetTime();
    if (!force && now - lastUpdate < UPDATE_PERIOD_MS)
        return;
    lastUpdate = now;
    unsigned long long start = svcGetSystemTick();

    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    rowCount = 0;
    AddLine("state: %s", currentState);
    AddLine("frame: %llu.%03llu ms #%lu", lastFrameNs / 1000000, (lastFrameNs % 1000000) / 1000, frameCount);
    AddLine("heap free: %lu KiB, %u failed", (unsigned long)(usage.freeHeap / 1024), usage.failedAllocations);
    AddLine("linear free: %lu KiB", (unsigned long)(usage.freeLinear / 1024));
    AddLine("VRAM free: %lu KiB", (unsigned long)(usage.freeVram / 1024));
    // task-6.28: superseded single streaming figure
    // AddLine("stream: %lu + %lu KiB", (unsigned long)(usage.streamingResident / 1024),
    //         (unsigned long)(usage.streamingBuffers / 1024));
    // AddLine("degraded: %u tex, %lu KiB", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
    // Both pools as used/limit, then substitutions
    AddLine("tex pool: %lu/%lu KiB, %lu queued", (unsigned long)(usage.textureUsed / 1024),
            (unsigned long)(usage.textureBudget / 1024), (unsigned long)(usage.textureQueued / 1024));
    AddLine("stream: %lu/%lu KiB + %lu buf", (unsigned long)(usage.streamingResident / 1024),
            (unsigned long)(usage.streamingBudget / 1024), (unsigned long)(usage.streamingBuffers / 1024));
    AddLine("substituted: %u tex, %lu KiB", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
    if (drawDistanceText[0])
        AddLine("draw scale: %s", drawDistanceText);
    AddRows(threadsText);
    AddRows(skinJobsText);
    AddRows(countersText);
    AddRows(grantText);
    if (lastFailure[0]) {
        AddRows("last failure:");
        AddRows(lastFailure);
    }
    // task-8.8: last, so a full screen drops these first
    AddRows(updateSplitText);
    for (int row = rowCount; row < SCREEN_ROWS; row++)
        rows[row][0] = '\0';
    for (int row = 0; row < SCREEN_ROWS; row++) {
        if (shownValid && strcmp(rows[row], shown[row]) == 0)
            continue;
        iprintf("\x1b[%d;1H%-40s", row + 1, rows[row]);
        memcpy(shown[row], rows[row], sizeof(shown[row]));
    }
    shownValid = true;
    PresentBottom();
    refreshTicks = svcGetSystemTick() - start;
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
    shownValid = false;
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenReset()
{
    LockScreen();
    consoleInit(GFX_BOTTOM, NULL);
    shownValid = false;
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

void PortDiagScreenDrawDistance(const char *text)
{
    LockScreen();
    snprintf(drawDistanceText, sizeof(drawDistanceText), "%s", text ? text : "");
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenThreads(const char *text)
{
    LockScreen();
    snprintf(threadsText, sizeof(threadsText), "%s", text ? text : "");
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenSkinJobs(const char *text)
{
    LockScreen();
    snprintf(skinJobsText, sizeof(skinJobsText), "%s", text ? text : "");
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenCounters(const char *text)
{
    LockScreen();
    snprintf(countersText, sizeof(countersText), "%s", text ? text : "");
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenUpdateSplit(const char *text)
{
    LockScreen();
    snprintf(updateSplitText, sizeof(updateSplitText), "%s", text ? text : "");
    LightLock_Unlock(&screenLock);
}

unsigned long long PortDiagScreenRefreshTicks()
{
    LockScreen();
    unsigned long long ticks = refreshTicks;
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
