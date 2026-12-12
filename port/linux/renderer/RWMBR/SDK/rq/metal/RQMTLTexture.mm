// PC: the Metal backend's textures and render targets (#4680), after rq/vulkan/RQVKTexture.cpp (rq/es2/RQES2Texture.cpp's
// commands). PC's formats: 8888 as it is, 888 and the 16-bit ones widened to 8888 (Metal's packed 16-bit formats
// aren't GL's bit orders), luminance through a swizzle, DXT1/1A/3/5 as BC1, BC2 and BC3 where the GPU samples them
// (DXT1 with its alpha swizzled to one, as GL's RGB DXT1; else decompressed by RWMBR's DXTTextureSwizzler). Each
// texture's sampler is GL's texture parameters. A render target's texture is its colour attachment, with a depth and
// stencil texture of its own or shared; the back buffer (RQMTLDevice.mm) is the NULL target. The camera's copy of the
// back buffer into a texture is a draw on the GPU (rqTextureFromBackBuffer), as is glClear inside a pass.
//
// A mip is written by the CPU (replaceRegion) when no frame the GPU hasn't finished uses the texture; else it's copied
// in by a blit in the frame's commands, so the draws encoded before it see the old mip and those after the new, as
// GL's do.
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>

#include "RQMTL.h"
#include "../RQVector.h"
#include "../../../../OSWrapper/OS_BASE/OS/OSSystem.h"

// defined in DXTTextureSwizzler.cpp
void *ConvertDXTToRaw8888(const void *src, RQTextureFormat format, unsigned int w, unsigned int h);

class MTLRQTexture : public RQTexture
{
public:
    id<MTLTexture> texture;
    id<MTLTexture> sampled;  // a swizzled view of a render target's texture (Metal swizzles no render target), else nil
    bool isTarget = false;
    unsigned used = 0;  // the last frame whose commands use it
    // how the image is converted at an upload (Convert), and its sampler's state (GL's texture parameters)
    int conversion = 0;
    unsigned blockBytes = 0;  // a BC format's bytes a 4x4 block, else 0
    RQWrapMode wrapS = WM_Clamp, wrapT = WM_Clamp;
    RQMipMode mip = MM_None;
    RQAnisoMode aniso = AM_Normal;

    MTLRQTexture(RQTextureFormat f, unsigned int w, unsigned int h, bool mips)
        : RQTexture(f, w, h, mips)
    {
    }
    MTLRQTexture(RQRenderTarget *forTarget, unsigned int w, unsigned int h)
        : RQTexture(forTarget->GetColorType() == TCT_RGB_565 ? TF_RGB_565 : TF_RGBA_8888, w, h, false)
    {
        target = forTarget;
        isTarget = true;
    }
    virtual ~MTLRQTexture();
    // the main thread's: RQES2Texture.cpp's ES2Texture::UploadMip and Select
    virtual void UploadMip(unsigned int mipLevel, const void *data);
    virtual void Select(unsigned int slot);
};

class MTLRQRenderTarget : public RQRenderTarget
{
public:
    id<MTLTexture> depth;
    MTLRQRenderTarget(unsigned int width, unsigned int height, RQTargetColorType colorType,
                      RQTargetDepthType depthType)
        : RQRenderTarget(colorType, depthType)
    {
        targetTexture = new MTLRQTexture(this, width, height);
    }
    MTLRQRenderTarget(unsigned int width, unsigned int height, RQTargetColorType colorType, MTLRQRenderTarget *shared)
        : RQRenderTarget(colorType, shared->GetDepthType())
    {
        sharedDepth = shared;
        targetTexture = new MTLRQTexture(this, width, height);
    }
    MTLRQTexture *Texture() { return (MTLRQTexture *)targetTexture; }
};

namespace {

enum
{
    CONVERT_NONE,
    CONVERT_RGB888,
    CONVERT_565,
    CONVERT_5551,
    CONVERT_4444,
    CONVERT_DXT,
    CONVERT_UNSUPPORTED,
};

MTLRQTexture *slotTextures[3];
id<MTLTexture> blackTexture;
id<MTLSamplerState> blackSampler;
std::map<unsigned, id<MTLSamplerState>> samplers;
// the clear's and the back buffer copy's pipelines (hand-written: they're the backend's own, not the game's shaders)
id<MTLLibrary> utilityLibrary;
std::map<std::string, id<MTLRenderPipelineState>> clearPipelines;
std::map<std::string, id<MTLDepthStencilState>> clearDepthStates;
id<MTLRenderPipelineState> copyPipelines[2];  // to an 8-bit target, and to Smooth Gradients' 16-bit one (#5614)
id<MTLSamplerState> copySampler;
// the live render targets, whose colour textures Smooth Gradients' change makes again (#5614, mtl::TargetsSetFormat)
std::vector<MTLRQRenderTarget *> liveTargets;

const char utilitySource[] =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct ClearOut { float4 position [[position]]; };\n"
    "vertex ClearOut clearVertex(uint vid [[vertex_id]], constant float &depth [[buffer(0)]])\n"
    "{\n"
    "    ClearOut out;\n"
    "    float2 p = float2((vid << 1) & 2, vid & 2);\n"
    "    out.position = float4(p * 2.0 - 1.0, depth, 1.0);\n"
    "    return out;\n"
    "}\n"
    "fragment float4 clearFragment(constant float4 &color [[buffer(0)]]) { return color; }\n"
    "struct CopyOut { float4 position [[position]]; float2 uv; };\n"
    "struct CopyCorners { float4 position[4]; float4 uv[4]; };\n"
    "vertex CopyOut copyVertex(uint vid [[vertex_id]], constant CopyCorners &corners [[buffer(0)]])\n"
    "{\n"
    "    CopyOut out;\n"
    "    out.position = corners.position[vid];\n"
    "    out.uv = corners.uv[vid].xy;\n"
    "    return out;\n"
    "}\n"
    "fragment float4 copyFragment(CopyOut in [[stage_in]], texture2d<float> scene [[texture(0)]],\n"
    "                             sampler nearest [[sampler(0)]])\n"
    "{\n"
    "    return scene.sample(nearest, in.uv);\n"
    "}\n";

id<MTLLibrary> UtilityLibrary()
{
    if (!utilityLibrary)
    {
        NSError *error = nil;
        utilityLibrary = [mtl::device newLibraryWithSource:[NSString stringWithUTF8String:utilitySource]
                                                   options:nil
                                                     error:&error];
        if (!utilityLibrary)
            fprintf(stderr, "renderer: Metal: the backend's own shaders don't compile: %s\n",
                    error ? error.localizedDescription.UTF8String : "?");
    }
    return utilityLibrary;
}

id<MTLSamplerState> Sampler(const MTLRQTexture *tex)
{
    unsigned key = tex->wrapS | tex->wrapT << 1 | tex->mip << 2 | tex->aniso << 4;
    __strong id<MTLSamplerState> &sampler = samplers[key];
    if (sampler)
        return sampler;
    MTLSamplerDescriptor *descriptor = [[MTLSamplerDescriptor alloc] init];
    descriptor.minFilter = descriptor.magFilter = MTLSamplerMinMagFilterLinear;
    // GL_LINEAR (the base level only), GL_LINEAR_MIPMAP_NEAREST or GL_LINEAR_MIPMAP_LINEAR
    descriptor.mipFilter = tex->mip == MM_None           ? MTLSamplerMipFilterNotMipmapped
                           : tex->mip == MM_LinearLinear ? MTLSamplerMipFilterLinear
                                                         : MTLSamplerMipFilterNearest;
    descriptor.sAddressMode = tex->wrapS == WM_Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
    descriptor.tAddressMode = tex->wrapT == WM_Repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
    // RQES2Texture.cpp's anisotropy: 2, or 4 for AM_High
    descriptor.maxAnisotropy = tex->aniso == AM_High ? 4 : 2;
    sampler = [mtl::device newSamplerStateWithDescriptor:descriptor];
    return sampler;
}

// the texture's format for PC's texture format, how its data is converted, and its swizzle
MTLPixelFormat TextureFormat(RQTextureFormat format, int &conversion, unsigned &blockBytes, MTLTextureSwizzleChannels &swizzle)
{
    conversion = CONVERT_NONE;
    blockBytes = 0;
    swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue,
                                            MTLTextureSwizzleAlpha);
    switch (format)
    {
    case TF_RGBA_8888:
        return MTLPixelFormatRGBA8Unorm;
    case TF_RGB_888:
        conversion = CONVERT_RGB888;
        return MTLPixelFormatRGBA8Unorm;
    case TF_RGB_565:
        conversion = CONVERT_565;
        return MTLPixelFormatRGBA8Unorm;
    case TF_RGBA_5551:
        conversion = CONVERT_5551;
        return MTLPixelFormatRGBA8Unorm;
    case TF_RGBA_4444:
        conversion = CONVERT_4444;
        return MTLPixelFormatRGBA8Unorm;
    // GL_LUMINANCE (L, L, L, 1) and GL_LUMINANCE_ALPHA (L, L, L, A)
    case TF_L_8:
        swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                MTLTextureSwizzleOne);
        return MTLPixelFormatR8Unorm;
    case TF_LA_88:
        swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                MTLTextureSwizzleGreen);
        return MTLPixelFormatRG8Unorm;
    case TF_DXT1:
    case TF_DXT1A:
    case TF_DXT3:
    case TF_DXT5:
    {
        if (!RQHasCap(RQC_DXT))
        {
            conversion = CONVERT_DXT;
            return MTLPixelFormatRGBA8Unorm;
        }
        static const MTLPixelFormat bc[4] = {MTLPixelFormatBC1_RGBA, MTLPixelFormatBC1_RGBA, MTLPixelFormatBC2_RGBA,
                                             MTLPixelFormatBC3_RGBA};
        blockBytes = format == TF_DXT1 || format == TF_DXT1A ? 8 : 16;
        // GL's COMPRESSED_RGB_S3TC_DXT1 (Vulkan's BC1_RGB): a three-colour block's fourth colour is black, opaque
        if (format == TF_DXT1)
            swizzle.alpha = MTLTextureSwizzleOne;
        return bc[format - TF_DXT1];
    }
    default:
        // ATC, PVRTC and ETC1, Android's GPUs' formats, which PC's textures never are
        conversion = CONVERT_UNSUPPORTED;
        return MTLPixelFormatRGBA8Unorm;
    }
}

unsigned char Expand(unsigned value, unsigned bits)
{
    return (unsigned char)((value * 255 + ((1u << bits) - 1) / 2) / ((1u << bits) - 1));
}

// a mip's pixels as the texture's format has them; owned is the converted copy to free (NULL: data as it is)
const void *ConvertMip(MTLRQTexture *tex, unsigned width, unsigned height, const void *data, unsigned size,
                       NSUInteger &bytesPerRow, void *&owned)
{
    const unsigned char *src = (const unsigned char *)data;
    owned = NULL;
    switch (tex->conversion)
    {
    case CONVERT_NONE:
        if (tex->blockBytes)
            bytesPerRow = ((width + 3) / 4) * tex->blockBytes;
        else
            bytesPerRow = height ? size / height : size;
        return data;
    case CONVERT_DXT:
    {
        bytesPerRow = width * 4;
        owned = ConvertDXTToRaw8888(data, tex->GetFormat(), width, height);
        if (!owned)
            owned = calloc((size_t)width * height, 4);
        return owned;
    }
    default:
        break;
    }
    bytesPerRow = width * 4;
    unsigned char *dst = (unsigned char *)malloc((size_t)width * height * 4);
    owned = dst;
    for (unsigned i = 0; i < width * height; i++, dst += 4)
    {
        switch (tex->conversion)
        {
        case CONVERT_RGB888:
            dst[0] = src[i * 3];
            dst[1] = src[i * 3 + 1];
            dst[2] = src[i * 3 + 2];
            dst[3] = 255;
            break;
        case CONVERT_565:
        {
            unsigned v = ((const unsigned short *)src)[i];
            dst[0] = Expand(v >> 11, 5);
            dst[1] = Expand((v >> 5) & 63, 6);
            dst[2] = Expand(v & 31, 5);
            dst[3] = 255;
            break;
        }
        case CONVERT_5551:
        {
            unsigned v = ((const unsigned short *)src)[i];
            dst[0] = Expand(v >> 11, 5);
            dst[1] = Expand((v >> 6) & 31, 5);
            dst[2] = Expand((v >> 1) & 31, 5);
            dst[3] = v & 1 ? 255 : 0;
            break;
        }
        case CONVERT_4444:
        {
            unsigned v = ((const unsigned short *)src)[i];
            dst[0] = Expand(v >> 12, 4);
            dst[1] = Expand((v >> 8) & 15, 4);
            dst[2] = Expand((v >> 4) & 15, 4);
            dst[3] = Expand(v & 15, 4);
            break;
        }
        default:
            dst[0] = dst[1] = dst[2] = 0;
            dst[3] = 255;
            break;
        }
    }
    return owned;
}

unsigned MipCount(unsigned width, unsigned height)
{
    unsigned mips = 1;
    while (width > 1 || height > 1)
    {
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
        mips++;
    }
    return mips;
}

}  // namespace

MTLRQTexture::~MTLRQTexture()
{
    for (unsigned i = 0; i < 3; i++)
    {
        if (slotTextures[i] == this)
            slotTextures[i] = NULL;
    }
}

namespace mtl {

id<MTLTexture> TargetColor(MTLRQRenderTarget *target) { return target ? target->Texture()->texture : BackColor(); }

id<MTLTexture> TargetDepth(MTLRQRenderTarget *target)
{
    if (!target)
        return BackDepth();
    if (target->GetSharedDepth())
        target = (MTLRQRenderTarget *)target->GetSharedDepth();
    return target->depth;
}

void TargetSize(MTLRQRenderTarget *target, unsigned &width, unsigned &height)
{
    id<MTLTexture> color = TargetColor(target);
    width = color.width;
    height = color.height;
}

void BindTextures(MTLRQShader *shader, id<MTLRenderCommandEncoder> encoder)
{
    for (unsigned slot = 0; slot < 3; slot++)
    {
        if (!(shader->samplerMask & (1u << slot)))
            continue;
        MTLRQTexture *tex = slotTextures[slot];
        if (tex && tex->texture)
        {
            id<MTLTexture> texture = tex->sampled ? tex->sampled : tex->texture;
            [encoder setFragmentTexture:texture atIndex:slot];
            [encoder setFragmentSamplerState:Sampler(tex) atIndex:slot];
            [encoder setVertexTexture:texture atIndex:slot];
            [encoder setVertexSamplerState:Sampler(tex) atIndex:slot];
            tex->used = FrameSerial();
        }
        else
        {
            // GL's texture 0 (RQES2Texture.cpp's unbound unit): black
            [encoder setFragmentTexture:blackTexture atIndex:slot];
            [encoder setFragmentSamplerState:blackSampler atIndex:slot];
            [encoder setVertexTexture:blackTexture atIndex:slot];
            [encoder setVertexSamplerState:blackSampler atIndex:slot];
        }
    }
}

void TexturesInit()
{
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:1
                                                                                         height:1
                                                                                      mipmapped:NO];
    descriptor.usage = MTLTextureUsageShaderRead;
    descriptor.storageMode = device.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
    blackTexture = [device newTextureWithDescriptor:descriptor];
    const unsigned char black[4] = {0, 0, 0, 255};
    [blackTexture replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:black bytesPerRow:4];
    MTLSamplerDescriptor *sampler = [[MTLSamplerDescriptor alloc] init];
    sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterLinear;
    blackSampler = [device newSamplerStateWithDescriptor:sampler];
    sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterNearest;
    copySampler = [device newSamplerStateWithDescriptor:sampler];
}

void ClearQuad(id<MTLRenderCommandEncoder> encoder, bool color, bool depth, bool stencil, const float rgba[4],
               float depthValue, int stencilValue, int x, int y, int width, int height)
{
    id<MTLLibrary> library = UtilityLibrary();
    if (!library)
        return;
    bool hasDepth = TargetDepth(currentTarget) != nil;
    unsigned samples = currentTarget ? 1 : BackSamples();
    std::string key;
    key.push_back((char)color);
    key.push_back((char)hasDepth);
    key.push_back((char)samples);
    key.push_back((char)(mtl::ColourFormat() == MTLPixelFormatRGBA16Unorm));  // Smooth Gradients' targets (#5614)
    __strong id<MTLRenderPipelineState> &pipeline = clearPipelines[key];
    if (!pipeline)
    {
        MTLRenderPipelineDescriptor *descriptor = [[MTLRenderPipelineDescriptor alloc] init];
        descriptor.vertexFunction = [library newFunctionWithName:@"clearVertex"];
        descriptor.fragmentFunction = [library newFunctionWithName:@"clearFragment"];
        descriptor.colorAttachments[0].pixelFormat = ColourFormat();
        descriptor.colorAttachments[0].writeMask = color ? MTLColorWriteMaskAll : MTLColorWriteMaskNone;
        descriptor.rasterSampleCount = samples;
        if (hasDepth)
        {
            descriptor.depthAttachmentPixelFormat = depthFormat;
            descriptor.stencilAttachmentPixelFormat = depthFormat;
        }
        NSError *error = nil;
        pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pipeline)
        {
            fprintf(stderr, "renderer: Metal: the clear's pipeline doesn't build: %s\n",
                    error ? error.localizedDescription.UTF8String : "?");
            return;
        }
    }
    [encoder setRenderPipelineState:pipeline];
    if (hasDepth)
    {
        uint32_t writeMask = stencil ? StencilWriteMask() & 0xff : 0;
        std::string depthKey;
        depthKey.push_back((char)depth);
        depthKey.push_back((char)writeMask);
        __strong id<MTLDepthStencilState> &depthState = clearDepthStates[depthKey];
        if (!depthState)
        {
            MTLDepthStencilDescriptor *descriptor = [[MTLDepthStencilDescriptor alloc] init];
            descriptor.depthCompareFunction = MTLCompareFunctionAlways;
            descriptor.depthWriteEnabled = depth;
            if (writeMask)
            {
                MTLStencilDescriptor *stencilDescriptor = [[MTLStencilDescriptor alloc] init];
                stencilDescriptor.stencilCompareFunction = MTLCompareFunctionAlways;
                stencilDescriptor.depthStencilPassOperation = MTLStencilOperationReplace;
                stencilDescriptor.writeMask = writeMask;
                descriptor.frontFaceStencil = stencilDescriptor;
                descriptor.backFaceStencil = stencilDescriptor;
            }
            depthState = [device newDepthStencilStateWithDescriptor:descriptor];
        }
        [encoder setDepthStencilState:depthState];
        [encoder setStencilReferenceValue:stencilValue & 0xff];
    }
    MTLViewport viewport = {(double)x, (double)y, (double)width, (double)height, 0.0, 1.0};
    [encoder setViewport:viewport];
    MTLScissorRect scissor = {(NSUInteger)x, (NSUInteger)y, (NSUInteger)width, (NSUInteger)height};
    [encoder setScissorRect:scissor];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
    float z = depthValue < 0.0f ? 0.0f : depthValue > 1.0f ? 1.0f : depthValue;
    [encoder setVertexBytes:&z length:sizeof(z) atIndex:0];
    [encoder setFragmentBytes:rgba length:sizeof(float) * 4 atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    // the game's state is set again for the next draw
    InvalidateState();
}

}  // namespace mtl

// ---- the main thread's (RQES2Texture.cpp's) ----

void MTLRQTexture::UploadMip(unsigned int mipLevel, const void *data)
{
    unsigned int mipsize = GetMipSize(mipLevel);
    // the pixels go into the queue when they fit; else the queue gets the caller's pointer and is flushed, so the
    // render thread has read them before this returns (ES2Texture::UploadMip's)
    if (renderQueue->HasFree(mipsize + 64))
    {
        renderQueue->QueueCommand(rqTextureMip);
        {
            const MTLRQTexture *send = this;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->QueueData(&mipLevel, sizeof(mipLevel));
        renderQueue->QueueData(&mipsize, sizeof(mipsize));
        unsigned int padded = (mipsize + 3) & ~3;
        renderQueue->QueueData(&padded, sizeof(padded));
        renderQueue->QueueDataAligned(data, mipsize);
        renderQueue->ApplyQueued();
    }
    else
    {
        renderQueue->QueueCommand(rqTextureMip);
        {
            const MTLRQTexture *send = this;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->QueueData(&mipLevel, sizeof(mipLevel));
        renderQueue->QueueData(&mipsize, sizeof(mipsize));
        {
            const unsigned int send = 0;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->QueueDataAligned(&data, sizeof(data));
        renderQueue->ApplyQueued();
        renderQueue->Flush();
    }
}

void MTLRQTexture::Select(unsigned int slot)
{
    selected[slot] = this;
    renderQueue->QueueCommand(rqSelectTexture);
    {
        const MTLRQTexture *send = this;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->QueueData(&slot, sizeof(slot));
    renderQueue->ApplyQueued();
}

RQTexture *RQTexture::RQ_BACKEND_MEMBER(Create)(RQTextureFormat f, unsigned int w, unsigned int h, bool mips)
{
    MTLRQTexture *ret = new MTLRQTexture(f, w, h, mips);
    renderQueue->QueueCommand(rqInitTexture);
    {
        const MTLRQTexture *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    return ret;
}

void RQTexture::RQ_BACKEND_MEMBER(Delete)(RQTexture *toDelete)
{
    for (unsigned int i = 0; i < 4; i++)
    {
        if (selected[i] == toDelete)
            selected[i] = NULL;
    }
    renderQueue->QueueCommand(rqDeleteTexture);
    {
        const MTLRQTexture *send = (MTLRQTexture *)toDelete;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

void RQTexture::RQ_BACKEND_MEMBER(CopyFromBackBuffer)(RQTexture *toTexture, const int rect[8])
{
    renderQueue->QueueCommand(rqTextureFromBackBuffer);
    {
        const MTLRQTexture *send = (MTLRQTexture *)toTexture;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->QueueData(rect, 8 * sizeof(int));
    renderQueue->ApplyQueued();
}

RQRenderTarget *RQRenderTarget::RQ_BACKEND_MEMBER(Create)(unsigned int width, unsigned int height, RQTargetColorType colorType,
                                       RQTargetDepthType depthType)
{
    MTLRQRenderTarget *ret = new MTLRQRenderTarget(width, height, colorType, depthType);
    renderQueue->QueueCommand(rqTargetCreate);
    {
        const MTLRQRenderTarget *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    return ret;
}

RQRenderTarget *RQRenderTarget::RQ_BACKEND_MEMBER(Create)(unsigned int width, unsigned int height, RQTargetColorType colorType,
                                       RQRenderTarget *sharedDepth)
{
    MTLRQRenderTarget *ret = new MTLRQRenderTarget(width, height, colorType, (MTLRQRenderTarget *)sharedDepth);
    renderQueue->QueueCommand(rqTargetCreate);
    {
        const MTLRQRenderTarget *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    return ret;
}

void RQRenderTarget::RQ_BACKEND_MEMBER(Select)(RQRenderTarget *toSelect, bool force)
{
    if (selected != toSelect || force)
    {
        selected = toSelect;
        renderQueue->QueueCommand(rqTargetSelect);
        {
            const MTLRQRenderTarget *send = (MTLRQRenderTarget *)toSelect;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
        // culling is turned off while a square target is selected, back on otherwise (RQES2Texture.cpp's)
        renderQueue->QueueCommand(rqDisableCull);
        {
            const unsigned int send = toSelect && toSelect->GetWidth() == toSelect->GetHeight();
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
    }
}

void RQRenderTarget::RQ_BACKEND_MEMBER(Delete)(RQRenderTarget *toDelete)
{
    if (selected == toDelete)
    {
        renderQueue->QueueCommand(rqTargetSelect);
        {
            const MTLRQRenderTarget *send = NULL;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
        selected = NULL;
    }
    renderQueue->QueueCommand(rqTargetDelete);
    {
        const MTLRQRenderTarget *send = (MTLRQRenderTarget *)toDelete;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

// ---- the render queue's ----

void RQ_Command_rqCleanup(char *&qData) {}

void RQ_Command_rqInitTexture(char *&qData)
{
    MTLRQTexture *tex = RQ_PopFromQueue<MTLRQTexture *>(qData);
    MTLTextureSwizzleChannels swizzle;
    MTLPixelFormat format = TextureFormat(tex->GetFormat(), tex->conversion, tex->blockBytes, swizzle);
    if (tex->conversion == CONVERT_UNSUPPORTED)
        fprintf(stderr, "renderer: Metal: texture format %d isn't PC's: black\n", (int)tex->GetFormat());
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:tex->GetWidth()
                                                                                         height:tex->GetHeight()
                                                                                      mipmapped:NO];
    descriptor.mipmapLevelCount = tex->HasMips() ? MipCount(tex->GetWidth(), tex->GetHeight()) : 1;
    // a texture the camera's copy can draw into (rqTextureFromBackBuffer); a compressed or swizzled one can't be
    bool identity = swizzle.red == MTLTextureSwizzleRed && swizzle.green == MTLTextureSwizzleGreen &&
                    swizzle.blue == MTLTextureSwizzleBlue && swizzle.alpha == MTLTextureSwizzleAlpha;
    descriptor.usage = MTLTextureUsageShaderRead | (tex->blockBytes || !identity ? 0 : MTLTextureUsageRenderTarget);
    descriptor.storageMode = mtl::device.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
    descriptor.swizzle = swizzle;
    tex->texture = [mtl::device newTextureWithDescriptor:descriptor];
}

void RQ_Command_rqDeleteTexture(char *&qData)
{
    MTLRQTexture *toDelete = RQ_PopFromQueue<MTLRQTexture *>(qData);
    delete toDelete;
}

void RQ_Command_rqSelectTexture(char *&qData)
{
    MTLRQTexture *tex = RQ_PopFromQueue<MTLRQTexture *>(qData);
    unsigned int slot = RQ_PopFromQueue<unsigned int>(qData);
    if (slot < 3)
        slotTextures[slot] = tex;
}

void RQ_Command_rqTextureMipMode(char *&qData)
{
    MTLRQTexture *tex = RQ_PopFromQueue<MTLRQTexture *>(qData);
    tex->mip = (RQMipMode)RQ_PopFromQueue<unsigned int>(qData);
}

void RQ_Command_rqTextureAniso(char *&qData)
{
    MTLRQTexture *tex = RQ_PopFromQueue<MTLRQTexture *>(qData);
    tex->aniso = (RQAnisoMode)RQ_PopFromQueue<unsigned int>(qData);
}

void RQ_Command_rqTextureWrap(char *&qData)
{
    MTLRQTexture *tex = RQ_PopFromQueue<MTLRQTexture *>(qData);
    tex->wrapS = (RQWrapMode)RQ_PopFromQueue<unsigned int>(qData);
    tex->wrapT = (RQWrapMode)RQ_PopFromQueue<unsigned int>(qData);
}

void RQ_Command_rqTextureMip(char *&qData)
{
    MTLRQTexture *tex = RQ_PopFromQueue<MTLRQTexture *>(qData);
    unsigned int level = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int dataSize = RQ_PopFromQueue<unsigned int>(qData);
    const void *imgData;
    if (dataSize)
        imgData = RQ_GetDataQueue(qData, size);
    else
        imgData = RQ_PopFromQueueAligned<const void *>(qData);
    if (!tex->texture || level >= tex->texture.mipmapLevelCount || !imgData || tex->conversion == CONVERT_UNSUPPORTED)
        return;
    unsigned width = RQMax(tex->GetWidth() >> level, 1u);
    unsigned height = RQMax(tex->GetHeight() >> level, 1u);
    // DXT's data is whole 4x4 blocks (RQTexture::GetMipDimensions); its decompression is at those sizes
    unsigned convertWidth = width, convertHeight = height;
    if (tex->conversion == CONVERT_DXT)
    {
        convertWidth = RQMax(width, 4u);
        convertHeight = RQMax(height, 4u);
    }
    NSUInteger bytesPerRow = 0;
    void *owned = NULL;
    const void *pixels = ConvertMip(tex, convertWidth, convertHeight, imgData, size, bytesPerRow, owned);
    if (!tex->isTarget && tex->used <= mtl::FinishedSerial())
    {
        // nothing the GPU is still to run reads it: written now
        [tex->texture replaceRegion:MTLRegionMake2D(0, 0, width, height)
                        mipmapLevel:level
                          withBytes:pixels
                        bytesPerRow:bytesPerRow];
    }
    else
    {
        // a frame in flight, or this one, draws with it: copied in, in order with those draws
        NSUInteger rows = tex->blockBytes ? (height + 3) / 4 : height;
        MTLSlice slice = mtl::Allocate(bytesPerRow * rows, 16);
        memcpy(slice.mapped, pixels, bytesPerRow * rows);
        [mtl::Blit() copyFromBuffer:slice.buffer
                       sourceOffset:slice.offset
                  sourceBytesPerRow:bytesPerRow
                sourceBytesPerImage:bytesPerRow * rows
                         sourceSize:MTLSizeMake(width, height, 1)
                          toTexture:tex->texture
                   destinationSlice:0
                   destinationLevel:level
                  destinationOrigin:MTLOriginMake(0, 0, 0)];
        mtl::EndBlit();
        tex->used = mtl::FrameSerial();
    }
    if (owned)
        free(owned);
}

// the target's colour texture in the targets' format (mtl::ColourFormat: RGBA16Unorm with Smooth Gradients' 16-bit
// targets, unorm, which clamps as PC's 8-bit ones do; else RGBA8Unorm)
static void MakeTargetColour(MTLRQRenderTarget *target)
{
    MTLRQTexture *texture = target->Texture();
    MTLPixelFormat format = mtl::ColourFormat();
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:texture->GetWidth()
                                                                                         height:texture->GetHeight()
                                                                                      mipmapped:NO];
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;
    texture->texture = [mtl::device newTextureWithDescriptor:descriptor];
    texture->sampled = nil;
    // GL_RGB's texture (RQES2Texture.cpp's 565 target) samples an alpha of 1: a swizzled view of it
    if (target->GetColorType() == TCT_RGB_565)
        texture->sampled = [texture->texture
            newTextureViewWithPixelFormat:format
                              textureType:MTLTextureType2D
                                   levels:NSMakeRange(0, 1)
                                   slices:NSMakeRange(0, 1)
                                  swizzle:MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleGreen,
                                                                        MTLTextureSwizzleBlue, MTLTextureSwizzleOne)];
}

// a target's colour cleared to transparent black (and its depth, with its own, to 1 and its stencil to 0)
static void ClearTarget(MTLRQRenderTarget *target, bool depth)
{
    mtl::EndRendering();
    mtl::EndBlit();
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target->Texture()->texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 0.0);
    if (depth && target->depth)
    {
        pass.depthAttachment.texture = target->depth;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1.0;
        pass.stencilAttachment.texture = target->depth;
        pass.stencilAttachment.loadAction = MTLLoadActionClear;
        pass.stencilAttachment.storeAction = MTLStoreActionStore;
    }
    [[mtl::Cmd() renderCommandEncoderWithDescriptor:pass] endEncoding];
}

void mtl::TargetsSetFormat(MTLPixelFormat format)
{
    for (size_t i = 0; i < liveTargets.size(); i++)
    {
        MTLRQTexture *texture = liveTargets[i]->Texture();
        if (texture->texture && texture->texture.pixelFormat == format)
            continue;
        if (liveTargets[i] == mtl::currentTarget)
            mtl::EndRendering();
        MakeTargetColour(liveTargets[i]);
        ClearTarget(liveTargets[i], false);
    }
}

void RQ_Command_rqTargetCreate(char *&qData)
{
    MTLRQRenderTarget *target = RQ_PopFromQueue<MTLRQRenderTarget *>(qData);
    MTLRQTexture *texture = target->Texture();
    const unsigned int width = texture->GetWidth();
    const unsigned int height = texture->GetHeight();
    MakeTargetColour(target);
    liveTargets.push_back(target);
    if (!target->GetSharedDepth() && target->GetDepthType() != TDT_None)
    {
        MTLTextureDescriptor *depth = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:mtl::depthFormat
                                                                                         width:width
                                                                                        height:height
                                                                                     mipmapped:NO];
        depth.usage = MTLTextureUsageRenderTarget;
        depth.storageMode = MTLStorageModePrivate;
        target->depth = [mtl::device newTextureWithDescriptor:depth];
    }
    // cleared: colour to transparent black, depth to 1, stencil to 0
    ClearTarget(target, true);
}

void RQ_Command_rqTargetSelect(char *&qData)
{
    MTLRQRenderTarget *target = RQ_PopFromQueue<MTLRQRenderTarget *>(qData);
    if (target != mtl::currentTarget)
        mtl::EndRendering();
    mtl::currentTarget = target;
    unsigned width, height;
    mtl::TargetSize(target, width, height);
    // RQES2Texture.cpp's: the back buffer's viewport is the video mode's
    if (!target)
        mtl::SetViewport(0, 0, OS_ScreenGetWidth(), OS_ScreenGetHeight());
    else
        mtl::SetViewport(0, 0, width, height);
    mtl::TargetChanged();
}

void RQ_Command_rqTargetDelete(char *&qData)
{
    MTLRQRenderTarget *target = RQ_PopFromQueue<MTLRQRenderTarget *>(qData);
    for (size_t i = 0; i < liveTargets.size(); i++)
        if (liveTargets[i] == target)
        {
            liveTargets.erase(liveTargets.begin() + i);
            break;
        }
    if (target == mtl::currentTarget)
    {
        mtl::EndRendering();
        mtl::currentTarget = NULL;
    }
    if (target->GetTexture())
        delete target->GetTexture();
    delete target;
}

// one axis of a blit's two rectangles clipped to their images' sizes (0..srcSize and 0..dstSize), as
// glBlitFramebuffer's: a cut from one cuts the matching length from the other, in their ratio. Either rectangle may run
// backwards (a flip). False when nothing is left (rq/vulkan/RQVKTexture.cpp's)
static bool ClipBlit(int32_t &s0, int32_t &s1, int32_t &d0, int32_t &d1, int32_t srcSize, int32_t dstSize)
{
    if (s0 == s1 || d0 == d1)
        return false;
    for (int pass = 0; pass < 2; pass++)
    {
        int32_t &a0 = pass ? d0 : s0, &a1 = pass ? d1 : s1, &b0 = pass ? s0 : d0, &b1 = pass ? s1 : d1;
        const int32_t size = pass ? dstSize : srcSize;
        const double scale = (double)(b1 - b0) / (double)(a1 - a0);
        const int32_t lo0 = a0, lo1 = a1, from0 = b0;
        int32_t c0 = RQMax(0, RQMin(lo0, size)), c1 = RQMax(0, RQMin(lo1, size));
        if (c0 == c1)
            return false;
        b0 = from0 + (int32_t)floor((c0 - lo0) * scale + 0.5);
        b1 = from0 + (int32_t)floor((c1 - lo0) * scale + 0.5);
        a0 = c0;
        a1 = c1;
        if (b0 == b1)
            return false;
    }
    return true;
}

// the camera's copy into a texture (basprigl.cpp), glBlitFramebuffer's rectangles: the back buffer's and the
// texture's top mip's, either upside down by its corners' order. A draw of the back buffer's rectangle over the
// texture's, sampled at texel centres with no filter, as the blit's nearest copy
void RQ_Command_rqTextureFromBackBuffer(char *&qData)
{
    MTLRQTexture *texture = RQ_PopFromQueue<MTLRQTexture *>(qData);
    int rect[8];
    for (int i = 0; i < 8; i++)
        rect[i] = RQ_PopFromQueue<int>(qData);
    if (!texture->texture || !(texture->texture.usage & MTLTextureUsageRenderTarget))
        return;
    id<MTLTexture> back = mtl::BackColor();
    int32_t sx0 = rect[0], sy0 = rect[1], sx1 = rect[2], sy1 = rect[3];
    int32_t dx0 = rect[4], dy0 = rect[5], dx1 = rect[6], dy1 = rect[7];
    unsigned dstWidth = texture->texture.width, dstHeight = texture->texture.height;
    if (!ClipBlit(sx0, sx1, dx0, dx1, (int32_t)back.width, (int32_t)dstWidth) ||
        !ClipBlit(sy0, sy1, dy0, dy1, (int32_t)back.height, (int32_t)dstHeight))
        return;
    id<MTLLibrary> library = UtilityLibrary();
    if (!library)
        return;
    // the copy's pipeline for the texture's format (Smooth Gradients' 16 bits, #5614, or PC's 8)
    const bool wide = texture->texture.pixelFormat == MTLPixelFormatRGBA16Unorm;
    __strong id<MTLRenderPipelineState> &copyPipeline = copyPipelines[wide];
    if (!copyPipeline)
    {
        MTLRenderPipelineDescriptor *descriptor = [[MTLRenderPipelineDescriptor alloc] init];
        descriptor.vertexFunction = [library newFunctionWithName:@"copyVertex"];
        descriptor.fragmentFunction = [library newFunctionWithName:@"copyFragment"];
        descriptor.colorAttachments[0].pixelFormat = texture->texture.pixelFormat;
        NSError *error = nil;
        copyPipeline = [mtl::device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!copyPipeline)
        {
            fprintf(stderr, "renderer: Metal: the back buffer copy's pipeline doesn't build: %s\n",
                    error ? error.localizedDescription.UTF8String : "?");
            return;
        }
    }
    mtl::EndRendering();
    mtl::EndBlit();
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = texture->texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [mtl::Cmd() renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:copyPipeline];
    // the corners in the order of a strip: (x0, y0), (x1, y0), (x0, y1), (x1, y1), each a texture row as a row (Metal's
    // clip space has its first row at y = 1), each sampled at the back buffer's matching point
    struct
    {
        float position[4][4];
        float uv[4][4];
    } corners;
    for (int i = 0; i < 4; i++)
    {
        float dx = (i & 1) ? dx1 : dx0, dy = (i & 2) ? dy1 : dy0;
        float sx = (i & 1) ? sx1 : sx0, sy = (i & 2) ? sy1 : sy0;
        corners.position[i][0] = dx / dstWidth * 2.0f - 1.0f;
        corners.position[i][1] = 1.0f - dy / dstHeight * 2.0f;
        corners.position[i][2] = 0.0f;
        corners.position[i][3] = 1.0f;
        corners.uv[i][0] = sx / back.width;
        corners.uv[i][1] = sy / back.height;
        corners.uv[i][2] = corners.uv[i][3] = 0.0f;
    }
    [encoder setVertexBytes:&corners length:sizeof(corners) atIndex:0];
    [encoder setFragmentTexture:back atIndex:0];
    [encoder setFragmentSamplerState:copySampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [encoder endEncoding];
    texture->used = mtl::FrameSerial();
}

void RQ_Command_rqTargetViewport(char *&qData)
{
    int x = RQ_PopFromQueue<int>(qData);
    int y = RQ_PopFromQueue<int>(qData);
    unsigned int width = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int height = RQ_PopFromQueue<unsigned int>(qData);
    mtl::SetViewport(x, y, width, height);
}

void RQ_Command_rqTargetScissor(char *&qData)
{
    int x = RQ_PopFromQueue<int>(qData);
    int y = RQ_PopFromQueue<int>(qData);
    unsigned int width = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int height = RQ_PopFromQueue<unsigned int>(qData);
    // RQES2Texture.cpp's: an empty rectangle turns the scissor test off; y counts from the top, GL's from the bottom
    if (x + y + width + height == 0)
        mtl::SetScissor(false, 0, 0, 0, 0);
    else
    {
        int targetHeight = mtl::currentTarget ? (int)mtl::currentTarget->GetHeight() : (int)OS_ScreenGetHeight();
        mtl::SetScissor(true, x, targetHeight - (int)(y + height), width, height);
    }
}

// glClear's: inside the scissor when it's on, depth only while it's written (glDepthMask), stencil while its write
// mask has bits
void RQ_Command_rqTargetClear(char *&qData)
{
    unsigned int flags = RQ_PopFromQueue<unsigned int>(qData);
    const RQVector *clearColor = RQ_GetFromQueue<RQVector>(qData);
    float clearDepth = RQ_PopFromQueue<float>(qData);
    int stencil = RQ_PopFromQueue<int>(qData);
    bool hasDepth = mtl::TargetDepth(mtl::currentTarget) != nil;
    bool color = (flags & CC_Color) != 0;
    bool depth = hasDepth && (flags & CC_Depth) && mtl::DepthWriteEnabled();
    bool stencils = hasDepth && (flags & CC_Stencil) && mtl::StencilWriteMask();
    if (!color && !depth && !stencils)
        return;
    unsigned width, height;
    mtl::TargetSize(mtl::currentTarget, width, height);
    int x0 = 0, y0 = 0, x1 = width, y1 = height;
    int sx, sy, sw, sh;
    if (mtl::ClearRect(sx, sy, sw, sh))
    {
        x0 = RQMax(sx, 0);
        y0 = RQMax(sy, 0);
        x1 = RQMin(sx + sw, (int)width);
        y1 = RQMin(sy + sh, (int)height);
        if (x1 <= x0 || y1 <= y0)
            return;
    }
    mtl::ClearQuad(mtl::Render(), color, depth, stencils, clearColor->arr, clearDepth, stencil, x0, y0, x1 - x0,
                   y1 - y0);
}
