// The window layer (platform.h) on SDL2: the game's window, its events, video modes, the cursor and the mouse, where
// osw.cpp has a Win32 window class, MainWndProc, DirectDraw's mode list and DirectInput's mouse.
//
// Keys are translated as osw.cpp's gtaTranslateKey translates Windows' virtual keys: the named keys to RsKeyCodes, and
// the rest to the character MapVirtualKey gives (an upper-case letter, a digit, the unshifted punctuation). The window
// is made for a GL ES 2.0 context with 24-bit depth and 8-bit stencil, as Android's driver wants (Android's Linux
// port, port/linux/platform/SDL.cpp, asks SDL for the same); it is made with the window, through the first of SDL's GL
// paths that gives a context which draws (StartGL, #4745), the renderer takes it and swaps in PortWindowSwap.
//
// The pads are SDL's game controllers and joysticks (pads_sdl2.cpp, which the Windows exes share): this layer starts
// SDL's joystick and game controller subsystems, passes SDL's hot-plug events to it (PORT_EVENT_PADS_CHANGED) and
// drives $GTASA_PORT_TEST_PAD's virtual pads.
#include "platform.h"

#include <SDL.h>
#if defined(GTASA_PORT_VULKAN)
#include <SDL_vulkan.h>
#endif
#if defined(__APPLE__)
#include <SDL_metal.h>
#endif
#include <pthread.h>

#if !defined(__APPLE__)
#include <dlfcn.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>
#include <vector>

#include "skeleton/skeleton.h"

namespace {

SDL_Window *window;
// the selection window's display (#4686), and whether the renderer draws with Vulkan (a window made for it)
int chosenDisplay;
bool vulkanWindow;
// the null renderer's build (no GL ES 2, GTASA_PORT_RENDERER_NULL): a window with no GL context, which draws nothing.
// macOS has no GL ES at all, so its null build's window can only be this one (docs/macos-port.md)
#if defined(GTASA_PORT_RENDERER_NULL)
const bool plainWindow = true;
#else
const bool plainWindow = false;
#endif
// macOS's Metal backend (#4680): the window's Metal view and its CAMetalLayer
bool metalWindow;
#if defined(__APPLE__)
SDL_MetalView metalView;
#endif
SDL_GLContext context;
bool windowFullScreen;
int wheelSinceRead;
int gameWidth, gameHeight;  // the video mode's, which the renderer scales to the window
// SDL's relative mode, asked for by DirectInput's exclusive mouse (PortWindowSetRelativeMouse) or by the game's play
// (PortWindowHoldMouse, #5357), and whether it's on; the game's last warp while it was (in the window's coordinates,
// heldX -1 for none), where the cursor goes when it ends
bool relativeForDevice, relativeForPlay, relativeMouse;
int heldX = -1, heldY;

// the event pumps (#4742): the thread SDL's video was initialised on, the only one that may read the window system's
// events, and when they were last read (PortNanoseconds; 0 before the first), for PortWindowKeepAlive and the trace's
// long gaps
pthread_t eventThread;
unsigned long long lastPump;
bool pumpTrace;
// the trace's longest gap, and the pump that ended it, said at the end
unsigned long long longestGap;
const char *longestGapUntil;

// a gap between two pumps the trace reports: long enough to be more than a slow frame, well short of the compositors'
// timeouts (Hyprland's and GNOME's pings, X11's _NET_WM_PING: a few seconds)
const unsigned long long PUMP_GAP_TRACE_NS = 200000000ull;

void NotePump(const char *where)
{
    unsigned long long now = PortNanoseconds();
    if (pumpTrace && lastPump && now - lastPump >= PUMP_GAP_TRACE_NS)
        fprintf(stderr, "SDL2: no event pump for %.0f ms, until %s\n", (now - lastPump) / 1e6, where);
    if (lastPump && now - lastPump > longestGap) {
        longestGap = now - lastPump;
        longestGapUntil = where;
    }
    lastPump = now;
}

// where the game's screen is in the window (in the window's coordinates, the mouse's): the largest rectangle of the
// mode's aspect, centred, as the renderer blits it (renderer/glue/rwmbr_os.cpp's OS_ScreenSwapBuffers)
bool GameRect(int *x, int *y, int *width, int *height)
{
    int windowWidth, windowHeight;
    if (!window || gameWidth <= 0 || gameHeight <= 0)
        return false;
    SDL_GetWindowSize(window, &windowWidth, &windowHeight);
    if (windowWidth <= 0 || windowHeight <= 0 || (windowWidth == gameWidth && windowHeight == gameHeight))
        return false;
    *width = windowWidth;
    *height = windowHeight;
    if ((long long)windowWidth * gameHeight > (long long)windowHeight * gameWidth)
        *width = (int)((long long)windowHeight * gameWidth / gameHeight);
    else
        *height = (int)((long long)windowWidth * gameHeight / gameWidth);
    *x = (windowWidth - *width) / 2;
    *y = (windowHeight - *height) / 2;
    return true;
}

int TranslateKey(const SDL_Keysym &key)
{
    switch (key.sym) {
    case SDLK_ESCAPE: return rsESC;
    case SDLK_F1: return rsF1;
    case SDLK_F2: return rsF2;
    case SDLK_F3: return rsF3;
    case SDLK_F4: return rsF4;
    case SDLK_F5: return rsF5;
    case SDLK_F6: return rsF6;
    case SDLK_F7: return rsF7;
    case SDLK_F8: return rsF8;
    case SDLK_F9: return rsF9;
    case SDLK_F10: return rsF10;
    case SDLK_F11: return rsF11;
    case SDLK_F12: return rsF12;
    case SDLK_INSERT: return rsINS;
    case SDLK_DELETE: return rsDEL;
    case SDLK_HOME: return rsHOME;
    case SDLK_END: return rsEND;
    case SDLK_PAGEUP: return rsPGUP;
    case SDLK_PAGEDOWN: return rsPGDN;
    case SDLK_UP: return rsUP;
    case SDLK_DOWN: return rsDOWN;
    case SDLK_LEFT: return rsLEFT;
    case SDLK_RIGHT: return rsRIGHT;
    case SDLK_KP_DIVIDE: return rsNUMPAD_FRW_SLASH;
    case SDLK_KP_MULTIPLY: return rsNUMPAD_STAR;
    case SDLK_KP_PLUS: return rsNUMPAD_PLUS_SIGN;
    case SDLK_KP_MINUS: return rsNUMPAD_MINUS;
    case SDLK_KP_PERIOD: return rsNUMPAD_DOT;
    case SDLK_KP_1: return rsNUMPAD_ONE;
    case SDLK_KP_2: return rsNUMPAD_TWO;
    case SDLK_KP_3: return rsNUMPAD_THREE;
    case SDLK_KP_4: return rsNUMPAD_FOUR;
    case SDLK_KP_5: return rsNUMPAD_FIVE;
    case SDLK_NUMLOCKCLEAR: return rsNUMLOCK;
    case SDLK_KP_6: return rsNUMPAD_SIX;
    case SDLK_KP_7: return rsNUMPAD_SEVEN;
    case SDLK_KP_8: return rsNUMPAD_EIGHT;
    case SDLK_KP_9: return rsNUMPAD_NINE;
    case SDLK_KP_0: return rsNUMPAD_ZERO;
    case SDLK_KP_ENTER: return rsNUMPAD_ENTER;
    case SDLK_SCROLLLOCK: return rsSCROLL_LOCK;
    case SDLK_PAUSE: return rsPAUSE_BREAK;
    case SDLK_BACKSPACE: return rsBACKSP;
    case SDLK_TAB: return rsTAB;
    case SDLK_CAPSLOCK: return rsCAPSLK;
    case SDLK_RETURN: return rsENTER;
    // the shift keys go through gtaTranslateShiftKey, as on Windows XP and later (osw.cpp's WM_KEYDOWN)
    case SDLK_LSHIFT: case SDLK_RSHIFT: return rsNULL;
    case SDLK_LCTRL: return rsLCTRL;
    case SDLK_RCTRL: return rsRCTRL;
    case SDLK_LALT: return rsLALT;
    case SDLK_RALT: return rsRALT;
    case SDLK_LGUI: return rsLEFT_WINDOW_KEY;
    case SDLK_RGUI: return rsRIGHT_WINDOW_KEY;
    case SDLK_APPLICATION: return rsRIGHT_CLICK_MENU;
    default:
        if (key.sym >= 'a' && key.sym <= 'z')
            return key.sym - 'a' + 'A';
        if (key.sym > 0 && key.sym < 255)
            return key.sym;
        // the number row's keys whose character the game's codes can't hold (Czech's ě, š, č..., Lithuanian's ą, č,
        // ę...: PC's MapVirtualKeyA gave them as the system code page's bytes) as their digits, so they can be bound
        if (key.scancode >= SDL_SCANCODE_1 && key.scancode <= SDL_SCANCODE_9)
            return '1' + (key.scancode - SDL_SCANCODE_1);
        if (key.scancode == SDL_SCANCODE_0)
            return '0';
        return rsNULL;
    }
}

// ---- $GTASA_PORT_TEST_PAD: a virtual game controller driven from a file, for tests on a virtual display ----
//
// SDL's virtual joystick API (SDL_JoystickAttachVirtualEx) makes a game controller with SDL's button and axis order;
// lines read from the named file or FIFO set it: "axis <n> <-32768..32767>", "button <n> <0|1>"; "detach" unplugs it
// and "attach" plugs it in again (a new device, as a real pad plugged in again is). "attach <type>" plugs in another
// virtual joystick of an SDL joystick type (unknown, gamecontroller, wheel, arcadestick, flightstick, dancepad,
// guitar, drumkit, arcadepad, throttle: SDL_JoystickType's names), with 19 buttons, an axis and a hat, as the keyboard
// interface of #4644 has; $GTASA_PORT_TEST_PAD_EXTRA lists such types (comma-separated) to attach at start. With
// $GTASA_PORT_TEST_PAD set, only virtual pads are enumerated, so a test never opens a real device.
SDL_Joystick *testPad;
int testPadFile = -1;
std::string testPadLine;

// the device index of an attached joystick's instance id, or -1
int DeviceIndexOf(SDL_JoystickID id)
{
    int total = SDL_NumJoysticks();
    for (int i = 0; i < total; i++) {
        if (SDL_JoystickGetDeviceInstanceID(i) == id)
            return i;
    }
    return -1;
}

void AttachTestJoystick(const char *typeName)
{
    int type = -1;
    for (int i = 0; i < portJoystickTypeCount; i++) {
        if (!strcmp(typeName, portJoystickTypeNames[i]))
            type = i;
    }
    if (type < 0) {
        fprintf(stderr, "test pad: no joystick type %s\n", typeName);
        return;
    }
    SDL_VirtualJoystickDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = (Uint16)type;
    desc.naxes = 1;
    desc.nbuttons = 19;
    desc.nhats = 1;
    desc.name = "GTASA_PORT_TEST_PAD_EXTRA";
    if (SDL_JoystickAttachVirtualEx(&desc) < 0)
        fprintf(stderr, "test pad: %s\n", SDL_GetError());
    else
        fprintf(stderr, "test pad: attached a virtual joystick of type %s\n", typeName);
}

void AttachTestPad()
{
    SDL_VirtualJoystickDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1;
    desc.name = "GTASA_PORT_TEST_PAD";
    int device = SDL_JoystickAttachVirtualEx(&desc);
    if (device < 0 || !(testPad = SDL_JoystickOpen(device)))
        fprintf(stderr, "test pad: %s\n", SDL_GetError());
}

void DetachTestPad()
{
    if (!testPad)
        return;
    int device = DeviceIndexOf(SDL_JoystickInstanceID(testPad));
    SDL_JoystickClose(testPad);
    testPad = NULL;
    if (device >= 0 && SDL_JoystickDetachVirtual(device) != 0)
        fprintf(stderr, "test pad: %s\n", SDL_GetError());
}

void StartTestPads()
{
    const char *path = getenv("GTASA_PORT_TEST_PAD");
    if (!path || !*path)
        return;
    PortPadsSetVirtualOnly(true);
    if (const char *extra = getenv("GTASA_PORT_TEST_PAD_EXTRA")) {
        std::string list = extra;
        size_t start = 0;
        while (start <= list.size()) {
            size_t end = list.find(',', start);
            if (end == std::string::npos)
                end = list.size();
            if (end > start)
                AttachTestJoystick(list.substr(start, end - start).c_str());
            start = end + 1;
        }
    }
    AttachTestPad();
    testPadFile = open(path, O_RDONLY | O_NONBLOCK);
    if (testPadFile < 0)
        fprintf(stderr, "test pad: %s: %s\n", path, strerror(errno));
}

pthread_mutex_t screenshotLock = PTHREAD_MUTEX_INITIALIZER;
std::string screenshotPath;

void RequestScreenshot(const char *path)
{
    pthread_mutex_lock(&screenshotLock);
    screenshotPath = path;
    pthread_mutex_unlock(&screenshotLock);
}

// a test pad file's `key <SDL key name> <0|1>`: a key pressed or released, as from the keyboard, for runs with no X
// server to send keys through (the offscreen driver on a GPU); names with spaces as SDL_GetKeyFromName takes them
// with underscores (Left_Shift) (#4681)
void PushTestKey(const char *line)
{
    char name[32];
    int down;
    if (sscanf(line, "key %31s %d", name, &down) != 2)
        return;
    for (char *c = name; *c; c++)
        if (*c == '_')
            *c = ' ';
    SDL_Event event;
    memset(&event, 0, sizeof(event));
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.sym = SDL_GetKeyFromName(name);
    event.key.keysym.scancode = SDL_GetScancodeFromKey(event.key.keysym.sym);
    if (event.key.keysym.sym == SDLK_UNKNOWN)
        fprintf(stderr, "test pad: no key %s\n", name);
    else
        SDL_PushEvent(&event);
}

// a test pad file's "mode <n>", taken by osw_linux.cpp's loop (PortTakeTestModeRequest)
int testMode = -1;

void ReadTestPad()
{
    if (testPadFile < 0)
        return;
    char buffer[256];
    ssize_t length;
    while ((length = read(testPadFile, buffer, sizeof(buffer))) > 0) {
        testPadLine.append(buffer, length);
        size_t end;
        while ((end = testPadLine.find('\n')) != std::string::npos) {
            char what[16], type[16];
            int which, value;
            std::string line = testPadLine.substr(0, end);
            testPadLine.erase(0, end + 1);
            int fields = sscanf(line.c_str(), "%15s %d %d", what, &which, &value);
            if (getenv("GTASA_PORT_TRACE"))
                fprintf(stderr, "test pad: %s\n", line.c_str());
            if (fields == 3 && !strcmp(what, "axis") && testPad)
                SDL_JoystickSetVirtualAxis(testPad, which, (Sint16)value);
            else if (fields == 3 && !strcmp(what, "button") && testPad)
                SDL_JoystickSetVirtualButton(testPad, which, (Uint8)value);
            else if (fields >= 1 && !strcmp(what, "screenshot"))
                RequestScreenshot(line.c_str() + strlen("screenshot "));
            else if (fields >= 1 && !strcmp(what, "key"))
                PushTestKey(line.c_str());
            else if (fields >= 2 && !strcmp(what, "mode"))
                testMode = which;
            else if (fields >= 1 && !strcmp(what, "detach"))
                DetachTestPad();
            else if (sscanf(line.c_str(), "attach %15s", type) == 1)
                AttachTestJoystick(type);
            else if (fields >= 1 && !strcmp(what, "attach") && !testPad)
                AttachTestPad();
        }
    }
}

#if !defined(__APPLE__)
// The X server gone (#4427, edgeA): Xlib calls its I/O error handler when the connection to the X server breaks (the
// server killed or crashed, the session ended, XWayland stopped with the compositor), and its default prints "X
// connection to :0 broken" and calls exit(1). SDL (SDL 3 under sdl2-compat too) leaves that default in place, so the
// game's static destructors ran in the middle of play, without CGame::Shutdown to empty what they free first: the null
// renderer's rasters (#5513), and the collision models' data (CColModel::~CColModel aborting with "free(): invalid
// size" after a long drive). The game can't go on without its window, and Xlib ends the process when the handler
// returns, so it ends here at once, with Xlib's exit code and no destructors. Saves are written to a file of their own
// and renamed over the slot's only when whole (#5504), so one cut short by this leaves the old save. SDL's Wayland
// driver turns a lost compositor into a quit event instead, the game's normal quit
int XServerGone(void *display)
{
    (void)display;
    fflush(stdout);
    const char *name = getenv("DISPLAY");
    fprintf(stderr, "port: the X server's connection (%s) is gone: the game ends here (exit 1)\n", name ? name : "?");
    _exit(1);
}

// XServerGone as Xlib's I/O error handler, when SDL's video driver is X11 (its own libX11, loaded by SDL: the port
// doesn't link it). Xlib keeps one handler for the process, so it holds for every connection SDL opens
void CatchXServerLoss()
{
    const char *driver = SDL_GetCurrentVideoDriver();
    if (!driver || strcmp(driver, "x11") != 0)
        return;
    void *x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
    if (!x11)
        return;
    typedef int (*IOErrorHandler)(void *);
    IOErrorHandler (*setHandler)(IOErrorHandler) = (IOErrorHandler(*)(IOErrorHandler))dlsym(x11, "XSetIOErrorHandler");
    if (setHandler)
        setHandler(XServerGone);
    dlclose(x11);
}
#else
void CatchXServerLoss() {}
#endif

}  // namespace

bool PortWindowInitialise()
{
    // A key's code is its unshifted character in the layout, as PC's gtaTranslateKey has it from MapVirtualKeyA, so
    // AZERTY's number row is & é " ' ( - è _ ç à (PC's French defaults bind é, its 2 key, to the sub-missions). SDL 3,
    // and so sdl2-compat, gives that row's digits instead by default (its "french_numbers"): only its Latin letters on a
    // non-Latin layout (Russian's, Greek's), the default's other half, which keeps those layouts' letter keys working.
    // Classic SDL 2 has no such option and gives the digits
    SDL_SetHint("SDL_KEYCODE_OPTIONS", "latin_letters");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return false;
    }
    // SDL drops a pad's button presses while none of the app's windows has keyboard focus, as PC's DISCL_FOREGROUND
    // pads read nothing in the background, and players keep that. A test pad's run often has no focus (a locked Mac
    // screen, a display with no window manager), so its presses would be lost while its `key` lines, pushed as
    // events, still arrive: the test pads get background events
    if (getenv("GTASA_PORT_TEST_PAD") && *getenv("GTASA_PORT_TEST_PAD"))
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    CatchXServerLoss();
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0)
        fprintf(stderr, "SDL_InitSubSystem (pads): %s\n", SDL_GetError());
    eventThread = pthread_self();
    pumpTrace = getenv("GTASA_PORT_TRACE") != NULL;
    StartTestPads();
    // the game reads keys, not text (osw.cpp has no WM_CHAR): no input method in between
    SDL_StopTextInput();
    if (getenv("GTASA_PORT_TRACE")) {
        SDL_version linked;
        SDL_GetVersion(&linked);
        fprintf(stderr, "SDL2: %d.%d.%d, video driver %s\n", linked.major, linked.minor, linked.patch,
                SDL_GetCurrentVideoDriver());
    }
    return true;
}

void PortWindowShutdown()
{
    if (pumpTrace && longestGapUntil)
        fprintf(stderr, "SDL2: longest gap between event pumps %.0f ms, until %s\n", longestGap / 1e6, longestGapUntil);
    PortPadsClose();
    if (testPad)
        SDL_JoystickClose(testPad);
    testPad = NULL;
    if (testPadFile >= 0)
        close(testPadFile);
    testPadFile = -1;
    SDL_Quit();
}

namespace {

// the sizes PC's mode list offers on a Windows desktop (4:3, 5:4, 16:10 and the wide ones a D3D9 adapter lists), for
// displays that list fewer modes than that: Wayland and Xvfb give only the desktop's
const int standardSizes[][2] = {
    {640, 480},   {800, 600},   {1024, 768},  {1152, 864},  {1280, 720},  {1280, 768},  {1280, 800},
    {1280, 960},  {1280, 1024}, {1360, 768},  {1366, 768},  {1440, 900},  {1600, 900},  {1600, 1200},
    {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600}, {3840, 2160},
};

void AddMode(PortVideoMode *modes, int &count, int maxModes, int width, int height, int refreshRate)
{
    if (width < 640 || height < 480 || count >= maxModes)
        return;
    for (int i = 0; i < count; i++)
        if (modes[i].width == width && modes[i].height == height)
            return;
    // in a D3D9 adapter's order: by width, then height
    int at = count;
    while (at > 0 && (modes[at - 1].width > width || (modes[at - 1].width == width && modes[at - 1].height > height)))
        at--;
    for (int i = count; i > at; i--)
        modes[i] = modes[i - 1];
    modes[at].width = width;
    modes[at].height = height;
    modes[at].depth = 32;
    modes[at].fullScreen = true;
    modes[at].refreshRate = refreshRate;
    count++;
}

}  // namespace

// The display's own modes, and the standard sizes up to the desktop's. Every one is full-screen as on PC, where the
// game only offers exclusive modes; the window shows it on the desktop's full screen (SDL_WINDOW_FULLSCREEN_DESKTOP),
// with no mode change, and the renderer scales the game's back buffer to it. macOS's Windowed setting or
// $GTASA_PORT_WINDOWED keeps a window of the mode's size instead.
int PortWindowGetVideoModes(PortVideoMode *modes, int maxModes)
{
    int count = 0;
    int display = window ? SDL_GetWindowDisplayIndex(window) : chosenDisplay;
    SDL_DisplayMode desktop;
    if (SDL_GetDesktopDisplayMode(display, &desktop) != 0) {
        fprintf(stderr, "SDL_GetDesktopDisplayMode: %s\n", SDL_GetError());
        desktop.w = 800;
        desktop.h = 600;
        desktop.refresh_rate = 60;
    }
    int total = SDL_GetNumDisplayModes(display);
    for (int i = 0; i < total; i++) {
        SDL_DisplayMode mode;
        if (SDL_GetDisplayMode(display, i, &mode) == 0)
            AddMode(modes, count, maxModes, mode.w, mode.h, mode.refresh_rate);
    }
    for (unsigned i = 0; i < sizeof(standardSizes) / sizeof(standardSizes[0]); i++)
        if (standardSizes[i][0] <= desktop.w && standardSizes[i][1] <= desktop.h)
            AddMode(modes, count, maxModes, standardSizes[i][0], standardSizes[i][1], desktop.refresh_rate);
    if (getenv("GTASA_PORT_TRACE")) {
        fprintf(stderr, "SDL2: desktop %dx%d, %d display modes; the game's:", desktop.w, desktop.h, total);
        for (int i = 0; i < count; i++)
            fprintf(stderr, " %dx%d", modes[i].width, modes[i].height);
        fprintf(stderr, "\n");
    }
    return count;
}

bool PortWindowGetDesktopSize(int *width, int *height)
{
    SDL_DisplayMode desktop;
    if (SDL_GetDesktopDisplayMode(window ? SDL_GetWindowDisplayIndex(window) : chosenDisplay, &desktop) != 0)
        return false;
    *width = desktop.w;
    *height = desktop.h;
    return true;
}

namespace {

// why PortWindowCreate last failed (#4745)
std::string lastError;

// the game's window, made for Vulkan or for GL (depthStencil: the GL config with 24-bit depth and 8-bit stencil)
SDL_Window *MakeWindow(const char *title, int width, int height, bool fullScreen, bool depthStencil)
{
    // At the display's pixels on a scaled display (#4427, dpiA): the drawable, which the swap scales the back buffer to
    // (GL's framebuffer, Vulkan's swapchain, Metal's layer), is the window's size in pixels, while the window's size and
    // the mouse stay in points, as GameRect maps them. Without it, where SDL leaves the scale to the program (classic
    // SDL 2's Wayland driver, or SDL 3 under sdl2-compat with SDL_VIDEO_WAYLAND_SCALE_TO_DISPLAY=0), the drawable was
    // the window's points, which the compositor stretched, blurred: at 1.5 a full-screen game, a 1920x1080 mode
    // included, was drawn into 1280x720. sdl2-compat's default (SCALE_TO_DISPLAY=1) makes a window's points its pixels
    // anyway, and X11 has no window scale: there it changes nothing
    Uint32 flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_ALLOW_HIGHDPI | (fullScreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (vulkanWindow)
        // the Vulkan backend's (#4685, #4687): its surface on the window, made by the backend
        flags |= SDL_WINDOW_VULKAN;
#if defined(__APPLE__)
    else if (metalWindow)
        // the Metal backend's (#4680): a Metal view, its layer drawn by the backend; at the display's pixels
        flags |= SDL_WINDOW_METAL;
#endif
    else if (!plainWindow) {
        SDL_GL_ResetAttributes();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, depthStencil ? 24 : 0);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, depthStencil ? 8 : 0);
        flags |= SDL_WINDOW_OPENGL;
    }
    // the test runs' offscreen driver (a GPU with no display): its window's EGL surface is a pbuffer made at the size
    // the window is created at and never resized, so a later mode (800x600 windowed, the desktop's 1024x768 full
    // screen) would draw into a 640x480 corner (#4701). The window is made at the desktop's size, the largest mode,
    // then sized as asked: the surface holds any mode, and the drawable size is the window's, its lower left corner,
    // where the swap draws and a window screenshot reads
    const char *driver = SDL_GetCurrentVideoDriver();
    SDL_DisplayMode desktop;
    const bool offscreen = driver && strcmp(driver, "offscreen") == 0 &&
                           SDL_GetDesktopDisplayMode(chosenDisplay, &desktop) == 0 &&
                           (desktop.w > width || desktop.h > height);
    SDL_Window *made = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED_DISPLAY(chosenDisplay),
                                        SDL_WINDOWPOS_CENTERED_DISPLAY(chosenDisplay),
                                        offscreen && desktop.w > width ? desktop.w : width,
                                        offscreen && desktop.h > height ? desktop.h : height, flags);
    if (made)
        CatchXServerLoss();  // the GL paths may have changed the video driver (StartGL)
    if (made && offscreen) {
        SDL_SetWindowSize(made, width, height);
        if (getenv("GTASA_PORT_TRACE"))
            fprintf(stderr, "SDL2: offscreen surface %dx%d for a %dx%d window\n", desktop.w > width ? desktop.w : width,
                    desktop.h > height ? desktop.h : height, width, height);
    }
    return made;
}

// ---- the GL context's start (#4745): SDL's GL paths tried in turn, and the context checked before it's taken ----

typedef const unsigned char *(*GetStringFunction)(unsigned);
typedef unsigned (*GetErrorFunction)();
typedef void (*ClearColorFunction)(float, float, float, float);
typedef void (*ClearFunction)(unsigned);
typedef void (*GenFunction)(int, unsigned *);
typedef void (*BindFunction)(unsigned, unsigned);
typedef void (*StorageFunction)(unsigned, unsigned, int, int);
typedef void (*AttachFunction)(unsigned, unsigned, unsigned, unsigned);
typedef unsigned (*StatusFunction)(unsigned);
typedef void (*ReadPixelsFunction)(int, int, int, int, unsigned, unsigned, void *);
typedef void (*ViewportFunction)(int, int, int, int);

bool IsSoftwareRenderer(const char *renderer)
{
    return renderer && (strstr(renderer, "llvmpipe") || strstr(renderer, "softpipe") || strstr(renderer, "swrast") ||
                        strstr(renderer, "Software Rasterizer"));
}

// The context just made, current on this thread: it must answer glGetString, give GL ES 3.0's glBlitFramebuffer if the
// window has no depth and stencil of its own (the back buffer then has them, rwmbr_gl.cpp), and draw: a framebuffer
// cleared to green must read back green (a context of a vendor library that loads but has no driver behind it draws
// nothing, which is a black window). Else false with why. What it is goes to the diagnostics line.
bool CheckGLContext(bool depthStencil, std::string &why)
{
    GetStringFunction getString = (GetStringFunction)SDL_GL_GetProcAddress("glGetString");
    GetErrorFunction getError = (GetErrorFunction)SDL_GL_GetProcAddress("glGetError");
    if (!getString || !getError) {
        why = "the context has no glGetString";
        return false;
    }
    const char *version = (const char *)getString(0x1f02);   // GL_VERSION
    const char *vendor = (const char *)getString(0x1f00);    // GL_VENDOR
    const char *renderer = (const char *)getString(0x1f01);  // GL_RENDERER
    if (!version) {
        char text[64];
        snprintf(text, sizeof(text), "glGetString(GL_VERSION) gives nothing (GL error 0x%x)", getError());
        why = text;
        return false;
    }
    int major = 0, minor = 0;
    if (sscanf(version, "OpenGL ES %d.%d", &major, &minor) != 2)
        major = 2;
    bool blit = major >= 3 && SDL_GL_GetProcAddress("glBlitFramebuffer");
    if (!blit && !depthStencil) {
        why = std::string("no depth and stencil in the window's config and no GL ES 3.0 glBlitFramebuffer (") +
              version + ") for a back buffer with them";
        return false;
    }

    // the draw test: a 4x4 RGBA4 renderbuffer (GL ES 2.0 core) cleared to green and read back
    GenFunction genFramebuffers = (GenFunction)SDL_GL_GetProcAddress("glGenFramebuffers");
    GenFunction genRenderbuffers = (GenFunction)SDL_GL_GetProcAddress("glGenRenderbuffers");
    GenFunction deleteFramebuffers = (GenFunction)SDL_GL_GetProcAddress("glDeleteFramebuffers");
    GenFunction deleteRenderbuffers = (GenFunction)SDL_GL_GetProcAddress("glDeleteRenderbuffers");
    BindFunction bindFramebuffer = (BindFunction)SDL_GL_GetProcAddress("glBindFramebuffer");
    BindFunction bindRenderbuffer = (BindFunction)SDL_GL_GetProcAddress("glBindRenderbuffer");
    StorageFunction storage = (StorageFunction)SDL_GL_GetProcAddress("glRenderbufferStorage");
    AttachFunction attach = (AttachFunction)SDL_GL_GetProcAddress("glFramebufferRenderbuffer");
    StatusFunction status = (StatusFunction)SDL_GL_GetProcAddress("glCheckFramebufferStatus");
    ClearColorFunction clearColor = (ClearColorFunction)SDL_GL_GetProcAddress("glClearColor");
    ClearFunction clear = (ClearFunction)SDL_GL_GetProcAddress("glClear");
    ReadPixelsFunction readPixels = (ReadPixelsFunction)SDL_GL_GetProcAddress("glReadPixels");
    ViewportFunction viewport = (ViewportFunction)SDL_GL_GetProcAddress("glViewport");
    const char *drawTest = "not run";
    if (genFramebuffers && genRenderbuffers && deleteFramebuffers && deleteRenderbuffers && bindFramebuffer &&
        bindRenderbuffer && storage && attach && status && clearColor && clear && readPixels && viewport) {
        unsigned framebuffer = 0, colour = 0;
        genFramebuffers(1, &framebuffer);
        genRenderbuffers(1, &colour);
        bindRenderbuffer(0x8d41, colour);              // GL_RENDERBUFFER
        storage(0x8d41, 0x8056, 4, 4);                 // GL_RGBA4
        bindFramebuffer(0x8d40, framebuffer);          // GL_FRAMEBUFFER
        attach(0x8d40, 0x8ce0, 0x8d41, colour);        // GL_COLOR_ATTACHMENT0
        if (status(0x8d40) == 0x8cd5) {                // GL_FRAMEBUFFER_COMPLETE
            unsigned char pixel[4] = {0x55, 0x55, 0x55, 0x55};
            viewport(0, 0, 4, 4);
            clearColor(0.0f, 1.0f, 0.0f, 1.0f);
            clear(0x4000);                             // GL_COLOR_BUFFER_BIT
            readPixels(1, 1, 1, 1, 0x1908, 0x1401, pixel);  // GL_RGBA, GL_UNSIGNED_BYTE
            if (pixel[0] > 0x20 || pixel[1] < 0xe0 || pixel[2] > 0x20) {
                char text[160];
                snprintf(text, sizeof(text), "the context doesn't draw: a framebuffer cleared to green reads back "
                         "%02x%02x%02x (GL error 0x%x)", pixel[0], pixel[1], pixel[2], getError());
                why = text;
            } else
                drawTest = "ok";
        } else
            drawTest = "skipped (an RGBA4 framebuffer isn't complete)";
        bindFramebuffer(0x8d40, 0);
        bindRenderbuffer(0x8d41, 0);
        deleteFramebuffers(1, &framebuffer);
        deleteRenderbuffers(1, &colour);
        clearColor(0.0f, 0.0f, 0.0f, 0.0f);
        while (getError() != 0) {
        }
        if (!why.empty())
            return false;
    }
    bool software = IsSoftwareRenderer(renderer);
    PortDiagnosticsSetGL(software, "%s, %s, %s%s%s", version, vendor ? vendor : "?", renderer ? renderer : "?",
                         blit ? "" : ", no GL ES 3.0 blit (drawn unscaled)", software ? ", software rendering" : "");
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "SDL2: GL context %s / %s / %s, draw test %s\n", version, vendor, renderer, drawTest);
    if (software)
        fprintf(stderr, "renderer: OpenGL renders in software (%s): no GPU driver for this %d-bit build was found, so "
                "the game will be slow (docs/linux-port.md#troubleshooting)\n", renderer, (int)sizeof(void *) * 8);
    if (!blit)
        fprintf(stderr, "renderer: %s has no GL ES 3.0 glBlitFramebuffer: the game is drawn unscaled, bottom left\n",
                version);
    return true;
}

// the X11 GL API SDL's video device was made with ("1": EGL, "0": SDL's default, GLX where it gives GL ES, else EGL):
// SDL reads the hint as it makes the device, so another one needs the video subsystem started again
std::string deviceEgl;

// One of SDL's GL paths: the video driver (NULL: as it is), X11's EGL ("1") or SDL's default ("0"), and the GL config
// with or without depth and stencil. The window and its checked context, or false with why
bool TryGLPath(const char *title, int width, int height, bool fullScreen, const char *driver, const char *forceEgl,
               bool depthStencil, std::string &why)
{
    const char *now = SDL_GetCurrentVideoDriver();
    std::string current = now ? now : "";
    std::string wanted = driver ? driver : current;
    if (wanted != current || deviceEgl != forceEgl) {
        // over the environment's SDL_VIDEO_X11_FORCE_EGL
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_X11_FORCE_EGL, forceEgl, SDL_HINT_OVERRIDE);
        SDL_VideoQuit();
        if (SDL_VideoInit(wanted.empty() ? NULL : wanted.c_str()) != 0) {
            why = std::string("SDL_VideoInit: ") + SDL_GetError();
            if (SDL_VideoInit(current.empty() ? NULL : current.c_str()) != 0)
                fprintf(stderr, "SDL2: video driver %s again: %s\n", current.c_str(), SDL_GetError());
            return false;
        }
        deviceEgl = forceEgl;
        chosenDisplay = chosenDisplay < SDL_GetNumVideoDisplays() ? chosenDisplay : 0;
    }
    window = MakeWindow(title, width, height, fullScreen, depthStencil);
    if (!window) {
        why = std::string("SDL_CreateWindow: ") + SDL_GetError();
        return false;
    }
    context = SDL_GL_CreateContext(window);
    if (!context) {
        why = std::string("SDL_GL_CreateContext: ") + SDL_GetError();
    } else if (SDL_GL_MakeCurrent(window, context) != 0) {
        why = std::string("SDL_GL_MakeCurrent: ") + SDL_GetError();
    } else if (CheckGLContext(depthStencil, why))
        return true;
    if (context)
        SDL_GL_DeleteContext(context);
    context = NULL;
    SDL_DestroyWindow(window);
    window = NULL;
    return false;
}

// The GL window and context: SDL's own path first; then, as each can fail where another works (a 32-bit libglvnd with
// no 32-bit vendor library for GLX or for EGL, an EGL that has no X11 or Wayland platform), X11's other GL API (EGL for
// GLX, or GLX for EGL), the other window system (Wayland for X11 or X11 for Wayland, when its display is there), and a
// config with no depth and stencil (the back buffer has its own when GL ES 3.0's blit is there). Each path tried and
// why it failed is kept for the message (lastError)
bool StartGL(const char *title, int width, int height, bool fullScreen)
{
    const char *driver = SDL_GetCurrentVideoDriver();
    std::string original = driver ? driver : "";
    const char *forced = SDL_GetHint(SDL_HINT_VIDEO_X11_FORCE_EGL);
    bool x11 = original == "x11";
    bool egl = forced && atoi(forced) != 0;
    deviceEgl = egl ? "1" : "0";
    struct Path
    {
        std::string driver;    // empty: the original
        const char *forceEgl;  // NULL: as it was (the environment's SDL_VIDEO_X11_FORCE_EGL, or SDL's default)
        bool depthStencil;
        const char *label;
    };
    std::vector<Path> paths;
    Path first = {"", NULL, true, ""};
    paths.push_back(first);
    if (!getenv("GTASA_PORT_GL_ONE_PATH")) {
        if (x11) {
            Path other = {"", egl ? "0" : "1", true, egl ? "GLX" : "EGL"};
            paths.push_back(other);
        }
        if (x11 && getenv("WAYLAND_DISPLAY")) {
            Path wayland = {"wayland", NULL, true, ""};
            paths.push_back(wayland);
        } else if (original == "wayland" && getenv("DISPLAY")) {
            Path glx = {"x11", "0", true, "GLX"}, eglX11 = {"x11", "1", true, "EGL"};
            paths.push_back(eglX11);
            paths.push_back(glx);
        }
        Path noDepth = {original, NULL, false, "no depth/stencil"};
        paths.push_back(noDepth);
    }
    lastError.clear();
    for (size_t i = 0; i < paths.size(); i++) {
        const Path &path = paths[i];
        std::string why;
        // the path's name: the video driver, and X11's GL API
        const char *driverName = path.driver.empty() ? original.c_str() : path.driver.c_str();
        std::string name = driverName[0] ? driverName : "?";
        if (path.label[0])
            name += std::string(" (") + path.label + ")";
        else if (strcmp(driverName, "x11") == 0)
            name += egl ? " (EGL)" : " (SDL's choice of GLX or EGL)";
        const char *forceEgl = path.forceEgl ? path.forceEgl : egl ? "1" : "0";
        if (TryGLPath(title, width, height, fullScreen, path.driver.empty() ? NULL : path.driver.c_str(), forceEgl,
                      path.depthStencil, why)) {
            if (i > 0)
                fprintf(stderr, "SDL2: GL started on %s, after: %s\n", name.c_str(), lastError.c_str());
            return true;
        }
        fprintf(stderr, "SDL2: GL on %s: %s\n", name.c_str(), why.c_str());
        if (!lastError.empty())
            lastError += "; ";
        lastError += name + ": " + why;
    }
    // back as it was, for the message box
    const char *now = SDL_GetCurrentVideoDriver();
    if (!original.empty() && (!now || original != now || deviceEgl != (egl ? "1" : "0"))) {
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_X11_FORCE_EGL, egl ? "1" : "0", SDL_HINT_OVERRIDE);
        SDL_VideoQuit();
        SDL_VideoInit(original.c_str());
        deviceEgl = egl ? "1" : "0";
    }
    return false;
}

}  // namespace

void *PortWindowCreate(const char *title, int width, int height, bool fullScreen)
{
    lastError.clear();
    windowFullScreen = fullScreen;
#if defined(__APPLE__)
    if (metalWindow) {
        window = MakeWindow(title, width, height, fullScreen, false);
        if (window)
            metalView = SDL_Metal_CreateView(window);
        if (!window || !metalView) {
            lastError = std::string(window ? "SDL_Metal_CreateView: " : "SDL_CreateWindow: ") + SDL_GetError();
            fprintf(stderr, "%s\n", lastError.c_str());
            if (window)
                SDL_DestroyWindow(window);
            window = NULL;
        }
        return window;
    }
#endif
    if (plainWindow) {
        window = MakeWindow(title, width, height, fullScreen, false);
        if (!window) {
            lastError = std::string("SDL_CreateWindow: ") + SDL_GetError();
            fprintf(stderr, "%s\n", lastError.c_str());
        }
        return window;
    }
    if (vulkanWindow) {
        window = MakeWindow(title, width, height, fullScreen, true);
        if (!window) {
            // SDL couldn't load the Vulkan loader, or no driver gives the window system's surface: most often no Vulkan
            // driver of this build's architecture is installed
            char text[512];
            snprintf(text, sizeof(text), "SDL can't make a Vulkan window (no Vulkan driver for this %d-bit build?): %s",
                     (int)sizeof(void *) * 8, SDL_GetError());
            lastError = text;
            fprintf(stderr, "SDL_CreateWindow: %s\n", lastError.c_str());
        }
        return window;
    }
    if (!StartGL(title, width, height, fullScreen)) {
        PortDiagnosticsSetGL(false, "failed: %s", lastError.c_str());
        return NULL;
    }
    return window;
}

const char *PortWindowLastError() { return lastError.c_str(); }

void PortWindowSetDisplay(int display)
{
    chosenDisplay = display >= 0 && display < SDL_GetNumVideoDisplays() ? display : 0;
}

int PortWindowGetNumDisplays()
{
    int count = SDL_GetNumVideoDisplays();
    return count > 0 ? count : 1;
}

void PortWindowGetDisplayName(int display, char *name, unsigned size)
{
    const char *sdlName = SDL_GetDisplayName(display);
    SDL_DisplayMode desktop;
    if (SDL_GetDesktopDisplayMode(display, &desktop) == 0)
        snprintf(name, size, "%d: %s (%dx%d)", display + 1, sdlName ? sdlName : "Display", desktop.w, desktop.h);
    else
        snprintf(name, size, "%d: %s", display + 1, sdlName ? sdlName : "Display");
}

void PortWindowUseVulkan(bool vulkan) { vulkanWindow = vulkan; }

void PortWindowUseMetal(bool metal) { metalWindow = metal; }

void *PortWindowMetalLayer()
{
#if defined(__APPLE__)
    return metalView ? SDL_Metal_GetLayer(metalView) : NULL;
#else
    return NULL;
#endif
}

void PortWindowSetVideoMode(const PortVideoMode &mode)
{
    if (!window)
        return;
    bool fullScreen = mode.fullScreen && !PortWindowedMode();
    if (!fullScreen) {
        if (windowFullScreen)
            SDL_SetWindowFullscreen(window, 0);
        SDL_SetWindowSize(window, mode.width, mode.height);
        int display = SDL_GetWindowDisplayIndex(window);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    } else if (!windowFullScreen && SDL_SetWindowFullscreen(window, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0)
        fprintf(stderr, "SDL_SetWindowFullscreen: %s\n", SDL_GetError());
    windowFullScreen = fullScreen;
    gameWidth = mode.width;
    gameHeight = mode.height;
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "SDL2: mode %dx%d, %s\n", mode.width, mode.height, fullScreen ? "full screen" : "windowed");
}

void PortWindowShow()
{
    if (window)
        SDL_ShowWindow(window);
}

void PortWindowDestroy()
{
    if (context)
        SDL_GL_DeleteContext(context);
    context = NULL;
#if defined(__APPLE__)
    if (metalView)
        SDL_Metal_DestroyView(metalView);
    metalView = NULL;
#endif
    if (window)
        SDL_DestroyWindow(window);
    window = NULL;
}

void PortWindowSetTitle(const char *title)
{
    if (window)
        SDL_SetWindowTitle(window, title);
}

// a pump at most every 100 ms (a few of the loading screens' frames at vsync), so it costs next to nothing
void PortWindowKeepAlive(const char *where)
{
    if (!pthread_equal(pthread_self(), eventThread) || PortNanoseconds() - lastPump < 100000000ull)
        return;
    SDL_PumpEvents();
    NotePump(where);
}

bool PortWindowPollEvent(PortEvent *event)
{
    NotePump("MessageLoop");
    ReadTestPad();
    SDL_Event sdl;
    while (SDL_PollEvent(&sdl)) {
        memset(event, 0, sizeof(*event));
        switch (sdl.type) {
        case SDL_QUIT:
            event->type = PORT_EVENT_QUIT;
            return true;
        case SDL_WINDOWEVENT:
            switch (sdl.window.event) {
            case SDL_WINDOWEVENT_FOCUS_GAINED:
            case SDL_WINDOWEVENT_FOCUS_LOST:
                event->type = PORT_EVENT_FOCUS;
                event->down = sdl.window.event == SDL_WINDOWEVENT_FOCUS_GAINED;
                return true;
            case SDL_WINDOWEVENT_MINIMIZED:
            case SDL_WINDOWEVENT_RESTORED:
                event->type = PORT_EVENT_MINIMISED;
                event->down = sdl.window.event == SDL_WINDOWEVENT_MINIMIZED;
                return true;
            case SDL_WINDOWEVENT_SIZE_CHANGED:
                // full screen, the window is the desktop's size and the camera keeps the mode's
                if (windowFullScreen)
                    break;
                event->type = PORT_EVENT_RESIZE;
                event->x = sdl.window.data1;
                event->y = sdl.window.data2;
                return true;
            }
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (sdl.key.repeat)
                break;
            event->type = PORT_EVENT_KEY;
            event->down = sdl.type == SDL_KEYDOWN;
            event->key = TranslateKey(sdl.key.keysym);
            return true;
        case SDL_MOUSEMOTION: {
            // WM_MOUSEMOVE's position is in the client area, which on PC is the mode's size
            event->type = PORT_EVENT_MOUSE_MOVE;
            event->x = sdl.motion.x;
            event->y = sdl.motion.y;
            int x, y, width, height;
            if (GameRect(&x, &y, &width, &height)) {
                event->x = (int)((long long)(event->x - x) * gameWidth / width);
                event->y = (int)((long long)(event->y - y) * gameHeight / height);
            }
            return true;
        }
        case SDL_MOUSEWHEEL:
            // DirectInput's lZ is in WHEEL_DELTA units (120 a notch), and turns as the wheel does: positive away from the
            // player. Under the system's "natural" scrolling (macOS's default, and a Wayland compositor's setting) SDL
            // gives the content's direction instead, the wheel's reversed, and says so (SDL_MOUSEWHEEL_FLIPPED); the port
            // turned it into a notch the other way, so the weapon, the sniper's zoom, the radio and the map's zoom went
            // backwards. The wheel's own direction, as DirectInput reads it (#4427)
            wheelSinceRead += (sdl.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -sdl.wheel.y : sdl.wheel.y) * 120;
            break;
        // hot-plug (#4641): pads_sdl2.cpp says whether it changes the pads offered
        case SDL_JOYDEVICEADDED:
        case SDL_JOYDEVICEREMOVED:
            if (PortPadsHotplugEvent(&sdl)) {
                event->type = PORT_EVENT_PADS_CHANGED;
                return true;
            }
            break;
        }
    }
    return false;
}

void PortWindowWarpMouse(int x, int y)
{
    if (!window)
        return;
    int left, top, width, height;
    if (GameRect(&left, &top, &width, &height)) {
        x = left + (int)((long long)x * width / gameWidth);
        y = top + (int)((long long)y * height / gameHeight);
    }
    // in relative mode the cursor is held: the warp is only where it goes when it's freed. SDL 2.0.22 made a warp
    // there a movement too (the warp's distance from the cursor's position), which the game would read
    if (relativeMouse) {
        heldX = x;
        heldY = y;
        return;
    }
    SDL_WarpMouseInWindow(window, x, y);
}

void PortWindowShowCursor(bool show) { SDL_ShowCursor(show ? SDL_ENABLE : SDL_DISABLE); }

static void UpdateRelativeMouse()
{
    bool relative = relativeForDevice || relativeForPlay;
    if (relative == relativeMouse)
        return;
    relativeMouse = relative;
    if (SDL_SetRelativeMouseMode(relative ? SDL_TRUE : SDL_FALSE) != 0)
        fprintf(stderr, "SDL_SetRelativeMouseMode: %s\n", SDL_GetError());
    // the cursor, freed, where the game last put it (the menu's centre, CMenuManager::Initialise's), if the window
    // still has the focus: not pulled back into it from another window's
    if (!relative && heldX >= 0 && window && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS))
        SDL_WarpMouseInWindow(window, heldX, heldY);
    heldX = -1;
    // what moved before the switch isn't the game's to read
    SDL_GetRelativeMouseState(NULL, NULL);
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "SDL2: mouse %s\n",
                !relative ? "free" : relativeForDevice ? "relative (DirectInput exclusive)" : "relative (in play)");
}

void PortWindowSetRelativeMouse(bool relative)
{
    relativeForDevice = relative;
    UpdateRelativeMouse();
}

// The game's play holds the mouse (#5357). PC's play re-centres the cursor each frame (Idle's RsMouseSetPos), which
// with the cursor hidden keeps it in the window while DirectInput reads the movement; the port's window is often a
// window, where PC's play was only ever full screen, and since the menu no longer switches the mouse to exclusive
// (Frontend.cpp's CMenuManager::SwitchMenuOnAndOff, GTA_FIXES) nothing else holds it. A warp can't do that job on
// Wayland: a client can't move the pointer there, so SDL3 (sdl2-compat) either warps through a pointer lock's hint,
// unlocked again at once (the pointer is free between frames and leaves the window, and the motion SDL makes up for
// the warp sets the next movement's origin before the compositor has moved the pointer: choppy, and jumps), or turns
// the warps into relative mode itself, but only once it sees two warps to the centre within 30 ms ("warp
// emulation"). At the 30 fps frame limit they're 33 ms apart: on at the start of play only by chance (a late frame
// then an early one), and once a focus change has ended it, not back. So SDL's relative mode in play, asked for:
// on X11 and XWayland too (XInput2's raw motion and a pointer grab), and on macOS
void PortWindowHoldMouse(bool hold)
{
    relativeForPlay = hold;
    UpdateRelativeMouse();
}

void PortWindowGetMouseState(PortMouseState *state)
{
    Uint32 buttons = SDL_GetRelativeMouseState(&state->dx, &state->dy);
    state->wheel = wheelSinceRead;
    wheelSinceRead = 0;
    memset(state->buttons, 0, sizeof(state->buttons));
    // DirectInput's order: left, right, middle, then the two X buttons
    state->buttons[0] = (buttons & SDL_BUTTON_LMASK) ? 0x80 : 0;
    state->buttons[1] = (buttons & SDL_BUTTON_RMASK) ? 0x80 : 0;
    state->buttons[2] = (buttons & SDL_BUTTON_MMASK) ? 0x80 : 0;
    state->buttons[3] = (buttons & SDL_BUTTON_X1MASK) ? 0x80 : 0;
    state->buttons[4] = (buttons & SDL_BUTTON_X2MASK) ? 0x80 : 0;
}

bool PortWindowIsShiftDown(bool right)
{
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    return keys[right ? SDL_SCANCODE_RSHIFT : SDL_SCANCODE_LSHIFT] != 0;
}

#if !defined(__APPLE__)
// Shift held on the X server, whatever window has the focus: XQueryKeymap on a connection of its own, from the libX11
// SDL's x11 driver loaded (the port doesn't link it). SDL's own keyboard state is only a focused window's
static bool X11ShiftHeld()
{
    void *x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_NOLOAD);
    if (!x11) {
        fprintf(stderr, "selection: no libX11 loaded: Shift isn't read\n");
        return false;
    }
    typedef void *(*OpenDisplay)(const char *);
    typedef int (*CloseDisplay)(void *);
    typedef int (*QueryKeymap)(void *, char *);
    typedef unsigned char (*KeysymToKeycode)(void *, unsigned long);
    OpenDisplay openDisplay = (OpenDisplay)dlsym(x11, "XOpenDisplay");
    CloseDisplay closeDisplay = (CloseDisplay)dlsym(x11, "XCloseDisplay");
    QueryKeymap queryKeymap = (QueryKeymap)dlsym(x11, "XQueryKeymap");
    KeysymToKeycode keysymToKeycode = (KeysymToKeycode)dlsym(x11, "XKeysymToKeycode");
    bool held = false;
    void *display = openDisplay && closeDisplay && queryKeymap && keysymToKeycode ? openDisplay(NULL) : NULL;
    if (display) {
        char keys[32];
        memset(keys, 0, sizeof(keys));
        queryKeymap(display, keys);
        const unsigned long shifts[] = {0xffe1, 0xffe2};  // XK_Shift_L, XK_Shift_R
        for (int i = 0; i < 2; i++) {
            unsigned char code = keysymToKeycode(display, shifts[i]);
            if (code && (keys[code / 8] & (1 << (code % 8))))
                held = true;
        }
        closeDisplay(display);
    } else
        fprintf(stderr, "selection: no X display for Shift's state\n");
    dlclose(x11);
    return held;
}
#endif

bool PortWindowStartWindowRequested()
{
    // a test pad file's lines so far (a "button 4 1" written before the start holds its Back)
    ReadTestPad();
    bool shift = false;
#if !defined(__APPLE__)
    const char *driver = SDL_GetCurrentVideoDriver();
    if (driver && strcmp(driver, "x11") == 0)
        shift = X11ShiftHeld();
#endif
    if (shift)
        fprintf(stderr, "selection: Shift is held\n");
    return shift || PortPadsBackHeld();
}

// The layouts PC's defaults are written for, told apart by the characters at four of a US keyboard's places: Q, Y, the
// minus beside 0 and the semicolon (an X server's, Wayland's and macOS's layouts alike):
// - AZERTY, French and Belgian: A where US has Q;
// - QWERTZ (Z where US has Y): German and Austrian with their ß beside 0, Swiss German with ' there and ö at the
//   semicolon, Swiss French with ' there and é at the semicolon (Windows' Swiss French is LANG_FRENCH); other QWERTZ
//   layouts (Czech, Hungarian...) are their own languages on PC, so English's defaults;
// - Spanish (Spain's and Latin America's) with ñ at the semicolon, Italian with ò.
// A layout of another language with the same keys there gives English's defaults (Canadian French, which Windows calls
// LANG_FRENCH, looks like US English's here)
PortKeyboardLayout PortWindowKeyboardLayout()
{
    if (!SDL_WasInit(SDL_INIT_VIDEO))
        return PORT_LAYOUT_UNKNOWN;
    // SDL's Wayland driver takes the seat's keymap from an event, which it reads only at a pump: InitialiseLanguage
    // runs before the first, and every key read as SDL's default US layout there, so every keyboard got English's
    // defaults (#4427, rev3: #5497 on Wayland). One pump takes the keymap in; the events it queues stay for
    // PortWindowPollEvent. X11's and macOS's keymaps are read at SDL_Init, and read the same either way
    SDL_PumpEvents();
    SDL_Keycode q = SDL_GetKeyFromScancode(SDL_SCANCODE_Q);
    SDL_Keycode y = SDL_GetKeyFromScancode(SDL_SCANCODE_Y);
    SDL_Keycode minus = SDL_GetKeyFromScancode(SDL_SCANCODE_MINUS);
    SDL_Keycode semicolon = SDL_GetKeyFromScancode(SDL_SCANCODE_SEMICOLON);
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "SDL2: keyboard layout's Q, Y, minus and semicolon: 0x%x 0x%x 0x%x 0x%x\n", (unsigned)q,
                (unsigned)y, (unsigned)minus, (unsigned)semicolon);
    if (q == SDLK_a)
        return PORT_LAYOUT_FRENCH;
    if (y == SDLK_z) {
        if (minus == 0xdf || (minus == SDLK_QUOTE && semicolon == 0xf6))
            return PORT_LAYOUT_GERMAN;
        if (minus == SDLK_QUOTE && semicolon == 0xe9)
            return PORT_LAYOUT_FRENCH;
        return PORT_LAYOUT_OTHER;
    }
    if (semicolon == 0xf1)
        return PORT_LAYOUT_SPANISH;
    if (semicolon == 0xf2)
        return PORT_LAYOUT_ITALIAN;
    return PORT_LAYOUT_OTHER;
}

void PortWindowSwap(bool vsync)
{
    if (!context)
        return;
    // on the thread whose context is current (the render queue's): the flip's rwRASTERFLIPWAITVSYNC, which PC's
    // psCameraShowRaster passes with the frame limiter on (D3D9's _rwD3D9RasterShowRaster resets the device with
    // D3DPRESENT_INTERVAL_ONE for it), and GTA_FIXES' in play at every frame limit (osw_linux.cpp's PlayFlipFlags: GL
    // has no mailbox present, so a limit above the refresh is capped there). Adaptive where the driver has it (a late
    // frame swaps at once rather than a whole refresh later), else every refresh (#4654)
    static int vsyncSet = -1;
    if (vsyncSet != (vsync ? 1 : 0)) {
        vsyncSet = vsync ? 1 : 0;
        int interval = 0;
        if (vsync)
            interval = SDL_GL_SetSwapInterval(-1) == 0 ? -1 : 1;
        if (interval != -1 && SDL_GL_SetSwapInterval(interval) != 0)
            fprintf(stderr, "SDL2: swap interval %d: %s\n", interval, SDL_GetError());
        else if (getenv("GTASA_PORT_TRACE"))
            fprintf(stderr, "SDL2: swap interval %d\n", interval);
    }
    // the first swaps' errors (#4745): a surface that never shows (eglSwapBuffers failing on a window system its EGL
    // platform isn't) is a black window, said here once
    static int checkedSwaps;
    if (checkedSwaps < 3) {
        checkedSwaps++;
        SDL_ClearError();
        SDL_GL_SwapWindow(window);
        const char *error = SDL_GetError();
        static bool said;
        if (error && *error && !said) {
            said = true;
            fprintf(stderr, "renderer: the swap failed, the window may show nothing: %s (video driver %s; "
                    "gta_sa --diagnose)\n", error, SDL_GetCurrentVideoDriver());
        }
        return;
    }
    PortWaitNote("the swap (SDL_GL_SwapWindow)");
    SDL_GL_SwapWindow(window);
    PortWaitNote(NULL);
}

bool PortWindowCreateGLContext()
{
    if (!window)
        return false;
    if (!context) {
        context = SDL_GL_CreateContext(window);
        if (!context) {
            fprintf(stderr, "SDL_GL_CreateContext: %s\n", SDL_GetError());
            return false;
        }
    }
    return true;
}

void PortWindowGLMakeCurrent(bool current)
{
    if (SDL_GL_MakeCurrent(window, current ? context : NULL) != 0)
        fprintf(stderr, "SDL_GL_MakeCurrent: %s\n", SDL_GetError());
}

void PortWindowGetDrawableSize(int *width, int *height)
{
    *width = *height = 0;
#if defined(GTASA_PORT_VULKAN)
    if (window && vulkanWindow) {
        SDL_Vulkan_GetDrawableSize(window, width, height);
        return;
    }
#endif
#if defined(__APPLE__)
    if (window && metalWindow) {
        SDL_Metal_GetDrawableSize(window, width, height);
        return;
    }
#endif
    if (window && plainWindow)
        SDL_GetWindowSizeInPixels(window, width, height);
    else if (window)
        SDL_GL_GetDrawableSize(window, width, height);
}

#if defined(GTASA_PORT_VULKAN)
bool PortWindowVulkanInstanceExtensions(unsigned *count, const char **names)
{
    return window && SDL_Vulkan_GetInstanceExtensions(window, count, names);
}

bool PortWindowCreateVulkanSurface(void *instance, void *surface)
{
    if (window && SDL_Vulkan_CreateSurface(window, (VkInstance)instance, (VkSurfaceKHR *)surface))
        return true;
    fprintf(stderr, "SDL_Vulkan_CreateSurface: %s\n", SDL_GetError());
    return false;
}

const char *PortWindowVulkanDeviceExtension() { return NULL; }
const void *PortWindowVulkanSwapchainNext() { return NULL; }
#endif

void *PortWindowGLGetProcAddress(const char *name) { return SDL_GL_GetProcAddress(name); }

// $GTASA_PORT_RENDER_CHECK: the window and its GL ES 2.0 context, as the renderer makes them, one cleared frame, and
// out, before the data folder is looked for (no game files needed): the CI's check that the GL ES context starts
// (Mesa's llvmpipe on SDL's offscreen driver on Linux, .github/workflows/linux-port.yml). With $GTASA_RENDERER=vulkan,
// in a build with the Vulkan backend, the Vulkan renderer's (render_check_vulkan.cpp, #4718)
int PortWindowRenderCheck()
{
#if defined(GTASA_PORT_METAL)
    // macOS: Metal's (render_check_metal.mm), its only renderer
    return PortWindowMetalRenderCheck();
#endif
#if defined(GTASA_PORT_VULKAN)
    const char *renderer = getenv("GTASA_RENDERER");
    if (renderer && strcmp(renderer, "vulkan") == 0) {
        vulkanWindow = true;
        return PortWindowVulkanRenderCheck();
    }
#endif
    typedef const unsigned char *(*GetStringFunction)(unsigned);
    typedef void (*ClearColorFunction)(float, float, float, float);
    typedef void (*ClearFunction)(unsigned);
    typedef unsigned (*GetErrorFunction)();
    if (!PortWindowInitialise())
        return 1;
    int status = 1;
    if (PortWindowCreate("gtasa-pc render check", 640, 480, false) && PortWindowCreateGLContext()) {
        PortWindowGLMakeCurrent(true);
        GetStringFunction getString = (GetStringFunction)SDL_GL_GetProcAddress("glGetString");
        ClearColorFunction clearColor = (ClearColorFunction)SDL_GL_GetProcAddress("glClearColor");
        ClearFunction clear = (ClearFunction)SDL_GL_GetProcAddress("glClear");
        GetErrorFunction getError = (GetErrorFunction)SDL_GL_GetProcAddress("glGetError");
        if (getString && clearColor && clear && getError) {
            const unsigned names[] = {0x1f00, 0x1f01, 0x1f02, 0x8b8c};  // GL_VENDOR, _RENDERER, _VERSION, GLSL's
            const char *labels[] = {"vendor", "renderer", "version", "shading language"};
            for (int i = 0; i < 4; i++) {
                const unsigned char *text = getString(names[i]);
                fprintf(stderr, "render check: GL %s: %s\n", labels[i], text ? (const char *)text : "(none)");
            }
            clearColor(0.0f, 0.0f, 0.0f, 1.0f);
            clear(0x4000 | 0x100 | 0x400);  // colour, depth, stencil
            PortWindowSwap(false);
            unsigned error = getError();
            int pointWidth, pointHeight, pixelWidth, pixelHeight;
            SDL_GetWindowSize(window, &pointWidth, &pointHeight);
            SDL_GL_GetDrawableSize(window, &pixelWidth, &pixelHeight);
            fprintf(stderr, "render check: window %dx%d, drawable %dx%d, GL error 0x%x, video driver %s\n", pointWidth,
                    pointHeight, pixelWidth, pixelHeight, error, SDL_GetCurrentVideoDriver());
            status = error == 0 && getString(0x1f02) ? 0 : 1;
        } else
            fprintf(stderr, "render check: no glGetString/glClear from the context\n");
        PortWindowGLMakeCurrent(false);
    }
    PortWindowDestroy();
    PortWindowShutdown();
    fprintf(stderr, "render check: %s\n", status == 0 ? "ok" : "failed");
    return status;
}

void PortWindowMessageBox(bool error, const char *title, const char *text)
{
    fprintf(stderr, "%s: %s: %s\n", error ? "error" : "warning", title ? title : "", text ? text : "");
    // tests on a virtual display: no box to wait on
    if (getenv("GTASA_PORT_NO_MESSAGE_BOX"))
        return;
    // the box waits for the user, which the hang watchdog doesn't count
    PortHangWaitForUser(true);
    SDL_ShowSimpleMessageBox(error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_WARNING, title, text, window);
    PortHangWaitForUser(false);
}

int PortWindowAsk(const char *title, const char *text, const char *const *buttons, int count)
{
    SDL_MessageBoxButtonData data[4];
    if (count < 1 || count > 4)
        return -1;
    // the default first, shown right to left (the last on the right): SDL3's X11 box (under sdl2-compat) focuses the
    // first button and Return presses the focused one, whatever the Return flag says (it also draws them left to right)
    for (int i = 0; i < count; i++) {
        data[i].flags = i == 0 ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0;
        data[i].buttonid = count - 1 - i;
        data[i].text = buttons[count - 1 - i];
    }
    SDL_MessageBoxData box;
    memset(&box, 0, sizeof(box));
    box.flags = SDL_MESSAGEBOX_WARNING;
#if SDL_VERSION_ATLEAST(2, 0, 12)
    box.flags |= SDL_MESSAGEBOX_BUTTONS_RIGHT_TO_LEFT;
#endif
    box.title = title;
    box.message = text;
    box.numbuttons = count;
    box.buttons = data;
    int pressed = count - 1;
    // the box waits for the user, which the hang watchdog doesn't count
    PortHangWaitForUser(true);
    if (SDL_ShowMessageBox(&box, &pressed) != 0) {
        fprintf(stderr, "SDL_ShowMessageBox: %s\n", SDL_GetError());
        pressed = -1;
    } else if (pressed < 0)  // closed
        pressed = count - 1;
    PortHangWaitForUser(false);
    return pressed;
}

bool PortWindowIsHeadless() { return false; }

// the current mode's of the window's display: the desktop's, as a full-screen mode is the desktop's own
// (SDL_WINDOW_FULLSCREEN_DESKTOP); SDL keeps it, updated when the display's mode changes, so this is cheap each frame
int PortWindowRefreshRate()
{
    SDL_DisplayMode mode;
    if (!window || SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &mode) != 0)
        return 0;
    return mode.refresh_rate;
}

int PortTakeTestModeRequest()
{
    int mode = testMode;
    testMode = -1;
    return mode;
}

bool PortTakeScreenshotRequest(char *path, unsigned size)
{
    pthread_mutex_lock(&screenshotLock);
    bool wanted = !screenshotPath.empty();
    if (wanted) {
        snprintf(path, size, "%s", screenshotPath.c_str());
        screenshotPath.clear();
    }
    pthread_mutex_unlock(&screenshotLock);
    return wanted;
}
