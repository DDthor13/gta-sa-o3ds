// The headless window layer (platform.h): no window and no display, for the build without SDL2 and for running the
// game on a machine with no screen. It lists one 800x600x32 mode, as the game asks for one (psSelectDevice), takes no
// input, and quits after $GTASA_HEADLESS_FRAMES frames if that is set.
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>

namespace {
int framesLeft = -1;
bool quitSent;
}

bool PortWindowInitialise()
{
    const char *frames = getenv("GTASA_HEADLESS_FRAMES");
    if (frames && *frames)
        framesLeft = atoi(frames);
    return true;
}

void PortWindowShutdown() {}

int PortWindowGetVideoModes(PortVideoMode *modes, int maxModes)
{
    static const PortVideoMode list[] = {{640, 480, 32, true, 60}, {800, 600, 32, true, 60}};
    int count = 0;
    for (; count < (int)(sizeof(list) / sizeof(list[0])) && count < maxModes; count++)
        modes[count] = list[count];
    return count;
}

// no display: the 800x600 mode is the "desktop"
bool PortWindowGetDesktopSize(int *width, int *height)
{
    *width = 800;
    *height = 600;
    return true;
}

void *PortWindowCreate(const char *, int, int, bool)
{
    static int window;
    return &window;
}

void PortWindowSetVideoMode(const PortVideoMode &) {}
void PortWindowShow() {}
void PortWindowDestroy() {}
void PortWindowSetTitle(const char *) {}

bool PortWindowPollEvent(PortEvent *event)
{
    if (framesLeft == 0 && !quitSent) {
        quitSent = true;
        event->type = PORT_EVENT_QUIT;
        return true;
    }
    return false;
}

void PortWindowKeepAlive(const char *) {}
void PortWindowWarpMouse(int, int) {}
void PortWindowShowCursor(bool) {}

void PortWindowGetMouseState(PortMouseState *state)
{
    state->dx = state->dy = state->wheel = 0;
    for (int i = 0; i < 8; i++)
        state->buttons[i] = 0;
}

bool PortWindowIsShiftDown(bool) { return false; }
PortKeyboardLayout PortWindowKeyboardLayout() { return PORT_LAYOUT_UNKNOWN; }
void PortWindowSetRelativeMouse(bool) {}
void PortWindowHoldMouse(bool) {}

// no pads: DirectInput's enumeration finds none, as on a PC with none attached
int PortPadEnumerate() { return 0; }
bool PortPadGetInfo(int, PortPadInfo *) { return false; }
bool PortPadGetState(int, PortPadState *) { return false; }
void PortPadRumble(int, unsigned short, unsigned short, unsigned) {}
bool PortPadsActive() { return false; }
bool PortPadsBackHeld() { return false; }
int PortPadFamily(int) { return PORT_PAD_FAMILY_NONE; }
int PortPadButtonOf(int, int) { return PORT_PAD_BUTTON_NONE; }

void PortWindowSwap(bool)
{
    if (framesLeft > 0) {
        framesLeft--;
        if (framesLeft % 100 == 0)
            fprintf(stderr, "headless: %d frames to go\n", framesLeft);
    }
}

void PortWindowMessageBox(bool error, const char *title, const char *text)
{
    fprintf(stderr, "%s: %s: %s\n", error ? "error" : "warning", title ? title : "", text ? text : "");
}

int PortWindowAsk(const char *title, const char *text, const char *const *, int)
{
    fprintf(stderr, "%s: %s\n", title ? title : "", text ? text : "");
    return -1;
}

bool PortWindowIsHeadless() { return true; }
int PortWindowRefreshRate() { return 0; }
void PortWindowSetDisplay(int) {}
int PortWindowGetNumDisplays() { return 1; }
void PortWindowGetDisplayName(int, char *name, unsigned size) { snprintf(name, size, "Headless"); }
void PortWindowUseVulkan(bool) {}
void PortWindowUseMetal(bool) {}
void *PortWindowMetalLayer() { return NULL; }
const char *PortWindowLastError() { return "the headless build has no window"; }
int PortTakeTestModeRequest() { return -1; }
bool PortWindowSelectionDialog(PortSelectionDialog *) { return true; }
bool PortWindowStartWindowRequested() { return false; }

// no display, so no GL context: the headless build keeps the null device (stubs/render_null.cpp)
bool PortWindowCreateGLContext() { return false; }
void PortWindowGLMakeCurrent(bool) {}
void PortWindowGetDrawableSize(int *width, int *height) { *width = *height = 0; }
void *PortWindowGLGetProcAddress(const char *) { return 0; }
int PortWindowRenderCheck()
{
    fprintf(stderr, "render check: the headless build has no window or GL context\n");
    return 1;
}
