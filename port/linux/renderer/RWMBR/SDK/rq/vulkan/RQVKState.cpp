// PC: the Vulkan backend's render states (#4687), rq/es2/RQES2State.cpp's commands: GL's state kept as GL has it, and
// at each draw the pipeline for the shader, the vertex layout, the topology, the blend and the target's attachments
// (made once, then cached), with the rest (depth, stencil, culling, winding, depth bias, viewport, scissor) as
// Vulkan 1.3's dynamic state
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "RQVK.h"

// defined in rq/RenderQueue.cpp
unsigned long long RQ_Nanoseconds();

namespace {

// GL's state, as RQES2State.cpp sets it, from GL's defaults
struct GLState
{
    bool blend = false;
    VkBlendFactor src = VK_BLEND_FACTOR_ONE, dst = VK_BLEND_FACTOR_ZERO;
    VkBlendFactor srcAlpha = VK_BLEND_FACTOR_ONE, dstAlpha = VK_BLEND_FACTOR_ZERO;
    // rqColorWriteMask's channels: D3D9's bits are Vulkan's (red 1, green 2, blue 4, alpha 8)
    VkColorComponentFlags colorWriteMask = 0xf;
    bool depthTest = false, depthWrite = true;
    VkCompareOp depthOp = VK_COMPARE_OP_LESS;
    bool stencil = false;
    VkCompareOp stencilOp = VK_COMPARE_OP_ALWAYS;
    uint32_t stencilRef = 0, stencilMask = 0xffffffff, stencilWriteMask = 0xffffffff;
    VkStencilOp fail = VK_STENCIL_OP_KEEP, depthFail = VK_STENCIL_OP_KEEP, pass = VK_STENCIL_OP_KEEP;
    bool cullEnabled = false, cullDisabled = false;
    RQCullMode cullMode = RCM_None;
    RQWindingOrder winding = WO_CCW;
    bool depthBias = false;
    int viewport[4] = {0, 0, 640, 480};
    bool scissor = false;
    int scissorRect[4] = {0, 0, 0, 0};
};

GLState state;
bool dynamicDirty = true;
VkPipeline boundPipeline;
std::map<std::string, VkPipeline> pipelines;

VkBlendFactor FactorFromRQ(RQBlendFactor factor)
{
    switch (factor)
    {
    case RBF_Zero:
        return VK_BLEND_FACTOR_ZERO;
    case RBF_One:
        return VK_BLEND_FACTOR_ONE;
    case RBF_SrcColor:
        return VK_BLEND_FACTOR_SRC_COLOR;
    case RBF_InvSrcColor:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case RBF_SrcAlpha:
        return VK_BLEND_FACTOR_SRC_ALPHA;
    case RBF_InvSrcAlpha:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case RBF_DstAlpha:
        return VK_BLEND_FACTOR_DST_ALPHA;
    case RBF_InvDstAlpha:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case RBF_DstColor:
        return VK_BLEND_FACTOR_DST_COLOR;
    case RBF_InvDstColor:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    }
    return VK_BLEND_FACTOR_ZERO;
}

VkCompareOp CompareFromRQ(RQDepthFunc func)
{
    switch (func)
    {
    case RDF_Never:
        return VK_COMPARE_OP_NEVER;
    case RDF_Less:
        return VK_COMPARE_OP_LESS;
    case RDF_Equal:
        return VK_COMPARE_OP_EQUAL;
    case RDF_LEqual:
        return VK_COMPARE_OP_LESS_OR_EQUAL;
    case RDF_Greater:
        return VK_COMPARE_OP_GREATER;
    case RDF_NEqual:
        return VK_COMPARE_OP_NOT_EQUAL;
    case RDF_GEqual:
        return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case RDF_Always:
        return VK_COMPARE_OP_ALWAYS;
    }
    return VK_COMPARE_OP_ALWAYS;
}

VkStencilOp StencilOpFromRQ(RQStencilOp op)
{
    switch (op)
    {
    case RSO_Keep:
        return VK_STENCIL_OP_KEEP;
    case RSO_Zero:
        return VK_STENCIL_OP_ZERO;
    case RSO_Replace:
        return VK_STENCIL_OP_REPLACE;
    case RSO_IncrSat:
        return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case RSO_DecrSat:
        return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case RSO_Invert:
        return VK_STENCIL_OP_INVERT;
    case RSO_Incr:
        return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case RSO_Decr:
        return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    }
    return VK_STENCIL_OP_KEEP;
}

// what a pipeline is made of apart from its shader: its key's and MakePipeline's, so a pipeline can be made away from
// the draw (the warm-up's, below)
struct PipelineState
{
    VkPrimitiveTopology topology;
    bool hasDepth;
    VkSampleCountFlagBits samples;
    VkFormat colorFormat;  // the attachment's: Smooth Gradients' 16 bits (#5614) or PC's 8 (vk::ColourFormat)
    bool blend;
    VkBlendFactor src, dst, srcAlpha, dstAlpha;
    VkColorComponentFlags colorWriteMask;
    VkFormat formats[VAT_MAX];
    uint32_t strides[VAT_MAX];
};

// the pipelines' map's key: the shader's (its modules', RQVKShader.cpp's id), then the state
std::string PipelineKey(unsigned shaderId, const PipelineState &st)
{
    std::string key;
    key.reserve(64);
    key.append((const char *)&shaderId, sizeof(shaderId));
    key.append((const char *)&st.topology, sizeof(st.topology));
    key.push_back((char)st.hasDepth);
    key.push_back((char)st.samples);
    key.append((const char *)&st.colorFormat, sizeof(st.colorFormat));
    key.push_back((char)st.blend);
    if (st.blend)
    {
        key.push_back((char)st.src);
        key.push_back((char)st.dst);
        key.push_back((char)st.srcAlpha);
        key.push_back((char)st.dstAlpha);
    }
    key.push_back((char)st.colorWriteMask);
    for (int i = 0; i < VAT_MAX; i++)
    {
        key.append((const char *)&st.formats[i], sizeof(st.formats[i]));
        if (st.formats[i] != VK_FORMAT_UNDEFINED)
            key.append((const char *)&st.strides[i], sizeof(st.strides[i]));
    }
    return key;
}

// reads nothing of the render queue's thread's (the device's handles only), so the warm-up's thread makes them too
VkPipeline MakePipeline(VkShaderModule vertexModule, VkShaderModule pixelModule, unsigned shaderId,
                        const PipelineState &st)
{
    VkPrimitiveTopology topology = st.topology;
    const uint32_t *strides = st.strides;
    const VkFormat *formats = st.formats;
    bool hasDepth = st.hasDepth;
    VkSampleCountFlagBits samples = st.samples;
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = pixelModule;
    stages[1].pName = "main";
    // each attribute its own binding: the draw binds each at its buffer and offset (a disabled one the shader reads
    // at a constant, with no stride)
    VkVertexInputBindingDescription bindings[VAT_MAX];
    VkVertexInputAttributeDescription attributes[VAT_MAX];
    uint32_t count = 0;
    for (uint32_t i = 0; i < VAT_MAX; i++)
    {
        if (formats[i] == VK_FORMAT_UNDEFINED)
            continue;
        bindings[count].binding = i;
        bindings[count].stride = strides[i];
        bindings[count].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        attributes[count].location = i;
        attributes[count].binding = i;
        attributes[count].format = formats[i];
        attributes[count].offset = 0;
        count++;
    }
    VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    input.vertexBindingDescriptionCount = count;
    input.pVertexBindingDescriptions = bindings;
    input.vertexAttributeDescriptionCount = count;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = topology;
    VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = samples;
    VkPipelineDepthStencilStateCreateInfo depth = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState attachment = {};
    attachment.blendEnable = st.blend;
    attachment.srcColorBlendFactor = st.src;
    attachment.dstColorBlendFactor = st.dst;
    attachment.colorBlendOp = VK_BLEND_OP_ADD;
    attachment.srcAlphaBlendFactor = st.srcAlpha;
    attachment.dstAlphaBlendFactor = st.dstAlpha;
    attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    attachment.colorWriteMask = st.colorWriteMask;
    VkPipelineColorBlendStateCreateInfo blend = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    VkDynamicState dynamics[] = {VK_DYNAMIC_STATE_VIEWPORT,
                                 VK_DYNAMIC_STATE_SCISSOR,
                                 VK_DYNAMIC_STATE_DEPTH_BIAS,
                                 VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                 VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
                                 VK_DYNAMIC_STATE_STENCIL_REFERENCE,
                                 VK_DYNAMIC_STATE_CULL_MODE,
                                 VK_DYNAMIC_STATE_FRONT_FACE,
                                 VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                                 VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
                                 VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                                 VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
                                 VK_DYNAMIC_STATE_STENCIL_OP,
                                 VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE};
    VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = sizeof(dynamics) / sizeof(dynamics[0]);
    dynamic.pDynamicStates = dynamics;
    VkFormat colorFormat = st.colorFormat;
    VkPipelineRenderingCreateInfo rendering = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
    rendering.depthAttachmentFormat = hasDepth ? vk::depthFormat : VK_FORMAT_UNDEFINED;
    rendering.stencilAttachmentFormat = hasDepth ? vk::depthFormat : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo info = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = vk::pipelineLayout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(vk::device, vk::pipelineCache, 1, &info, NULL, &pipeline) != VK_SUCCESS)
    {
        fprintf(stderr, "renderer: Vulkan: a pipeline of shader %u doesn't build\n", shaderId);
        pipeline = VK_NULL_HANDLE;
    }
    return pipeline;
}

// ---- the pipelines made before play (#4427, pipeA) ----
//
// A pipeline was made at the first draw that needed it, on the render queue's thread: on a cold start (an empty
// VkPipelineCache: the first start, or one after a driver update) 3-9 ms each on RADV, in bunches where the game first
// meets a kind of scene, frames of 25-53 ms in play and 100 ms on its first frame. So each pipeline the draws make is
// noted in the cache folder's list (RQVKCache.cpp's CacheNotePipeline: its shader's flags and modules' SPIR-V keys and
// PipelineState, in words that don't change between starts), and when a shader is built (rqBuildShader, which the
// shader list's prebuild runs for every set as the renderer opens: gl2toes2/ImplShaderCache.cpp) the list's pipelines
// of that shader, and the compiled-in ones (RQVKPipelineDefaults.h, a play-through's), are made by a thread of their
// own. Vulkan lets any thread make pipelines, with the same pipeline cache (it's synchronised inside); the thread
// touches nothing else of the backend's. Its pipelines are taken into the map by the render queue's thread, at a draw
// whose pipeline isn't in it (a draw that comes before its pipeline is ready makes its own, as before: the second one
// made is destroyed unused) and when the cache is saved. A list entry whose shader is another sample count's back
// buffer is left out. $GTASA_PORT_VULKAN_CACHE=0 turns the list off with the caches.

struct WarmJob
{
    std::string key;
    VkShaderModule vertexModule, pixelModule;
    unsigned shaderId;
    PipelineState st;
};

// what the thread shares, made once and never destroyed: an exit() without the renderer's shutdown (the thread then
// still waits on the condition) runs the static destructors, and a condition variable destroyed under its waiter hangs
// the exit (seen: a run's exit(0) waited until it was killed)
struct WarmShared
{
    std::mutex mutex;
    std::condition_variable wake;
    std::vector<WarmJob> jobs;  // to make, last first
    std::vector<std::pair<std::string, VkPipeline> > made;  // made, for the map
    bool stop;
    unsigned count;  // made by the thread (the stats' line), and its time
    unsigned long long ns;
    WarmShared() : stop(false), count(0), ns(0) {}
};
WarmShared &warm = *new WarmShared;
std::thread *warmThread;
std::set<std::string> warmQueued;  // the render queue's thread's: the keys queued, never queued twice

void WarmThread()
{
    std::unique_lock<std::mutex> lock(warm.mutex);
    while (true)
    {
        while (!warm.stop && warm.jobs.empty())
            warm.wake.wait(lock);
        if (warm.stop)
            return;
        WarmJob job = warm.jobs.back();
        warm.jobs.pop_back();
        lock.unlock();
        unsigned long long start = RQ_Nanoseconds();
        VkPipeline pipeline = MakePipeline(job.vertexModule, job.pixelModule, job.shaderId, job.st);
        unsigned long long took = RQ_Nanoseconds() - start;
        lock.lock();
        warm.count++;
        warm.ns += took;
        if (pipeline)
            warm.made.push_back(std::make_pair(job.key, pipeline));
    }
}

// a pipeline list's entry: "flags vertex-key pixel-key topology depth samples blend src dst src-alpha dst-alpha mask",
// then each attribute's "format:stride"
struct PipelineEntry
{
    unsigned flags;
    unsigned long long vertexKey, pixelKey;
    PipelineState st;
};

// the vertex formats BindForDraw gives an attribute (RQVKBuffer.cpp's AttributeFormat, and a disabled one's constant)
bool VertexFormat(int format)
{
    static const VkFormat formats[] = {
        VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT,
        VK_FORMAT_R8_SSCALED, VK_FORMAT_R8G8_SSCALED, VK_FORMAT_R8G8B8_SSCALED, VK_FORMAT_R8G8B8A8_SSCALED,
        VK_FORMAT_R8_SNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8B8_SNORM, VK_FORMAT_R8G8B8A8_SNORM,
        VK_FORMAT_R8_USCALED, VK_FORMAT_R8G8_USCALED, VK_FORMAT_R8G8B8_USCALED, VK_FORMAT_R8G8B8A8_USCALED,
        VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R16_SSCALED, VK_FORMAT_R16G16_SSCALED, VK_FORMAT_R16G16B16_SSCALED, VK_FORMAT_R16G16B16A16_SSCALED,
        VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16B16_SNORM, VK_FORMAT_R16G16B16A16_SNORM,
        VK_FORMAT_R16_USCALED, VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16B16_USCALED, VK_FORMAT_R16G16B16A16_USCALED,
        VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16_UNORM, VK_FORMAT_R16G16B16A16_UNORM};
    for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++)
        if (format == (int)formats[i])
            return true;
    return false;
}

// a line of the list, with only the values EntryText can write (fuzzA, #4427: a damaged line's went into
// vkCreateGraphicsPipelines unchecked); false for anything else
bool ParseEntry(const char *line, PipelineEntry &entry)
{
    unsigned topology, depth, samples, blend, src, dst, srcAlpha, dstAlpha, mask;
    int used = 0;
    if (sscanf(line, "%8x %16llx %16llx %u %u %u %u %u %u %u %u %u%n", &entry.flags, &entry.vertexKey, &entry.pixelKey,
               &topology, &depth, &samples, &blend, &src, &dst, &srcAlpha, &dstAlpha, &mask, &used) != 12)
        return false;
    line += used;
    // RQVKBuffer.cpp's topologies; PC's Antialiasing's sample counts; FactorFromRQ's factors, ZERO to
    // ONE_MINUS_DST_ALPHA; rqColorWriteMask's four bits
    if (topology < VK_PRIMITIVE_TOPOLOGY_LINE_LIST || topology > VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN || depth > 1 ||
        blend > 1 || samples < VK_SAMPLE_COUNT_1_BIT || samples > VK_SAMPLE_COUNT_64_BIT || (samples & (samples - 1)) ||
        src > VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA || dst > VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA ||
        srcAlpha > VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA || dstAlpha > VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA || mask > 0xf)
        return false;
    entry.st.topology = (VkPrimitiveTopology)topology;
    entry.st.hasDepth = depth != 0;
    entry.st.samples = (VkSampleCountFlagBits)samples;
    entry.st.colorFormat = VK_FORMAT_R8G8B8A8_UNORM;  // not in the list: Warm makes it the targets' at the time
    entry.st.blend = blend != 0;
    entry.st.src = (VkBlendFactor)src;
    entry.st.dst = (VkBlendFactor)dst;
    entry.st.srcAlpha = (VkBlendFactor)srcAlpha;
    entry.st.dstAlpha = (VkBlendFactor)dstAlpha;
    entry.st.colorWriteMask = mask;
    for (int i = 0; i < VAT_MAX; i++)
    {
        int format;
        unsigned stride;
        if (sscanf(line, " %d:%u%n", &format, &stride, &used) != 2)
            return false;
        line += used;
        // an unused attribute's stride is 0; 2048 is every device's maxVertexInputBindingStride at least
        if (format == VK_FORMAT_UNDEFINED ? stride != 0 : !VertexFormat(format) || stride > 2048)
            return false;
        entry.st.formats[i] = (VkFormat)format;
        entry.st.strides[i] = stride;
    }
    return *line == '\0';
}

std::string EntryText(const VKShader *shader, const PipelineState &st)
{
    char text[512];
    int at = snprintf(text, sizeof(text), "%08x %016llx %016llx %u %u %u %u %u %u %u %u %u", shader->flags,
                      shader->vertexKey, shader->pixelKey, (unsigned)st.topology, (unsigned)st.hasDepth,
                      (unsigned)st.samples, (unsigned)st.blend, (unsigned)st.src, (unsigned)st.dst,
                      (unsigned)st.srcAlpha, (unsigned)st.dstAlpha, (unsigned)st.colorWriteMask);
    for (int i = 0; i < VAT_MAX && at > 0 && at < (int)sizeof(text); i++)
        at += snprintf(text + at, sizeof(text) - at, " %d:%u", (int)st.formats[i],
                       st.formats[i] == VK_FORMAT_UNDEFINED ? 0u : st.strides[i]);
    return text;
}

// the list's entries by shader: a builder's set by its flags (its sources may have changed since), a custom shader's
// (flags 0xffffffff, the post effects') by its modules' keys
bool entriesRead;
std::multimap<unsigned, PipelineEntry> entriesByFlags;
std::multimap<std::pair<unsigned long long, unsigned long long>, PipelineEntry> entriesByModules;

void ReadEntries()
{
    entriesRead = true;
    const std::vector<std::string> &lines = vk::CachePipelineList();
    for (size_t i = 0; i < lines.size(); i++)
    {
        PipelineEntry entry;
        if (!ParseEntry(lines[i].c_str(), entry))
            continue;
        if (entry.flags != 0xffffffff)
            entriesByFlags.insert(std::make_pair(entry.flags, entry));
        else
            entriesByModules.insert(std::make_pair(std::make_pair(entry.vertexKey, entry.pixelKey), entry));
    }
}

// whether this device reads the format from a vertex buffer (each asked once)
bool VertexBufferFormat(VkFormat format)
{
    static std::map<VkFormat, bool> known;
    std::map<VkFormat, bool>::iterator found = known.find(format);
    if (found != known.end())
        return found->second;
    VkFormatProperties properties;
    vkGetPhysicalDeviceFormatProperties(vk::physicalDevice, format, &properties);
    bool reads = (properties.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0;
    known[format] = reads;
    return reads;
}

void Warm(VKShader *shader, const PipelineEntry &entry, std::vector<WarmJob> &jobs)
{
    // the back buffer's other sample counts' are never drawn with (a render target's is 1)
    if (entry.st.samples != VK_SAMPLE_COUNT_1_BIT && entry.st.samples != vk::BackSamples())
        return;
    // a draw gives a format to the attributes the shader reads and to no other; and the list may be another device's,
    // whose formats this one may not read from a vertex buffer
    for (int i = 0; i < VAT_MAX; i++)
    {
        bool read = (shader->attributeMask & (1u << i)) != 0;
        if ((entry.st.formats[i] != VK_FORMAT_UNDEFINED) != read)
            return;
        if (read && !VertexBufferFormat(entry.st.formats[i]))
            return;
    }
    WarmJob job;
    job.st = entry.st;
    // the targets' colour format now (Smooth Gradients', #5614): the list's entries are the same in both
    job.st.colorFormat = vk::ColourFormat();
    job.key = PipelineKey(shader->id, job.st);
    if (pipelines.count(job.key) || !warmQueued.insert(job.key).second)
        return;
    job.vertexModule = shader->vertexModule;
    job.pixelModule = shader->pixelModule;
    job.shaderId = shader->id;
    jobs.push_back(job);
}

void SetDynamicState(VkCommandBuffer cmd)
{
    unsigned width, height;
    vk::TargetSize(vk::currentTarget, width, height);
    VkViewport viewport = {(float)state.viewport[0], (float)state.viewport[1], (float)state.viewport[2],
                           (float)state.viewport[3], 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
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
        if (x1 < x0)
            x1 = x0;
        if (y1 < y0)
            y1 = y0;
    }
    VkRect2D scissor = {{x0, y0}, {(uint32_t)(x1 - x0), (uint32_t)(y1 - y0)}};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    // glPolygonOffset(-0.15625, -0.015625) (RQES2Misc.cpp's rqInit): factor, then units
    vkCmdSetDepthBiasEnable(cmd, state.depthBias);
    vkCmdSetDepthBias(cmd, -0.015625f, 0.0f, -0.15625f);
    vkCmdSetDepthTestEnable(cmd, state.depthTest);
    vkCmdSetDepthWriteEnable(cmd, state.depthWrite);
    vkCmdSetDepthCompareOp(cmd, state.depthOp);
    vkCmdSetStencilTestEnable(cmd, state.stencil);
    vkCmdSetStencilOp(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.fail, state.pass, state.depthFail, state.stencilOp);
    vkCmdSetStencilCompareMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.stencilMask);
    vkCmdSetStencilWriteMask(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.stencilWriteMask);
    vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, state.stencilRef);
    // RQES2State.cpp's es2SetCull: on while the mode isn't RCM_None and rqDisableCull hasn't turned it off
    VkCullModeFlags cull = VK_CULL_MODE_NONE;
    if (state.cullMode != RCM_None && !state.cullDisabled)
    {
        switch (state.cullMode)
        {
        case RCM_Front:
            cull = VK_CULL_MODE_FRONT_BIT;
            break;
        case RCM_Back:
            cull = VK_CULL_MODE_BACK_BIT;
            break;
        case RCM_All:
            cull = VK_CULL_MODE_FRONT_AND_BACK;
            break;
        default:
            break;
        }
    }
    vkCmdSetCullMode(cmd, cull);
    // GL's counter-clockwise is Vulkan's clockwise here (RQVK.h: nothing is flipped)
    vkCmdSetFrontFace(cmd, state.winding == WO_CCW ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
}

}  // namespace

namespace vk {

bool PipelineEntryValid(const char *line)
{
    PipelineEntry entry;
    return ParseEntry(line, entry);
}

void WarmPipelines(VKShader *shader)
{
    if (!shader->vertexModule || !shader->pixelModule)
        return;
    if (!entriesRead)
        ReadEntries();
    std::vector<WarmJob> jobs;
    if (shader->flags != 0xffffffff)
    {
        std::pair<std::multimap<unsigned, PipelineEntry>::iterator, std::multimap<unsigned, PipelineEntry>::iterator>
            range = entriesByFlags.equal_range(shader->flags);
        for (std::multimap<unsigned, PipelineEntry>::iterator i = range.first; i != range.second; ++i)
            Warm(shader, i->second, jobs);
    }
    else
    {
        typedef std::multimap<std::pair<unsigned long long, unsigned long long>, PipelineEntry> ByModules;
        std::pair<ByModules::iterator, ByModules::iterator> range =
            entriesByModules.equal_range(std::make_pair(shader->vertexKey, shader->pixelKey));
        for (ByModules::iterator i = range.first; i != range.second; ++i)
            Warm(shader, i->second, jobs);
    }
    if (jobs.empty())
        return;
    std::lock_guard<std::mutex> lock(warm.mutex);
    // last first: a shader built later (in play) comes before the start's that are left
    warm.jobs.insert(warm.jobs.end(), jobs.rbegin(), jobs.rend());
    if (!warmThread)
        warmThread = new std::thread(WarmThread);
    warm.wake.notify_one();
}

void WarmDrain()
{
    std::vector<std::pair<std::string, VkPipeline> > made;
    {
        std::lock_guard<std::mutex> lock(warm.mutex);
        if (warm.made.empty())
            return;
        made.swap(warm.made);
    }
    for (size_t i = 0; i < made.size(); i++)
    {
        if (!pipelines.insert(made[i]).second)
            vkDestroyPipeline(device, made[i].second, NULL);  // a draw made it first; this one was never bound
    }
    CachePipelineMade();
}

void WarmStop()
{
    if (!warmThread)
        return;
    {
        std::lock_guard<std::mutex> lock(warm.mutex);
        warm.stop = true;
        warm.jobs.clear();
        warm.wake.notify_one();
    }
    warmThread->join();
    delete warmThread;
    warmThread = NULL;
    WarmDrain();
    if (statsEnabled)
        fprintf(stderr, "vkstats: %u pipelines made before their draws, %.1f ms on the warm-up's thread\n", warm.count,
                warm.ns / 1e6);
}

void InvalidateState()
{
    dynamicDirty = true;
    boundPipeline = VK_NULL_HANDLE;
}

bool PrepareDraw(VKShader *shader, VkPrimitiveTopology topology, const uint32_t *strides, const VkFormat *formats)
{
    if (!shader || !shader->vertexModule || !shader->pixelModule || state.viewport[2] <= 0 || state.viewport[3] <= 0)
        return false;
    VkCommandBuffer cmd = Cmd();
    bool hasDepth = TargetDepth(currentTarget) != NULL;
    // the back buffer's samples (PC's Antialiasing), a render target's one
    VkSampleCountFlagBits samples = currentTarget ? VK_SAMPLE_COUNT_1_BIT : BackSamples();
    PipelineState st;
    st.topology = topology;
    st.hasDepth = hasDepth;
    st.samples = samples;
    st.colorFormat = ColourFormat();
    st.blend = state.blend;
    st.src = state.src;
    st.dst = state.dst;
    st.srcAlpha = state.srcAlpha;
    st.dstAlpha = state.dstAlpha;
    st.colorWriteMask = state.colorWriteMask;
    for (int i = 0; i < VAT_MAX; i++)
    {
        st.formats[i] = formats[i];
        st.strides[i] = formats[i] == VK_FORMAT_UNDEFINED ? 0 : strides[i];
    }
    std::string key = PipelineKey(shader->id, st);
    std::map<std::string, VkPipeline>::iterator found = pipelines.find(key);
    if (found == pipelines.end())
    {
        // the warm-up thread's, if it has made it; else made here, and noted in the list for the next start
        WarmDrain();
        found = pipelines.find(key);
    }
    if (found == pipelines.end())
    {
        unsigned long long start = RQ_Nanoseconds();
        VkPipeline made = MakePipeline(shader->vertexModule, shader->pixelModule, shader->id, st);
        CachePipelineMade();
        stats.pipelines++;
        stats.pipelineNs += RQ_Nanoseconds() - start;
        found = pipelines.insert(std::make_pair(key, made)).first;
        CacheNotePipeline(EntryText(shader, st));
    }
    VkPipeline pipeline = found->second;
    if (!pipeline)
        return false;
    if (pipeline != boundPipeline)
    {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        boundPipeline = pipeline;
    }
    if (dynamicDirty)
    {
        SetDynamicState(cmd);
        dynamicDirty = false;
    }

    // the shader's uniforms (copied into the frame's ring when they've changed) and its textures
    VkDescriptorBufferInfo uniforms = {};
    VkDescriptorImageInfo images[3];
    VkWriteDescriptorSet writes[4];
    uint32_t numWrites = 0;
    if (!shader->block.empty())
    {
        if (shader->blockDirty || shader->blockFrame != vkFrameSerial)
        {
            VKSlice slice = Allocate(shader->block.size(), properties.limits.minUniformBufferOffsetAlignment);
            memcpy(slice.mapped, Data(shader->block), shader->block.size());
            shader->blockBuffer = slice.buffer;
            shader->blockOffset = slice.offset;
            shader->blockFrame = vkFrameSerial;
            shader->blockDirty = false;
        }
        uniforms.buffer = shader->blockBuffer;
        uniforms.offset = shader->blockOffset;
        uniforms.range = shader->block.size();
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &uniforms;
        writes[numWrites++] = write;
    }
    for (unsigned slot = 0; slot < 3; slot++)
    {
        if (!(shader->samplerMask & (1u << slot)))
            continue;
        TextureDescriptor(slot, images[slot]);
        VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstBinding = 1 + slot;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &images[slot];
        writes[numWrites++] = write;
    }
    if (numWrites)
        cmdPushDescriptorSet(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, numWrites, writes);
    return true;
}

// ---- what the target commands (RQVKTexture.cpp) set of GL's state ----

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

}  // namespace vk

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
    dynamicDirty = true;
}

void RQ_Command_rqEnableDepthWrite(char *&qData)
{
    state.depthWrite = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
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
    if (state.src == VK_BLEND_FACTOR_ZERO && state.dst == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR)
    {
        state.srcAlpha = VK_BLEND_FACTOR_ONE;
        state.dstAlpha = VK_BLEND_FACTOR_ONE;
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
    dynamicDirty = true;
}

void RQ_Command_rqEnableStencil(char *&qData)
{
    state.stencil = RQ_PopFromQueue<unsigned int>(qData) != 0;
    dynamicDirty = true;
}

void RQ_Command_rqStencilFunc(char *&qData)
{
    state.stencilOp = CompareFromRQ((RQDepthFunc)RQ_PopFromQueue<unsigned int>(qData));
    state.stencilRef = RQ_PopFromQueue<unsigned int>(qData);
    state.stencilMask = RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
}

void RQ_Command_rqStencilOp(char *&qData)
{
    state.fail = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    state.depthFail = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    state.pass = StencilOpFromRQ((RQStencilOp)RQ_PopFromQueue<unsigned int>(qData));
    dynamicDirty = true;
}

void RQ_Command_rqStencilWriteMask(char *&qData)
{
    state.stencilWriteMask = RQ_PopFromQueue<unsigned int>(qData);
    dynamicDirty = true;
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
