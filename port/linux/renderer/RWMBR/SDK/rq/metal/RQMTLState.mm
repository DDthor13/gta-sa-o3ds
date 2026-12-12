// PC: the Metal backend's render states (#4680), after rq/vulkan/RQVKState.cpp (rq/es2/RQES2State.cpp's commands):
// GL's state kept as GL has it, and at each draw the pipeline for the shader, the vertex layout, the blend and the
// target's attachments (made once, then cached), the depth and stencil state (cached too), and the rest (culling,
// winding, depth bias, viewport, scissor, the stencil reference) set on the render encoder when it has changed or a
// new pass has begun.
#include <string.h>

#include <map>
#include <string>

#include "RQMTL.h"

namespace {

// GL's state, as RQES2State.cpp sets it, from GL's defaults
struct GLState
{
    bool blend = false;
    MTLBlendFactor src = MTLBlendFactorOne, dst = MTLBlendFactorZero;
    MTLBlendFactor srcAlpha = MTLBlendFactorOne, dstAlpha = MTLBlendFactorZero;
    // rqColorWriteMask's channels, in D3D9's bits (red 1, green 2, blue 4, alpha 8)
    unsigned colorWriteMask = 0xf;
    bool depthTest = false, depthWrite = true;
    MTLCompareFunction depthOp = MTLCompareFunctionLess;
    bool stencil = false;
    MTLCompareFunction stencilOp = MTLCompareFunctionAlways;
    uint32_t stencilRef = 0, stencilMask = 0xffffffff, stencilWriteMask = 0xffffffff;
    MTLStencilOperation fail = MTLStencilOperationKeep, depthFail = MTLStencilOperationKeep,
                        pass = MTLStencilOperationKeep;
    bool cullDisabled = false;
    RQCullMode cullMode = RCM_None;
    RQWindingOrder winding = WO_CCW;
    bool depthBias = false;
    int viewport[4] = {0, 0, 640, 480};
    bool scissor = false;
    int scissorRect[4] = {0, 0, 0, 0};
};

GLState state;
bool dynamicDirty = true;
bool depthStateDirty = true;
__unsafe_unretained id<MTLRenderPipelineState> boundPipeline;
__unsafe_unretained id<MTLDepthStencilState> boundDepthState;
std::map<std::string, id<MTLRenderPipelineState>> pipelines;
std::map<std::string, id<MTLDepthStencilState>> depthStates;
// what a draw into a pass whose cull mode is RCM_All does: GL culls every face, so nothing is drawn
bool cullAll;

MTLBlendFactor FactorFromRQ(RQBlendFactor factor)
{
    switch (factor)
    {
    case RBF_Zero:
        return MTLBlendFactorZero;
    case RBF_One:
        return MTLBlendFactorOne;
    case RBF_SrcColor:
        return MTLBlendFactorSourceColor;
    case RBF_InvSrcColor:
        return MTLBlendFactorOneMinusSourceColor;
    case RBF_SrcAlpha:
        return MTLBlendFactorSourceAlpha;
    case RBF_InvSrcAlpha:
        return MTLBlendFactorOneMinusSourceAlpha;
    case RBF_DstAlpha:
        return MTLBlendFactorDestinationAlpha;
    case RBF_InvDstAlpha:
        return MTLBlendFactorOneMinusDestinationAlpha;
    case RBF_DstColor:
        return MTLBlendFactorDestinationColor;
    case RBF_InvDstColor:
        return MTLBlendFactorOneMinusDestinationColor;
    }
    return MTLBlendFactorZero;
}

MTLCompareFunction CompareFromRQ(RQDepthFunc func)
{
    switch (func)
    {
    case RDF_Never:
        return MTLCompareFunctionNever;
    case RDF_Less:
        return MTLCompareFunctionLess;
    case RDF_Equal:
        return MTLCompareFunctionEqual;
    case RDF_LEqual:
        return MTLCompareFunctionLessEqual;
    case RDF_Greater:
        return MTLCompareFunctionGreater;
    case RDF_NEqual:
        return MTLCompareFunctionNotEqual;
    case RDF_GEqual:
        return MTLCompareFunctionGreaterEqual;
    case RDF_Always:
        return MTLCompareFunctionAlways;
    }
    return MTLCompareFunctionAlways;
}

MTLStencilOperation StencilOpFromRQ(RQStencilOp op)
{
    switch (op)
    {
    case RSO_Keep:
        return MTLStencilOperationKeep;
    case RSO_Zero:
        return MTLStencilOperationZero;
    case RSO_Replace:
        return MTLStencilOperationReplace;
    case RSO_IncrSat:
        return MTLStencilOperationIncrementClamp;
    case RSO_DecrSat:
        return MTLStencilOperationDecrementClamp;
    case RSO_Invert:
        return MTLStencilOperationInvert;
    case RSO_Incr:
        return MTLStencilOperationIncrementWrap;
    case RSO_Decr:
        return MTLStencilOperationDecrementWrap;
    }
    return MTLStencilOperationKeep;
}

id<MTLRenderPipelineState> MakePipeline(MTLRQShader *shader, const unsigned *strides, const MTLVertexFormat *formats,
                                        const bool *constant, bool hasDepth, unsigned samples)
{
    MTLRenderPipelineDescriptor *descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.vertexFunction = shader->vertexFunction;
    descriptor.fragmentFunction = shader->pixelFunction;
    // each attribute its own buffer: the draw binds each at its buffer and offset (a disabled one the shader reads at
    // a constant, stepping never)
    MTLVertexDescriptor *vertex = [MTLVertexDescriptor vertexDescriptor];
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        if (formats[i] == MTLVertexFormatInvalid)
            continue;
        vertex.attributes[i].format = formats[i];
        vertex.attributes[i].offset = 0;
        vertex.attributes[i].bufferIndex = i;
        if (constant[i])
        {
            vertex.layouts[i].stride = 16;
            vertex.layouts[i].stepFunction = MTLVertexStepFunctionConstant;
            vertex.layouts[i].stepRate = 0;
        }
        else
        {
            vertex.layouts[i].stride = strides[i];
            vertex.layouts[i].stepFunction = MTLVertexStepFunctionPerVertex;
            vertex.layouts[i].stepRate = 1;
        }
    }
    descriptor.vertexDescriptor = vertex;
    descriptor.rasterSampleCount = samples;
    MTLRenderPipelineColorAttachmentDescriptor *color = descriptor.colorAttachments[0];
    color.pixelFormat = mtl::ColourFormat();  // Smooth Gradients' 16 bits (#5614) or PC's 8
    color.blendingEnabled = state.blend;
    color.sourceRGBBlendFactor = state.src;
    color.destinationRGBBlendFactor = state.dst;
    color.rgbBlendOperation = MTLBlendOperationAdd;
    color.sourceAlphaBlendFactor = state.srcAlpha;
    color.destinationAlphaBlendFactor = state.dstAlpha;
    color.alphaBlendOperation = MTLBlendOperationAdd;
    // Metal's bits are the other way round (red 8, green 4, blue 2, alpha 1)
    color.writeMask = ((state.colorWriteMask & 1) ? MTLColorWriteMaskRed : MTLColorWriteMaskNone) |
                      ((state.colorWriteMask & 2) ? MTLColorWriteMaskGreen : MTLColorWriteMaskNone) |
                      ((state.colorWriteMask & 4) ? MTLColorWriteMaskBlue : MTLColorWriteMaskNone) |
                      ((state.colorWriteMask & 8) ? MTLColorWriteMaskAlpha : MTLColorWriteMaskNone);
    if (hasDepth)
    {
        descriptor.depthAttachmentPixelFormat = mtl::depthFormat;
        descriptor.stencilAttachmentPixelFormat = mtl::depthFormat;
    }
    NSError *error = nil;
    id<MTLRenderPipelineState> pipeline = [mtl::device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline)
        fprintf(stderr, "renderer: Metal: a pipeline of shader %u (flags 0x%08x) doesn't build: %s\n",
                shader->shaderId, shader->flags, error ? error.localizedDescription.UTF8String : "?");
    return pipeline;
}

id<MTLDepthStencilState> DepthState()
{
    std::string key;
    key.push_back((char)state.depthTest);
    key.push_back((char)state.depthWrite);
    key.push_back((char)state.depthOp);
    key.push_back((char)state.stencil);
    if (state.stencil)
    {
        key.push_back((char)state.stencilOp);
        key.push_back((char)state.fail);
        key.push_back((char)state.depthFail);
        key.push_back((char)state.pass);
        key.append((const char *)&state.stencilMask, sizeof(state.stencilMask));
        key.append((const char *)&state.stencilWriteMask, sizeof(state.stencilWriteMask));
    }
    __strong id<MTLDepthStencilState> &depthState = depthStates[key];
    if (depthState)
        return depthState;
    MTLDepthStencilDescriptor *descriptor = [[MTLDepthStencilDescriptor alloc] init];
    // GL's depth test off is no test and no write (glDepthMask is only read with the test on)
    descriptor.depthCompareFunction = state.depthTest ? state.depthOp : MTLCompareFunctionAlways;
    descriptor.depthWriteEnabled = state.depthTest && state.depthWrite;
    if (state.stencil)
    {
        MTLStencilDescriptor *stencil = [[MTLStencilDescriptor alloc] init];
        stencil.stencilCompareFunction = state.stencilOp;
        stencil.stencilFailureOperation = state.fail;
        stencil.depthFailureOperation = state.depthFail;
        stencil.depthStencilPassOperation = state.pass;
        stencil.readMask = state.stencilMask & 0xff;
        stencil.writeMask = state.stencilWriteMask & 0xff;
        descriptor.frontFaceStencil = stencil;
        descriptor.backFaceStencil = stencil;
    }
    depthState = [mtl::device newDepthStencilStateWithDescriptor:descriptor];
    return depthState;
}

void SetDynamicState(id<MTLRenderCommandEncoder> encoder)
{
    unsigned width, height;
    mtl::TargetSize(mtl::currentTarget, width, height);
    MTLViewport viewport = {(double)state.viewport[0], (double)state.viewport[1], (double)state.viewport[2],
                            (double)state.viewport[3], 0.0, 1.0};
    [encoder setViewport:viewport];
    // the scissor's rectangle, or the target's when it's off, inside the target
    int x0 = 0, y0 = 0, x1 = width, y1 = height;
    if (state.scissor)
    {
        x0 = state.scissorRect[0] > 0 ? state.scissorRect[0] : 0;
        y0 = state.scissorRect[1] > 0 ? state.scissorRect[1] : 0;
        x1 = state.scissorRect[0] + state.scissorRect[2];
        y1 = state.scissorRect[1] + state.scissorRect[3];
        if (x1 > (int)width)
            x1 = width;
        if (y1 > (int)height)
            y1 = height;
        if (x0 > (int)width)
            x0 = width;
        if (y0 > (int)height)
            y0 = height;
        if (x1 < x0)
            x1 = x0;
        if (y1 < y0)
            y1 = y0;
    }
    MTLScissorRect scissor = {(NSUInteger)x0, (NSUInteger)y0, (NSUInteger)(x1 - x0), (NSUInteger)(y1 - y0)};
    [encoder setScissorRect:scissor];
    // glPolygonOffset(-0.15625, -0.015625) (RQES2Misc.cpp's rqInit): units, then factor
    if (state.depthBias)
        [encoder setDepthBias:-0.015625f slopeScale:-0.15625f clamp:0.0f];
    else
        [encoder setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
    [encoder setStencilReferenceValue:state.stencilRef & 0xff];
    // RQES2State.cpp's es2SetCull: on while the mode isn't RCM_None and rqDisableCull hasn't turned it off
    MTLCullMode cull = MTLCullModeNone;
    cullAll = false;
    if (state.cullMode != RCM_None && !state.cullDisabled)
    {
        switch (state.cullMode)
        {
        case RCM_Front:
            cull = MTLCullModeFront;
            break;
        case RCM_Back:
            cull = MTLCullModeBack;
            break;
        case RCM_All:
            cullAll = true;
            break;
        default:
            break;
        }
    }
    [encoder setCullMode:cull];
    // GL's counter-clockwise is clockwise here (RQMTL.h: the rows are GL's)
    [encoder setFrontFacingWinding:state.winding == WO_CCW ? MTLWindingClockwise : MTLWindingCounterClockwise];
}

}  // namespace

namespace mtl {

void InvalidateState()
{
    dynamicDirty = true;
    depthStateDirty = true;
    boundPipeline = nil;
    boundDepthState = nil;
}

bool PrepareDraw(MTLRQShader *shader, id<MTLRenderCommandEncoder> encoder, const unsigned *strides,
                 const MTLVertexFormat *formats, const bool *constant)
{
    if (!shader || !shader->vertexFunction || !shader->pixelFunction || state.viewport[2] <= 0 ||
        state.viewport[3] <= 0)
        return false;
    bool hasDepth = TargetDepth(currentTarget) != nil;
    // the back buffer's samples (PC's Antialiasing), a render target's one
    unsigned samples = currentTarget ? 1 : BackSamples();
    std::string key;
    key.reserve(96);
    key.append((const char *)&shader->shaderId, sizeof(shader->shaderId));
    key.push_back((char)hasDepth);
    key.push_back((char)samples);
    key.push_back((char)(mtl::ColourFormat() == MTLPixelFormatRGBA16Unorm));  // Smooth Gradients' targets (#5614)
    key.push_back((char)state.blend);
    if (state.blend)
    {
        key.push_back((char)state.src);
        key.push_back((char)state.dst);
        key.push_back((char)state.srcAlpha);
        key.push_back((char)state.dstAlpha);
    }
    key.push_back((char)state.colorWriteMask);
    for (int i = 0; i < VAT_MAX; i++)
    {
        key.push_back((char)formats[i]);
        if (formats[i] != MTLVertexFormatInvalid)
        {
            key.push_back((char)constant[i]);
            key.append((const char *)&strides[i], sizeof(strides[i]));
        }
    }
    __strong id<MTLRenderPipelineState> &pipeline = pipelines[key];
    if (!pipeline)
        pipeline = MakePipeline(shader, strides, formats, constant, hasDepth, samples);
    if (!pipeline)
        return false;
    if (dynamicDirty)
    {
        SetDynamicState(encoder);
        dynamicDirty = false;
    }
    if (cullAll)
        return false;
    if (pipeline != boundPipeline)
    {
        [encoder setRenderPipelineState:pipeline];
        boundPipeline = pipeline;
    }
    if (hasDepth && depthStateDirty)
    {
        id<MTLDepthStencilState> depthState = DepthState();
        if (depthState != boundDepthState)
        {
            [encoder setDepthStencilState:depthState];
            boundDepthState = depthState;
        }
        depthStateDirty = false;
    }

    // the shader's uniforms (copied into the frame's ring when they've changed) and its textures
    if (!shader->block.empty())
    {
        if (shader->blockDirty || shader->blockFrame != FrameSerial())
        {
            MTLSlice slice = Allocate(shader->block.size(), 256);
            memcpy(slice.mapped, MTLData(shader->block), shader->block.size());
            shader->blockBuffer = slice.buffer;
            shader->blockOffset = slice.offset;
            shader->blockFrame = FrameSerial();
            shader->blockDirty = false;
        }
        [encoder setVertexBuffer:shader->blockBuffer offset:shader->blockOffset atIndex:MTL_UNIFORM_BUFFER];
        [encoder setFragmentBuffer:shader->blockBuffer offset:shader->blockOffset atIndex:MTL_UNIFORM_BUFFER];
    }
    BindTextures(shader, encoder);
    return true;
}

// ---- what the target commands (RQMTLTexture.mm) set of GL's state ----

void SetViewport(int x, int y, int width, int height)
{
    state.viewport[0] = x;
    state.viewport[1] = y;
    state.viewport[2] = width;
    state.viewport[3] = height;
    dynamicDirty = true;
}

void SetScissor(bool enabled, int x, int y, int width, int height)
{
    state.scissor = enabled;
    state.scissorRect[0] = x;
    state.scissorRect[1] = y;
    state.scissorRect[2] = width;
    state.scissorRect[3] = height;
    dynamicDirty = true;
}

// glClear's: the scissor's rectangle when it's on, and the depth and stencil write masks
bool ClearRect(int &x, int &y, int &width, int &height)
{
    if (!state.scissor)
        return false;
    x = state.scissorRect[0];
    y = state.scissorRect[1];
    width = state.scissorRect[2];
    height = state.scissorRect[3];
    return true;
}

bool DepthWriteEnabled() { return state.depthWrite; }
uint32_t StencilWriteMask() { return state.stencilWriteMask; }

void TargetChanged() { dynamicDirty = true; }

}  // namespace mtl

// ---- the commands ----

void RQ_Command_rqSetWindingOrder(char *&qData)
{
    state.winding = (RQWindingOrder)RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

void RQ_Command_rqEnableBlend(char *&qData) { state.blend = RQ_PopFromQueue<unsigned int>(qData) != 0; }

void RQ_Command_rqEnableDepthRead(char *&qData)
{
    state.depthTest = RQ_PopFromQueue<unsigned int>(qData) != 0;
    depthStateDirty = true;
}

void RQ_Command_rqEnableDepthWrite(char *&qData)
{
    state.depthWrite = RQ_PopFromQueue<unsigned int>(qData) != 0;
    depthStateDirty = true;
}

void RQ_Command_rqSetZBias(char *&qData)
{
    state.depthBias = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

void RQ_Command_rqBlendFunc(char *&qData)
{
    state.src = FactorFromRQ((RQBlendFactor)RQ_PopFromQueue<unsigned int>(qData));
    state.dst = FactorFromRQ((RQBlendFactor)RQ_PopFromQueue<unsigned int>(qData));
    // RQES2State.cpp's: the multiplicative blend (zero, 1 - source colour) blends alpha with (one, one) instead
    if (state.src == MTLBlendFactorZero && state.dst == MTLBlendFactorOneMinusSourceColor)
    {
        state.srcAlpha = MTLBlendFactorOne;
        state.dstAlpha = MTLBlendFactorOne;
    }
    else
    {
        state.srcAlpha = state.src;
        state.dstAlpha = state.dst;
    }
}

void RQ_Command_rqDepthFunc(char *&qData)
{
    state.depthOp = CompareFromRQ((RQDepthFunc)RQ_PopFromQueue<unsigned int>(qData));
    depthStateDirty = true;
}

void RQ_Command_rqEnableStencil(char *&qData)
{
    state.stencil = RQ_PopFromQueue<unsigned int>(qData) != 0;
    depthStateDirty = true;
}

void RQ_Command_rqStencilFunc(char *&qData)
{
    state.stencilOp = CompareFromRQ((RQDepthFunc)RQ_PopFromQueue<unsigned int>(qData));
    state.stencilRef = RQ_PopFromQueue<unsigned int>(qData);
    state.stencilMask = RQ_PopFromQueue<unsigned int>(qData);
    depthStateDirty = true;
    dynamicDirty = true;
}

void RQ_Command_rqStencilOp(char *&qData)
{
    state.fail = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    state.depthFail = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    state.pass = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    depthStateDirty = true;
}

void RQ_Command_rqStencilWriteMask(char *&qData)
{
    state.stencilWriteMask = RQ_PopFromQueue<unsigned int>(qData);
    depthStateDirty = true;
}

// a part of the pipeline, as the blend is
void RQ_Command_rqColorWriteMask(char *&qData) { state.colorWriteMask = RQ_PopFromQueue<unsigned int>(qData) & 0xf; }

void RQ_Command_rqSetCull(char *&qData)
{
    state.cullMode = (RQCullMode)RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

void RQ_Command_rqDisableCull(char *&qData)
{
    state.cullDisabled = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

// Qualcomm's fixed-function alpha test, which RQES2State.cpp sets where the GPU has it: the shaders test alpha
// themselves (AlphaTestRef), as on a desktop GL
void RQ_Command_rqSetAlphaTest(char *&qData)
{
    RQ_PopFromQueue<unsigned int>(qData);
    RQ_PopFromQueue<float>(qData);
}
