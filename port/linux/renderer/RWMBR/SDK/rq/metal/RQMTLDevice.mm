// PC: the Metal backend's device (#4680), after rq/vulkan/RQVKDevice.cpp: the device and command queue, SDL's Metal
// view's layer, the frames (three in flight, each a command buffer and a ring of buffers for its data), the back buffer
// (a texture at the game's video mode, as rwmbr_gl.cpp's framebuffer) and the swap: the back buffer drawn to the
// window, the right way up, scaled with its aspect kept, through PC's gamma ramp (rwmbr_os.cpp's table), as the other
// backends' swaps do. Also the render queue's device commands (rqInit, rqSwapBuffers, rqReadPixels ...), as
// rq/es2/RQES2Misc.cpp's.
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <string>

#include "RQMTL.h"
#include "../../../../../platform/platform.h"
#include "../../../../OSWrapper/OS_BASE/OS/OSSystem.h"
#include "../../../../glue/renderer_glue.h"

// defined in rq/RenderQueue.cpp
unsigned long long RQ_Nanoseconds();

// the Objective-C runtime's pools (objc/objc-internal.h, public since the runtime's beginning): the render queue's
// thread has none of its own, so each frame's autoreleased objects (command buffers, encoders, drawables) are freed at
// its swap
extern "C" void *objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void *pool);

namespace mtl {

id<MTLDevice> device;
id<MTLCommandQueue> queue;
MTLPixelFormat depthFormat = MTLPixelFormatDepth32Float_Stencil8;
bool trace;
MTLRQRenderTarget *currentTarget;

namespace {

const unsigned FRAMES = 3;
const NSUInteger CHUNK_SIZE = 8 << 20;

struct Frame
{
    std::vector<id<MTLBuffer>> chunks;
    size_t chunk = 0;
    NSUInteger used = 0;
};

CAMetalLayer *layer;
dispatch_semaphore_t framesInFlight;
Frame frames[FRAMES];
unsigned frameIndex;
id<MTLCommandBuffer> cmd;
id<MTLRenderCommandEncoder> renderEncoder;
id<MTLBlitCommandEncoder> blitEncoder;
bool inFrame;
unsigned frameSerial = 1;
std::atomic<unsigned> finishedSerial(0);
id<MTLTexture> backColor, backDepth;
// PC's Antialiasing (docs/linux-port.md#antialiasing): with more than one sample the back buffer is drawn in
// backMultisampled (and backDepth, multisampled too), and backColor is its resolve, made as each pass on it ends
id<MTLTexture> backMultisampled;
unsigned backSamples = 1;
id<MTLRenderPipelineState> presentPipeline, presentFxaaPipeline;
bool presentFxaaFailed;
id<MTLTexture> gammaTexture;
unsigned gammaSeen = ~0u;
// Smooth Gradients (#5614): the swap's pass with the ramp read at 16 bits and the dither (without and with FXAA, made
// when first wanted) and its table, and what the swap does now: smooth, and 16-bit targets (every Mac's GPU draws to,
// blends into and filters RGBA16Unorm)
id<MTLRenderPipelineState> presentSmoothPipeline, presentSmoothFxaaPipeline;
bool presentSmoothFailed, presentSmoothFxaaFailed;
id<MTLTexture> smoothTexture;
unsigned smoothSeen = ~0u;
bool smooth, highPrecision;
id<MTLSamplerState> nearestSampler, linearSampler;
int frameNumber;
bool swapVsync;
CGSize layerSize;
// the frame's pool, and the thread it's on (the queue's; its last commands run on the main thread at the end)
void *framePool;
pthread_t framePoolThread;

// while Open runs (#4745): a failure is kept as the reason the backend didn't start
char openFailure[256];

MTLStorageMode SharedStorage()
{
    // Apple's GPUs share the host's memory; an Intel Mac's discrete or integrated GPU takes managed textures
    return device.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
}

void BeginFrame()
{
    PortWaitNote("the GPU: a frame in flight (Metal's command buffers)");
    dispatch_semaphore_wait(framesInFlight, DISPATCH_TIME_FOREVER);
    PortWaitNote(NULL);
    Frame &frame = frames[frameIndex];
    frame.chunk = 0;
    frame.used = 0;
    frameSerial++;
    inFrame = true;
}

id<MTLRenderPipelineState> MakePresentPipeline(const char *pixelSource, const char *name)
{
    id<MTLFunction> vertex = CompileGLSL(vk::presentVertex, true, "present.vert", 0);
    id<MTLFunction> pixel = CompileGLSL(pixelSource, false, name, 0);
    if (!vertex || !pixel)
        return nil;
    MTLRenderPipelineDescriptor *descriptor = [[MTLRenderPipelineDescriptor alloc] init];
    descriptor.vertexFunction = vertex;
    descriptor.fragmentFunction = pixel;
    descriptor.colorAttachments[0].pixelFormat = layer.pixelFormat;
    NSError *error = nil;
    id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline)
        fprintf(stderr, "renderer: Metal: the swap's pipeline (%s) doesn't build: %s\n", name,
                error ? error.localizedDescription.UTF8String : "?");
    return pipeline;
}

id<MTLSamplerState> MakeSampler(MTLSamplerMinMagFilter filter)
{
    MTLSamplerDescriptor *descriptor = [[MTLSamplerDescriptor alloc] init];
    descriptor.minFilter = descriptor.magFilter = filter;
    descriptor.sAddressMode = descriptor.tAddressMode = MTLSamplerAddressModeClampToEdge;
    return [device newSamplerStateWithDescriptor:descriptor];
}

id<MTLTexture> MakeTarget(unsigned width, unsigned height, MTLPixelFormat format, unsigned samples, bool sampled)
{
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:width
                                                                                         height:height
                                                                                      mipmapped:NO];
    descriptor.textureType = samples > 1 ? MTLTextureType2DMultisample : MTLTextureType2D;
    descriptor.sampleCount = samples;
    descriptor.usage = MTLTextureUsageRenderTarget | (sampled ? MTLTextureUsageShaderRead : 0);
    descriptor.storageMode = MTLStorageModePrivate;
    return [device newTextureWithDescriptor:descriptor];
}

// a texture cleared, in a pass of its own
void ClearTexture(id<MTLTexture> texture, bool depth)
{
    EndRendering();
    EndBlit();
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    if (depth)
    {
        pass.depthAttachment.texture = texture;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1.0;
        pass.stencilAttachment.texture = texture;
        pass.stencilAttachment.loadAction = MTLLoadActionClear;
        pass.stencilAttachment.storeAction = MTLStoreActionStore;
        pass.stencilAttachment.clearStencil = 0;
    }
    else
    {
        pass.colorAttachments[0].texture = texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
    }
    [[Cmd() renderCommandEncoderWithDescriptor:pass] endEncoding];
}

// the back buffer at the game's video mode: colour (sampled by the swap's pass, copied from by the camera's raster
// copy and read back) and depth with stencil, with the samples PC's Antialiasing chose
void MakeBackBuffer()
{
    unsigned width = OS_ScreenGetWidth(), height = OS_ScreenGetHeight();
    unsigned samples = PortRendererSamples();
    if (samples < 1)
        samples = 1;
    if (backColor && backColor.width == width && backColor.height == height && backSamples == samples &&
        backColor.pixelFormat == ColourFormat())
        return;
    EndRendering();
    backSamples = samples;
    backColor = MakeTarget(width, height, ColourFormat(), 1, true);
    backDepth = MakeTarget(width, height, depthFormat, samples, false);
    backMultisampled = samples > 1 ? MakeTarget(width, height, ColourFormat(), samples, false) : nil;
    ClearTexture(backColor, false);
    if (backMultisampled)
        ClearTexture(backMultisampled, false);
    ClearTexture(backDepth, true);
    if (trace)
        fprintf(stderr, "renderer: back buffer %ux%u, %u sample%s%s\n", width, height, samples, samples > 1 ? "s" : "",
                highPrecision ? ", RGBA16Unorm (smooth gradients)" : "");
}

// Smooth Gradients (#5614): the row's state as the swap takes it (as the device opens, then at each present): its
// pass, and the 16-bit targets, the render targets' textures made again when that changes (the back buffer by
// MakeBackBuffer, after)
void TakeSmoothGradients()
{
    bool wanted = PortRendererSmoothGradients();
    if (wanted != smooth && trace)
        fprintf(stderr, "renderer: smooth gradients %s\n",
                wanted ? "on: 16-bit targets (RGBA16Unorm), the swap dithered" : "off: 8-bit targets, no dither");
    smooth = wanted;
    if (wanted != highPrecision)
    {
        highPrecision = wanted;
        TargetsSetFormat(ColourFormat());
    }
}

// Smooth Gradients' (#5614): the ramp's 16-bit table (PortRendererGetGammaRamp16's 256x2 RGBA8) into its texture when
// it has changed, made the first time
void UpdateSmoothTable()
{
    unsigned char texels[256 * 2 * 4];
    unsigned version = PortRendererGetGammaRamp16(texels);
    if (version == smoothSeen && smoothTexture)
        return;
    smoothSeen = version;
    if (!smoothTexture)
    {
        MTLTextureDescriptor *descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                               width:256
                                                              height:2
                                                           mipmapped:NO];
        descriptor.usage = MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        smoothTexture = [device newTextureWithDescriptor:descriptor];
    }
    MTLSlice slice = Allocate(sizeof(texels), 16);
    memcpy(slice.mapped, texels, sizeof(texels));
    [Blit() copyFromBuffer:slice.buffer
               sourceOffset:slice.offset
          sourceBytesPerRow:256 * 4
        sourceBytesPerImage:sizeof(texels)
                 sourceSize:MTLSizeMake(256, 2, 1)
                  toTexture:smoothTexture
           destinationSlice:0
           destinationLevel:0
          destinationOrigin:MTLOriginMake(0, 0, 0)];
    EndBlit();
}

// the sample counts the back buffer can have, for the menu (render_null.cpp's RwD3D9EngineGetMaxMultiSamplingLevels)
void FindSampleCounts()
{
    unsigned counts = 1;
    for (unsigned samples = 2; samples <= 16; samples *= 2)
        if ([device supportsTextureSampleCount:samples])
            counts |= samples;
    PortRendererSetSampleCounts(counts);
}

// the gamma ramp's table into its texture when it has changed (the identity's when it's the identity)
void UpdateGammaTable()
{
    unsigned char table[256 * 3];
    bool identity;
    unsigned version = PortRendererGetGammaRamp(table, &identity);
    if (version == gammaSeen)
        return;
    gammaSeen = version;
    MTLSlice slice = Allocate(256 * 4, 16);
    unsigned char *texels = (unsigned char *)slice.mapped;
    for (int i = 0; i < 256; i++)
    {
        for (int c = 0; c < 3; c++)
            texels[i * 4 + c] = identity ? i : table[i * 3 + c];
        texels[i * 4 + 3] = 255;
    }
    [Blit() copyFromBuffer:slice.buffer
               sourceOffset:slice.offset
          sourceBytesPerRow:256 * 4
        sourceBytesPerImage:256 * 4
                 sourceSize:MTLSizeMake(256, 1, 1)
                  toTexture:gammaTexture
           destinationSlice:0
           destinationLevel:0
          destinationOrigin:MTLOriginMake(0, 0, 0)];
    EndBlit();
}

}  // namespace

MTLPixelFormat ColourFormat() { return highPrecision ? MTLPixelFormatRGBA16Unorm : MTLPixelFormatRGBA8Unorm; }

// an image's rectangle read back into pixels as RGBA8, its first row first (Smooth Gradients' 16-bit textures, #5614,
// rounded to 8 bits)
void ReadBack(id<MTLTexture> texture, int x, int y, unsigned width, unsigned height, void *pixels)
{
    if (!width || !height || !texture)
        return;
    if (x < 0 || y < 0 || x + width > texture.width || y + height > texture.height)
        return;
    const bool wide = texture.pixelFormat == MTLPixelFormatRGBA16Unorm;
    const unsigned bytes = wide ? 8 : 4;
    id<MTLBuffer> buffer = [device newBufferWithLength:(NSUInteger)width * height * bytes
                                               options:MTLResourceStorageModeShared];
    [Blit() copyFromTexture:texture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(x, y, 0)
                      sourceSize:MTLSizeMake(width, height, 1)
                        toBuffer:buffer
               destinationOffset:0
          destinationBytesPerRow:width * bytes
        destinationBytesPerImage:(NSUInteger)width * height * bytes];
    EndBlit();
    SubmitAndWait();
    if (wide)
    {
        const uint16_t *from = (const uint16_t *)buffer.contents;
        unsigned char *to = (unsigned char *)pixels;
        for (size_t i = 0; i < (size_t)width * height * 4; i++)
            to[i] = (unsigned char)((from[i] * 255u + 32767u) / 65535u);
    }
    else
        memcpy(pixels, buffer.contents, (size_t)width * height * 4);
}

namespace {

void Present()
{
    @autoreleasepool
    {
        Cmd();
        EndRendering();
        EndBlit();
        // the port's FXAA (docs/linux-port.md#antialiasing): its pass, made the first time it's on
        bool fxaa = PortRendererFxaa() && !presentFxaaFailed;
        if (fxaa && !presentFxaaPipeline)
        {
            presentFxaaPipeline = MakePresentPipeline(vk::presentFxaaPixel, "present-fxaa.frag");
            presentFxaaFailed = !presentFxaaPipeline;
            fxaa = !presentFxaaFailed;
            if (presentFxaaFailed)
                fprintf(stderr, "renderer: Metal: the FXAA pass can't be made: no FXAA\n");
        }
        // $GTASA_PORT_SCREENSHOT's frames: the back buffer as the game drew it, or with $GTASA_PORT_SCREENSHOT_WINDOW
        // the window's image as it's presented, scaled and through the gamma ramp
        static const bool windowShots = getenv("GTASA_PORT_SCREENSHOT_WINDOW") != NULL;
        char windowShot[1024] = "";
        int shotFrame = frameNumber;
        {
            char name[1024];
            if (!PortRendererScreenshotName(frameNumber, name, sizeof(name)))
                ;
            else if (windowShots)
                snprintf(windowShot, sizeof(windowShot), "%s", name);
            else
            {
                std::vector<unsigned char> pixels((size_t)backColor.width * backColor.height * 4);
                ReadBack(backColor, 0, 0, backColor.width, backColor.height, MTLData(pixels));
                PortRendererWriteScreenshot(name, frameNumber, "back buffer", backColor.width, backColor.height,
                                            MTLData(pixels));
            }
        }
        frameNumber++;
        UpdateGammaTable();
        // Smooth Gradients' pass (#5614): its pipeline for this pass, made the first time it's wanted, and its table;
        // a pipeline that can't be made leaves the 8-bit pass
        id<MTLRenderPipelineState> smoothPass = nil;
        if (smooth)
        {
            __strong id<MTLRenderPipelineState> &pipeline = fxaa ? presentSmoothFxaaPipeline : presentSmoothPipeline;
            bool &failed = fxaa ? presentSmoothFxaaFailed : presentSmoothFailed;
            if (!pipeline && !failed)
            {
                pipeline = MakePresentPipeline(fxaa ? vk::presentSmoothFxaaPixel : vk::presentSmoothPixel,
                                               fxaa ? "present-smooth-fxaa.frag" : "present-smooth.frag");
                failed = !pipeline;
            }
            smoothPass = pipeline;
            if (smoothPass)
                UpdateSmoothTable();
        }

        // the flip's vsync; with PORT_RASTERFLIPMAILBOX too (GTA_FIXES' frame limit above the refresh, or none), as
        // CAMetalLayer has no mailbox present: displaySyncEnabled off would tear, so a limit above the refresh is
        // capped there
        if (swapVsync != PortRendererSwapVsync())
        {
            swapVsync = PortRendererSwapVsync();
            layer.displaySyncEnabled = swapVsync;
            if (getenv("GTASA_PORT_TRACE"))
                fprintf(stderr, "renderer: displaySyncEnabled %s\n", swapVsync ? "YES" : "NO");
        }
        int windowWidth, windowHeight;
        PortWindowGetDrawableSize(&windowWidth, &windowHeight);
        if (windowWidth > 0 && windowHeight > 0 && (windowWidth != layerSize.width || windowHeight != layerSize.height))
        {
            layerSize = CGSizeMake(windowWidth, windowHeight);
            layer.drawableSize = layerSize;
            if (trace)
                fprintf(stderr, "renderer: Metal drawable %dx%d\n", windowWidth, windowHeight);
        }
        id<CAMetalDrawable> drawable = nil;
        if (windowWidth > 0 && windowHeight > 0)
        {
            PortWaitNote("the layer's next drawable ([CAMetalLayer nextDrawable])");
            drawable = [layer nextDrawable];
            PortWaitNote(NULL);
        }
        id<MTLBuffer> shotBuffer = nil;
        unsigned shotWidth = 0, shotHeight = 0;
        if (drawable)
        {
            id<MTLTexture> target = drawable.texture;
            MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
            pass.colorAttachments[0].texture = target;
            pass.colorAttachments[0].loadAction = MTLLoadActionClear;
            pass.colorAttachments[0].storeAction = MTLStoreActionStore;
            pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
            id<MTLRenderCommandEncoder> encoder = [Cmd() renderCommandEncoderWithDescriptor:pass];
            // the largest rectangle of the back buffer's aspect, centred (rwmbr_gl.cpp's)
            long long extentWidth = target.width, extentHeight = target.height;
            long long width = extentWidth, height = extentHeight;
            if (extentWidth * backColor.height > extentHeight * backColor.width)
                width = extentHeight * backColor.width / backColor.height;
            else
                height = extentWidth * backColor.height / backColor.width;
            MTLViewport viewport = {(double)((extentWidth - width) / 2), (double)((extentHeight - height) / 2),
                                    (double)width, (double)height, 0.0, 1.0};
            [encoder setViewport:viewport];
            [encoder setRenderPipelineState:smoothPass ? smoothPass : fxaa ? presentFxaaPipeline : presentPipeline];
            // FXAA's taps are bilinear
            bool nearest = !fxaa && width == (long long)backColor.width && height == (long long)backColor.height;
            [encoder setFragmentTexture:backColor atIndex:0];
            [encoder setFragmentSamplerState:nearest ? nearestSampler : linearSampler atIndex:0];
            [encoder setFragmentTexture:smoothPass ? smoothTexture : gammaTexture atIndex:1];
            [encoder setFragmentSamplerState:nearestSampler atIndex:1];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [encoder endEncoding];
            if (windowShot[0])
            {
                // the window's image copied out before it's presented (the layer isn't framebuffer-only then)
                shotWidth = target.width;
                shotHeight = target.height;
                shotBuffer = [device newBufferWithLength:(NSUInteger)shotWidth * shotHeight * 4
                                                 options:MTLResourceStorageModeShared];
                id<MTLBlitCommandEncoder> blit = [Cmd() blitCommandEncoder];
                [blit copyFromTexture:target
                                 sourceSlice:0
                                 sourceLevel:0
                                sourceOrigin:MTLOriginMake(0, 0, 0)
                                  sourceSize:MTLSizeMake(shotWidth, shotHeight, 1)
                                    toBuffer:shotBuffer
                           destinationOffset:0
                      destinationBytesPerRow:shotWidth * 4
                    destinationBytesPerImage:(NSUInteger)shotWidth * shotHeight * 4];
                [blit endEncoding];
            }
            [cmd presentDrawable:drawable];
        }
        unsigned serial = frameSerial;
        dispatch_semaphore_t semaphore = framesInFlight;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
            finishedSerial.store(serial);
            dispatch_semaphore_signal(semaphore);
        }];
        [cmd commit];
        if (shotBuffer)
        {
            [cmd waitUntilCompleted];
            // the window's image (its first row the top one, BGRA) as the screenshot writer's RGBA, bottom row first
            std::vector<unsigned char> pixels((size_t)shotWidth * shotHeight * 4);
            for (unsigned y = 0; y < shotHeight; y++)
            {
                const unsigned char *src =
                    (const unsigned char *)shotBuffer.contents + (size_t)(shotHeight - 1 - y) * shotWidth * 4;
                unsigned char *dst = MTLData(pixels) + (size_t)y * shotWidth * 4;
                for (unsigned x = 0; x < shotWidth; x++, src += 4, dst += 4)
                {
                    dst[0] = src[2];
                    dst[1] = src[1];
                    dst[2] = src[0];
                    dst[3] = 255;
                }
            }
            PortRendererWriteScreenshot(windowShot, shotFrame, "window", shotWidth, shotHeight, MTLData(pixels));
        }
        cmd = nil;
        inFrame = false;
        frameIndex = (frameIndex + 1) % FRAMES;
    }
    // the frame's autoreleased objects
    if (framePool && pthread_equal(framePoolThread, pthread_self()))
    {
        objc_autoreleasePoolPop(framePool);
        framePool = objc_autoreleasePoolPush();
    }
    // a new video mode's back buffer, or antialiasing's count, or Smooth Gradients' targets (#5614), from the next
    // frame on (rwmbr_gl.cpp's SizeBackBuffer after its swap)
    TakeSmoothGradients();
    if (backColor.width != OS_ScreenGetWidth() || backColor.height != OS_ScreenGetHeight() ||
        backSamples != (PortRendererSamples() < 1 ? 1 : PortRendererSamples()) ||
        backColor.pixelFormat != ColourFormat())
        MakeBackBuffer();
}

}  // namespace

id<MTLCommandBuffer> Cmd()
{
    if (!inFrame)
        BeginFrame();
    if (!cmd)
        cmd = [queue commandBuffer];
    return cmd;
}

id<MTLRenderCommandEncoder> Render()
{
    if (renderEncoder)
        return renderEncoder;
    EndBlit();
    id<MTLTexture> color = TargetColor(currentTarget);
    id<MTLTexture> depth = TargetDepth(currentTarget);
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    if (!currentTarget && backSamples > 1)
    {
        // the multisampled back buffer, resolved into backColor as the pass ends
        pass.colorAttachments[0].texture = backMultisampled;
        pass.colorAttachments[0].resolveTexture = backColor;
        pass.colorAttachments[0].storeAction = MTLStoreActionStoreAndMultisampleResolve;
    }
    else
    {
        pass.colorAttachments[0].texture = color;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    }
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    if (depth)
    {
        pass.depthAttachment.texture = depth;
        pass.depthAttachment.loadAction = MTLLoadActionLoad;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.stencilAttachment.texture = depth;
        pass.stencilAttachment.loadAction = MTLLoadActionLoad;
        pass.stencilAttachment.storeAction = MTLStoreActionStore;
    }
    renderEncoder = [Cmd() renderCommandEncoderWithDescriptor:pass];
    InvalidateState();
    return renderEncoder;
}

void EndRendering()
{
    if (renderEncoder)
    {
        [renderEncoder endEncoding];
        renderEncoder = nil;
    }
}

id<MTLBlitCommandEncoder> Blit()
{
    EndRendering();
    if (!blitEncoder)
        blitEncoder = [Cmd() blitCommandEncoder];
    return blitEncoder;
}

void EndBlit()
{
    if (blitEncoder)
    {
        [blitEncoder endEncoding];
        blitEncoder = nil;
    }
}

MTLSlice Allocate(NSUInteger size, NSUInteger alignment)
{
    Cmd();
    Frame &frame = frames[frameIndex];
    while (true)
    {
        if (frame.chunk < frame.chunks.size())
        {
            id<MTLBuffer> chunk = frame.chunks[frame.chunk];
            NSUInteger offset = (frame.used + alignment - 1) / alignment * alignment;
            if (offset + size <= chunk.length)
            {
                frame.used = offset + size;
                MTLSlice slice = {chunk, offset, (char *)chunk.contents + offset};
                return slice;
            }
            frame.chunk++;
            frame.used = 0;
            continue;
        }
        id<MTLBuffer> chunk = [device newBufferWithLength:size > CHUNK_SIZE ? size : CHUNK_SIZE
                                                  options:MTLResourceStorageModeShared |
                                                          MTLResourceCPUCacheModeWriteCombined];
        if (!chunk)
            abort();
        frame.chunks.push_back(chunk);
        frame.chunk = frame.chunks.size() - 1;
        frame.used = 0;
    }
}

void SubmitAndWait()
{
    if (!cmd)
        return;
    EndRendering();
    EndBlit();
    id<MTLCommandBuffer> submitted = cmd;
    cmd = nil;
    [submitted commit];
    PortWaitNote("the GPU: a read-back ([MTLCommandBuffer waitUntilCompleted])");
    [submitted waitUntilCompleted];
    PortWaitNote(NULL);
    if (submitted.status == MTLCommandBufferStatusError)
        fprintf(stderr, "renderer: Metal: a command buffer failed: %s\n",
                submitted.error ? submitted.error.localizedDescription.UTF8String : "?");
    finishedSerial.store(frameSerial - 1);
}

unsigned FrameSerial() { return frameSerial; }
unsigned FinishedSerial() { return finishedSerial.load(); }

id<MTLTexture> BackColor() { return backColor; }
id<MTLTexture> BackMultisampled() { return backMultisampled; }
id<MTLTexture> BackDepth() { return backDepth; }
unsigned BackSamples() { return backSamples; }

// Open's failure (#4745): the reason kept
bool Fail(const char *format, ...) __attribute__((format(printf, 1, 2)));
bool Fail(const char *format, ...)
{
    char reason[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(reason, sizeof(reason), format, args);
    va_end(args);
    fprintf(stderr, "renderer: Metal can't start: %s\n", reason);
    device = nil;
    queue = nil;
    PortRendererFailed("%s", reason);
    return false;
}

// the device on the window's layer, the frames, the back buffer and the swap's pass. Every step is checked: a failure
// says why and returns false, which the game reports (#4745)
bool Open()
{
    trace = getenv("GTASA_PORT_TRACE") != NULL;
    openFailure[0] = 0;
    layer = (__bridge CAMetalLayer *)PortWindowMetalLayer();
    if (!layer)
        return Fail("the window has no Metal layer (SDL_Metal_CreateView failed)");
    device = MTLCreateSystemDefaultDevice();
    if (!device)
        return Fail("no Metal device (MTLCreateSystemDefaultDevice gave none)");
    queue = [device newCommandQueue];
    if (!queue)
        return Fail("no Metal command queue on %s", device.name.UTF8String);
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = getenv("GTASA_PORT_SCREENSHOT_WINDOW") == NULL;
    layer.maximumDrawableCount = 3;
    swapVsync = PortRendererSwapVsync();
    layer.displaySyncEnabled = swapVsync;
    fprintf(stderr, "renderer: Metal, %s\n", device.name.UTF8String);
    PortRendererSetDescription("Metal, %s (%s memory)", device.name.UTF8String,
                               device.hasUnifiedMemory ? "unified" : "discrete");
    framesInFlight = dispatch_semaphore_create(FRAMES);
    // PC's D3D9 device has a D24S8 depth buffer: Apple's GPUs have no 24-bit depth, so 32-bit float with stencil
    depthFormat = MTLPixelFormatDepth32Float_Stencil8;
    nearestSampler = MakeSampler(MTLSamplerMinMagFilterNearest);
    linearSampler = MakeSampler(MTLSamplerMinMagFilterLinear);
    presentPipeline = MakePresentPipeline(vk::presentPixel, "present.frag");
    if (!presentPipeline)
        return Fail("the swap's shaders don't compile to Metal");
    MTLTextureDescriptor *gamma = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                    width:256
                                                                                   height:1
                                                                                mipmapped:NO];
    gamma.usage = MTLTextureUsageShaderRead;
    gamma.storageMode = MTLStorageModePrivate;
    gammaTexture = [device newTextureWithDescriptor:gamma];
    FindSampleCounts();
    PortRendererSetSmoothGradientsSupport(true, "");
    TakeSmoothGradients();
    MakeBackBuffer();
    TexturesInit();
    SubmitAndWait();
    if (!framePool)
    {
        framePool = objc_autoreleasePoolPush();
        framePoolThread = pthread_self();
    }
    return true;
}

}  // namespace mtl

// ---- the glue's backend functions (renderer_glue.h) ----

bool PortRendererCreateContext()
{
    if (mtl::device)
        return true;
    return mtl::Open();
}

// the queue's thread takes its pool from the first command it runs (rqInit), not from the main thread that opened
void PortRendererMakeCurrent(bool current)
{
    if (current && mtl::framePool && !pthread_equal(mtl::framePoolThread, pthread_self()))
    {
        mtl::framePool = objc_autoreleasePoolPush();
        mtl::framePoolThread = pthread_self();
    }
}
// the camera's copy into a texture is rqTextureFromBackBuffer's, on the GPU (RQMTLTexture.mm)
bool PortRendererCanBlit() { return true; }

// ---- the device's commands (rq/es2/RQES2Misc.cpp's) ----

void RQ_Command_rqInit(char *&qData)
{
    // a desktop GPU's caps, as RQES2Misc.cpp's: 24-bit (here 32-bit) depth and stencil, RGBA8 targets, DXT as BC1-3
    // where the device samples them (else RWMBR's DXTTextureSwizzler decompresses them, through rqTextureMip's RGBA)
    RQCaps[RQC_Depth24] = true;
    RQCaps[RQC_PackedDepthStencil] = true;
    bool bc = false;
    if (@available(macOS 11.0, *))
        bc = mtl::device.supportsBCTextureCompression;
    RQCaps[RQC_DXT] = bc;
    RQCaps[RQC_RenderRGBA8] = true;
    RQCaps[RQC_Aniso] = true;
    RQCaps[RQC_VertexState] = false;
    // as many bones as RQES2Misc.cpp's at its most (128): 384 vectors in the uniforms' block
    RQMaxBones = 128;
}

void RQ_Command_rqShutdown(char *&qData)
{
    mtl::SubmitAndWait();
}

// GL's glReadPixels on the selected target: its first row is the bottom one
void RQ_Command_rqReadPixels(char *&qData)
{
    unsigned int x = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int y = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int width = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int height = RQ_PopFromQueue<unsigned int>(qData);
    void *dst = RQ_PopFromQueue<void *>(qData);
    mtl::EndRendering();
    mtl::ReadBack(mtl::TargetColor(mtl::currentTarget), x, y, width, height, dst);
}

// defined in rq/RenderQueue.cpp: $GTASA_PORT_RATE's time in the swap
extern unsigned long long rqRateSwap;

void RQ_Command_rqSwapBuffers(char *&qData)
{
    unsigned long long start = RQ_Nanoseconds();
    mtl::Present();
    rqRateSwap += RQ_Nanoseconds() - start;
}

void OS_ScreenSwapBuffers() { mtl::Present(); }

void RQ_Command_rqDebugMarker(char *&qData) {}
