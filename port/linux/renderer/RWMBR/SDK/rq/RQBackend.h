// PC: the render queue's backends, chosen at start-up (#4685). Not Android's: its RWMBR builds one backend (rq/es2).
//
// A backend is the code behind the render queue: its commands (RQ_Command_*, RQCommands.inl), the factories of its
// buffers, textures, render targets and shaders, and its glue (the context on the window, the swap). Each is written
// as if it were the only one, under the same names (rq/es2 and glue/rwmbr_gl.cpp for GL ES 2; rq/vulkan for Vulkan).
// The build compiles each backend's units as a set of its own, with RQ_BACKEND_PREFIX set to the backend's prefix and
// RQBackendNames.h included first: the names every backend defines (the commands, the entries below, the glue's) are
// the set's own in the source, <prefix><name>, so several sets link into one executable with no symbol renamed after
// compiling. Each set also compiles RQBackendTable.cpp, which fills an RQBackend with the set's own functions; the
// common code calls the entries below through the dispatchers of RQBackend.cpp, which forward to the selected
// backend's.
//
// A build that links one backend only (RQ_SINGLE_BACKEND: the macOS port's Metal one, #4680) sets no prefix: the set
// keeps the common names, RQBackend.cpp leaves out its dispatchers, and the set's own functions are the ones called.
//
// A backend to add: its units in a set of their own (port/linux/CMakeLists.txt's GTASA_RQ_BACKENDS, ide/vs2025's
// rq_*.vcxproj), defining every entry below and every command but rqFree and rqCopy (RenderQueue.cpp's), and filling
// RQCaps and RQMaxBones (shared, defined in RenderQueue.cpp) in its rqInit. Its static members among the entries are
// defined as RQ_BACKEND_MEMBER(name) (RQTexture *RQTexture::RQ_BACKEND_MEMBER(Create)(...)).
#pragma once

#include "RenderQueue.h"
#include "RQBuffer.h"
#include "RQRenderTarget.h"
#include "RQShader.h"
#include "RQTexture.h"

// RQBACKEND_ENTRY(field, return type, the function common code calls, parameters, arguments). A static member is
// RQ_BACKEND_MEMBER(name) (RQBackendNames.h): the set's own, prefixed, in a backend's RQBackendTable.cpp; the name
// itself in RQBackend.cpp's dispatchers
#define RQBACKEND_ENTRIES \
    RQBACKEND_ENTRY(vertexBufferCreate, RQVertexBuffer *, RQVertexBuffer::RQ_BACKEND_MEMBER(Create), \
                    (const void *data, unsigned int size), (data, size)) \
    RQBACKEND_ENTRY(vertexBufferSetSafe, void, RQVertexBuffer::RQ_BACKEND_MEMBER(SetSafe), (), ()) \
    RQBACKEND_ENTRY(indexBufferCreate, RQIndexBuffer *, RQIndexBuffer::RQ_BACKEND_MEMBER(Create), \
                    (RQIndexBufferFormat format, const void *data, unsigned int size), (format, data, size)) \
    RQBACKEND_ENTRY(indexBufferSetSafe, void, RQIndexBuffer::RQ_BACKEND_MEMBER(SetSafe), (), ()) \
    RQBACKEND_ENTRY(vertexStateCreate, RQVertexState *, RQVertexState::RQ_BACKEND_MEMBER(Create), \
                    (RQVertexBuffer * vBuffer, RQIndexBuffer * iBuffer, RQVertexBufferDescription * usingDesc), \
                    (vBuffer, iBuffer, usingDesc)) \
    RQBACKEND_ENTRY(textureCreate, RQTexture *, RQTexture::RQ_BACKEND_MEMBER(Create), \
                    (RQTextureFormat f, unsigned int w, unsigned int h, bool mips), (f, w, h, mips)) \
    RQBACKEND_ENTRY(textureDelete, void, RQTexture::RQ_BACKEND_MEMBER(Delete), (RQTexture * toDelete), (toDelete)) \
    RQBACKEND_ENTRY(textureCopyFromBackBuffer, void, RQTexture::RQ_BACKEND_MEMBER(CopyFromBackBuffer), \
                    (RQTexture * toTexture, const int rect[8]), (toTexture, rect)) \
    RQBACKEND_ENTRY(renderTargetCreate, RQRenderTarget *, RQRenderTarget::RQ_BACKEND_MEMBER(Create), \
                    (unsigned int width, unsigned int height, RQTargetColorType colorType, \
                     RQTargetDepthType depthType), \
                    (width, height, colorType, depthType)) \
    RQBACKEND_ENTRY(renderTargetCreateShared, RQRenderTarget *, RQRenderTarget::RQ_BACKEND_MEMBER(Create), \
                    (unsigned int width, unsigned int height, RQTargetColorType colorType, \
                     RQRenderTarget * sharedDepth), \
                    (width, height, colorType, sharedDepth)) \
    RQBACKEND_ENTRY(renderTargetSelect, void, RQRenderTarget::RQ_BACKEND_MEMBER(Select), (RQRenderTarget * toSelect, bool force), \
                    (toSelect, force)) \
    RQBACKEND_ENTRY(renderTargetDelete, void, RQRenderTarget::RQ_BACKEND_MEMBER(Delete), (RQRenderTarget * toDelete), (toDelete)) \
    RQBACKEND_ENTRY(createShader, RQShader *, RQCreateShader, \
                    (const char *pSource, const char *vSource, unsigned int flags), (pSource, vSource, flags)) \
    RQBACKEND_ENTRY(deleteShader, void, RQDeleteShader, (RQShader * toDelete), (toDelete)) \
    /* the glue (renderer_glue.h): the context on the window, made current on the queue's thread, and the swap */ \
    RQBACKEND_ENTRY(createContext, bool, PortRendererCreateContext, (), ()) \
    RQBACKEND_ENTRY(makeCurrent, void, PortRendererMakeCurrent, (bool current), (current)) \
    RQBACKEND_ENTRY(canBlit, bool, PortRendererCanBlit, (), ()) \
    RQBACKEND_ENTRY(screenSwapBuffers, void, OS_ScreenSwapBuffers, (), ())

// the free functions among them, as RWMBR's units declare them
RQShader *RQCreateShader(const char *pSource, const char *vSource, unsigned int flags);
void RQDeleteShader(RQShader *toDelete);
bool PortRendererCreateContext();
void PortRendererMakeCurrent(bool current);
bool PortRendererCanBlit();
void OS_ScreenSwapBuffers();

struct RQBackend
{
    const char *description;  // for the trace: what the set is (RQBackendTable.cpp's RQ_BACKEND_DESCRIPTION)
    bool vulkanWindow;        // a window made for Vulkan (RQ_BACKEND_VULKAN_WINDOW), else for GL
    bool metalWindow;         // a window with a Metal layer (RQ_BACKEND_METAL_WINDOW: macOS's, rq/metal, #4680)
    RQCommandFunction commands[RQC_MAX];
#define RQBACKEND_ENTRY(field, ret, function, params, args) ret(*field) params;
    RQBACKEND_ENTRIES
#undef RQBACKEND_ENTRY
};

// the selected backend's (RQSelectBackend), which RenderQueue's constructor copies the commands of
extern RQBackend rqBackend;

// the backends linked in, by name: "gles2" and "vulkan" (port/linux/CMakeLists.txt's GTASA_RQ_BACKENDS), and
// "gles2test", a second copy of GL ES 2's under another prefix that a test build can add (-DGTASA_PORT_RQ_TEST_BACKEND=ON)
// to prove that two backends of the same names coexist and the selected one runs
bool RQHasBackend(const char *name);
// before RenderWare opens its device (the render queue starts in _rwOpenGLOpen): false if the build has no such backend
bool RQSelectBackend(const char *name);
const char *RQSelectedBackend();
// whether the selected backend draws on a window made for Vulkan (SDL_WINDOW_VULKAN) rather than for GL
bool RQBackendWantsVulkanWindow();
// whether it draws on a window with a Metal layer (SDL_WINDOW_METAL, SDL_Metal_CreateView: the macOS port's)
bool RQBackendWantsMetalWindow();
