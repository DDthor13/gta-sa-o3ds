// PC: the render queue's Metal backend (#4680), the macOS port's renderer, beside rq/es2's GL ES 2 and rq/vulkan's
// Vulkan ones: the same commands (RQCommands.inl), executed on the render queue's thread with Metal. Not Android's:
// the port's own, written after rq/vulkan (its structure, its GLSL and its state mappings), on SDL's Metal view
// (CAMetalLayer). Objective-C++ with ARC; the units that include this are .mm files.
//
// Shaders: the ES2 builder's GLSL ES (the same feature flags) turned into Vulkan GLSL by rq/vulkan's translator
// (RQVKGLSL.cpp, compiled into this set as it is), compiled to SPIR-V by shaderc, and to the Metal shading language by
// SPIRV-Cross, which Metal compiles at run time (RQMTLShader.mm). Nothing needs Xcode's offline Metal compiler.
//
// Rows: as rq/vulkan's, the images keep GL's row order. SPIRV-Cross flips each vertex's y (Metal's clip space has y
// up and its framebuffer's first row at the top, Vulkan's clip space y down), so a vertex lands on the row Vulkan's
// would: a render target's first row is the bottom one as in a GL framebuffer, viewports and scissors have GL's
// numbers, GL's counter-clockwise front faces are clockwise here, and only the swap's pass turns the back buffer the
// right way up.
#pragma once

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <string>
#include <vector>

#include "../RenderQueue.h"
#include "../RQBuffer.h"
#include "../RQRenderTarget.h"
#include "../RQShader.h"
#include "../RQTexture.h"
#include "../vulkan/RQVKGLSL.h"

// defined in ../RenderQueue.cpp, set by rqInit
extern int RQMaxBones;

// a vector's elements, NULL if it's empty
template <typename T> inline T *MTLData(std::vector<T> &v) { return v.empty() ? NULL : &v[0]; }

// a slice of the frame's ring buffer: where data for this frame's commands goes (vertices, indices, uniforms)
struct MTLSlice
{
    __unsafe_unretained id<MTLBuffer> buffer;  // the frame's chunk, kept alive by the frame
    NSUInteger offset;
    void *mapped;
};

// the buffer indices: each vertex attribute at its VAT_ index (0..7), the uniforms' block at 16 in both stages
enum
{
    MTL_UNIFORM_BUFFER = 16,
};

class MTLRQTexture;
class MTLRQRenderTarget;
class MTLRQShader;

namespace mtl {

extern id<MTLDevice> device;
extern id<MTLCommandQueue> queue;
extern MTLPixelFormat depthFormat;
extern bool trace;

// the frame's command buffer, made when the first command needs it
id<MTLCommandBuffer> Cmd();
// the render encoder on the selected target, begun if it isn't (each begin a new pass that loads what's there)
id<MTLRenderCommandEncoder> Render();
// ends the render pass if one is on (blits and copies come outside it)
void EndRendering();
// a blit encoder in the frame's command buffer (ends the render pass); EndBlit ends it
id<MTLBlitCommandEncoder> Blit();
void EndBlit();
// the data of this frame's commands
MTLSlice Allocate(NSUInteger size, NSUInteger alignment);
// commits what's encoded and waits for it (a read-back); encoding goes on after it in a new command buffer
void SubmitAndWait();
// the serial of the frame being encoded, and the last one the GPU has finished: a resource used by no frame after the
// finished one can be written by the CPU (an upload with replaceRegion)
unsigned FrameSerial();
unsigned FinishedSerial();
// a library of a GLSL shader's MSL (RQMTLShader.mm's), named by its shader's flags; nil if it can't be made
id<MTLFunction> CompileGLSL(const std::string &source, bool vertex, const char *name, unsigned flags);

// the back buffer (RQMTLDevice.mm): BackColor is the resolve of a multisampled back buffer (PC's Antialiasing,
// docs/linux-port.md#antialiasing), resolved at the end of each pass on it; BackSamples is the count the draws into
// it rasterize with
id<MTLTexture> BackColor();
id<MTLTexture> BackMultisampled();
id<MTLTexture> BackDepth();
unsigned BackSamples();
// the selected render target: NULL for the back buffer
extern MTLRQRenderTarget *currentTarget;
// the target's textures (the back buffer's for NULL) and its size
id<MTLTexture> TargetColor(MTLRQRenderTarget *target);
id<MTLTexture> TargetDepth(MTLRQRenderTarget *target);
void TargetSize(MTLRQRenderTarget *target, unsigned &width, unsigned &height);
// a render pass's encoder just begun: the state's (RQMTLState.mm) is set again on it
void InvalidateState();
// GL's viewport and scissor (GL's numbers: RQMTL.h), and what glClear reads of the state
void SetViewport(int x, int y, int width, int height);
void SetScissor(bool enabled, int x, int y, int width, int height);
bool ClearRect(int &x, int &y, int &width, int &height);
bool DepthWriteEnabled();
uint32_t StencilWriteMask();
void TargetChanged();
// before a draw: the pipeline for the shader and the vertex layout, the depth and stencil state and the encoder's
// state, set on the encoder; formats[i] MTLVertexFormatInvalid for an attribute that isn't read, constant[i] for one
// that's a constant (a disabled attribute: GL's current value)
bool PrepareDraw(MTLRQShader *shader, id<MTLRenderCommandEncoder> encoder, const unsigned *strides,
                 const MTLVertexFormat *formats, const bool *constant);
// the textures the draws sample (RQMTLTexture.mm): slot's, or a black one
void BindTextures(MTLRQShader *shader, id<MTLRenderCommandEncoder> encoder);
void TexturesInit();
// Smooth Gradients (#5614, ../../../../glue/smooth_glsl.h): the colour format of the back buffer and the render
// targets, and so of every pipeline's attachment: RGBA16Unorm while the row is on, else PC's 8 bits; and the render
// targets' textures made again in it (RQMTLTexture.mm), at the swap that changes it
MTLPixelFormat ColourFormat();
void TargetsSetFormat(MTLPixelFormat format);
// glClear's on the selected target, inside the rectangle (GL's numbers): a quad drawn with the clear pipeline
void ClearQuad(id<MTLRenderCommandEncoder> encoder, bool color, bool depth, bool stencil, const float rgba[4],
               float depthValue, int stencilValue, int x, int y, int width, int height);

}  // namespace mtl

// the main thread's side of the shader's constants, as ES2Shader's (es2/RQES2.h): sent with rqSelectShader when they
// change
struct MTLVectorBinding
{
    float value[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    unsigned numVals = 4;
    bool isDirty = true;
};

struct MTLMatrixBinding
{
    float value[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    bool isDirty = true;
};

// a shader (RQMTLShader.mm): the ES2 builder's GLSL, as Vulkan GLSL (RQVKGLSL.h), SPIR-V and MSL, and its uniforms'
// block
class MTLRQShader : public RQShader
{
public:
    // the main thread's
    MTLVectorBinding vBindings[SCV_MAX];
    MTLMatrixBinding mBindings[SCM_MAX];
    static float colorAttribute[4];
    static bool colorAttributeDirty;
    // the render queue's
    id<MTLFunction> vertexFunction, pixelFunction;
    unsigned shaderId = 0;  // the pipelines' key
    std::vector<VKUniform> uniforms;
    int vectorOffsets[SCV_MAX];
    int vectorSizes[SCV_MAX];
    int matrixOffsets[SCM_MAX];
    int matrixSizes[SCM_MAX];  // 9 or 16
    int bonesOffset = -1;
    unsigned bonesCapacity = 0;
    std::vector<unsigned char> block;  // the uniforms' std140 block
    bool blockDirty = true;
    __unsafe_unretained id<MTLBuffer> blockBuffer = nil;  // the frame's ring chunk holding it
    NSUInteger blockOffset = 0;
    unsigned blockFrame = ~0u;
    unsigned attributeMask = 0;  // the VAT_ locations the vertex shader reads
    unsigned samplerMask = 0;  // the texture slots the pixel shader samples
    unsigned flags = 0;

    MTLRQShader();
    virtual ~MTLRQShader();
    bool Build(const char *pCode, const char *vCode);
    virtual void SetVectorConstant(RQShaderVectorConstantID which, const float *val, int numVals);
    virtual void SetMatrixConstant(RQShaderMatrixConstantID which, const float *val);
    virtual void SetBonesConstant(int boneCount, const float *val);
    virtual void SetColorAttribute(const float *val);
    virtual void Select();
    static MTLRQShader *activeShader;
};

// GL's constant colour attribute (glVertexAttrib4fv(VAT_Color)): a disabled VAT_Color reads it
extern float mtlConstantColor[4];
