// The window layer RWMBR's glue calls (port/linux/platform/platform.h's PortWindow*), in the clang-built Windows exe
// (#4688): the window is the one PC's osw.cpp makes (RwEngineOpen's displayID), and the GL context is WGL's on it.
//
// Windows has no GL ES. The GL ES 2 backend (rq/es2, glue/rwmbr_gl.cpp) draws on a desktop GL context instead, of the
// compatibility profile wglCreateContext gives: GL 4.1 and later take GLSL ES 1.00 shaders (#version 100, the
// ES2_compatibility of OpenGL 4.1's core) and have every GL ES 2 and 3.0 function the backend calls under the same
// name, which gl_win32.cpp (written by tools/modernrender.py) loads. Nothing of opengl32.dll or the pixel format
// functions is imported: they're looked up when the renderer is chosen, so a D3D9 start never loads them.
//
// Vulkan (#4724, GTASA_WINDOWS_VULKAN: tools/modernrender.py found its headers and made the SPIR-V table): a
// VK_KHR_win32_surface surface on the same window. vulkan-1.dll isn't imported either: vk_win32.cpp's functions look
// themselves up in it (PortVulkanProcAddress), loaded when the Vulkan renderer asks for the window's extensions.
//
// The video modes are D3D9's list of the window's monitor's adapter, as RenderWare's D3D9 driver makes it, so that
// the menu's resolution's index (gta_sa.set's before sa.ini, #5664) is the same mode for every renderer (#4767); the display's own list
// (EnumDisplaySettings) without D3D9. A full-screen mode changes the display's mode (ChangeDisplaySettingsEx, CDS_FULLSCREEN: a change that's the process's
// own) and covers the monitor with a window without borders, as D3D9's exclusive mode does (#4725), with the refresh
// rate osw.cpp's GetRefreshRate gives RwD3D9EngineSetRefreshRate. As D3D9 does for its focus window, the desktop's mode
// comes back when the game loses the focus (WM_ACTIVATEAPP: the window is minimised) and at the end, and the game's
// mode when it's active again. A mode of the desktop's own size and rate needs no change, and is that borderless window
// over the desktop; so is every mode when the change fails or $GTASA_PORT_BORDERLESS is set, the back buffer scaled to
// the monitor (the renderer's swap: rwmbr_gl.cpp's for GL). Vulkan's swapchain disallows exclusive mode and GL's window
// has a hidden row above the monitor, so that DWM presents it and screen capture sees it (#4766: CoverMonitor).
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(GTASA_WINDOWS_VULKAN)
#define VK_USE_PLATFORM_WIN32_KHR
#include <vulkan/vulkan.h>
#endif

#include <d3d9.h>
#include <direct.h>

#include <string>

#include "../../linux/platform/platform.h"

// ---- what platform.h declares for the Linux layer that the renderer's units read ----

bool portRateTrace;
unsigned long long portRateQueueWait;
unsigned portRateQueueFlushes, portRateQueueFinishes;

bool PortTakeScreenshotRequest(char *, unsigned) { return false; }
bool PortWindowIsHeadless() { return false; }
// the Linux hang watchdog's notes (platform/hang_watchdog.cpp, #4843): no watchdog here
void PortWaitNote(const char *, const void *) {}

namespace {

HWND window;
WNDPROC gameProc;  // osw.cpp's MainWndProc, which WindowProc passes every message on to
HDC deviceContext;
HGLRC context;
HMODULE openGL;

// opengl32.dll's and gdi32.dll's, looked up in PortWindowCreateGLContext
HGLRC(WINAPI *createContext)(HDC);
BOOL(WINAPI *deleteContext)(HGLRC);
BOOL(WINAPI *makeCurrent)(HDC, HGLRC);
PROC(WINAPI *getProcAddress)(LPCSTR);
int(WINAPI *choosePixelFormat)(HDC, const PIXELFORMATDESCRIPTOR *);
BOOL(WINAPI *setPixelFormat)(HDC, int, const PIXELFORMATDESCRIPTOR *);
BOOL(WINAPI *swapBuffers)(HDC);
BOOL(WINAPI *swapInterval)(int);  // WGL_EXT_swap_control's
bool adaptive;                     // WGL_EXT_swap_control_tear's interval of -1 is there
int interval = 2;                  // none set yet

template <typename Function>
bool Find(Function &function, HMODULE module, const char *name)
{
    function = (Function)GetProcAddress(module, name);
    return function != NULL;
}

// ---- the full-screen mode (#4725) ----

PortVideoMode shownMode;  // PortWindowSetVideoMode's last
bool fullScreen;          // that mode is a full-screen one
bool displayChanged;      // the display is in that mode's (ChangeDisplaySettingsEx), not the desktop's
int refreshRate;          // RwD3D9EngineSetRefreshRate's (0: the display's choice)
bool vulkanWindow;        // the selected backend is Vulkan's (PortWindowUseVulkan), not GL's
int hiddenRows;           // the full-screen GL window's rows above the monitor's top edge (CoverMonitor)

// the display device of the window's monitor (NULL, the primary display's, without a window)
const char *MonitorDevice(MONITORINFOEXA &monitor)
{
    monitor.cbSize = sizeof(monitor);
    if (window && GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor))
        return monitor.szDevice;
    return NULL;
}

// the desktop's mode (the registry's: the one the display has without the game's change)
DEVMODEA DesktopMode(const char *device)
{
    DEVMODEA mode;
    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsA(device, ENUM_REGISTRY_SETTINGS, &mode))
        EnumDisplaySettingsA(device, ENUM_CURRENT_SETTINGS, &mode);
    return mode;
}

// the desktop's mode on the display again
void RestoreDisplay()
{
    if (!displayChanged)
        return;
    MONITORINFOEXA monitor;
    ChangeDisplaySettingsExA(MonitorDevice(monitor), NULL, NULL, 0, NULL);
    displayChanged = false;
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: the desktop's display mode restored\n");
}

void RestoreDisplayAtExit() { RestoreDisplay(); }

// the shown full-screen mode on the display, unless it's the desktop's (or the borderless window is wanted)
void ChangeDisplay()
{
    static const bool borderless = getenv("GTASA_PORT_BORDERLESS") != NULL;
    MONITORINFOEXA monitor;
    const char *device = MonitorDevice(monitor);
    DEVMODEA desktop = DesktopMode(device);
    bool desktopSize = (int)desktop.dmPelsWidth == shownMode.width && (int)desktop.dmPelsHeight == shownMode.height;
    if (borderless || (desktopSize && (refreshRate == 0 || (int)desktop.dmDisplayFrequency == refreshRate))) {
        RestoreDisplay();
        return;
    }
    DEVMODEA mode;
    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    mode.dmPelsWidth = shownMode.width;
    mode.dmPelsHeight = shownMode.height;
    mode.dmBitsPerPel = 32;
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    if (refreshRate > 0) {
        mode.dmDisplayFrequency = refreshRate;
        mode.dmFields |= DM_DISPLAYFREQUENCY;
    }
    LONG result = ChangeDisplaySettingsExA(device, &mode, NULL, CDS_FULLSCREEN, NULL);
    if (result != DISP_CHANGE_SUCCESSFUL && refreshRate > 0) {
        // the size at the display's own choice of rate
        mode.dmFields &= ~DM_DISPLAYFREQUENCY;
        result = ChangeDisplaySettingsExA(device, &mode, NULL, CDS_FULLSCREEN, NULL);
    }
    if (result == DISP_CHANGE_SUCCESSFUL) {
        static bool registered;
        if (!registered) {
            registered = true;
            atexit(RestoreDisplayAtExit);
        }
        displayChanged = true;
    } else {
        // a borderless window over the desktop's mode, the back buffer scaled to it
        RestoreDisplay();
    }
    if (getenv("GTASA_PORT_TRACE")) {
        DEVMODEA now;
        memset(&now, 0, sizeof(now));
        now.dmSize = sizeof(now);
        EnumDisplaySettingsA(device, ENUM_CURRENT_SETTINGS, &now);
        fprintf(stderr, "renderer: display mode %dx%d at %d Hz: %s (%ld), the display is %lux%lu at %lu Hz\n",
                shownMode.width, shownMode.height, refreshRate, result == DISP_CHANGE_SUCCESSFUL ? "changed" : "failed",
                result, now.dmPelsWidth, now.dmPelsHeight, now.dmDisplayFrequency);
    }
}

// $GTASA_PORT_EXCLUSIVE: the full-screen window exactly the monitor's size, and Vulkan's exclusive mode left to the
// driver (#4766)
bool Exclusive()
{
    static const bool exclusive = getenv("GTASA_PORT_EXCLUSIVE") != NULL;
    return exclusive;
}

// The window over the whole monitor the window is on, at the display's mode now (#4766). A GL or Vulkan window of
// exactly the monitor's size is taken by the GPU drivers (NVIDIA's and Intel's) for a full-screen one that they flip
// straight to the display, past DWM. DWM's copy of the window then keeps the last frame drawn through it (the intro
// movie's, which DirectShow draws, or the white of an unpainted window), and that copy is what Win+PrtScn, the
// Snipping Tool and GDI's screen capture show, while the panel shows the game. PC's D3D9 is capturable because Windows
// 10 and 11 run a D3D9 exclusive device on DWM's own flip model ("full-screen optimizations"), which DWM knows about.
//
// So that the drivers present through DWM (composed, or DWM's own independent flip, both of which capture sees):
// - Vulkan asks for it: VK_EXT_full_screen_exclusive, its exclusive mode disallowed (PortWindowVulkanSwapchainNext).
//   The window is the monitor's size.
// - GL can't ask, so its window isn't the monitor's size: it starts one row above the monitor's top edge. The row is
//   off the screen and the drawable is the rest (PortWindowGetDrawableSize), the monitor's size: GL's origin is the
//   bottom left, so the swap's blit lands on the monitor's rows 1:1, nothing scaled. The window still covers the
//   monitor, so the shell hides the taskbar as for any full-screen window.
// $GTASA_PORT_EXCLUSIVE: the window exactly the monitor's size and Vulkan's exclusive mode the driver's choice, as
// before: the drivers' direct flip (perhaps a frame less latency), and a stale screen capture.
void CoverMonitor()
{
    MONITORINFO monitor;
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor);
    SetWindowLongA(window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    hiddenRows = Exclusive() || vulkanWindow ? 0 : 1;
    SetWindowPos(window, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top - hiddenRows,
                 monitor.rcMonitor.right - monitor.rcMonitor.left,
                 monitor.rcMonitor.bottom - monitor.rcMonitor.top + hiddenRows, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    if (getenv("GTASA_PORT_TRACE")) {
        RECT rect;
        GetWindowRect(window, &rect);
        const char *how = "exclusive";
        if (hiddenRows)
            how = "GL: a row above it, for DWM";
        else if (vulkanWindow && !Exclusive())
            how = "Vulkan: exclusive disallowed";
        fprintf(stderr, "renderer: full-screen window %ld,%ld %ldx%ld on a %ldx%ld monitor (%s)\n", rect.left, rect.top,
                rect.right - rect.left, rect.bottom - rect.top, monitor.rcMonitor.right - monitor.rcMonitor.left,
                monitor.rcMonitor.bottom - monitor.rcMonitor.top, how);
    }
}

// ahead of osw.cpp's MainWndProc: what D3D9 does for a full-screen device's focus window
LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message) {
    case WM_ACTIVATEAPP:
        if (fullScreen) {
            if (!wParam) {
                // alt-tab, another program's window: the desktop's mode, and the game minimised
                RestoreDisplay();
                ShowWindow(hwnd, SW_MINIMIZE);
            } else {
                ChangeDisplay();
                if (IsIconic(hwnd))
                    ShowWindow(hwnd, SW_RESTORE);
                CoverMonitor();
            }
        }
        break;
    case WM_SIZE:
        // a full-screen window's own size (the monitor's, or a row taller: CoverMonitor) isn't the game's: its camera
        // is the mode's size, as D3D9's back buffer is, whatever the window's
        if (fullScreen && wParam != SIZE_MINIMIZED)
            lParam = MAKELPARAM(shownMode.width, shownMode.height);
        break;
    case WM_DESTROY:
        RestoreDisplay();
        break;
    }
    return CallWindowProcA(gameProc, hwnd, message, wParam, lParam);
}

}  // namespace

// From render_null.cpp's PortDeviceSystem, at RwEngineOpen: the window PC made, its displayID
void PortWindowSetHandle(void *handle)
{
    if (window == (HWND)handle)
        return;
    window = (HWND)handle;
    if (window)
        gameProc = (WNDPROC)SetWindowLongPtrA(window, GWLP_WNDPROC, (LONG_PTR)WindowProc);
}

// From render_null.cpp's PortRenderBackendSelect, before the mode is set: the full-screen window of Vulkan or of GL
// (CoverMonitor)
void PortWindowUseVulkan(bool vulkan) { vulkanWindow = vulkan; }
// macOS's Metal window (#4680): none here
void PortWindowUseMetal(bool) {}
void *PortWindowMetalLayer() { return NULL; }

// From render_null.cpp's RwD3D9EngineSetRefreshRate: osw.cpp's GetRefreshRate's for a full-screen mode, after the mode
// is set (psSelectDevice), as D3D9 takes it at the device's creation
void PortWindowSetRefreshRate(int rate)
{
    refreshRate = rate > 0 && rate < 1000 ? rate : 0;
    if (fullScreen && window && !IsIconic(window))
        ChangeDisplay();
}

// ---- video modes ----

namespace {

// D3D9's list, as RenderWare's D3D9 driver makes it (d3d9device.c's D3D9CreateDisplayModesList), so that a mode's
// index means the same mode for every renderer (#4767): the menu's resolution is an index into the
// driver's list (sa.ini keeps its size, #5664), the dialog shows it from that index, and the matching exe, cl's non-matching exe and this one's D3D9
// all read the same file. First the desktop's mode in a window, then each size and format of R5G6B5, X8R8G8B8 and
// A2R10G10B10 (D3D9's back buffer formats) once, in the adapter's order, at its highest rate. The adapter is the
// window's monitor's. d3d9.dll isn't imported here: the D3D9 set imports it, and it's loaded when the list is made.
// Returns -1 without D3D9.
int D3D9VideoModes(PortVideoMode *modes, int maxModes)
{
    typedef IDirect3D9 *(WINAPI * CreateFunction)(UINT);
    HMODULE library = LoadLibraryA("d3d9.dll");
    CreateFunction create = library ? (CreateFunction)GetProcAddress(library, "Direct3DCreate9") : NULL;
    IDirect3D9 *d3d = create ? create(D3D_SDK_VERSION) : NULL;
    if (!d3d)
        return -1;
    UINT adapter = D3DADAPTER_DEFAULT;
    HMONITOR monitor = window ? MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY) : NULL;
    for (UINT i = 0; monitor && i < d3d->GetAdapterCount(); i++)
        if (d3d->GetAdapterMonitor(i) == monitor)
            adapter = i;
    static const D3DFORMAT formats[3] = {D3DFMT_R5G6B5, D3DFMT_X8R8G8B8, D3DFMT_A2R10G10B10};
    D3DFORMAT format[1024];  // each listed mode's (the list's own sizes and depths can't tell A2R10G10B10's apart)
    if (maxModes > 1024)
        maxModes = 1024;
    int count = 0;
    D3DDISPLAYMODE mode;
    // the desktop's, in a window (D3D9FormatDepth: a format of no depth isn't listed)
    if (maxModes > 0 && SUCCEEDED(d3d->GetAdapterDisplayMode(adapter, &mode)) &&
        (mode.Format == D3DFMT_R5G6B5 || mode.Format == D3DFMT_X8R8G8B8 || mode.Format == D3DFMT_A8R8G8B8 ||
         mode.Format == D3DFMT_X1R5G5B5 || mode.Format == D3DFMT_A1R5G5B5 || mode.Format == D3DFMT_A2R10G10B10)) {
        modes[0].width = mode.Width;
        modes[0].height = mode.Height;
        modes[0].depth = mode.Format == D3DFMT_R5G6B5 || mode.Format == D3DFMT_X1R5G5B5 || mode.Format == D3DFMT_A1R5G5B5 ? 16 : 32;
        modes[0].fullScreen = false;
        modes[0].refreshRate = mode.RefreshRate;
        format[0] = mode.Format;
        count = 1;
    }
    for (int f = 0; f < 3; f++) {
        UINT numModes = d3d->GetAdapterModeCount(adapter, formats[f]);
        for (UINT i = 0; i < numModes; i++) {
            if (FAILED(d3d->EnumAdapterModes(adapter, formats[f], i, &mode)))
                continue;
            int n;
            for (n = 1; n < count; n++)  // from 1, as D3D9's (the desktop's is skipped)
                if (modes[n].width == (int)mode.Width && modes[n].height == (int)mode.Height && format[n] == mode.Format)
                    break;
            if (n < count) {
                if (modes[n].refreshRate < (int)mode.RefreshRate)
                    modes[n].refreshRate = mode.RefreshRate;
                continue;
            }
            if (count == maxModes)
                break;
            modes[count].width = mode.Width;
            modes[count].height = mode.Height;
            modes[count].depth = mode.Format == D3DFMT_R5G6B5 ? 16 : 32;
            modes[count].fullScreen = true;
            modes[count].refreshRate = mode.RefreshRate;
            format[count] = mode.Format;
            count++;
        }
    }
    d3d->Release();
    return count;
}

// the display's own list (EnumDisplaySettings), when there's no D3D9 to ask
int DisplayVideoModes(PortVideoMode *modes, int maxModes)
{
    int count = 0;
    MONITORINFOEXA monitor;
    const char *device = MonitorDevice(monitor);
    DEVMODEA mode;
    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    DEVMODEA desktop = DesktopMode(device);
    // every 32-bit mode the display has, as D3D9's adapter lists X8R8G8B8's
    for (DWORD i = 0; count < maxModes && EnumDisplaySettingsA(device, i, &mode); i++) {
        if (mode.dmBitsPerPel != 32 || mode.dmPelsWidth < 640 || mode.dmPelsHeight < 480)
            continue;
        bool known = false;
        for (int j = 0; j < count; j++)
            if (modes[j].width == (int)mode.dmPelsWidth && modes[j].height == (int)mode.dmPelsHeight)
                known = true;
        if (known)
            continue;
        PortVideoMode &added = modes[count++];
        added.width = mode.dmPelsWidth;
        added.height = mode.dmPelsHeight;
        added.depth = 32;
        added.fullScreen = true;
        added.refreshRate = mode.dmDisplayFrequency;
    }
    // the desktop's own, when the list has nothing (a display driver that lists no modes)
    if (count == 0 && maxModes > 0) {
        modes[0].width = desktop.dmPelsWidth;
        modes[0].height = desktop.dmPelsHeight;
        modes[0].depth = 32;
        modes[0].fullScreen = true;
        modes[0].refreshRate = desktop.dmDisplayFrequency;
        count = 1;
    }
    // by width then height, as a D3D9 adapter lists them
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && (modes[j].width < modes[j - 1].width ||
                                  (modes[j].width == modes[j - 1].width && modes[j].height < modes[j - 1].height));
             j--) {
            PortVideoMode swap = modes[j];
            modes[j] = modes[j - 1];
            modes[j - 1] = swap;
        }
    return count;
}

}  // namespace

int PortWindowGetVideoModes(PortVideoMode *modes, int maxModes)
{
    int count = D3D9VideoModes(modes, maxModes);
    if (count < 0)
        count = DisplayVideoModes(modes, maxModes);
    if (getenv("GTASA_PORT_TRACE"))
        for (int i = 0; i < count; i++)
            fprintf(stderr, "renderer: video mode %d: %dx%dx%d%s at %d Hz\n", i, modes[i].width, modes[i].height,
                    modes[i].depth, modes[i].fullScreen ? "" : " (window)", modes[i].refreshRate);
    return count;
}

void PortWindowSetVideoMode(const PortVideoMode &mode)
{
    if (!window)
        return;
    shownMode = mode;
    fullScreen = mode.fullScreen;
    if (mode.fullScreen) {
        ChangeDisplay();
        CoverMonitor();
    } else {
        RestoreDisplay();
        hiddenRows = 0;
        RECT rect = {0, 0, mode.width, mode.height};
        DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
        AdjustWindowRect(&rect, style, FALSE);
        SetWindowLongA(window, GWL_STYLE, style);
        SetWindowPos(window, HWND_TOP, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                     SWP_NOMOVE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    // PC's D3D9 device shows a mode in a window of the mode's size, and that SetWindowPos's WM_SIZE (sent at once)
    // resizes the camera (osw.cpp's MainWndProc: rsCAMERASIZE) before CSettings__SetCurrentVideoMode's
    // SetupBackBufferVertex sizes the post effects' front buffer from the camera. Here the window covers the monitor,
    // which has the mode's size only when the display's mode changed: the borderless window over the desktop (the
    // desktop's own size, a failed change, $GTASA_PORT_BORDERLESS) sends no WM_SIZE when its size stays, or one of the
    // monitor's size, and the front buffer kept the old mode's size: the colour filter lit only that rectangle of a
    // larger mode (#4780). The mode's size is sent last, as D3D9's window would; after a real change it's a repeat.
    SendMessageA(window, WM_SIZE, SIZE_RESTORED, MAKELPARAM(mode.width, mode.height));
}

void PortWindowGetDrawableSize(int *width, int *height)
{
    RECT rect = {0, 0, 640, 480};
    if (window)
        GetClientRect(window, &rect);
    rect.top += hiddenRows;  // the full-screen GL window's row above the monitor (CoverMonitor)
    *width = rect.right - rect.left > 0 ? rect.right - rect.left : 1;
    *height = rect.bottom - rect.top > 0 ? rect.bottom - rect.top : 1;
}

// ---- the GL context ----

bool PortWindowCreateGLContext()
{
    if (context)
        return true;
    if (!window) {
        fprintf(stderr, "renderer: no window for the GL context\n");
        return false;
    }
    HMODULE gdi = GetModuleHandleA("gdi32.dll");
    openGL = LoadLibraryA("opengl32.dll");
    if (!gdi || !openGL || !Find(createContext, openGL, "wglCreateContext") ||
        !Find(deleteContext, openGL, "wglDeleteContext") || !Find(makeCurrent, openGL, "wglMakeCurrent") ||
        !Find(getProcAddress, openGL, "wglGetProcAddress") || !Find(choosePixelFormat, gdi, "ChoosePixelFormat") ||
        !Find(setPixelFormat, gdi, "SetPixelFormat") || !Find(swapBuffers, gdi, "SwapBuffers")) {
        fprintf(stderr, "renderer: no opengl32.dll\n");
        return false;
    }
    deviceContext = GetDC(window);
    PIXELFORMATDESCRIPTOR format;
    memset(&format, 0, sizeof(format));
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;
    format.cAlphaBits = 8;
    format.cDepthBits = 24;
    format.cStencilBits = 8;
    format.iLayerType = PFD_MAIN_PLANE;
    int index = choosePixelFormat(deviceContext, &format);
    if (!index || !setPixelFormat(deviceContext, index, &format)) {
        fprintf(stderr, "renderer: no GL pixel format on the window\n");
        return false;
    }
    context = createContext(deviceContext);
    if (!context || !makeCurrent(deviceContext, context)) {
        fprintf(stderr, "renderer: no GL context\n");
        return false;
    }
    typedef const unsigned char *(WINAPI * GetStringFunction)(unsigned);
    GetStringFunction getString = (GetStringFunction)GetProcAddress(openGL, "glGetString");
    const char *version = getString ? (const char *)getString(0x1F02 /* GL_VERSION */) : NULL;
    // GLSL ES 1.00 and GL ES 3.0's functions: GL 4.1's ES2_compatibility, or the extension on an older one
    int major = version ? atoi(version) : 0;
    const char *dot = version ? strchr(version, '.') : NULL;
    int minor = dot ? atoi(dot + 1) : 0;
    if (major < 4 || (major == 4 && minor < 1)) {
        fprintf(stderr, "renderer: OpenGL %s: the GL ES shaders need OpenGL 4.1\n", version ? version : "?");
        makeCurrent(NULL, NULL);
        deleteContext(context);
        context = NULL;
        return false;
    }
    swapInterval = (BOOL(WINAPI *)(int))getProcAddress("wglSwapIntervalEXT");
    const char *(WINAPI * extensions)() = (const char *(WINAPI *)())getProcAddress("wglGetExtensionsStringEXT");
    const char *names = extensions ? extensions() : NULL;
    adaptive = names && strstr(names, "WGL_EXT_swap_control_tear") != NULL;
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: WGL context, OpenGL %s\n", version);
    return true;
}

void PortWindowGLMakeCurrent(bool current)
{
    if (context)
        makeCurrent(current ? deviceContext : NULL, current ? context : NULL);
}

void *PortWindowGLGetProcAddress(const char *name)
{
    void *function = getProcAddress ? (void *)getProcAddress(name) : NULL;
    // wglGetProcAddress gives what's past GL 1.1 (and some drivers return 1, 2, 3 or -1 for none); GL 1.1's are
    // opengl32.dll's own exports
    if ((size_t)function <= 3 || function == (void *)-1)
        function = openGL ? (void *)GetProcAddress(openGL, name) : NULL;
    return function;
}

// the flip's vsync, as SDL2's swap on Linux (window_sdl2.cpp's PortWindowSwap, #4654): adaptive (-1) where the driver
// has WGL_EXT_swap_control_tear, else every refresh (1); 0 without it. Under GTA_FIXES the flip in play always has it
// (osw.cpp's PlayFlipFlags): GL has no mailbox present, so a frame limit above the refresh is capped there
void PortWindowSwap(bool vsync)
{
    int wanted = vsync ? (adaptive ? -1 : 1) : 0;
    if (swapInterval && interval != wanted) {
        interval = wanted;
        BOOL set = swapInterval(interval);
        if (getenv("GTASA_PORT_TRACE"))
            fprintf(stderr, "renderer: swap interval %d%s\n", interval, set ? "" : " (failed)");
    }
    swapBuffers(deviceContext);
}

// ---- the cache folder (platform.h's PortCacheDirectory: the Vulkan renderer's pipeline cache) ----

// %LOCALAPPDATA%\gtasa-pc ($GTASA_USER_DIR\cache when that's set, as on Linux), else a cache folder beside the exe
const char *PortCacheDirectory()
{
    static std::string folder;
    if (folder.empty()) {
        const char *own = getenv("GTASA_USER_DIR");
        const char *local = getenv("LOCALAPPDATA");
        if (own && *own)
            folder = std::string(own) + "\\cache";
        else if (local && *local)
            folder = std::string(local) + "\\gtasa-pc";
        else {
            char path[MAX_PATH];
            DWORD length = GetModuleFileNameA(NULL, path, sizeof(path));
            while (length > 0 && path[length - 1] != '\\' && path[length - 1] != '/')
                length--;
            folder = std::string(path, length) + "cache";
        }
        // each folder of the path, the ones that are there failing harmlessly
        for (size_t at = folder.find_first_of("\\/", 3); at != std::string::npos;
             at = folder.find_first_of("\\/", at + 1))
            _mkdir(folder.substr(0, at).c_str());
        _mkdir(folder.c_str());
    }
    return folder.c_str();
}

#if defined(GTASA_WINDOWS_VULKAN)
// ---- Vulkan ----

namespace {
HMODULE vulkanLoader;
bool vulkanLoaderTried;
}  // namespace

// a function of the Vulkan loader, for vk_win32.cpp (NULL without vulkan-1.dll)
void *PortVulkanProcAddress(const char *name)
{
    if (!vulkanLoaderTried) {
        vulkanLoaderTried = true;
        vulkanLoader = LoadLibraryA("vulkan-1.dll");
    }
    return vulkanLoader ? (void *)GetProcAddress(vulkanLoader, name) : NULL;
}

bool PortWindowVulkanInstanceExtensions(unsigned *count, const char **names)
{
    if (!window || !PortVulkanProcAddress("vkCreateInstance")) {
        fprintf(stderr, "renderer: no vulkan-1.dll (the Vulkan loader)\n");
        return false;
    }
    // VK_EXT_full_screen_exclusive's instance extension too, when the loader has it (#4766)
    static const char *const extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
                                             VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME};
    static unsigned numExtensions;
    if (!numExtensions) {
        numExtensions = 2;
        PFN_vkEnumerateInstanceExtensionProperties enumerate =
            (PFN_vkEnumerateInstanceExtensionProperties)PortVulkanProcAddress("vkEnumerateInstanceExtensionProperties");
        uint32_t listed = 0;
        if (!Exclusive() && enumerate && enumerate(NULL, &listed, NULL) == VK_SUCCESS && listed) {
            VkExtensionProperties *properties = new VkExtensionProperties[listed];
            if (enumerate(NULL, &listed, properties) >= 0)
                for (uint32_t i = 0; i < listed; i++)
                    if (strcmp(properties[i].extensionName, extensions[2]) == 0)
                        numExtensions = 3;
            delete[] properties;
        }
    }
    if (names)
        for (unsigned i = 0; i < *count && i < numExtensions; i++)
            names[i] = extensions[i];
    *count = numExtensions;
    return true;
}

// VK_EXT_full_screen_exclusive, with its exclusive mode disallowed: the driver doesn't take the full-screen window
// for one it flips straight to the display, past DWM, so screen capture sees the game (#4766; CoverMonitor). Not
// without the instance extension it needs, nor with $GTASA_PORT_EXCLUSIVE (the driver's own choice).
const char *PortWindowVulkanDeviceExtension()
{
    unsigned count = 0;
    if (Exclusive() || !PortWindowVulkanInstanceExtensions(&count, NULL) || count < 3)
        return NULL;
    return VK_EXT_FULL_SCREEN_EXCLUSIVE_EXTENSION_NAME;
}

const void *PortWindowVulkanSwapchainNext()
{
    static VkSurfaceFullScreenExclusiveInfoEXT info;
    info.sType = VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT;
    info.pNext = NULL;
    info.fullScreenExclusive = VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT;
    return &info;
}

bool PortWindowCreateVulkanSurface(void *instance, void *surface)
{
    VkWin32SurfaceCreateInfoKHR info;
    memset(&info, 0, sizeof(info));
    info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    info.hinstance = GetModuleHandleA(NULL);
    info.hwnd = window;
    VkResult result = vkCreateWin32SurfaceKHR((VkInstance)instance, &info, NULL, (VkSurfaceKHR *)surface);
    if (result == VK_SUCCESS)
        return true;
    fprintf(stderr, "renderer: vkCreateWin32SurfaceKHR failed (%d)\n", (int)result);
    return false;
}
#endif
