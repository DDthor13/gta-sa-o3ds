// The GL ES 2 backend's part of the renderer's glue (rwmbr_os.cpp has what both backends share): the GL context, the
// back buffer, the gamma ramp's pass and the swap.
//
// The back buffer: the game renders at its video mode's size (PC's D3D9 back buffer), into a framebuffer of that size
// which is what RWMBR's "back buffer" target binds (ES2RenderTarget::ResolveBackBuffer takes the framebuffer bound when
// the render queue first selects it). The swap scales it to the window (a full-screen window covers the desktop, with
// no mode change: docs/linux-port.md#video-modes), keeping its aspect with black bars, through glBlitFramebuffer
// (GL ES 3.0, which Mesa and the desktop drivers give an ES 2.0 request). Without it the game draws to the window's
// own framebuffer at the mode's size, bottom left.
//
// PC's Antialiasing (docs/linux-port.md#antialiasing): with GL ES 3.0 the back buffer's renderbuffers are multisampled
// at the count chosen (glRenderbufferStorageMultisample), on the same framebuffer name. Whatever reads the back buffer
// (the camera's copies for the post effects, a read of its pixels, the swap and its screenshots) reads it resolved
// into a single-sampled framebuffer first, as D3D9's StretchRect and GetRenderTargetData read a multisampled surface.
//
// Smooth Gradients (#5614, smooth_glsl.h, docs/linux-port.md#smooth-gradients): with the row on, the back buffer, its
// resolve and the ramp's copy of it are RGBA16 (unorm), as the render targets' textures are (RQES2Texture.cpp), where
// the context has 16-bit colour targets (GL ES 3.1's EXT_texture_norm16, desktop GL 3.3), and the swap always runs
// the ramp's pass, with the ramp read at 16 bits and the output dithered. Without such targets, the pass alone (the
// dither of the ramp's output). The row is taken at the swap, as a new video mode is.
#include <GLES2/gl2.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../platform/platform.h"
#include "../OSWrapper/OS_BASE/OS/OSSystem.h"
#include "fxaa_glsl.h"
#include "renderer_glue.h"
#include "smooth_glsl.h"

// EGL's, which RQES2State asks for an extension's function: SDL's context gives it
#if defined(_WIN32)
// the clang-built Windows exe's (#4688): EGL's calling convention there (EGLAPIENTRY), as RQES2State.cpp calls it
extern "C" void *__stdcall eglGetProcAddress(const char *name) { return PortWindowGLGetProcAddress(name); }
#else
extern "C" void *eglGetProcAddress(const char *name) { return PortWindowGLGetProcAddress(name); }
#endif

namespace {

int backWidth = 640, backHeight = 480;
GLuint backFramebuffer, backColour, backDepth;
// GL's calling convention: stdcall on Windows (the clang-built Windows exe, #4688)
typedef void(GL_APIENTRY *BlitFramebufferFunc)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
BlitFramebufferFunc blitFramebuffer;
bool checkedBlit;
// GL ES 3.0's, for the multisampled back buffer: its storage, and the counts a format has
typedef void(GL_APIENTRY *RenderbufferStorageMultisampleFunc)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
typedef void(GL_APIENTRY *GetInternalformativFunc)(GLenum, GLenum, GLenum, GLsizei, GLint *);
RenderbufferStorageMultisampleFunc renderbufferStorageMultisample;
int backSamples = 1;
GLuint resolveFramebuffer, resolveColour;  // the multisampled back buffer resolved, for what reads it
// Smooth Gradients (#5614): whether the context has 16-bit colour targets (and why not), the counts of samples their
// back buffer can have, and what the swap does now: smooth (its pass with the dither), and 16-bit targets
bool highPrecisionSupported;
const char *highPrecisionMissing = "not known yet";
unsigned highPrecisionSampleCounts = 1;
bool smooth, highPrecision;

#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#endif
#ifndef GL_DEPTH24_STENCIL8_OES
#define GL_DEPTH24_STENCIL8_OES 0x88F0
#endif
#ifndef GL_RGBA8_OES
#define GL_RGBA8_OES 0x8058
#endif
#ifndef GL_RGBA16_EXT
#define GL_RGBA16_EXT 0x805B  // EXT_texture_norm16's, desktop GL's GL_RGBA16
#endif
#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif
#ifndef GL_SAMPLES
#define GL_SAMPLES 0x80A9
#endif
#ifndef GL_NUM_SAMPLE_COUNTS
#define GL_NUM_SAMPLE_COUNTS 0x9380
#endif
#ifndef GL_DRAW_FRAMEBUFFER_BINDING
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#endif

// the sample counts a renderbuffer format has (GL ES 3.0's glGetInternalformativ), as a mask of the counts; GL ES 3.0
// gives every count up to GL_MAX_SAMPLES for its colour and depth formats, which is taken without the query
unsigned FormatSampleCounts(GetInternalformativFunc getInternalformativ, GLenum format, GLint maxSamples)
{
    unsigned counts = 1;
    GLint num = 0, list[16];
    if (getInternalformativ) {
        getInternalformativ(GL_RENDERBUFFER, format, GL_NUM_SAMPLE_COUNTS, 1, &num);
        if (num > 16)
            num = 16;
        if (num > 0)
            getInternalformativ(GL_RENDERBUFFER, format, GL_SAMPLES, num, list);
        while (glGetError() != GL_NO_ERROR)
            ;
    }
    for (GLint i = 0; i < num; i++)
        if (list[i] > 1 && list[i] <= 64 && (list[i] & (list[i] - 1)) == 0)
            counts |= (unsigned)list[i];
    if (num <= 0)
        for (GLint n = 2; n <= maxSamples && n <= 64; n <<= 1)
            counts |= (unsigned)n;
    return counts;
}

// on the GL thread, once the back buffer's framebuffer is made: the counts its storage can have, for the menu
void FindSampleCounts()
{
    renderbufferStorageMultisample =
        (RenderbufferStorageMultisampleFunc)PortWindowGLGetProcAddress("glRenderbufferStorageMultisample");
    GetInternalformativFunc getInternalformativ =
        (GetInternalformativFunc)PortWindowGLGetProcAddress("glGetInternalformativ");
    GLint maxSamples = 0;
    if (renderbufferStorageMultisample) {
        glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
        while (glGetError() != GL_NO_ERROR)
            ;
    }
    unsigned counts = 1;
    if (maxSamples > 1)
        counts = FormatSampleCounts(getInternalformativ, GL_RGBA8_OES, maxSamples) &
                 FormatSampleCounts(getInternalformativ, GL_DEPTH24_STENCIL8_OES, maxSamples);
    if (counts == 1)
        renderbufferStorageMultisample = NULL;
    PortRendererSetSampleCounts(counts);
    // Smooth Gradients' back buffer's (#5614): the menu's counts stay the 8-bit one's, and a count the 16-bit one
    // hasn't steps down to one it has (SizeBackBuffer)
    highPrecisionSampleCounts = 1;
    if (maxSamples > 1 && highPrecisionSupported)
        highPrecisionSampleCounts = FormatSampleCounts(getInternalformativ, GL_RGBA16_EXT, maxSamples) &
                                    FormatSampleCounts(getInternalformativ, GL_DEPTH24_STENCIL8_OES, maxSamples);
}

// Smooth Gradients (#5614): whether the context has RGBA16 unorm colour targets that are textures too, with the swizzle
// that gives a "565" target's texture an alpha of 1 (RQES2Texture.cpp): GL ES 3.1 with EXT_texture_norm16, or desktop
// GL 3.3 (the Windows exe's context). Else why not, for the trace and the diagnostics
void FindHighPrecision(const char *version)
{
    int major = 0, minor = 0;
    highPrecisionSupported = false;
    if (!version)
        highPrecisionMissing = "no GL version";
    else if (strncmp(version, "OpenGL ES ", 10) == 0) {
        sscanf(version + 10, "%d.%d", &major, &minor);
        const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
        if (major < 3 || (major == 3 && minor < 1))
            highPrecisionMissing = "GL ES 3.1 needed";
        else if (!extensions || !strstr(extensions, "GL_EXT_texture_norm16"))
            highPrecisionMissing = "no GL_EXT_texture_norm16";
        else
            highPrecisionSupported = true;
    } else {
        sscanf(version, "%d.%d", &major, &minor);
        if (major < 3 || (major == 3 && minor < 3))
            highPrecisionMissing = "GL 3.3 needed";
        else
            highPrecisionSupported = true;
    }
    if (highPrecisionSupported)
        highPrecisionMissing = "";
}

// the back buffer's colour format: RGBA16 with Smooth Gradients' 16-bit targets, else PC's 8 bits
GLenum BackColourFormat() { return highPrecision ? GL_RGBA16_EXT : GL_RGBA8_OES; }

// the storage of the back buffer's renderbuffers at its size, samples of them (1: not multisampled)
void BackBufferStorage(int samples)
{
    glBindRenderbuffer(GL_RENDERBUFFER, backColour);
    if (samples > 1)
        renderbufferStorageMultisample(GL_RENDERBUFFER, samples, BackColourFormat(), backWidth, backHeight);
    else
        glRenderbufferStorage(GL_RENDERBUFFER, BackColourFormat(), backWidth, backHeight);
    glBindRenderbuffer(GL_RENDERBUFFER, backDepth);
    if (samples > 1)
        renderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8_OES, backWidth, backHeight);
    else
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, backWidth, backHeight);
    backSamples = samples;
}

// a multisampled back buffer's resolve: a single-sampled colour of its size, false if it can't be made
bool MakeResolveFramebuffer()
{
    if (!resolveFramebuffer) {
        glGenFramebuffers(1, &resolveFramebuffer);
        glGenRenderbuffers(1, &resolveColour);
    }
    glBindRenderbuffer(GL_RENDERBUFFER, resolveColour);
    glRenderbufferStorage(GL_RENDERBUFFER, BackColourFormat(), backWidth, backHeight);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, resolveColour);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

// the count of samples chosen (PC's Antialiasing), where the context has multisampled renderbuffers; with Smooth
// Gradients' 16-bit back buffer (#5614), a count it hasn't steps down to one it has
int WantedSamples()
{
    int samples = renderbufferStorageMultisample ? (int)PortRendererSamples() : 1;
    while (highPrecision && samples > 1 && !(highPrecisionSampleCounts & (unsigned)samples))
        samples >>= 1;
    return samples;
}

// on the GL thread: the back buffer's storage at the wanted size, on the same framebuffer name (the render queue
// keeps it)
void SizeBackBuffer()
{
    backWidth = OS_ScreenGetWidth();
    backHeight = OS_ScreenGetHeight();
    // the count chosen (PC's Antialiasing), where the context has multisampled renderbuffers
    int samples = WantedSamples();
    if (samples > 1 && !MakeResolveFramebuffer()) {
        fprintf(stderr, "renderer: the back buffer's resolve %dx%d is incomplete: no antialiasing\n", backWidth,
                backHeight);
        samples = 1;
    }
    BackBufferStorage(samples);
    glBindFramebuffer(GL_FRAMEBUFFER, backFramebuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, backColour);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, backDepth);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, backDepth);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE && samples > 1) {
        fprintf(stderr, "renderer: the back buffer with %d samples is incomplete (0x%x): no antialiasing\n", samples,
                status);
        BackBufferStorage(1);
        status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    }
    if (status != GL_FRAMEBUFFER_COMPLETE && highPrecision) {
        // Smooth Gradients' RGBA16 back buffer (#5614) the driver won't draw to after all: its dither alone from now on
        fprintf(stderr, "renderer: the RGBA16 back buffer is incomplete (0x%x): smooth gradients without 16-bit "
                        "targets\n", status);
        highPrecisionSupported = false;
        highPrecisionMissing = "the RGBA16 back buffer is incomplete";
        PortRendererSetSmoothGradientsSupport(false, highPrecisionMissing);
        highPrecision = false;
        ES2TargetsSetHighPrecision(false);
        BackBufferStorage(1);
        status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    }
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "renderer: back buffer %dx%d incomplete (0x%x), drawing to the window\n", backWidth,
                backHeight, status);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &backFramebuffer);
        backFramebuffer = 0;
    }
    if (getenv("GTASA_PORT_TRACE"))
        fprintf(stderr, "renderer: back buffer %dx%d, %d sample%s%s\n", backWidth, backHeight, backSamples,
                backSamples > 1 ? "s" : "", highPrecision ? ", RGBA16 (smooth gradients)" : "");
}

// Smooth Gradients (#5614): the row's state as the swap takes it (at the first bind, then after each swap): the
// swap's pass, and the 16-bit targets where the context has them. True if the targets' precision changed (the back
// buffer is made again then)
bool TakeSmoothGradients()
{
    bool wanted = PortRendererSmoothGradients() && blitFramebuffer;
    bool wantedHigh = wanted && highPrecisionSupported;
    bool changed = wantedHigh != highPrecision;
    if (wanted != smooth && getenv("GTASA_PORT_TRACE")) {
        if (!wanted)
            fprintf(stderr, "renderer: smooth gradients off: 8-bit targets, no dither\n");
        else if (wantedHigh)
            fprintf(stderr, "renderer: smooth gradients on: 16-bit targets (RGBA16), the swap dithered\n");
        else
            fprintf(stderr, "renderer: smooth gradients on: dither only, no 16-bit targets (%s)\n",
                    highPrecisionMissing);
    }
    smooth = wanted;
    highPrecision = wantedHigh;
    if (changed)
        ES2TargetsSetHighPrecision(highPrecision);
    return changed;
}

// on the GL thread: the framebuffer that has the back buffer's pixels to read, the back buffer itself or, when it's
// multisampled, its resolve, resolved now (the blit is outside the scissor; the draw framebuffer's binding is kept)
GLuint ReadableBackBuffer()
{
    if (backSamples <= 1 || !backFramebuffer)
        return backFramebuffer;
    GLint draw = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor)
        glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, backFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFramebuffer);
    blitFramebuffer(0, 0, backWidth, backHeight, 0, 0, backWidth, backHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
    return resolveFramebuffer;
}

// the framebuffer bound for reading, width x height, if this frame's wanted (PortRendererScreenshotName)
void Screenshot(int frame, int width, int height, const char *what)
{
    char name[1024];
    if (!PortRendererScreenshotName(frame, name, sizeof(name)))
        return;
    unsigned char *pixels = (unsigned char *)malloc((size_t)width * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    PortRendererWriteScreenshot(name, frame, what, width, height, pixels);
    free(pixels);
}

}  // namespace

void PortRendererBindBackBuffer()
{
    if (!checkedBlit) {
        checkedBlit = true;
        const char *version = (const char *)glGetString(GL_VERSION);
        if (version && strncmp(version, "OpenGL ES 2", 11) != 0)
            blitFramebuffer = (BlitFramebufferFunc)PortWindowGLGetProcAddress("glBlitFramebuffer");
        if (getenv("GTASA_PORT_TRACE"))
            fprintf(stderr, "renderer: %s, %s, %s\n", version ? version : "?", glGetString(GL_RENDERER),
                    blitFramebuffer ? "back buffer scaled to the window" : "no glBlitFramebuffer: unscaled");
        FindHighPrecision(version);
        if (!blitFramebuffer)
            highPrecisionMissing = "no glBlitFramebuffer: no swap pass";
        PortRendererSetSmoothGradientsSupport(highPrecisionSupported && blitFramebuffer, highPrecisionMissing);
        if (blitFramebuffer) {
            glGenFramebuffers(1, &backFramebuffer);
            glGenRenderbuffers(1, &backColour);
            glGenRenderbuffers(1, &backDepth);
            FindSampleCounts();
            TakeSmoothGradients();
            SizeBackBuffer();
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, backFramebuffer);
}

bool PortRendererCanBlit() { return blitFramebuffer != NULL; }

void PortRendererBlitFromBackBuffer(int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0, int dstX1,
                                    int dstY1)
{
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor)
        glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, ReadableBackBuffer());
    blitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
}

void PortRendererReadPixels(int x, int y, int width, int height, void *pixels)
{
    GLint framebuffer = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    bool resolve = backSamples > 1 && backFramebuffer && (GLuint)framebuffer == backFramebuffer;
    if (resolve)
        glBindFramebuffer(GL_READ_FRAMEBUFFER, ReadableBackBuffer());
    glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    if (resolve)
        glBindFramebuffer(GL_READ_FRAMEBUFFER, backFramebuffer);
}
// defined in rq/RenderQueue.cpp: $GTASA_PORT_RATE's time in the swap
extern unsigned long long rqRateSwap;
unsigned long long RQ_Nanoseconds();

namespace {

void Swap()
{
    unsigned long long start = RQ_Nanoseconds();
    PortWindowSwap(PortRendererSwapVsync());
    rqRateSwap += RQ_Nanoseconds() - start;
}

}  // namespace

// ---- PC's gamma ramp (rwmbr_os.cpp's table) ----
//
// The back buffer is copied into a texture, and drawn to the window through the ramp's table. The GL state the render
// queue keeps is put back as it was after the draw.

namespace {

GLuint rampProgram, rampBuffer, rampTable, rampScene, rampFramebuffer;
GLuint fxaaProgram;  // the ramp's with the port's FXAA first (fxaa_glsl.h), made when FXAA is first on
GLint fxaaTexel;     // its uniform: a texel's size in the scene's coordinates
int rampSceneWidth, rampSceneHeight;
bool rampSceneHigh;               // the scene's copy is RGBA16 (Smooth Gradients' targets)
unsigned rampTableVersion = ~0u;  // the ramp's version (PortRendererGetGammaRamp's) in the table
bool rampOn, fxaaOn, fxaaFailed;
// Smooth Gradients' pass (#5614, smooth_glsl.h): its programs, without and with FXAA (made when first wanted), and
// the ramp's 16-bit table (PortRendererGetGammaRamp16's 256x2 RGBA8)
GLuint smoothProgram, smoothFxaaProgram, smoothTable;
GLint smoothFxaaTexel;
bool smoothFailed, smoothFxaaFailed;
unsigned smoothTableVersion = ~0u;

const char rampVertexShader[] = "attribute vec2 a_position;\n"
                                "varying vec2 v_uv;\n"
                                "void main()\n"
                                "{\n"
                                "    v_uv = a_position * 0.5 + 0.5;\n"
                                "    gl_Position = vec4(a_position, 0.0, 1.0);\n"
                                "}\n";
// the table's entry for each channel's 8-bit value, at its texel's centre
const char rampFragmentShader[] = "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
                                  "precision highp float;\n"
                                  "#else\n"
                                  "precision mediump float;\n"
                                  "#endif\n"
                                  "uniform sampler2D u_scene;\n"
                                  "uniform sampler2D u_table;\n"
                                  "varying vec2 v_uv;\n"
                                  "void main()\n"
                                  "{\n"
                                  "    vec3 c = texture2D(u_scene, v_uv).rgb * (255.0 / 256.0) + 0.5 / 256.0;\n"
                                  "    gl_FragColor = vec4(texture2D(u_table, vec2(c.r, 0.5)).r,\n"
                                  "                        texture2D(u_table, vec2(c.g, 0.5)).g,\n"
                                  "                        texture2D(u_table, vec2(c.b, 0.5)).b, 1.0);\n"
                                  "}\n";
// the same, with the scene through the port's FXAA (bilinear taps of the scene's texture)
const char fxaaFragmentShader[] = "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
                                  "precision highp float;\n"
                                  "#else\n"
                                  "precision mediump float;\n"
                                  "#endif\n"
                                  "uniform sampler2D u_scene;\n"
                                  "uniform sampler2D u_table;\n"
                                  "uniform vec2 u_texel;\n"
                                  "varying vec2 v_uv;\n"
                                  "#define FXAA_TEX(uv) texture2D(u_scene, uv)\n" PORT_FXAA_GLSL
                                  "void main()\n"
                                  "{\n"
                                  "    vec3 c = Fxaa(v_uv, u_texel) * (255.0 / 256.0) + 0.5 / 256.0;\n"
                                  "    gl_FragColor = vec4(texture2D(u_table, vec2(c.r, 0.5)).r,\n"
                                  "                        texture2D(u_table, vec2(c.g, 0.5)).g,\n"
                                  "                        texture2D(u_table, vec2(c.b, 0.5)).b, 1.0);\n"
                                  "}\n";

// Smooth Gradients' (#5614): the ramp read at 16 bits, between its entries, and the output dithered (smooth_glsl.h)
const char smoothFragmentShader[] = "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
                                    "precision highp float;\n"
                                    "#else\n"
                                    "precision mediump float;\n"
                                    "#endif\n"
                                    "uniform sampler2D u_scene;\n"
                                    "uniform sampler2D u_table;\n"
                                    "varying vec2 v_uv;\n"
                                    "#define TABLE_TEX(uv) texture2D(u_table, uv)\n" PORT_SMOOTH_GLSL
                                    "void main()\n"
                                    "{\n"
                                    "    gl_FragColor = vec4(PortSmoothOutput(texture2D(u_scene, v_uv).rgb, "
                                    "gl_FragCoord.xy), 1.0);\n"
                                    "}\n";
// the same, with the scene through the port's FXAA
const char smoothFxaaFragmentShader[] = "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
                                        "precision highp float;\n"
                                        "#else\n"
                                        "precision mediump float;\n"
                                        "#endif\n"
                                        "uniform sampler2D u_scene;\n"
                                        "uniform sampler2D u_table;\n"
                                        "uniform vec2 u_texel;\n"
                                        "varying vec2 v_uv;\n"
                                        "#define FXAA_TEX(uv) texture2D(u_scene, uv)\n" PORT_FXAA_GLSL
                                        "#define TABLE_TEX(uv) texture2D(u_table, uv)\n" PORT_SMOOTH_GLSL
                                        "void main()\n"
                                        "{\n"
                                        "    gl_FragColor = vec4(PortSmoothOutput(Fxaa(v_uv, u_texel), "
                                        "gl_FragCoord.xy), 1.0);\n"
                                        "}\n";

GLuint CompileRampShader(GLenum type, const char *source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[1024] = "";
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "renderer: gamma ramp shader: %s\n", log);
    }
    return shader;
}

// the ramp's vertex shader with a fragment shader, linked, its samplers set; 0 if it doesn't link
GLuint MakeRampProgram(const char *fragmentSource, const char *what)
{
    GLuint vertex = CompileRampShader(GL_VERTEX_SHADER, rampVertexShader);
    GLuint fragment = CompileRampShader(GL_FRAGMENT_SHADER, fragmentSource);
    GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glBindAttribLocation(program, 0, "a_position");
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        fprintf(stderr, "renderer: the %s program doesn't link: no %s\n", what, what);
        glDeleteProgram(program);
        return 0;
    }
    GLint savedProgram;
    glGetIntegerv(GL_CURRENT_PROGRAM, &savedProgram);
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "u_scene"), 0);
    glUniform1i(glGetUniformLocation(program, "u_table"), 1);
    glUseProgram(savedProgram);
    return program;
}

// on the GL thread, the first time a ramp other than the identity is set or FXAA is on: the ramp's program, quad and
// textures
bool MakeRampResources()
{
    if (rampProgram)
        return true;
    rampProgram = MakeRampProgram(rampFragmentShader, "gamma ramp");
    if (!rampProgram)
        return false;

    static const GLfloat quad[] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};
    GLint savedBuffer;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &savedBuffer);
    glGenBuffers(1, &rampBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, rampBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, savedBuffer);

    glGenTextures(1, &rampTable);
    glGenTextures(1, &rampScene);
    glGenFramebuffers(1, &rampFramebuffer);
    return true;
}

// the ramp's table into its texture when it has changed, if the ramp isn't the identity or FXAA's pass runs (the
// identity's table then)
void UpdateRampTable()
{
    unsigned char table[256 * 3];
    bool identity;
    unsigned version = PortRendererGetGammaRamp(table, &identity);
    rampOn = !identity || smooth;  // Smooth Gradients' dither is the pass's, ramp or not
    fxaaOn = PortRendererFxaa() && !fxaaFailed;
    if (fxaaOn && !fxaaProgram && MakeRampResources()) {
        fxaaProgram = MakeRampProgram(fxaaFragmentShader, "FXAA");
        fxaaFailed = !fxaaProgram;
        fxaaOn = fxaaProgram != 0;
        if (fxaaProgram)
            fxaaTexel = glGetUniformLocation(fxaaProgram, "u_texel");
    }
    if (smooth && MakeRampResources()) {
        // Smooth Gradients' (#5614): its program for this pass, made the first time it's wanted, and its table; a
        // program that doesn't build leaves the 8-bit pass
        GLuint &program = fxaaOn ? smoothFxaaProgram : smoothProgram;
        bool &failed = fxaaOn ? smoothFxaaFailed : smoothFailed;
        if (!program && !failed) {
            program = MakeRampProgram(fxaaOn ? smoothFxaaFragmentShader : smoothFragmentShader, "smooth gradients");
            failed = !program;
            if (program && fxaaOn)
                smoothFxaaTexel = glGetUniformLocation(program, "u_texel");
        }
        unsigned version16 = 0;
        unsigned char texels[256 * 2 * 4];
        if (program && (version16 = PortRendererGetGammaRamp16(texels)) != smoothTableVersion) {
            if (!smoothTable)
                glGenTextures(1, &smoothTable);
            smoothTableVersion = version16;
            glBindTexture(GL_TEXTURE_2D, smoothTable);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);  // 1024-byte rows
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        if (!program)
            rampOn = !identity;
    }
    if ((!rampOn && !fxaaOn) || version == rampTableVersion)
        return;
    if (!MakeRampResources()) {
        rampOn = fxaaOn = false;
        return;
    }
    rampTableVersion = version;
    if (identity)
        for (int i = 0; i < 256 * 3; i++)
            table[i] = (unsigned char)(i / 3);
    glBindTexture(GL_TEXTURE_2D, rampTable);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 256, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, table);  // 768-byte rows: any alignment
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

// on the GL thread, in place of the swap's blit: the back buffer (source: it or its resolve) into the window's
// rectangle through the ramp and FXAA, or false if the ramp is the identity and FXAA off (the caller blits)
bool BlitThroughRamp(GLuint source, int x, int y, int width, int height, GLenum filter)
{
    GLint savedActive, savedTextures[2], savedProgram, savedBuffer;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &savedActive);
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &savedTextures[1]);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &savedTextures[0]);
    UpdateRampTable();
    if (!rampOn && !fxaaOn) {
        glBindTexture(GL_TEXTURE_2D, savedTextures[0]);
        glActiveTexture(savedActive);
        return false;
    }
    glGetIntegerv(GL_CURRENT_PROGRAM, &savedProgram);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &savedBuffer);

    // the back buffer into a texture of its size
    glBindTexture(GL_TEXTURE_2D, rampScene);
    if (rampSceneWidth != backWidth || rampSceneHeight != backHeight || rampSceneHigh != highPrecision) {
        rampSceneWidth = backWidth;
        rampSceneHeight = backHeight;
        rampSceneHigh = highPrecision;
        if (highPrecision)  // Smooth Gradients' (#5614)
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16_EXT, backWidth, backHeight, 0, GL_RGBA, GL_UNSIGNED_SHORT, NULL);
        else
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, backWidth, backHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, rampFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rampScene, 0);
    }
    // FXAA's taps are bilinear
    if (fxaaOn)
        filter = GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rampFramebuffer);
    blitFramebuffer(0, 0, backWidth, backHeight, 0, 0, backWidth, backHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    // drawn into the window's rectangle, with nothing of the render queue's state in the way
    GLboolean blend = glIsEnabled(GL_BLEND), depth = glIsEnabled(GL_DEPTH_TEST), cull = glIsEnabled(GL_CULL_FACE),
              stencil = glIsEnabled(GL_STENCIL_TEST), colourMask[4];
    glGetBooleanv(GL_COLOR_WRITEMASK, colourMask);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    GLint numAttributes = 0;
    glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &numAttributes);
    if (numAttributes > 32)
        numAttributes = 32;
    GLint enabled[32];
    for (int i = 0; i < numAttributes; i++) {
        glGetVertexAttribiv(i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled[i]);
        if (i && enabled[i])
            glDisableVertexAttribArray(i);
    }
    GLint size0, type0, normalized0, stride0, buffer0;
    void *pointer0;
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size0);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type0);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &normalized0);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride0);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buffer0);
    glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &pointer0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(x, y, width, height);
    GLuint smoothPass = smooth ? (fxaaOn ? smoothFxaaProgram : smoothProgram) : 0;
    if (smoothPass) {
        glUseProgram(smoothPass);
        if (fxaaOn)
            glUniform2f(smoothFxaaTexel, 1.0f / backWidth, 1.0f / backHeight);
    } else {
        glUseProgram(fxaaOn ? fxaaProgram : rampProgram);
        if (fxaaOn)
            glUniform2f(fxaaTexel, 1.0f / backWidth, 1.0f / backHeight);
    }
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, smoothPass ? smoothTable : rampTable);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, rampScene);
    glBindBuffer(GL_ARRAY_BUFFER, rampBuffer);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // the render queue's state as it was
    glBindBuffer(GL_ARRAY_BUFFER, buffer0);
    glVertexAttribPointer(0, size0, type0, normalized0, stride0, pointer0);
    for (int i = 0; i < numAttributes; i++)
        if (enabled[i])
            glEnableVertexAttribArray(i);
        else if (!i)
            glDisableVertexAttribArray(i);
    glBindBuffer(GL_ARRAY_BUFFER, savedBuffer);
    glUseProgram(savedProgram);
    glBindTexture(GL_TEXTURE_2D, savedTextures[0]);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, savedTextures[1]);
    glActiveTexture(savedActive);
    if (blend)
        glEnable(GL_BLEND);
    if (depth)
        glEnable(GL_DEPTH_TEST);
    if (cull)
        glEnable(GL_CULL_FACE);
    if (stencil)
        glEnable(GL_STENCIL_TEST);
    glColorMask(colourMask[0], colourMask[1], colourMask[2], colourMask[3]);
    return true;
}

}  // namespace
void OS_ScreenSwapBuffers()
{
    static int frame;
    static const bool windowShots = getenv("GTASA_PORT_SCREENSHOT_WINDOW") != NULL;
    // what the swap reads: the back buffer, resolved first if it's multisampled
    GLuint source = ReadableBackBuffer();
    if (source != backFramebuffer)
        glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    if (!windowShots || !backFramebuffer)
        Screenshot(frame, backWidth, backHeight, "back buffer");
    frame++;
    if (backFramebuffer) {
        int windowWidth, windowHeight;
        PortWindowGetDrawableSize(&windowWidth, &windowHeight);
        GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
        if (scissor)
            glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, windowWidth, windowHeight);
        GLfloat clear[4];
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glClearColor(clear[0], clear[1], clear[2], clear[3]);
        // the largest rectangle of the back buffer's aspect, centred
        int width = windowWidth, height = windowHeight;
        if ((long long)windowWidth * backHeight > (long long)windowHeight * backWidth)
            width = (int)((long long)windowHeight * backWidth / backHeight);
        else
            height = (int)((long long)windowWidth * backHeight / backWidth);
        int x = (windowWidth - width) / 2, y = (windowHeight - height) / 2;
        GLenum filter = width == backWidth && height == backHeight ? GL_NEAREST : GL_LINEAR;
        if (!BlitThroughRamp(source, x, y, width, height, filter)) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
            blitFramebuffer(0, 0, backWidth, backHeight, x, y, x + width, y + height, GL_COLOR_BUFFER_BIT, filter);
        }
        if (windowShots) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            Screenshot(frame - 1, windowWidth, windowHeight, "window");
        }
        Swap();
        // a new video mode's size or antialiasing's count, or Smooth Gradients' targets (#5614), from the next frame on
        bool precisionChanged = TakeSmoothGradients();
        if (precisionChanged || backWidth != (int)OS_ScreenGetWidth() || backHeight != (int)OS_ScreenGetHeight() ||
            (renderbufferStorageMultisample && backSamples != WantedSamples()))
            SizeBackBuffer();
        glBindFramebuffer(GL_FRAMEBUFFER, backFramebuffer);
        glViewport(0, 0, backWidth, backHeight);
        if (scissor)
            glEnable(GL_SCISSOR_TEST);
    } else
        Swap();
}

bool PortRendererCreateContext()
{
    if (PortWindowCreateGLContext())
        return true;
#if !defined(_WIN32)
    // why, for the message (#4745)
    PortRendererFailed("no GL ES 2.0 context: %s", PortWindowLastError()[0] ? PortWindowLastError() : "no window");
#endif
    return false;
}

void PortRendererMakeCurrent(bool current)
{
    PortWindowGLMakeCurrent(current);
    if (current)
        PortRendererBindBackBuffer();
}
