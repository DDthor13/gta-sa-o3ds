// PC: the Vulkan backend's device (#4687): the instance and device on SDL's window surface, the swapchain, the frames
// (two in flight, each a command buffer, a fence and a ring buffer for its data), the back buffer (an image at the
// game's video mode, as rwmbr_gl.cpp's framebuffer), and the swap: the back buffer drawn to the window, the right way
// up, scaled with its aspect kept, through PC's gamma ramp (rwmbr_os.cpp's table), as rwmbr_gl.cpp's swap does. Also
// the render queue's device commands (rqInit, rqSwapBuffers, rqReadPixels ...), as rq/es2/RQES2Misc.cpp's.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>

#if defined(GTASA_VULKAN_SHADERC_RUNTIME)
#include <dlfcn.h>
#endif

#include "RQVK.h"
#include "../../../../../platform/platform.h"
#include "../../../../OSWrapper/OS_BASE/OS/OSSystem.h"
#include "../../../../OSWrapper/OS_BASE/OS/OSThread.h"
#include "../../../../glue/renderer_glue.h"

unsigned vkFrameSerial = 1;

// defined in rq/RenderQueue.cpp
unsigned long long RQ_Nanoseconds();

namespace vk {

VkInstance instance;
VkPhysicalDevice physicalDevice;
VkDevice device;
VkQueue queue;
VkPhysicalDeviceProperties properties;
VkPhysicalDeviceFeatures features;
VkFormat depthFormat;
VkDescriptorSetLayout setLayout;
VkPipelineLayout pipelineLayout;
PFN_vkCmdPushDescriptorSetKHR cmdPushDescriptorSet;
VKRenderTarget *currentTarget;
Stats stats;
bool statsEnabled;

namespace {

const unsigned FRAMES = 2;
const VkDeviceSize CHUNK_SIZE = 8 << 20;

struct Frame
{
    VkCommandBuffer cmd;
    VkCommandBuffer upload;  // submitted before cmd when uploading (UploadCmd)
    bool uploading;
    std::vector<VkImage> uploadImages;  // turned to SHADER_READ_ONLY_OPTIMAL at the upload commands' end
    VkFence fence;
    VkSemaphore acquire;
    std::vector<VKBuffer> chunks;
    size_t chunk;
    VkDeviceSize used;
    std::vector<DeferredBase *> deletes;
    bool submitted;
};

bool trace;
bool windowExtension;  // the device was opened with the window's extension (PortWindowVulkanDeviceExtension)
uint32_t queueFamily;
VkSurfaceKHR surface;
VkSwapchainKHR swapchain;
VkFormat swapFormat;
VkExtent2D swapExtent;
std::vector<VkImage> swapImages;
std::vector<VkImageView> swapViews;
std::vector<VkSemaphore> presentSemaphores;
bool swapStale;
bool swapVsync;
bool swapMailbox;
// Frame Pacing (#5588): the device was opened with VK_KHR_present_id and VK_KHR_present_wait; each present's id (one
// count for every swapchain, so it only grows), and the paced presents in a row whose wait timed out
bool presentWait;
PFN_vkWaitForPresentKHR waitForPresent;
uint64_t presentId;
unsigned presentWaitTimeouts;
uint64_t swapchainLastId;  // the last present's id on this swapchain, 0 none yet (Frame Pacing's lag 1 waits for it)
// Frame Pacing below the refresh (#5588): the instance has VK_KHR_get_surface_capabilities2 (to ask the surface), the
// device was opened with VK_EXT_present_timing and its relative times, which the window's surface takes too, and the
// latest present stage the surface reports, which the target times are for. A paced swap with a frame limit of the
// refresh over a whole number then asks for its frame to be shown that many refreshes after the one before, and the
// render thread holds the main thread's next frame back until it can just make its slot: it starts that long before
// the slot that the slowest of the last frames (timedWork: from a frame's start to its present) still makes it, with
// half a refresh to spare. Vulkan headers older than the extension (Ubuntu 24.04's 1.3.275) build without it: such a
// build paces as #5637 does
bool surfaceCapabilities2;
bool presentTiming;
bool swapTimed;  // the swapchain was made for timed presents
bool presentsSeen;  // a paced present's wait has come back on this window
#if defined(VK_EXT_present_timing)
VkPresentStageFlagsEXT presentTimingStage;
PFN_vkGetSwapchainTimingPropertiesEXT getSwapchainTiming;
#endif
uint64_t presentTimingDomain;
unsigned long long timedStart;  // when the main thread was let go to start the frame now presented; 0 unknown
unsigned long long timedWork[16];
unsigned timedWorkIndex;
VkCommandPool commandPool;
Frame frames[FRAMES];
unsigned frameIndex;
bool recording, rendering;
unsigned uploadBatch;
// static buffers written in place (the device's memory is the host's) rather than through the upload commands
bool sharedBuffers;
VKImage backColor, backDepth;
// PC's Antialiasing (docs/linux-port.md#antialiasing): with more than one sample the back buffer is drawn in
// backMultisampled (and backDepth, multisampled too), and backColor is its resolve, made when something reads it (the
// camera's copies, a read of its pixels, the swap), as D3D9's StretchRect and GetRenderTargetData resolve a
// multisampled surface
VKImage backMultisampled;
VkSampleCountFlagBits backSamples = VK_SAMPLE_COUNT_1_BIT;
bool backUnresolved;  // backMultisampled drawn to since its last resolve
VkPipeline presentPipeline;
VkPipeline presentFxaaPipeline;  // the swap's pass with the port's FXAA, made when FXAA is first on
bool presentFxaaFailed;
VKImage gammaImage;
unsigned gammaSeen = ~0u;
// Smooth Gradients (#5614, ../../../../glue/smooth_glsl.h): the device has R16G16B16A16_UNORM targets (and the counts
// of samples their back buffer can have), the swap's pass with the ramp read at 16 bits and the dither (without and
// with FXAA, made when first wanted) and its table, and what the swap does now: smooth, and 16-bit targets
bool highPrecisionSupported;
VkSampleCountFlags highPrecisionSampleCounts = VK_SAMPLE_COUNT_1_BIT;
VkPipeline presentSmoothPipeline, presentSmoothFxaaPipeline;
bool presentSmoothFailed, presentSmoothFxaaFailed;
VKImage smoothImage;
unsigned smoothSeen = ~0u;
bool smooth, highPrecision;
VkSampler nearestSampler, linearSampler;
int frameNumber;
unsigned long long lastPresent;

// $GTASA_PORT_VULKAN_STATS's line: the frame, its time since the last one's present, and the counters (RQVK.h)
void PrintStats()
{
    unsigned long long now = RQ_Nanoseconds();
    if (lastPresent)
        fprintf(stderr,
                "vkstats: frame %d ms %.2f memory %u made %u compiles %u (%.1f ms) pipelines %u (%.1f ms) spirv %u "
                "table %u\n",
                frameNumber, (now - lastPresent) / 1e6, stats.memoryLive, stats.memoryMade, stats.compiles,
                stats.compileNs / 1e6, stats.pipelines, stats.pipelineNs / 1e6, stats.spirvLoads,
                stats.tableLoads);
    lastPresent = now;
}

// what an image's layout is for: the stages and accesses before a barrier that leaves it (writes) and after one that
// enters it (reads and writes)
void LayoutScope(VkImageLayout layout, VkPipelineStageFlags &stages, VkAccessFlags &writes, VkAccessFlags &reads)
{
    switch (layout)
    {
    case VK_IMAGE_LAYOUT_UNDEFINED:
        stages = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        writes = reads = 0;
        break;
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        stages = VK_PIPELINE_STAGE_TRANSFER_BIT;
        writes = VK_ACCESS_TRANSFER_WRITE_BIT;
        reads = 0;
        break;
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        stages = VK_PIPELINE_STAGE_TRANSFER_BIT;
        writes = 0;
        reads = VK_ACCESS_TRANSFER_READ_BIT;
        break;
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        stages = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        writes = 0;
        reads = VK_ACCESS_SHADER_READ_BIT;
        break;
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        stages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        writes = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        reads = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
        break;
    default:  // GENERAL: a render target's colour, drawn to, sampled, copied from and into
        stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                 VK_PIPELINE_STAGE_TRANSFER_BIT;
        writes = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        reads = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
        break;
    }
}

// a VkResult's name, for the messages
const char *ResultName(VkResult result)
{
    switch (result)
    {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_INCOMPLETE: return "VK_INCOMPLETE";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    case VK_ERROR_INCOMPATIBLE_DISPLAY_KHR: return "VK_ERROR_INCOMPATIBLE_DISPLAY_KHR";
    default: return "an error";
    }
}

// while Open runs (#4745): a failed call is kept as the reason the backend didn't start, and Open gives up, so the
// game reports it and ends (osw_linux.cpp's main) rather than aborting; once it runs, the game can't go on without it
bool opening;
char openFailure[256];

bool Check(VkResult result, const char *what)
{
    if (result == VK_SUCCESS)
        return true;
    if (opening)
    {
        if (!openFailure[0])
            snprintf(openFailure, sizeof(openFailure), "%s failed (%s, %d)", what, ResultName(result), (int)result);
        return false;
    }
    fprintf(stderr,
            "renderer: Vulkan: %s failed (%s, %d): the Vulkan driver failed while the game ran; OpenGL (the selection "
            "window's, or GTASA_RENDERER=gles2) doesn't need it\n",
            what, ResultName(result), (int)result);
    abort();
    return false;
}

void RunDeletes(Frame &frame)
{
    std::vector<DeferredBase *> deletes;
    deletes.swap(frame.deletes);
    for (size_t i = 0; i < deletes.size(); i++)
    {
        deletes[i]->Run();
        delete deletes[i];
    }
}

void BeginCommandBuffer(Frame &frame)
{
    Check(vkResetCommandBuffer(frame.cmd, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    Check(vkBeginCommandBuffer(frame.cmd, &begin), "vkBeginCommandBuffer");
    recording = true;
    rendering = false;
    InvalidateState();
}

void BeginFrame()
{
    Frame &frame = frames[frameIndex];
    if (frame.submitted)
    {
        PortWaitNote("the GPU: a frame's fence (vkWaitForFences)");
        Check(vkWaitForFences(device, 1, &frame.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        PortWaitNote(NULL);
        Check(vkResetFences(device, 1, &frame.fence), "vkResetFences");
        frame.submitted = false;
    }
    RunDeletes(frame);
    frame.chunk = 0;
    frame.used = 0;
    vkFrameSerial++;
    BeginCommandBuffer(frame);
}

VkSampler MakeSampler(VkFilter filter)
{
    VkSamplerCreateInfo info = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    info.magFilter = info.minFilter = filter;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.maxLod = 0.0f;
    VkSampler sampler;
    Check(vkCreateSampler(device, &info, NULL, &sampler), "vkCreateSampler");
    return sampler;
}

// the count of samples the back buffer takes: PC's Antialiasing's, or with Smooth Gradients' 16-bit back buffer
// (#5614) the largest it has that isn't more
VkSampleCountFlagBits WantedSamples()
{
    unsigned samples = PortRendererSamples();
    while (highPrecision && samples > 1 && !(highPrecisionSampleCounts & samples))
        samples >>= 1;
    return (VkSampleCountFlagBits)samples;
}

// Smooth Gradients (#5614): the row's state as the swap takes it (as the device opens, then at each present): its
// pass, and the 16-bit targets where the device has them, the render targets' images made again when that changes
// (the back buffer by MakeBackBuffer, after)
void TakeSmoothGradients()
{
    bool wanted = PortRendererSmoothGradients();
    bool wantedHigh = wanted && highPrecisionSupported;
    if (wanted != smooth && trace)
    {
        if (!wanted)
            fprintf(stderr, "renderer: smooth gradients off: 8-bit targets, no dither\n");
        else if (wantedHigh)
            fprintf(stderr, "renderer: smooth gradients on: 16-bit targets (R16G16B16A16_UNORM), the swap dithered\n");
        else
            fprintf(stderr, "renderer: smooth gradients on: dither only, no 16-bit targets\n");
    }
    smooth = wanted;
    if (wantedHigh != highPrecision)
    {
        highPrecision = wantedHigh;
        TargetsSetFormat(ColourFormat());
    }
}

// the back buffer at the game's video mode: colour (sampled by the swap's pass, copied from by the camera's raster
// copy and read back) and depth with stencil (PC's D24S8), with the samples PC's Antialiasing chose (the colour drawn
// in backMultisampled then, backColor its resolve)
void MakeBackBuffer()
{
    unsigned width = OS_ScreenGetWidth(), height = OS_ScreenGetHeight();
    VkSampleCountFlagBits samples = WantedSamples();
    if (backColor.image)
    {
        if (backColor.width == width && backColor.height == height && backSamples == samples &&
            backColor.format == ColourFormat())
            return;
        EndRendering();
        DestroyImage(backColor);
        DestroyImage(backDepth);
        if (backMultisampled.image)
            DestroyImage(backMultisampled);
    }
    backSamples = samples;
    backUnresolved = false;
    CreateImage(backColor, width, height, 1, ColourFormat(),
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                    VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                VK_IMAGE_ASPECT_COLOR_BIT);
    CreateImage(backDepth, width, height, 1, depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, NULL, samples);
    if (samples > VK_SAMPLE_COUNT_1_BIT)
        CreateImage(backMultisampled, width, height, 1, ColourFormat(),
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                        VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                    VK_IMAGE_ASPECT_COLOR_BIT, NULL, samples);
    Cmd();
    EndRendering();
    Transition(backColor, VK_IMAGE_LAYOUT_GENERAL);
    Transition(backDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    VkClearColorValue black = {{0.0f, 0.0f, 0.0f, 1.0f}};
    VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(Cmd(), backColor.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &range);
    if (backMultisampled.image && samples > VK_SAMPLE_COUNT_1_BIT)
    {
        Transition(backMultisampled, VK_IMAGE_LAYOUT_GENERAL);
        vkCmdClearColorImage(Cmd(), backMultisampled.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &range);
    }
    Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT |
                VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
    if (trace)
        fprintf(stderr, "renderer: back buffer %ux%u, %u sample%s%s\n", width, height, (unsigned)samples,
                samples > VK_SAMPLE_COUNT_1_BIT ? "s" : "", highPrecision ? ", R16G16B16A16 (smooth gradients)" : "");
}

// the sample counts the back buffer's colour and depth can both have, for the menu (render_null.cpp's
// RwD3D9EngineGetMaxMultiSamplingLevels)
// the counts a colour format and the depth's can both have as the back buffer (FindSampleCounts')
VkSampleCountFlags ColourSampleCounts(VkFormat format)
{
    VkSampleCountFlags counts = properties.limits.framebufferColorSampleCounts &
                                properties.limits.framebufferDepthSampleCounts &
                                properties.limits.framebufferStencilSampleCounts;
    VkImageFormatProperties formatProperties;
    if (vkGetPhysicalDeviceImageFormatProperties(physicalDevice, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                     VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                                 0, &formatProperties) == VK_SUCCESS)
        counts &= formatProperties.sampleCounts;
    if (vkGetPhysicalDeviceImageFormatProperties(physicalDevice, depthFormat, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                 VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0,
                                                 &formatProperties) == VK_SUCCESS)
        counts &= formatProperties.sampleCounts;
    return counts;
}

// Smooth Gradients (#5614): whether the device draws to, blends into, samples (filtered), blits and copies
// R16G16B16A16_UNORM images, as the back buffer and the render targets are with it; else its dither alone
void FindHighPrecision()
{
    VkFormatProperties formatProperties;
    vkGetPhysicalDeviceFormatProperties(physicalDevice, VK_FORMAT_R16G16B16A16_UNORM, &formatProperties);
    const VkFormatFeatureFlags needed =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    highPrecisionSupported = (formatProperties.optimalTilingFeatures & needed) == needed;
    highPrecisionSampleCounts = highPrecisionSupported ? ColourSampleCounts(VK_FORMAT_R16G16B16A16_UNORM) | 1 : 1;
    PortRendererSetSmoothGradientsSupport(highPrecisionSupported,
                                          "the device has no R16G16B16A16_UNORM targets that blend and filter");
}

void FindSampleCounts()
{
    VkSampleCountFlags counts = properties.limits.framebufferColorSampleCounts &
                                properties.limits.framebufferDepthSampleCounts &
                                properties.limits.framebufferStencilSampleCounts;
    VkImageFormatProperties formatProperties;
    if (vkGetPhysicalDeviceImageFormatProperties(physicalDevice, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_TYPE_2D,
                                                 VK_IMAGE_TILING_OPTIMAL,
                                                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                     VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                                 0, &formatProperties) == VK_SUCCESS)
        counts &= formatProperties.sampleCounts;
    if (vkGetPhysicalDeviceImageFormatProperties(physicalDevice, depthFormat, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                 VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0,
                                                 &formatProperties) == VK_SUCCESS)
        counts &= formatProperties.sampleCounts;
    PortRendererSetSampleCounts((unsigned)counts & 0x7f);
}

void DestroySwapchainViews()
{
    for (size_t i = 0; i < swapViews.size(); i++)
        vkDestroyImageView(device, swapViews[i], NULL);
    swapViews.clear();
    for (size_t i = 0; i < presentSemaphores.size(); i++)
        vkDestroySemaphore(device, presentSemaphores[i], NULL);
    presentSemaphores.clear();
}

bool MakeSwapchain()
{
    vkDeviceWaitIdle(device);
    VkSurfaceCapabilitiesKHR caps;
    if (!Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps), "surface capabilities"))
        return false;
    int width, height;
    PortWindowGetDrawableSize(&width, &height);
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xffffffff)
    {
        extent.width = width;
        extent.height = height;
    }
    if (extent.width == 0 || extent.height == 0)
        return false;  // minimised
    uint32_t count = caps.minImageCount + 1;
    if (caps.maxImageCount && count > caps.maxImageCount)
        count = caps.maxImageCount;
    // The flip's rwRASTERFLIPWAITVSYNC waits for the refresh: FIFO (FIFO_RELAXED when it's there, as GL's adaptive
    // interval), or MAILBOX where it's there with PORT_RASTERFLIPMAILBOX (GTA_FIXES' frame limit above the refresh, or
    // none: no tearing, and no wait for the refresh). Without vsync (Display Setup's Vertical Sync row off, #5486:
    // PC's flip with its limiter off), IMMEDIATE, else MAILBOX (the least latency without it),
    // else FIFO_RELAXED (a late frame isn't held for the next refresh), else FIFO (Vulkan's one mode every driver has)
    uint32_t numModes = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &numModes, NULL);
    std::vector<VkPresentModeKHR> modes(numModes);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &numModes, Data(modes));
    bool relaxed = false, mailbox = false, immediate = false;
    for (size_t i = 0; i < modes.size(); i++)
    {
        relaxed |= modes[i] == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
        mailbox |= modes[i] == VK_PRESENT_MODE_MAILBOX_KHR;
        immediate |= modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (swapVsync && swapMailbox && mailbox)
        mode = VK_PRESENT_MODE_MAILBOX_KHR;
    else if (swapVsync && relaxed)
        mode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;
    else if (!swapVsync && immediate)
        mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    else if (!swapVsync && mailbox)
        mode = VK_PRESENT_MODE_MAILBOX_KHR;
    else if (!swapVsync && relaxed)
        mode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;
    if (trace)
    {
        static const char *const names[] = {"IMMEDIATE", "MAILBOX", "FIFO", "FIFO_RELAXED"};
        fprintf(stderr, "renderer: present mode %s (the flip: %s; the driver's: %s%s%sFIFO)\n", names[mode],
                swapMailbox ? "vsync, mailbox" : swapVsync ? "vsync" : "no vsync", immediate ? "IMMEDIATE, " : "",
                mailbox ? "MAILBOX, " : "", relaxed ? "FIFO_RELAXED, " : "");
    }
    VkSwapchainCreateInfoKHR info = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = surface;
    info.minImageCount = count;
    info.imageFormat = swapFormat;
    info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR))
        info.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = swapchain;
    // Frame Pacing below the refresh (#5588): a swapchain that waits for the refresh in a queue can take target times
    bool timed = presentTiming && (mode == VK_PRESENT_MODE_FIFO_KHR || mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR);
    // once the window's presents have been seen on screen: Mesa 26.2's X11 swapchain made for target times divides
    // by its display's RandR refresh as it's made, which Xvfb gives as 0 (SIGFPE in
    // x11_update_present_timing_xrandr_estimate), and there no present wait ever comes back
    timed = timed && presentsSeen;
    swapTimed = false;
#if defined(VK_EXT_present_timing)
    if (timed)
        info.flags |= VK_SWAPCHAIN_CREATE_PRESENT_TIMING_BIT_EXT;
#endif
    if (windowExtension)
        info.pNext = PortWindowVulkanSwapchainNext();
    VkSwapchainKHR newSwapchain;
    if (!Check(vkCreateSwapchainKHR(device, &info, NULL, &newSwapchain), "vkCreateSwapchainKHR"))
        return false;
    if (swapchain)
        vkDestroySwapchainKHR(device, swapchain, NULL);
    swapchain = newSwapchain;
    swapExtent = extent;
    // a new swapchain's presents are waited for again, after waits that didn't come back on the last one
    presentWaitTimeouts = 0;
    swapchainLastId = 0;
    if (presentWait)
        PortRendererSetPresentWait(true);
    // and its timed presents start their count again, in its first time domain (relative times are only durations,
    // but each target names one)
    swapTimed = timed;
    timedStart = 0;
    memset(timedWork, 0, sizeof(timedWork));
    presentTimingDomain = 0;
#if defined(VK_EXT_present_timing)
    if (timed)
    {
        PFN_vkGetSwapchainTimeDomainPropertiesEXT getDomains = (PFN_vkGetSwapchainTimeDomainPropertiesEXT)
            vkGetDeviceProcAddr(device, "vkGetSwapchainTimeDomainPropertiesEXT");
        VkTimeDomainKHR domain;
        VkSwapchainTimeDomainPropertiesEXT domains = {VK_STRUCTURE_TYPE_SWAPCHAIN_TIME_DOMAIN_PROPERTIES_EXT};
        domains.timeDomainCount = 1;
        domains.pTimeDomains = &domain;
        domains.pTimeDomainIds = &presentTimingDomain;
        uint64_t counter;
        if (getDomains)
            getDomains(device, swapchain, &domains, &counter);
    }
#endif
    DestroySwapchainViews();
    vkGetSwapchainImagesKHR(device, swapchain, &count, NULL);
    swapImages.resize(count);
    vkGetSwapchainImagesKHR(device, swapchain, &count, Data(swapImages));
    for (uint32_t i = 0; i < count; i++)
    {
        VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = swapImages[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = swapFormat;
        view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view.subresourceRange.levelCount = 1;
        view.subresourceRange.layerCount = 1;
        VkImageView imageView;
        if (!Check(vkCreateImageView(device, &view, NULL, &imageView), "swapchain view"))
            return false;
        swapViews.push_back(imageView);
        VkSemaphoreCreateInfo semaphoreInfo = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore semaphore;
        if (!Check(vkCreateSemaphore(device, &semaphoreInfo, NULL, &semaphore), "vkCreateSemaphore"))
            return false;
        presentSemaphores.push_back(semaphore);
    }
    swapStale = false;
    if (trace)
        fprintf(stderr, "renderer: Vulkan swapchain %ux%u, %u images, present mode %d\n", extent.width, extent.height,
                count, (int)mode);
    return true;
}

// the swap's pass with that pixel shader (presentPixel, or presentFxaaPixel: then a failure isn't the start's)
bool MakePresentPipeline(const char *pixelSource, const char *name, VkPipeline &pipeline)
{
    VkShaderModule vertex = CompileGLSL(presentVertex, true, "present.vert", 0);
    VkShaderModule pixel = CompileGLSL(pixelSource, false, name, 0);
    if (!vertex || !pixel)
    {
        if (vertex)
            vkDestroyShaderModule(device, vertex, NULL);
        if (pixel)
            vkDestroyShaderModule(device, pixel, NULL);
        if (pixelSource == presentPixel && !openFailure[0])
            snprintf(openFailure, sizeof(openFailure), "the swap's shaders don't compile to SPIR-V");
        return false;
    }
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = pixel;
    stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState attachment = {};
    attachment.colorWriteMask = 0xf;
    VkPipelineColorBlendStateCreateInfo blend = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamics;
    VkPipelineRenderingCreateInfo rendering = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &swapFormat;
    VkGraphicsPipelineCreateInfo info = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = pipelineLayout;
    bool made = Check(vkCreateGraphicsPipelines(device, pipelineCache, 1, &info, NULL, &pipeline), name);
    vkDestroyShaderModule(device, vertex, NULL);
    vkDestroyShaderModule(device, pixel, NULL);
    return made;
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
    VKSlice slice = Allocate(256 * 4, 4);
    unsigned char *texels = (unsigned char *)slice.mapped;
    for (int i = 0; i < 256; i++)
    {
        for (int c = 0; c < 3; c++)
            texels[i * 4 + c] = identity ? i : table[i * 3 + c];
        texels[i * 4 + 3] = 255;
    }
    EndRendering();
    Transition(gammaImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy = {};
    copy.bufferOffset = slice.offset;
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = 256;
    copy.imageExtent.height = 1;
    copy.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(Cmd(), slice.buffer, gammaImage.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    Transition(gammaImage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// Smooth Gradients' (#5614): the ramp's 16-bit table (PortRendererGetGammaRamp16's 256x2 RGBA8) into its texture when
// it has changed, made the first time
void UpdateSmoothTable()
{
    unsigned char texels[256 * 2 * 4];
    unsigned version = PortRendererGetGammaRamp16(texels);
    if (version == smoothSeen && smoothImage.image)
        return;
    smoothSeen = version;
    if (!smoothImage.image)
        CreateImage(smoothImage, 256, 2, 1, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    VKSlice slice = Allocate(sizeof(texels), 4);
    memcpy(slice.mapped, texels, sizeof(texels));
    EndRendering();
    Transition(smoothImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy = {};
    copy.bufferOffset = slice.offset;
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = 256;
    copy.imageExtent.height = 2;
    copy.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(Cmd(), slice.buffer, smoothImage.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    Transition(smoothImage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// an image's rectangle read back into pixels as RGBA8, its first row first (Smooth Gradients' 16-bit images, #5614,
// rounded to 8 bits)
void ReadBack(VKImage &image, int x, int y, unsigned width, unsigned height, void *pixels)
{
    if (!width || !height)
        return;
    VKBuffer buffer;
    const bool wide = image.format == VK_FORMAT_R16G16B16A16_UNORM;
    const unsigned bytes = wide ? 8 : 4;
    if (!CreateBuffer(buffer, (VkDeviceSize)width * height * bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, MEMORY_READBACK))
        return;
    EndRendering();
    VkImageLayout layout = image.layout;
    if (layout != VK_IMAGE_LAYOUT_GENERAL)
        Transition(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    else
        Barrier(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferImageCopy copy = {};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageOffset.x = x;
    copy.imageOffset.y = y;
    copy.imageExtent.width = width;
    copy.imageExtent.height = height;
    copy.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(Cmd(), image.image, image.layout, buffer.buffer, 1, &copy);
    // the copy made visible to the host's read after the wait
    Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
            VK_ACCESS_HOST_READ_BIT);
    if (layout != VK_IMAGE_LAYOUT_GENERAL)
        Transition(image, layout);
    SubmitAndWait();
    if (wide)
    {
        const uint16_t *from = (const uint16_t *)buffer.mapped;
        unsigned char *to = (unsigned char *)pixels;
        for (size_t i = 0; i < (size_t)width * height * 4; i++)
            to[i] = (unsigned char)((from[i] * 255u + 32767u) / 65535u);
    }
    else
        memcpy(pixels, buffer.mapped, (size_t)width * height * 4);
    FreeBufferNow(buffer);
}

// the frame's command buffers to submit, in order: the upload commands (ended here, with their barrier) if there are
// any, then the frame's own (ended by the caller)
uint32_t CommandBuffers(Frame &frame, VkCommandBuffer *cmds)
{
    uint32_t count = 0;
    if (frame.uploading)
    {
        // the copies, before the vertex input and the shaders of everything submitted after them
        VkMemoryBarrier memory = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        memory.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        memory.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        std::vector<VkImageMemoryBarrier> images(frame.uploadImages.size());
        for (size_t i = 0; i < images.size(); i++)
        {
            VkImageMemoryBarrier &barrier = images[i];
            barrier = VkImageMemoryBarrier();
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = frame.uploadImages[i];
            barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            barrier.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
            barrier.subresourceRange.layerCount = 1;
        }
        vkCmdPipelineBarrier(frame.upload, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             0, 1, &memory, 0, NULL, (uint32_t)images.size(), Data(images));
        Check(vkEndCommandBuffer(frame.upload), "vkEndCommandBuffer (uploads)");
        frame.uploadImages.clear();
        frame.uploading = false;
        cmds[count++] = frame.upload;
    }
    cmds[count++] = frame.cmd;
    return count;
}

void Present()
{
    Cmd();
    EndRendering();
    ResolveBack();
    // the port's FXAA (docs/linux-port.md#antialiasing): its pass, made the first time it's on
    bool fxaa = PortRendererFxaa() && !presentFxaaFailed;
    if (fxaa && !presentFxaaPipeline)
    {
        presentFxaaFailed = !MakePresentPipeline(presentFxaaPixel, "present-fxaa.frag", presentFxaaPipeline);
        fxaa = !presentFxaaFailed;
        if (presentFxaaFailed)
            fprintf(stderr, "renderer: Vulkan: the FXAA pass can't be made: no FXAA\n");
    }
    // $GTASA_PORT_SCREENSHOT's frames: the back buffer as the game drew it, or with $GTASA_PORT_SCREENSHOT_WINDOW the
    // window's image as it's presented, scaled and through the gamma ramp (rwmbr_gl.cpp's OS_ScreenSwapBuffers')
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
            ReadBack(backColor, 0, 0, backColor.width, backColor.height, Data(pixels));
            PortRendererWriteScreenshot(name, frameNumber, "back buffer", backColor.width, backColor.height,
                                        Data(pixels));
        }
    }
    if (statsEnabled)
        PrintStats();
    WarmDrain();  // the warm-up thread's pipelines into the map, for the cache's save (RQVKState.cpp)
    CacheSave(frameNumber, false);
    frameNumber++;
    UpdateGammaTable();
    // Smooth Gradients' pass (#5614): its pipeline for this pass, made the first time it's wanted, and its table; a
    // pipeline that can't be made leaves the 8-bit pass
    VkPipeline smoothPass = VK_NULL_HANDLE;
    if (smooth)
    {
        VkPipeline &pipeline = fxaa ? presentSmoothFxaaPipeline : presentSmoothPipeline;
        bool &failed = fxaa ? presentSmoothFxaaFailed : presentSmoothFailed;
        if (!pipeline && !failed)
        {
            failed = !MakePresentPipeline(fxaa ? presentSmoothFxaaPixel : presentSmoothPixel,
                                          fxaa ? "present-smooth-fxaa.frag" : "present-smooth.frag", pipeline);
            if (failed)
                fprintf(stderr, "renderer: Vulkan: the smooth gradients pass can't be made: the 8-bit pass\n");
        }
        smoothPass = pipeline;
        if (smoothPass)
            UpdateSmoothTable();
    }

    if (swapVsync != PortRendererSwapVsync() || swapMailbox != PortRendererSwapMailbox())
    {
        swapVsync = PortRendererSwapVsync();
        swapMailbox = PortRendererSwapMailbox();
        swapStale = true;
    }
    int windowWidth, windowHeight;
    PortWindowGetDrawableSize(&windowWidth, &windowHeight);
    if (swapStale || (unsigned)windowWidth != swapExtent.width || (unsigned)windowHeight != swapExtent.height)
    {
        // what's recorded goes first: the swapchain's made after the device is idle
        SubmitAndWait();
        MakeSwapchain();
    }
    Frame &frame = frames[frameIndex];
    uint32_t imageIndex = 0;
    PortWaitNote("the swapchain's next image (vkAcquireNextImageKHR)");
    VkResult acquired = swapchain ? vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, frame.acquire,
                                                          VK_NULL_HANDLE, &imageIndex)
                                  : VK_ERROR_OUT_OF_DATE_KHR;
    PortWaitNote(NULL);
    bool present = acquired == VK_SUCCESS || acquired == VK_SUBOPTIMAL_KHR;
    if (acquired == VK_SUBOPTIMAL_KHR || acquired == VK_ERROR_OUT_OF_DATE_KHR)
        swapStale = true;

    VkCommandBuffer cmd = Cmd();
    VKBuffer shotBuffer;
    if (present)
    {
        // the back buffer's drawing and copies, before the swap's pass samples it
        Barrier(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        VkImageMemoryBarrier toAttachment = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        toAttachment.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        toAttachment.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toAttachment.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        toAttachment.srcQueueFamilyIndex = toAttachment.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toAttachment.image = swapImages[imageIndex];
        toAttachment.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toAttachment.subresourceRange.levelCount = 1;
        toAttachment.subresourceRange.layerCount = 1;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &toAttachment);

        VkRenderingAttachmentInfo color = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = swapViews[imageIndex];
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color.float32[3] = 1.0f;
        VkRenderingInfo info = {VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea.extent = swapExtent;
        info.layerCount = 1;
        info.colorAttachmentCount = 1;
        info.pColorAttachments = &color;
        vkCmdBeginRendering(cmd, &info);
        // the largest rectangle of the back buffer's aspect, centred (rwmbr_gl.cpp's)
        int width = swapExtent.width, height = swapExtent.height;
        if ((long long)swapExtent.width * backColor.height > (long long)swapExtent.height * backColor.width)
            width = (int)((long long)swapExtent.height * backColor.width / backColor.height);
        else
            height = (int)((long long)swapExtent.width * backColor.height / backColor.width);
        VkViewport viewport = {(float)((swapExtent.width - width) / 2), (float)((swapExtent.height - height) / 2),
                               (float)width, (float)height, 0.0f, 1.0f};
        VkRect2D scissor = {{0, 0}, swapExtent};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          smoothPass ? smoothPass : fxaa ? presentFxaaPipeline : presentPipeline);
        VkDescriptorImageInfo images[2] = {};
        // FXAA's taps are bilinear
        images[0].sampler = !fxaa && (unsigned)width == backColor.width && (unsigned)height == backColor.height
                                ? nearestSampler
                                : linearSampler;
        images[0].imageView = backColor.view;
        images[0].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        images[1].sampler = nearestSampler;
        images[1].imageView = smoothPass ? smoothImage.view : gammaImage.view;
        images[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet writes[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET},
                                          {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
        for (int i = 0; i < 2; i++)
        {
            writes[i].dstBinding = 1 + i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[i].pImageInfo = &images[i];
        }
        cmdPushDescriptorSet(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 2, writes);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        InvalidateState();
        // the next frame's first draw into the back buffer (its clear) waits for this pass's reads of it
        // (BeginRendering's barrier): the next frame's commands are a later submission with nothing else ordering
        // them after these, so a GPU could clear and draw the next frame while this pass still sampled it, and show a
        // frame of the next one's clear colour and part of its world (#4741)
        backColor.sampled = true;

        VkImageMemoryBarrier toPresent = toAttachment;
        toPresent.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        toPresent.dstAccessMask = 0;
        toPresent.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkPipelineStageFlags presentSrcStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        if (windowShot[0] &&
            CreateBuffer(shotBuffer, (VkDeviceSize)swapExtent.width * swapExtent.height * 4,
                         VK_BUFFER_USAGE_TRANSFER_DST_BIT, MEMORY_READBACK))
        {
            // the window's image copied out before it's presented
            VkImageMemoryBarrier toCopy = toPresent;
            toCopy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            toCopy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                 0, NULL, 0, NULL, 1, &toCopy);
            VkBufferImageCopy copy = {};
            copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            copy.imageSubresource.layerCount = 1;
            copy.imageExtent.width = swapExtent.width;
            copy.imageExtent.height = swapExtent.height;
            copy.imageExtent.depth = 1;
            vkCmdCopyImageToBuffer(cmd, swapImages[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shotBuffer.buffer,
                                   1, &copy);
            Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                    VK_ACCESS_HOST_READ_BIT);
            toPresent.srcAccessMask = 0;
            toPresent.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            presentSrcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        }
        vkCmdPipelineBarrier(cmd, presentSrcStage, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1,
                             &toPresent);
    }
    Check(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkCommandBuffer cmds[2];
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = CommandBuffers(frame, cmds);
    submit.pCommandBuffers = cmds;
    if (present)
    {
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &frame.acquire;
        submit.pWaitDstStageMask = &waitStage;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &presentSemaphores[imageIndex];
    }
    Check(vkQueueSubmit(queue, 1, &submit, frame.fence), "vkQueueSubmit");
    frame.submitted = true;
    recording = false;
    bool seen = false;  // a paced swap's frame was on screen (Frame Pacing, below)
    unsigned long long seenAt = 0;
    unsigned slots = 0;  // a timed present's refreshes per frame for the limit, and the refresh (Frame Pacing, below)
    uint64_t refresh = 0;
    uint64_t timedTarget = 0;  // a timed present's target (Frame Pacing, below); 0 untimed
    if (present)
    {
        VkPresentInfoKHR info = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        info.waitSemaphoreCount = 1;
        info.pWaitSemaphores = &presentSemaphores[imageIndex];
        info.swapchainCount = 1;
        info.pSwapchains = &swapchain;
        info.pImageIndices = &imageIndex;
        uint64_t id = ++presentId;
        VkPresentIdKHR ids = {VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
        ids.swapchainCount = 1;
        ids.pPresentIds = &id;
        if (presentWait)
            info.pNext = &ids;
        // Frame Pacing below the refresh (#5588, VK_EXT_present_timing): a paced swap whose frame limit is the
        // refresh over a whole number (30 at 60 Hz, 60 at 120) is shown that many refreshes after the frame before
        // (NEAREST: on the refresh nearest that time), so its frames land evenly on the display's own clock rather
        // than the CPU timer's: every 2nd refresh at 30 on 60 Hz, and on 59.94 Hz too (at 29.97 fps). Within 2% is
        // near enough (a display's refresh is a little off 60 Hz, or not quite known: Xwayland's is RandR's). The
        // refresh is the swapchain's (vkGetSwapchainTimingPropertiesEXT). A limit that isn't a whole number of
        // refreshes (25 or 45 at 60 Hz) can't be even on the display; it's paced as before, with the timer keeping
        // the limit, as is a swap with no refresh known or a variable one the driver reports (VRR)
        int limit = PortRendererSwapLimit();
#if defined(VK_EXT_present_timing)
        VkPresentTimingInfoEXT timing = {VK_STRUCTURE_TYPE_PRESENT_TIMING_INFO_EXT};
        VkPresentTimingsInfoEXT timings = {VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT};
        if (PortRendererSwapPaced() && swapTimed && limit > 0)
        {
            VkSwapchainTimingPropertiesEXT properties = {VK_STRUCTURE_TYPE_SWAPCHAIN_TIMING_PROPERTIES_EXT};
            uint64_t counter;
            if (getSwapchainTiming(device, swapchain, &properties, &counter) == VK_SUCCESS &&
                properties.refreshInterval != UINT64_MAX)
                refresh = properties.refreshDuration;
            double ratio = refresh ? 1e9 / limit / (double)refresh : 0;
            slots = (unsigned)floor(ratio + 0.5);
            if (slots < 2 || fabs(ratio - slots) >= 0.02 * ratio)
                slots = 0;
        }
        if (slots > 0)
        {
            timing.flags = VK_PRESENT_TIMING_INFO_PRESENT_AT_RELATIVE_TIME_BIT_EXT |
                           VK_PRESENT_TIMING_INFO_PRESENT_AT_NEAREST_REFRESH_CYCLE_BIT_EXT;
            timing.targetTime = timedTarget = slots * refresh;
            timing.timeDomainId = presentTimingDomain;
            timing.targetTimeDomainPresentStage = presentTimingStage;
            timings.swapchainCount = 1;
            timings.pTimingInfos = &timing;
            ids.pNext = &timings;
            if (timedStart)
            {
                timedWork[timedWorkIndex++ % 16] = RQ_Nanoseconds() - timedStart;
                timedStart = 0;
            }
        }
        else
            timedStart = 0;
#endif
        PortWaitNote("the present (vkQueuePresentKHR)");
        VkResult presented = vkQueuePresentKHR(queue, &info);
        PortWaitNote(NULL);
        if (presented == VK_SUBOPTIMAL_KHR || presented == VK_ERROR_OUT_OF_DATE_KHR)
            swapStale = true;
        else
            Check(presented, "vkQueuePresentKHR");
        // Frame Pacing (#5588): a paced swap (FIFO or FIFO_RELAXED, the setting on) waits here until this frame is on
        // screen, so the main thread's next frame (PortRendererWaitForPresent) starts as it's shown, with no frames
        // queued ahead of the display: PC's own flip waited for the refresh (D3DPRESENT_INTERVAL_ONE) with D3D9's
        // queue of frames ahead of it. A wait gives up after 100 ms; three in a row (a window system that never says)
        // turn the pacing off until the next swapchain. A wait that fails (Mesa's software path on Xvfb answers
        // VK_ERROR_DEVICE_LOST, with the device itself fine) turns it off for good: the device's real faults are
        // still the submits' and presents' to report
        // At lag 1 (PortRendererSwapLag: the glue's, for a machine whose frames miss their refresh at lag 0) it waits
        // for this swapchain's present before this one instead, which stays queued while the next frame is drawn; a
        // timed present (above) keeps lag 0, its next frame's start being counted from this one's showing
        uint64_t waitId = id;
        if (PortRendererSwapLag() > 0 && slots == 0 && swapchainLastId != 0)
            waitId = swapchainLastId;
        if (PortRendererSwapPaced() && presentWait && (presented == VK_SUCCESS || presented == VK_SUBOPTIMAL_KHR))
        {
            PortWaitNote("the frame on screen (vkWaitForPresentKHR)");
            VkResult waited = waitForPresent(device, swapchain, waitId, 100000000ull);
            PortWaitNote(NULL);
            seen = waited == VK_SUCCESS || waited == VK_SUBOPTIMAL_KHR;
            seenAt = RQ_Nanoseconds();
            if (waited == VK_SUBOPTIMAL_KHR || waited == VK_ERROR_OUT_OF_DATE_KHR)
                swapStale = true;
            // the first frame seen on screen with a frame limit: the swapchain is made again, for target times
            if (seen && !presentsSeen)
            {
                presentsSeen = true;
                if (presentTiming && limit > 0)
                    swapStale = true;
            }
            if (seen)
                presentWaitTimeouts = 0;
            else if (waited == VK_TIMEOUT && ++presentWaitTimeouts == 3)
            {
                PortRendererSetPresentWait(false);
                fprintf(stderr, "renderer: Vulkan: no present wait came back in 100 ms, three in a row: frame pacing off "
                                "until the next swapchain\n");
            }
            else if (waited != VK_TIMEOUT && waited != VK_ERROR_OUT_OF_DATE_KHR)
            {
                presentWait = false;
                PortRendererSetPresentWait(false);
                fprintf(stderr, "renderer: Vulkan: vkWaitForPresentKHR failed (%s, %d): frame pacing off\n",
                        ResultName(waited), (int)waited);
            }
        }
    }
    // every paced swap answers the main thread's wait, presented or not (a minimised window, a swapchain made again).
    // A timed one's frame on screen lets the next frame start as late as it can and still make its slot (Frame Pacing
    // below the refresh, above): the slot's time, less half a refresh and the slowest of the last 16 frames' work
    bool timedShown = seen && timedTarget != 0;
    if (timedShown)
    {
        unsigned long long work = 0;
        for (unsigned i = 0; i < 16; i++)
            work = std::max(work, timedWork[i]);
        long long start = (long long)(seenAt + slots * refresh - refresh / 2 - work);
        long long wait = start - (long long)RQ_Nanoseconds();
        if (wait >= 1000000)
        {
            PortWaitNote("the next frame's slot (Frame Pacing)");
            OS_ThreadSleep((int)(wait / 1000));
            PortWaitNote(NULL);
        }
        timedStart = RQ_Nanoseconds();
    }
    if (present)
        swapchainLastId = presentId;
    if (PortRendererSwapPaced())
        PortRendererPresentShown(seen, timedShown, seenAt);
    if (shotBuffer.buffer)
    {
        // the window's image (its first row the top one, BGRA or RGBA) as the screenshot writer's RGBA, bottom row first
        Check(vkWaitForFences(device, 1, &frame.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        unsigned width = swapExtent.width, height = swapExtent.height;
        std::vector<unsigned char> pixels((size_t)width * height * 4);
        bool bgra = swapFormat == VK_FORMAT_B8G8R8A8_UNORM || swapFormat == VK_FORMAT_B8G8R8A8_SRGB;
        for (unsigned y = 0; y < height; y++)
        {
            const unsigned char *src = (const unsigned char *)shotBuffer.mapped + (size_t)(height - 1 - y) * width * 4;
            unsigned char *dst = Data(pixels) + (size_t)y * width * 4;
            for (unsigned x = 0; x < width; x++, src += 4, dst += 4)
            {
                dst[0] = src[bgra ? 2 : 0];
                dst[1] = src[1];
                dst[2] = src[bgra ? 0 : 2];
                dst[3] = 255;
            }
        }
        PortRendererWriteScreenshot(windowShot, shotFrame, "window", width, height, Data(pixels));
        FreeBufferNow(shotBuffer);
    }
    frameIndex = (frameIndex + 1) % FRAMES;
    // a new video mode's back buffer, or antialiasing's count, or Smooth Gradients' targets (#5614), from the next
    // frame on (rwmbr_gl.cpp's SizeBackBuffer after its swap)
    TakeSmoothGradients();
    if (backColor.width != OS_ScreenGetWidth() || backColor.height != OS_ScreenGetHeight() ||
        backSamples != WantedSamples() || backColor.format != ColourFormat())
        MakeBackBuffer();
}

}  // namespace

VkCommandBuffer Cmd()
{
    if (!recording)
        BeginFrame();
    return frames[frameIndex].cmd;
}

void EndRendering()
{
    if (rendering)
    {
        vkCmdEndRendering(frames[frameIndex].cmd);
        rendering = false;
    }
}

void Barrier(VkPipelineStageFlags srcStages, VkAccessFlags srcAccess, VkPipelineStageFlags dstStages,
             VkAccessFlags dstAccess)
{
    VkMemoryBarrier barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask = srcAccess;
    barrier.dstAccessMask = dstAccess;
    vkCmdPipelineBarrier(Cmd(), srcStages, dstStages, 0, 1, &barrier, 0, NULL, 0, NULL);
}

void Transition(VKImage &image, VkImageLayout layout, VkCommandBuffer cmd)
{
    VkPipelineStageFlags srcStages, dstStages;
    VkAccessFlags srcWrites, srcReads, dstWrites, dstReads;
    LayoutScope(image.layout, srcStages, srcWrites, srcReads);
    LayoutScope(layout, dstStages, dstWrites, dstReads);
    if (!cmd)
    {
        cmd = Cmd();
        image.recorded = vkFrameSerial;
    }
    VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = srcWrites;
    barrier.dstAccessMask = dstWrites | dstReads;
    barrier.oldLayout = image.layout;
    barrier.newLayout = layout;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image.image;
    barrier.subresourceRange.aspectMask = image.aspect;
    barrier.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
    barrier.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cmd, srcStages, dstStages, 0, 0, NULL, 0, NULL, 1, &barrier);
    image.layout = layout;
    image.drawnTo = false;
    image.sampled = false;
}

VkCommandBuffer UploadCmd()
{
    Cmd();
    Frame &frame = frames[frameIndex];
    if (!frame.uploading)
    {
        Check(vkResetCommandBuffer(frame.upload, 0), "vkResetCommandBuffer (uploads)");
        VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        Check(vkBeginCommandBuffer(frame.upload, &begin), "vkBeginCommandBuffer (uploads)");
        frame.uploading = true;
        uploadBatch++;
    }
    return frame.upload;
}

bool UploadImage(VKImage &image, VkBuffer buffer, const VkBufferImageCopy &copy)
{
    if (image.recorded == vkFrameSerial)
        return false;
    VkCommandBuffer cmd = UploadCmd();
    if (image.uploaded != uploadBatch)
    {
        // into TRANSFER_DST_OPTIMAL for this batch's copies, from the layout the commands submitted so far left it in
        Transition(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, cmd);
        frames[frameIndex].uploadImages.push_back(image.image);
        image.uploaded = uploadBatch;
    }
    vkCmdCopyBufferToImage(cmd, buffer, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    // as it is once the batch has ended (CommandBuffers), when the frame's commands run
    image.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return true;
}

void BeginRendering()
{
    VkCommandBuffer cmd = Cmd();
    if (rendering)
        return;
    VKImage *color = TargetColor(currentTarget);
    VKImage *depth = TargetDepth(currentTarget);
    if (!currentTarget && backSamples > VK_SAMPLE_COUNT_1_BIT)
    {
        // the multisampled back buffer: its resolve (backColor) is made when it's read (ResolveBack)
        color = &backMultisampled;
        backUnresolved = true;
    }
    if (color->sampled)
    {
        // drawn to after it was sampled: the draws wait for those reads
        Barrier(VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0);
        color->sampled = false;
    }
    color->recorded = vkFrameSerial;
    if (depth)
        depth->recorded = vkFrameSerial;
    VkRenderingAttachmentInfo colorAttachment = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    colorAttachment.imageView = color->attachmentView ? color->attachmentView : color->view;
    colorAttachment.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingAttachmentInfo depthAttachment = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (depth)
    {
        depthAttachment.imageView = depth->view;
        depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingInfo info = {VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea.extent.width = color->width;
    info.renderArea.extent.height = color->height;
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &colorAttachment;
    info.pDepthAttachment = depth ? &depthAttachment : NULL;
    info.pStencilAttachment = depth ? &depthAttachment : NULL;
    vkCmdBeginRendering(cmd, &info);
    rendering = true;
    color->drawnTo = true;
}

VKSlice Allocate(VkDeviceSize size, VkDeviceSize alignment)
{
    Cmd();
    Frame &frame = frames[frameIndex];
    while (true)
    {
        if (frame.chunk < frame.chunks.size())
        {
            VKBuffer &chunk = frame.chunks[frame.chunk];
            VkDeviceSize offset = (frame.used + alignment - 1) / alignment * alignment;
            if (offset + size <= chunk.size)
            {
                frame.used = offset + size;
                VKSlice slice = {chunk.buffer, offset, (char *)chunk.mapped + offset};
                return slice;
            }
            frame.chunk++;
            frame.used = 0;
            continue;
        }
        VKBuffer chunk;
        if (!CreateBuffer(chunk, size > CHUNK_SIZE ? size : CHUNK_SIZE,
                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                              VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
            abort();
        frame.chunks.push_back(chunk);
        frame.chunk = frame.chunks.size() - 1;
        frame.used = 0;
    }
}

// Between a frame's submission and the next frame's first command (frameIndex already the next frame's: Present's
// MakeBackBuffer after a mode change, a texture or buffer the game deletes after the swap), what's destroyed may be in
// the frame just submitted, which is still on the GPU. Its delete waits for that frame's fence, not for the next
// frame's slot, whose BeginFrame runs its deletes after the fence of the frame before (#4719: the validation layer's
// "in use by VkCommandBuffer" on vkDestroyImageView and vkDestroyBuffer; the HD 630's VK_ERROR_DEVICE_LOST after the
// first mode change)
void DeferRun(DeferredBase *deferred)
{
    frames[recording ? frameIndex : (frameIndex + FRAMES - 1) % FRAMES].deletes.push_back(deferred);
}

void SubmitAndWait()
{
    if (!recording)
        return;
    Frame &frame = frames[frameIndex];
    EndRendering();
    Check(vkEndCommandBuffer(frame.cmd), "vkEndCommandBuffer");
    VkCommandBuffer cmds[2];
    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = CommandBuffers(frame, cmds);
    submit.pCommandBuffers = cmds;
    Check(vkQueueSubmit(queue, 1, &submit, frame.fence), "vkQueueSubmit");
    Check(vkWaitForFences(device, 1, &frame.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    Check(vkResetFences(device, 1, &frame.fence), "vkResetFences");
    RunDeletes(frame);
    BeginCommandBuffer(frame);
}

bool CreateBuffer(VKBuffer &buffer, VkDeviceSize size, VkBufferUsageFlags usage, MemoryUse use)
{
    VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &info, NULL, &buffer.buffer) != VK_SUCCESS)
        return false;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, buffer.buffer, &requirements);
    if (!AllocateMemory(requirements, use, true, buffer.memory))
    {
        vkDestroyBuffer(device, buffer.buffer, NULL);
        buffer = VKBuffer();
        return false;
    }
    Check(vkBindBufferMemory(device, buffer.buffer, buffer.memory.memory, buffer.memory.offset), "vkBindBufferMemory");
    buffer.mapped = buffer.memory.mapped;
    buffer.size = size;
    return true;
}

bool CreateStaticBuffer(VKBuffer &buffer, const void *data, VkDeviceSize size, VkBufferUsageFlags usage)
{
    if (sharedBuffers)
    {
        if (!CreateBuffer(buffer, size, usage, MEMORY_SHARED))
            return false;
        memcpy(buffer.mapped, data, size);
        return true;
    }
    if (!CreateBuffer(buffer, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MEMORY_DEVICE))
        return false;
    VKSlice slice = Allocate(size, 16);
    memcpy(slice.mapped, data, size);
    VkBufferCopy copy = {slice.offset, 0, size};
    vkCmdCopyBuffer(UploadCmd(), slice.buffer, buffer.buffer, 1, &copy);
    return true;
}

void DestroyBuffer(VKBuffer &buffer)
{
    VkBuffer handle = buffer.buffer;
    VKAllocation memory = buffer.memory;
    if (handle)
        Defer([handle, memory]() mutable {
            vkDestroyBuffer(device, handle, NULL);
            FreeMemory(memory);
        });
    buffer = VKBuffer();
}

void FreeBufferNow(VKBuffer &buffer)
{
    if (buffer.buffer)
        vkDestroyBuffer(device, buffer.buffer, NULL);
    FreeMemory(buffer.memory);
    buffer = VKBuffer();
}

bool CreateImage(VKImage &image, unsigned width, unsigned height, unsigned mips, VkFormat format,
                 VkImageUsageFlags usage, VkImageAspectFlags aspect, const VkComponentMapping *swizzle,
                 VkSampleCountFlagBits samples)
{
    VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent.width = width;
    info.extent.height = height;
    info.extent.depth = 1;
    info.mipLevels = mips;
    info.arrayLayers = 1;
    info.samples = samples;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    Check(vkCreateImage(device, &info, NULL, &image.image), "vkCreateImage");
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, image.image, &requirements);
    if (!AllocateMemory(requirements, MEMORY_DEVICE, false, image.memory))
    {
        fprintf(stderr, "renderer: Vulkan: no memory for a %ux%u image\n", width, height);
        abort();
    }
    Check(vkBindImageMemory(device, image.image, image.memory.memory, image.memory.offset), "vkBindImageMemory");
    VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image = image.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    if (swizzle)
        view.components = *swizzle;
    view.subresourceRange.aspectMask = aspect;  // a depth and stencil attachment's view has both
    view.subresourceRange.levelCount = mips;
    view.subresourceRange.layerCount = 1;
    Check(vkCreateImageView(device, &view, NULL, &image.view), "vkCreateImageView");
    // an attachment's view must have the identity swizzle (VUID-VkRenderingInfo-colorAttachmentCount-09479): a render
    // target sampled through a swizzle (the 565 target's alpha of 1) is drawn to through a second view without it
    image.attachmentView = VK_NULL_HANDLE;
    if (swizzle && (usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) &&
        (swizzle->r != VK_COMPONENT_SWIZZLE_IDENTITY || swizzle->g != VK_COMPONENT_SWIZZLE_IDENTITY ||
         swizzle->b != VK_COMPONENT_SWIZZLE_IDENTITY || swizzle->a != VK_COMPONENT_SWIZZLE_IDENTITY))
    {
        view.components = VkComponentMapping();
        Check(vkCreateImageView(device, &view, NULL, &image.attachmentView), "vkCreateImageView");
    }
    image.format = format;
    image.aspect = aspect;
    image.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    image.width = width;
    image.height = height;
    image.mips = mips;
    image.drawnTo = false;
    image.sampled = false;
    image.recorded = image.uploaded = 0;
    return true;
}

void DestroyImage(VKImage &image)
{
    VkImage handle = image.image;
    VkImageView view = image.view;
    VkImageView attachmentView = image.attachmentView;
    VKAllocation memory = image.memory;
    if (handle)
        Defer([handle, view, attachmentView, memory]() mutable {
            vkDestroyImageView(device, view, NULL);
            if (attachmentView)
                vkDestroyImageView(device, attachmentView, NULL);
            vkDestroyImage(device, handle, NULL);
            FreeMemory(memory);
        });
    image = VKImage();
}

// A shader's SPIR-V (#4724, #5663): from the precompiled table, which tools/vkspirv.py compiles at build time for every
// shader flag set the renderer can ask for (its reachable(), #4728, and the sets port/windows/renderer/vulkan-shaders.txt
// adds), so that neither the Windows exes nor the Linux builds need shaderc to run. On Linux a source the table lacks
// (a flag set outside those, or a source changed without the table: a build from a changed tree) comes from the cache
// on disk or is compiled by shaderc, loaded at run time if the system has it, never linked: its library is
// libshaderc_shared.so.1 upstream and on Fedora, Arch and openSUSE, libshaderc.so.1 on Debian and Ubuntu, and a
// binary linked against one of the two names didn't start where only the other is (#5663)

// The modules' stream, unpacked from spirvPacked at the first lookup (RQVKGLSL.h's tokens)
const uint32_t *SPIRVStream()
{
    static std::vector<uint32_t> stream;
    if (stream.empty())
    {
        stream.reserve(spirvStreamWords);
        for (unsigned at = 0; at < spirvPackedWords;)
        {
            uint32_t token = spirvPacked[at++];
            uint32_t count = token >> 1;
            if (token & 1)
            {
                size_t from = stream.size() - spirvPacked[at++];
                for (uint32_t i = 0; i < count; i++)
                    stream.push_back(stream[from + i]);
            }
            else
            {
                stream.insert(stream.end(), spirvPacked + at, spirvPacked + at + count);
                at += count;
            }
        }
        if (stream.size() != spirvStreamWords)
            fprintf(stderr, "renderer: Vulkan: the precompiled SPIR-V unpacks to %u words, not %u\n",
                    (unsigned)stream.size(), spirvStreamWords);
    }
    return Data(stream);
}

// the table's module of the key, or NULL when the table hasn't it
VkShaderModule TableModule(uint64_t key)
{
    unsigned low = 0, high = spirvTableSize;
    while (low < high)
    {
        unsigned middle = (low + high) / 2;
        if (spirvTable[middle].key < key)
            low = middle + 1;
        else
            high = middle;
    }
    if (low >= spirvTableSize || spirvTable[low].key != key ||
        spirvTable[low].offset + spirvTable[low].words > spirvStreamWords)
        return VK_NULL_HANDLE;
    VkShaderModuleCreateInfo info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = spirvTable[low].words * 4;
    info.pCode = SPIRVStream() + spirvTable[low].offset;
    VkShaderModule module = VK_NULL_HANDLE;
    Check(vkCreateShaderModule(device, &info, NULL, &module), "vkCreateShaderModule");
    stats.tableLoads++;
    return module;
}

#if defined(GTASA_VULKAN_SHADERC_RUNTIME)
// shaderc's C API (shaderc/shaderc.h), the part used here, as its library exports it: opaque handles, and its enums'
// values (shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3, shaderc_vertex_shader and
// shaderc_fragment_shader, shaderc_compilation_status_success), which shaderc keeps across its versions
struct ShadercApi
{
    void *(*compiler_initialize)();
    void *(*compile_options_initialize)();
    void (*compile_options_set_target_env)(void *options, int target, uint32_t version);
    void (*compile_options_release)(void *options);
    void *(*compile_into_spv)(const void *compiler, const char *source, size_t size, int kind, const char *name,
                              const char *entry, const void *options);
    int (*result_get_compilation_status)(const void *result);
    const char *(*result_get_error_message)(const void *result);
    size_t (*result_get_length)(const void *result);
    const char *(*result_get_bytes)(const void *result);
    void (*result_release)(void *result);
};
const int SHADERC_TARGET_ENV_VULKAN = 0;
const uint32_t SHADERC_ENV_VERSION_VULKAN_1_3 = (1u << 22) | (3u << 12);
const int SHADERC_VERTEX_SHADER = 0, SHADERC_FRAGMENT_SHADER = 1;
const int SHADERC_COMPILATION_STATUS_SUCCESS = 0;

ShadercApi shaderc;
void *compiler;

// shaderc and its compiler, loaded at the first source that needs it (once: whether it's there is said in the log
// either way)
bool LoadShaderc()
{
    static int loaded = -1;
    if (loaded >= 0)
        return loaded != 0;
    loaded = 0;
    static const char *const names[] = {"libshaderc_shared.so.1", "libshaderc.so.1"};
    void *library = NULL;
    const char *name = NULL;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && !library; i++)
        if ((library = dlopen(names[i], RTLD_NOW | RTLD_LOCAL)) != NULL)
            name = names[i];
    if (!library)
    {
        fprintf(stderr, "renderer: Vulkan: no shaderc (libshaderc_shared.so.1 or libshaderc.so.1) for a shader the "
                        "precompiled SPIR-V lacks\n");
        return false;
    }
    struct Symbol
    {
        const char *name;
        void **to;
    };
    const Symbol symbols[] = {
        {"shaderc_compiler_initialize", (void **)&shaderc.compiler_initialize},
        {"shaderc_compile_options_initialize", (void **)&shaderc.compile_options_initialize},
        {"shaderc_compile_options_set_target_env", (void **)&shaderc.compile_options_set_target_env},
        {"shaderc_compile_options_release", (void **)&shaderc.compile_options_release},
        {"shaderc_compile_into_spv", (void **)&shaderc.compile_into_spv},
        {"shaderc_result_get_compilation_status", (void **)&shaderc.result_get_compilation_status},
        {"shaderc_result_get_error_message", (void **)&shaderc.result_get_error_message},
        {"shaderc_result_get_length", (void **)&shaderc.result_get_length},
        {"shaderc_result_get_bytes", (void **)&shaderc.result_get_bytes},
        {"shaderc_result_release", (void **)&shaderc.result_release},
    };
    for (size_t i = 0; i < sizeof(symbols) / sizeof(symbols[0]); i++)
    {
        if (!(*symbols[i].to = dlsym(library, symbols[i].name)))
        {
            fprintf(stderr, "renderer: Vulkan: %s has no %s: no shader compiles\n", name, symbols[i].name);
            dlclose(library);
            return false;
        }
    }
    if (!(compiler = shaderc.compiler_initialize()))
    {
        fprintf(stderr, "renderer: Vulkan: %s's compiler doesn't start\n", name);
        dlclose(library);
        return false;
    }
    fprintf(stderr, "renderer: Vulkan: shaderc (%s) for the shaders the precompiled SPIR-V lacks\n", name);
    loaded = 1;
    return true;
}

// a module of the source's SPIR-V from the cache on disk, else compiled by shaderc (and put in the cache), else NULL.
// shaderc's first compile in a process takes 70 ms more than the others (glslang builds its built-in symbol tables):
// with the table, no start that hasn't changed the shaders pays it
VkShaderModule CompiledModule(const std::string &source, bool vertex, const char *name, uint64_t key)
{
    std::vector<uint32_t> cached;
    if (CacheLoadSPIRV(key, cached))
    {
        VkShaderModuleCreateInfo info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = cached.size() * 4;
        info.pCode = Data(cached);
        VkShaderModule module = VK_NULL_HANDLE;
        if (vkCreateShaderModule(device, &info, NULL, &module) == VK_SUCCESS)
        {
            stats.spirvLoads++;
            return module;
        }
    }
    if (!LoadShaderc())
        return VK_NULL_HANDLE;
    unsigned long long start = RQ_Nanoseconds();
    void *options = shaderc.compile_options_initialize();
    shaderc.compile_options_set_target_env(options, SHADERC_TARGET_ENV_VULKAN, SHADERC_ENV_VERSION_VULKAN_1_3);
    void *result = shaderc.compile_into_spv(compiler, source.c_str(), source.size(),
                                            vertex ? SHADERC_VERTEX_SHADER : SHADERC_FRAGMENT_SHADER, name, "main",
                                            options);
    shaderc.compile_options_release(options);
    VkShaderModule module = VK_NULL_HANDLE;
    if (shaderc.result_get_compilation_status(result) != SHADERC_COMPILATION_STATUS_SUCCESS)
    {
        fprintf(stderr, "renderer: Vulkan: %s doesn't compile: %s\n%s\n", name, shaderc.result_get_error_message(result),
                source.c_str());
    }
    else
    {
        VkShaderModuleCreateInfo info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = shaderc.result_get_length(result);
        info.pCode = (const uint32_t *)shaderc.result_get_bytes(result);
        Check(vkCreateShaderModule(device, &info, NULL, &module), "vkCreateShaderModule");
        CacheStoreSPIRV(key, info.pCode, info.codeSize);
    }
    shaderc.result_release(result);
    stats.compiles++;
    stats.compileNs += RQ_Nanoseconds() - start;
    return module;
}
#endif

// a module of the source's SPIR-V: the table's; on Linux else the cache's or shaderc's. A source none of them has gets
// no module, so its shader's draws are skipped; it's said on stderr ($GTASA_PORT_LOG) once for its flags, with the
// stage and key, and kept in the cache folder's vulkan/missing-shaders.txt, which tools/vkspirv.py --merge adds to the
// list
VkShaderModule CompileGLSL(const std::string &source, bool vertex, const char *name, unsigned flags)
{
    uint64_t key = SPIRVKey(source, vertex);
    if (VkShaderModule module = TableModule(key))
        return module;
#if defined(GTASA_VULKAN_SHADERC_RUNTIME)
    if (VkShaderModule module = CompiledModule(source, vertex, name, key))
        return module;
#endif
    static std::vector<unsigned> reported;
    if (std::find(reported.begin(), reported.end(), flags) == reported.end())
    {
        reported.push_back(flags);
        fprintf(stderr,
                "renderer: Vulkan: no precompiled SPIR-V for the %s of shader flags 0x%08x (key %08x%08x): its draws "
                "are skipped (tools/vkspirv.py's reachable() lacks the flags: add them to it, or to "
                "port/windows/renderer/vulkan-shaders.txt with tools/vkspirv.py --merge)\n",
                name, flags, (unsigned)(key >> 32), (unsigned)key);
        CacheNoteMissingShader(flags);
    }
    return VK_NULL_HANDLE;
}

VKImage *BackColor() { return &backColor; }
VkFormat ColourFormat() { return highPrecision ? VK_FORMAT_R16G16B16A16_UNORM : VK_FORMAT_R8G8B8A8_UNORM; }
VKImage *BackDepth() { return &backDepth; }
VkSampleCountFlagBits BackSamples() { return backSamples; }

void ResolveBack()
{
    if (!backUnresolved)
        return;
    backUnresolved = false;
    EndRendering();
    // the multisampled colour's drawing, and the reads of the last resolve (the swap's pass, copies), before it's
    // resolved again
    Barrier(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageResolve region = {};
    region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.srcSubresource.layerCount = 1;
    region.dstSubresource = region.srcSubresource;
    region.extent.width = backColor.width;
    region.extent.height = backColor.height;
    region.extent.depth = 1;
    vkCmdResolveImage(Cmd(), backMultisampled.image, VK_IMAGE_LAYOUT_GENERAL, backColor.image, VK_IMAGE_LAYOUT_GENERAL,
                      1, &region);
    backColor.recorded = backMultisampled.recorded = vkFrameSerial;
    backColor.sampled = false;
    // the resolve before it's read (sampled, copied) and the multisampled colour is drawn to again
    Barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
}

// $GTASA_PORT_VULKAN_TEST_MASK (#4745, tests): a comma-separated list of what the devices are taken not to have, to
// try the start on a driver that lacks it: device extension names (VK_KHR_push_descriptor ...), "dynamicRendering",
// "vulkan1.3" (the device's version taken as 1.2), "present" (no queue presents to the window), "devices" (none listed)
bool Masked(const char *name)
{
    const char *mask = getenv("GTASA_PORT_VULKAN_TEST_MASK");
    size_t length = strlen(name);
    while (mask && *mask)
    {
        const char *end = strchr(mask, ',');
        size_t size = end ? (size_t)(end - mask) : strlen(mask);
        if (size == length && strncmp(mask, name, length) == 0)
            return true;
        mask = end ? end + 1 : NULL;
    }
    return false;
}

bool HasDeviceExtension(VkPhysicalDevice candidate, const char *name)
{
    if (Masked(name))
        return false;
    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(candidate, NULL, &count, NULL) != VK_SUCCESS)
        return false;
    std::vector<VkExtensionProperties> extensions(count);
    if (count && vkEnumerateDeviceExtensionProperties(candidate, NULL, &count, Data(extensions)) < 0)
        return false;
    for (uint32_t i = 0; i < count; i++)
    {
        if (strcmp(extensions[i].extensionName, name) == 0)
            return true;
    }
    return false;
}

// what this build's architecture is called in the messages
const char *BuildBits() { return sizeof(void *) == 4 ? "32-bit" : "64-bit"; }

// Open's failure (#4745): what was made is destroyed and the reason kept
bool Fail(const char *format, ...) __attribute__((format(printf, 1, 2)));
bool Fail(const char *format, ...)
{
    char reason[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(reason, sizeof(reason), format, args);
    va_end(args);
    fprintf(stderr, "renderer: Vulkan can't start: %s\n", reason);
    if (device)
    {
        vkDeviceWaitIdle(device);
        DestroySwapchainViews();
        if (swapchain)
            vkDestroySwapchainKHR(device, swapchain, NULL);
        vkDestroyDevice(device, NULL);
    }
    if (surface)
        vkDestroySurfaceKHR(instance, surface, NULL);
    if (instance)
        vkDestroyInstance(instance, NULL);
    device = VK_NULL_HANDLE;
    swapchain = VK_NULL_HANDLE;
    surface = VK_NULL_HANDLE;
    instance = VK_NULL_HANDLE;
    physicalDevice = VK_NULL_HANDLE;
    swapImages.clear();
    opening = false;
    PortRendererFailed("%s", reason);
    return false;
}

// the device, the window's surface and swapchain, the frames, the back buffer and the swap's pass. Every step is
// checked: a failure says why and returns false, which the game reports (#4745)
bool Open()
{
    trace = getenv("GTASA_PORT_TRACE") != NULL;
    statsEnabled = getenv("GTASA_PORT_VULKAN_STATS") != NULL;
    opening = true;
    openFailure[0] = 0;
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    vkEnumerateInstanceVersion(&loaderVersion);
    if (loaderVersion < VK_API_VERSION_1_3)
        return Fail("the Vulkan loader (libvulkan) is %u.%u.%u; 1.3 is needed", VK_API_VERSION_MAJOR(loaderVersion),
                    VK_API_VERSION_MINOR(loaderVersion), VK_API_VERSION_PATCH(loaderVersion));
    unsigned numExtensions = 0;
    if (!PortWindowVulkanInstanceExtensions(&numExtensions, NULL))
        return Fail("the window has no Vulkan surface extensions (the window system's Vulkan support is missing)");
    std::vector<const char *> extensions(numExtensions);
    PortWindowVulkanInstanceExtensions(&numExtensions, Data(extensions));
    // Frame Pacing below the refresh (#5588): VK_KHR_get_surface_capabilities2, where the loader has it, to ask the
    // window's surface whether it takes VK_EXT_present_timing's target times
    {
        uint32_t count = 0;
        vkEnumerateInstanceExtensionProperties(NULL, &count, NULL);
        std::vector<VkExtensionProperties> available(count);
        if (count)
            vkEnumerateInstanceExtensionProperties(NULL, &count, Data(available));
        bool listed = false, offered = false;  // the window's list has it already; the loader has it
        for (size_t i = 0; i < extensions.size(); i++)
            listed |= strcmp(extensions[i], VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME) == 0;
        for (uint32_t i = 0; i < count; i++)
            offered |= strcmp(available[i].extensionName, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME) == 0;
        if (offered && !listed)
            extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
        surfaceCapabilities2 = offered || listed;
    }
    VkApplicationInfo application = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    application.pApplicationName = "gta_sa";
    application.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo instanceInfo = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.pApplicationInfo = &application;
    instanceInfo.enabledExtensionCount = (uint32_t)extensions.size();
    instanceInfo.ppEnabledExtensionNames = Data(extensions);
    VkResult result = vkCreateInstance(&instanceInfo, NULL, &instance);
    if (result != VK_SUCCESS)
    {
        instance = VK_NULL_HANDLE;
        if (result == VK_ERROR_INCOMPATIBLE_DRIVER)
            return Fail("no Vulkan driver for this %s build (VK_ERROR_INCOMPATIBLE_DRIVER: the loader found no ICD it "
                        "could load, or none of Vulkan 1.3)",
                        BuildBits());
        if (result == VK_ERROR_EXTENSION_NOT_PRESENT)
        {
            std::string names;
            for (unsigned i = 0; i < numExtensions; i++)
                names += std::string(i ? ", " : "") + extensions[i];
            return Fail("the Vulkan drivers lack the window's surface extensions (%s: VK_ERROR_EXTENSION_NOT_PRESENT)",
                        names.c_str());
        }
        return Fail("vkCreateInstance failed (%s, %d)", ResultName(result), (int)result);
    }
    if (!PortWindowCreateVulkanSurface(instance, &surface))
    {
        surface = VK_NULL_HANDLE;
        return Fail("no Vulkan surface on the window (SDL_Vulkan_CreateSurface: the window system and the driver don't "
                    "match)");
    }

    // the first device with Vulkan 1.3, a queue that draws and presents, VK_KHR_swapchain, VK_KHR_push_descriptor and
    // dynamic rendering (1.3's extended dynamic state needs nothing more); $GTASA_PORT_VULKAN_DEVICE picks another by
    // its number. Why each other one isn't taken, for the message
    uint32_t numDevices = 0;
    result = vkEnumeratePhysicalDevices(instance, &numDevices, NULL);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
        return Fail("vkEnumeratePhysicalDevices failed (%s, %d)", ResultName(result), (int)result);
    if (Masked("devices"))
        numDevices = 0;
    std::vector<VkPhysicalDevice> devices(numDevices);
    if (numDevices)
    {
        result = vkEnumeratePhysicalDevices(instance, &numDevices, Data(devices));
        if (result != VK_SUCCESS && result != VK_INCOMPLETE)
            return Fail("vkEnumeratePhysicalDevices failed (%s, %d)", ResultName(result), (int)result);
    }
    if (!numDevices)
        return Fail("the Vulkan loader lists no device (no driver of this %s build's architecture for the GPU)",
                    BuildBits());
    const char *wantedDevice = getenv("GTASA_PORT_VULKAN_DEVICE");
    std::string rejected;
    for (uint32_t i = 0; i < numDevices && !physicalDevice; i++)
    {
        if (wantedDevice && (uint32_t)atoi(wantedDevice) != i)
            continue;
        VkPhysicalDeviceProperties deviceProperties;
        vkGetPhysicalDeviceProperties(devices[i], &deviceProperties);
        uint32_t apiVersion = Masked("vulkan1.3") ? VK_API_VERSION_1_2 : deviceProperties.apiVersion;
        char why[256] = "";
        if (apiVersion < VK_API_VERSION_1_3)
            snprintf(why, sizeof(why), "Vulkan %u.%u, 1.3 needed", VK_API_VERSION_MAJOR(apiVersion),
                     VK_API_VERSION_MINOR(apiVersion));
        else if (!HasDeviceExtension(devices[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME))
            snprintf(why, sizeof(why), "no %s", VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        else if (!HasDeviceExtension(devices[i], VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME))
            snprintf(why, sizeof(why), "no %s", VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
        else
        {
            VkPhysicalDeviceVulkan13Features supported13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceFeatures2 supported = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            supported.pNext = &supported13;
            vkGetPhysicalDeviceFeatures2(devices[i], &supported);
            if (!supported13.dynamicRendering || Masked("dynamicRendering"))
                snprintf(why, sizeof(why), "no dynamic rendering");
        }
        if (!why[0])
        {
            uint32_t numFamilies = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &numFamilies, NULL);
            std::vector<VkQueueFamilyProperties> families(numFamilies);
            vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &numFamilies, Data(families));
            for (uint32_t f = 0; f < numFamilies && !physicalDevice; f++)
            {
                VkBool32 presents = VK_FALSE;
                if (vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], f, surface, &presents) != VK_SUCCESS ||
                    Masked("present"))
                    presents = VK_FALSE;
                if ((families[f].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presents)
                {
                    physicalDevice = devices[i];
                    queueFamily = f;
                    properties = deviceProperties;
                }
            }
            if (!physicalDevice)
                snprintf(why, sizeof(why), "no queue that draws and presents to the window");
        }
        if (why[0])
        {
            char line[512];
            snprintf(line, sizeof(line), "%s%s: %s", rejected.empty() ? "" : "; ", deviceProperties.deviceName, why);
            rejected += line;
        }
    }
    if (!physicalDevice)
        return Fail("no usable Vulkan device (%s)",
                    rejected.empty() ? "GTASA_PORT_VULKAN_DEVICE names no device" : rejected.c_str());
    vkGetPhysicalDeviceFeatures(physicalDevice, &features);
    float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = queueFamily;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;
    VkPhysicalDeviceFeatures enabled = {};
    enabled.samplerAnisotropy = features.samplerAnisotropy;
    enabled.textureCompressionBC = features.textureCompressionBC;
    VkPhysicalDeviceVulkan13Features features13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    features13.dynamicRendering = VK_TRUE;
    // the Windows exe's precompiled SPIR-V (tools/vkspirv.py, glslc --target-env=vulkan1.3) turns GLSL's discard into
    // OpDemoteToHelperInvocation, which needs this feature on; every Vulkan 1.3 device has it (#4719)
    features13.shaderDemoteToHelperInvocation = VK_TRUE;
    const char *deviceExtensions[8] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
    unsigned numDeviceExtensions = 2;
    // the window's own, when the device has it (the Windows exe's VK_EXT_full_screen_exclusive, #4766)
    const char *windowExtensionName = PortWindowVulkanDeviceExtension();
    windowExtension = windowExtensionName && HasDeviceExtension(physicalDevice, windowExtensionName);
    if (windowExtension)
        deviceExtensions[numDeviceExtensions++] = windowExtensionName;
    if (trace && windowExtensionName)
        fprintf(stderr, "renderer: Vulkan %s %s\n", windowExtensionName, windowExtension ? "enabled" : "not there");
    // Frame Pacing (#5588): VK_KHR_present_id and VK_KHR_present_wait, when the device has both with their features
    // (RADV, NVIDIA's and others; not lavapipe), for each present's wait until it's on screen. Without them the
    // setting does nothing and presents are as before
    VkPhysicalDevicePresentIdFeaturesKHR presentIdFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    VkPhysicalDevicePresentWaitFeaturesKHR presentWaitFeatures = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
    presentWait = false;
    if (HasDeviceExtension(physicalDevice, VK_KHR_PRESENT_ID_EXTENSION_NAME) &&
        HasDeviceExtension(physicalDevice, VK_KHR_PRESENT_WAIT_EXTENSION_NAME))
    {
        presentWaitFeatures.pNext = &presentIdFeatures;
        VkPhysicalDeviceFeatures2 supported = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        supported.pNext = &presentWaitFeatures;
        vkGetPhysicalDeviceFeatures2(physicalDevice, &supported);
        presentWait = presentIdFeatures.presentId && presentWaitFeatures.presentWait;
    }
    if (presentWait)
    {
        deviceExtensions[numDeviceExtensions++] = VK_KHR_PRESENT_ID_EXTENSION_NAME;
        deviceExtensions[numDeviceExtensions++] = VK_KHR_PRESENT_WAIT_EXTENSION_NAME;
        presentIdFeatures.pNext = &features13;
    }
    if (trace)
        fprintf(stderr, "renderer: Vulkan VK_KHR_present_wait (frame pacing) %s\n", presentWait ? "enabled" : "not there");
    // Frame Pacing below the refresh (#5588): VK_EXT_present_timing (with the extensions it needs), with present_wait,
    // where the device has it with relative target times and the window's surface takes them, for presents scheduled
    // on the refresh. Its stage is the latest the surface reports (Xwayland's: the request taken off the queue)
    presentTiming = false;
#if defined(VK_EXT_present_timing)
    VkPhysicalDevicePresentTimingFeaturesEXT presentTimingFeatures = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_TIMING_FEATURES_EXT};
    if (presentWait && surfaceCapabilities2 &&
        HasDeviceExtension(physicalDevice, VK_EXT_PRESENT_TIMING_EXTENSION_NAME) &&
        HasDeviceExtension(physicalDevice, VK_KHR_PRESENT_ID_2_EXTENSION_NAME) &&
        HasDeviceExtension(physicalDevice, VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME))
    {
        VkPhysicalDeviceFeatures2 supported = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        supported.pNext = &presentTimingFeatures;
        vkGetPhysicalDeviceFeatures2(physicalDevice, &supported);
        VkPresentTimingSurfaceCapabilitiesEXT surfaceTiming = {
            VK_STRUCTURE_TYPE_PRESENT_TIMING_SURFACE_CAPABILITIES_EXT};
        VkSurfaceCapabilities2KHR capabilities = {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR};
        capabilities.pNext = &surfaceTiming;
        VkPhysicalDeviceSurfaceInfo2KHR surfaceInfo = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR};
        surfaceInfo.surface = surface;
        if (vkGetPhysicalDeviceSurfaceCapabilities2KHR(physicalDevice, &surfaceInfo, &capabilities) != VK_SUCCESS)
            surfaceTiming.presentTimingSupported = VK_FALSE;
        presentTiming = presentTimingFeatures.presentTiming && presentTimingFeatures.presentAtRelativeTime &&
                        surfaceTiming.presentTimingSupported && surfaceTiming.presentAtRelativeTimeSupported;
        presentTimingStage = 0;
        for (VkPresentStageFlagsEXT stage = VK_PRESENT_STAGE_IMAGE_FIRST_PIXEL_VISIBLE_BIT_EXT;
             stage && !presentTimingStage; stage >>= 1)
            presentTimingStage = surfaceTiming.presentStageQueries & stage;
    }
    if (presentTiming)
    {
        deviceExtensions[numDeviceExtensions++] = VK_EXT_PRESENT_TIMING_EXTENSION_NAME;
        deviceExtensions[numDeviceExtensions++] = VK_KHR_PRESENT_ID_2_EXTENSION_NAME;
        deviceExtensions[numDeviceExtensions++] = VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME;
        presentTimingFeatures = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_TIMING_FEATURES_EXT};
        presentTimingFeatures.presentTiming = VK_TRUE;
        presentTimingFeatures.presentAtRelativeTime = VK_TRUE;
        presentTimingFeatures.pNext = &features13;
        presentIdFeatures.pNext = &presentTimingFeatures;
    }
#endif
    if (trace && presentWait)
        fprintf(stderr, "renderer: Vulkan VK_EXT_present_timing (frame pacing below the refresh) %s\n",
                presentTiming ? "enabled" : "not there");
    VkDeviceCreateInfo deviceInfo = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.pNext = presentWait ? (void *)&presentWaitFeatures : (void *)&features13;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = numDeviceExtensions;
    deviceInfo.ppEnabledExtensionNames = deviceExtensions;
    deviceInfo.pEnabledFeatures = &enabled;
    result = vkCreateDevice(physicalDevice, &deviceInfo, NULL, &device);
    if (result != VK_SUCCESS)
    {
        device = VK_NULL_HANDLE;
        return Fail("the Vulkan device (%s) doesn't open with dynamic rendering and push descriptors (%s, %d)",
                    properties.deviceName, ResultName(result), (int)result);
    }
    vkGetDeviceQueue(device, queueFamily, 0, &queue);
    MemoryInit();
    CacheInit();
    // vertices and indices written in place where the device's memory is the host's (an integrated GPU, lavapipe),
    // else copied into device-local buffers
    sharedBuffers = (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ||
                     properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) &&
                    HasMemory(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                              VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (const char *staging = getenv("GTASA_PORT_VULKAN_STAGING"))
        sharedBuffers = atoi(staging) == 0;
    cmdPushDescriptorSet = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(device, "vkCmdPushDescriptorSetKHR");
    if (presentWait)
        waitForPresent = (PFN_vkWaitForPresentKHR)vkGetDeviceProcAddr(device, "vkWaitForPresentKHR");
    presentWait = presentWait && waitForPresent;
    PortRendererSetPresentWait(presentWait);
#if defined(VK_EXT_present_timing)
    if (presentTiming)
        getSwapchainTiming =
            (PFN_vkGetSwapchainTimingPropertiesEXT)vkGetDeviceProcAddr(device, "vkGetSwapchainTimingPropertiesEXT");
    presentTiming = presentTiming && presentWait && getSwapchainTiming;
#endif
    fprintf(stderr, "renderer: Vulkan %u.%u.%u, %s\n", VK_API_VERSION_MAJOR(properties.apiVersion),
            VK_API_VERSION_MINOR(properties.apiVersion), VK_API_VERSION_PATCH(properties.apiVersion),
            properties.deviceName);
    {
        // what it runs on, for the start-up diagnostics line: the device, its driver (Vulkan 1.2's driver properties)
        VkPhysicalDeviceDriverProperties driver = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceProperties2 properties2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        properties2.pNext = &driver;
        vkGetPhysicalDeviceProperties2(physicalDevice, &properties2);
        const char *types[] = {"other", "integrated GPU", "discrete GPU", "virtual GPU", "CPU (software)"};
        PortRendererSetDescription("Vulkan %u.%u.%u, %s (%s), driver %s %s, loader %u.%u.%u",
                                   VK_API_VERSION_MAJOR(properties.apiVersion),
                                   VK_API_VERSION_MINOR(properties.apiVersion),
                                   VK_API_VERSION_PATCH(properties.apiVersion), properties.deviceName,
                                   properties.deviceType <= VK_PHYSICAL_DEVICE_TYPE_CPU ? types[properties.deviceType]
                                                                                        : "?",
                                   driver.driverName[0] ? driver.driverName : "?", driver.driverInfo,
                                   VK_API_VERSION_MAJOR(loaderVersion), VK_API_VERSION_MINOR(loaderVersion),
                                   VK_API_VERSION_PATCH(loaderVersion));
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            fprintf(stderr, "renderer: Vulkan renders in software (%s): no GPU driver for this %s build was found, so "
                    "the game will be slow (docs/linux-port.md#troubleshooting)\n", properties.deviceName, BuildBits());
    }
    if (trace)
        fprintf(stderr, "renderer: Vulkan static buffers %s\n",
                sharedBuffers ? "written in place" : "device-local, copied by the upload commands");

    // PC's D3D9 device has a D24S8 depth buffer
    VkFormatProperties formatProperties;
    vkGetPhysicalDeviceFormatProperties(physicalDevice, VK_FORMAT_D24_UNORM_S8_UINT, &formatProperties);
    depthFormat = formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
                      ? VK_FORMAT_D24_UNORM_S8_UINT
                      : VK_FORMAT_D32_SFLOAT_S8_UINT;

    // the surface's format: 8-bit BGRA or RGBA, not sRGB (D3D9's back buffer has no sRGB conversion)
    uint32_t numFormats = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &numFormats, NULL);
    std::vector<VkSurfaceFormatKHR> formats(numFormats);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &numFormats, Data(formats));
    swapFormat = numFormats ? formats[0].format : VK_FORMAT_B8G8R8A8_UNORM;
    for (uint32_t i = 0; i < numFormats; i++)
    {
        if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM)
        {
            swapFormat = formats[i].format;
            break;
        }
    }

    // one set for every pipeline, pushed for each draw: the shader's uniforms, and three textures (rq/es2's units)
    VkDescriptorSetLayoutBinding bindings[4] = {};
    for (int i = 0; i < 4; i++)
    {
        bindings[i].binding = i;
        bindings[i].descriptorCount = 1;
        bindings[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        bindings[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo setInfo = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    setInfo.bindingCount = 4;
    setInfo.pBindings = bindings;
    Check(vkCreateDescriptorSetLayout(device, &setInfo, NULL, &setLayout), "vkCreateDescriptorSetLayout");
    VkPipelineLayoutCreateInfo layoutInfo = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &setLayout;
    Check(vkCreatePipelineLayout(device, &layoutInfo, NULL, &pipelineLayout), "vkCreatePipelineLayout");

    VkCommandPoolCreateInfo poolInfo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = queueFamily;
    Check(vkCreateCommandPool(device, &poolInfo, NULL, &commandPool), "vkCreateCommandPool");
    for (unsigned i = 0; i < FRAMES; i++)
    {
        VkCommandBufferAllocateInfo allocate = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = commandPool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        Check(vkAllocateCommandBuffers(device, &allocate, &frames[i].cmd), "vkAllocateCommandBuffers");
        Check(vkAllocateCommandBuffers(device, &allocate, &frames[i].upload), "vkAllocateCommandBuffers");
        frames[i].uploading = false;
        VkFenceCreateInfo fenceInfo = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        Check(vkCreateFence(device, &fenceInfo, NULL, &frames[i].fence), "vkCreateFence");
        VkSemaphoreCreateInfo semaphoreInfo = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        Check(vkCreateSemaphore(device, &semaphoreInfo, NULL, &frames[i].acquire), "vkCreateSemaphore");
        frames[i].chunk = 0;
        frames[i].used = 0;
        frames[i].submitted = false;
    }
    nearestSampler = MakeSampler(VK_FILTER_NEAREST);
    linearSampler = MakeSampler(VK_FILTER_LINEAR);
    if (openFailure[0])
        return Fail("%s", openFailure);
    swapVsync = PortRendererSwapVsync();
    swapMailbox = PortRendererSwapMailbox();
    // (none yet if the surface has no size: the first present makes it)
    MakeSwapchain();
    if (openFailure[0] || !MakePresentPipeline(presentPixel, "present.frag", presentPipeline))
        return Fail("%s", openFailure);
    CreateImage(gammaImage, 256, 1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    FindSampleCounts();
    FindHighPrecision();
    TakeSmoothGradients();
    MakeBackBuffer();
    TexturesInit();
    SubmitAndWait();
    if (openFailure[0])
        return Fail("%s", openFailure);
    opening = false;
    return true;
}

}  // namespace vk

// ---- the glue's backend functions (renderer_glue.h) ----

bool PortRendererCreateContext()
{
    if (vk::device)
        return true;
    return vk::Open();
}

void PortRendererMakeCurrent(bool current) {}
void PortRendererBindBackBuffer() {}
// the camera's copy into a texture is rqTextureFromBackBuffer's, on the GPU (RQVKTexture.cpp)
bool PortRendererCanBlit() { return true; }
void PortRendererBlitFromBackBuffer(int, int, int, int, int, int, int, int) {}

// ---- the device's commands (rq/es2/RQES2Misc.cpp's) ----

void RQ_Command_rqInit(char *&qData)
{
    // a desktop GPU's caps, as RQES2Misc.cpp's: 24-bit depth and stencil, RGBA8 targets, DXT as BC1-3 where the
    // device samples them (else RWMBR's DXTTextureSwizzler decompresses them, through rqTextureMip's RGBA)
    RQCaps[RQC_Depth24] = true;
    RQCaps[RQC_PackedDepthStencil] = true;
    RQCaps[RQC_DXT] = vk::features.textureCompressionBC != VK_FALSE;
    RQCaps[RQC_RenderRGBA8] = true;
    RQCaps[RQC_Aniso] = vk::features.samplerAnisotropy != VK_FALSE;
    RQCaps[RQC_VertexState] = false;
    // as many bones as RQES2Misc.cpp's at its most (128): 384 vectors in the uniforms' block
    RQMaxBones = 128;
}

void RQ_Command_rqShutdown(char *&qData)
{
    vkDeviceWaitIdle(vk::device);
    vk::WarmStop();  // before the save: the thread's pipelines are in the cache too
    vk::CacheSave(0, true);
}

const char *RQGetVendor() { return "Vulkan"; }
const char *RQGetRenderer() { return vk::properties.deviceName; }

// GL's glReadPixels on the selected target: its first row is the bottom one
void RQ_Command_rqReadPixels(char *&qData)
{
    unsigned int x = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int y = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int width = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int height = RQ_PopFromQueue<unsigned int>(qData);
    void *dst = RQ_PopFromQueue<void *>(qData);
    if (!vk::currentTarget)
        vk::ResolveBack();
    vk::ReadBack(*vk::TargetColor(vk::currentTarget), x, y, width, height, dst);
}

// defined in rq/RenderQueue.cpp: $GTASA_PORT_RATE's time in the swap
extern unsigned long long rqRateSwap;

void RQ_Command_rqSwapBuffers(char *&qData)
{
    unsigned long long start = RQ_Nanoseconds();
    vk::Present();
    rqRateSwap += RQ_Nanoseconds() - start;
}

void OS_ScreenSwapBuffers() { vk::Present(); }

void RQ_Command_rqDebugMarker(char *&qData) {}
