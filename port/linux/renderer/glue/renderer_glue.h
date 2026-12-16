// Between RWMBR's driver (renderer/RWMBR), its OS glue (rwmbr_os.cpp) and the port's device code
// (stubs/render_null.cpp, which keeps the video modes and the D3D9 entry points for both renderers)
#pragma once

#include <rwcore.h>

// rwmbr_os.cpp: the backend's context, the render queue and its thread (from _rwOpenGLOpen)
bool PortRendererOpen();
// from _rwOpenGLClose: the render queue's thread drains and stops, and the queue runs on the caller's thread from then
// on, the GL context current there (the window layer deletes the context next)
void PortRendererClose();
// the game's back buffer: its video mode's size, scaled to the window at the swap
void PortRendererSetBackBufferSize(int width, int height);
// the backend's (rwmbr_gl.cpp for GL ES 2, rq/vulkan/RQVKDevice.cpp for Vulkan): its context on the window, and
// making it current on the calling thread or none (GL's; Vulkan's device has no current thread)
bool PortRendererCreateContext();
void PortRendererMakeCurrent(bool current);
// rwmbr_os.cpp, for the backends (#4745): why the backend's context didn't start (printf's format; the backend prints
// it, this keeps it for main's message, the start-up diagnostics line and the selection window's note), and
// what the started one runs on (the diagnostics line's: Vulkan's device and driver)
void PortRendererFailed(const char *format, ...) __attribute__((format(printf, 1, 2)));
const char *PortRendererFailure();
void PortRendererSetDescription(const char *format, ...) __attribute__((format(printf, 1, 2)));
const char *PortRendererDescription();
// shared by the backends (rwmbr_os.cpp): the name of this frame's screenshot if one is wanted ($GTASA_PORT_SCREENSHOT,
// a test pad's "screenshot" line), and a screenshot written from RGBA pixels whose first row is the bottom one (GL's)
bool PortRendererScreenshotName(int frame, char *name, unsigned size);
void PortRendererWriteScreenshot(const char *name, int frame, const char *what, int width, int height,
                                 const unsigned char *pixels);
// a file the render queue's thread writes (a screenshot, Vulkan's shader log): a relative name is the data folder's,
// the folder the game started in. The process's current folder isn't: the game's thread moves it for its own loads
// (CFileMgr::SetDir: TEXT, DATA, the user folder), so a name taken from it went wherever that load was
void PortRendererFullPath(const char *name, char *path, unsigned size);
// the flip's vsync and, with it, whether a mailbox present is wanted where there is one (PortRendererSetSwapFlags's:
// rwRASTERFLIPWAITVSYNC, platform.h's PORT_RASTERFLIPMAILBOX), and the gamma ramp's table (PortRendererSetGammaRamp's:
// red, green and blue of each of 256 entries) with whether it's the identity; the version counts the changes
bool PortRendererSwapVsync();
bool PortRendererSwapMailbox();
// Frame Pacing (#5588, docs/linux-port.md#frame-pacing): the backend says whether it can tell when a present is on
// screen (Vulkan's VK_KHR_present_id and VK_KHR_present_wait; false again where its waits don't come back). With the
// setting on, a swap that waits for the refresh without a mailbox is paced (PortRendererSwapPaced, set with the
// flags): its backend waits, on the render queue's thread after the present, until that frame is on screen or it
// gives up, then calls PortRendererPresentShown once, with whether it was seen and whether it was shown at its slot
// for the frame limit (timed: Vulkan's VK_EXT_present_timing, the limit below the refresh). The main thread's
// PortRendererWaitForPresent (osw's WaitForFrameLimit, before a frame's work) passes the setting, the frame limit
// (0 none), which goes with the next paced swap (PortRendererSwapLimit), and the display's refresh (0 unknown: 60);
// only a limit the display can keep frame for frame is paced (the refresh or above it, uncapped, or the refresh over a
// whole number: rwmbr_os.cpp's PacedLimit). It waits for every paced swap it queued: 0 at once with nothing paced or
// when the last one wasn't seen, 1 when it was seen on screen, 2 when it was also timed (the display keeps the limit,
// and the timer only bounds it). The backend's wait is for the swap's own frame, or at the swap's lag 1
// (PortRendererSwapLag: frames missing their refresh at lag 0) for the frame before it, and says when it was seen
void PortRendererSetPresentWait(bool supported);
bool PortRendererSwapPaced();
int PortRendererSwapLimit();
int PortRendererSwapLag();
void PortRendererPresentShown(bool seen, bool timed, unsigned long long seenAt);
int PortRendererWaitForPresent(bool on, int limit, int refresh);
unsigned PortRendererGetGammaRamp(unsigned char *table, bool *identity);
// on the GL thread: binds the back buffer's framebuffer (made on the first call)
void PortRendererBindBackBuffer();
// glBlitFramebuffer (GL ES 3.0), or false without it: known once the render queue has run its first command
bool PortRendererCanBlit();
// on the GL thread: the back buffer's rectangle into the colour of the framebuffer bound for drawing, as
// glBlitFramebuffer takes them (a destination with its y the other way flips it), unscissored and unfiltered
void PortRendererBlitFromBackBuffer(int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0, int dstX1,
                                    int dstY1);

// antialiasing (rwmbr_os.cpp, docs/linux-port.md#antialiasing): the sample counts the backend's back buffer can have,
// a mask of the counts themselves (1, 2, 4, 8, 16, as VkSampleCountFlags' bits), set by the backend once its device is
// open; the count PC's Antialiasing setting chose (render_null.cpp's RwD3D9EngineSetMultiSamplingLevels), which the
// back buffer takes from the next swap on ($GTASA_PORT_MSAA overrides it, a test's); and the port's FXAA at the swap
// (render_null.cpp reads sa.ini's FXAA; $GTASA_PORT_FXAA overrides it), off by
// default
void PortRendererSetSampleCounts(unsigned counts);
unsigned PortRendererSampleCounts();
void PortRendererSetSamples(unsigned samples);
unsigned PortRendererSamples();
void PortRendererSetFxaa(bool on);
bool PortRendererFxaa();

// Smooth Gradients (#5614, smooth_glsl.h): Display Setup > Advanced's row, set on the main thread at each flip and
// taken by the backend at its next swap (16-bit targets where the device has them, and the swap's dither); and the
// gamma ramp's table at its 16 bits for that swap (a 256x2 RGBA8 texture's 2048 bytes: each entry's high byte in the
// first row, its low byte in the second), with the ramp's version
void PortRendererSetSmoothGradients(bool on);
bool PortRendererSmoothGradients();
unsigned PortRendererGetGammaRamp16(unsigned char *texels);
// what the backend can do of it, set as its device opens: 16-bit targets, or not and why (the dither alone then), for
// the trace and the diagnostics; and RQES2Texture.cpp's: the render targets' textures made again at 16 bits a channel
// (RGBA16, "565" ones with an alpha of 1) or at PC's 8, on the GL thread at the swap (rwmbr_gl.cpp)
void PortRendererSetSmoothGradientsSupport(bool highPrecision, const char *missing);
const char *PortRendererSmoothGradientsSupport();
void ES2TargetsSetHighPrecision(bool on);

// render_null.cpp's D3D9 device: PC's gamma ramp (CGamma::setGamma's), 256 16-bit entries a channel as D3DGAMMARAMP
// has them, applied from the next swap on as the back buffer goes to the window (docs/linux-port.md#gamma)
void PortRendererSetGammaRamp(const unsigned short *red, const unsigned short *green, const unsigned short *blue);
// from _rwOpenGLRasterShowRaster, before it queues the swap: the flip's flags (rwRASTERFLIPWAITVSYNC,
// PORT_RASTERFLIPMAILBOX)
void PortRendererSetSwapFlags(RwInt32 flags);
// the render queue's thread waits until hasWork() (called under the wake mutex) is true; the main thread wakes it
// after it queues, flushes, finishes or kills (#4654)
void PortRenderQueueSleep(bool (*hasWork)());
void PortRenderQueueWake();

// render_null.cpp: the requests PC's device answers that RWMBR's single-mode one doesn't (the window layer's video
// modes, the subsystem). True if it took the request, with its answer in *result
bool PortDeviceSystem(RwInt32 request, void *out, void *inOut, RwInt32 in, RwBool *result);
