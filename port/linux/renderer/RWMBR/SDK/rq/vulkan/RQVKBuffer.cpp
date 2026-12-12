// PC: the Vulkan backend's buffers and draws (#4687), rq/es2/RQES2Buffer.cpp's commands. A buffer is made again (the
// old one freed once the GPU is done with it) when it's updated: device-local, filled by the frame's upload commands
// before the frame's own run (RQVKDevice.cpp's CreateStaticBuffer, #4716), so a draw recorded before the update still
// reads the old one, as GL's would; client-side (CPU) vertices and
// indices, which point into the render queue, are copied into the frame's ring buffer at the draw. Each attribute is
// its own vertex binding, at the buffer and offset GL's glVertexAttribPointer would have; one the shader reads that's
// disabled reads GL's current value (VAT_Color's glVertexAttrib4fv, else 0, 0, 0, 1) through a binding with no stride.
#include <stdlib.h>
#include <string.h>

#include "RQVK.h"

float vkConstantColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};

namespace {

class VKVertexBuffer : public RQVertexBuffer
{
public:
    VKBuffer buffer;
    unsigned int size = 0;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;
    static unsigned cpuSerial;
    ~VKVertexBuffer() {}
};

const void *VKVertexBuffer::curCPUBuffer;
unsigned int VKVertexBuffer::curCPUSize;
void *VKVertexBuffer::safeCPUBuffer;
unsigned int VKVertexBuffer::safeCPUSize;
unsigned VKVertexBuffer::cpuSerial;

class VKIndexBuffer : public RQIndexBuffer
{
public:
    VKBuffer buffer;
    unsigned int size = 0;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;
    VKIndexBuffer(RQIndexBufferFormat f)
        : RQIndexBuffer(f)
    {
    }
    ~VKIndexBuffer() {}
};

const void *VKIndexBuffer::curCPUBuffer;
unsigned int VKIndexBuffer::curCPUSize;
void *VKIndexBuffer::safeCPUBuffer;
unsigned int VKIndexBuffer::safeCPUSize;

class VKVertexState : public RQVertexState
{
public:
    ~VKVertexState() {}
};

VKVertexBuffer *curVertexBuffer;
VKIndexBuffer *curIndexBuffer;
RQVertexBufferDescription activeDesc;
// each attribute's buffer as glVertexAttribPointer took it: a buffer, or NULL for the client-side vertices
VKVertexBuffer *attributeBuffers[VAT_MAX];
// the client-side vertices' copy in this frame's ring
unsigned cpuCopySerial = ~0u, cpuCopyFrame = ~0u;
VKSlice cpuCopy;

// GL's glVertexAttribPointer formats, with those of three 8- or 16-bit components as four where the device doesn't
// read three (the fourth isn't read by the shader's vec3)
VkFormat AttributeFormat(const RQVertexAttributeDescription &attr, unsigned &componentSize)
{
    static const VkFormat floats[4] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                                       VK_FORMAT_R32G32B32A32_SFLOAT};
    static const VkFormat bytes[2][4] = {
        {VK_FORMAT_R8_SSCALED, VK_FORMAT_R8G8_SSCALED, VK_FORMAT_R8G8B8_SSCALED, VK_FORMAT_R8G8B8A8_SSCALED},
        {VK_FORMAT_R8_SNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8B8_SNORM, VK_FORMAT_R8G8B8A8_SNORM}};
    static const VkFormat ubytes[2][4] = {
        {VK_FORMAT_R8_USCALED, VK_FORMAT_R8G8_USCALED, VK_FORMAT_R8G8B8_USCALED, VK_FORMAT_R8G8B8A8_USCALED},
        {VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_R8G8B8A8_UNORM}};
    static const VkFormat shorts[2][4] = {
        {VK_FORMAT_R16_SSCALED, VK_FORMAT_R16G16_SSCALED, VK_FORMAT_R16G16B16_SSCALED, VK_FORMAT_R16G16B16A16_SSCALED},
        {VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16B16_SNORM, VK_FORMAT_R16G16B16A16_SNORM}};
    static const VkFormat ushorts[2][4] = {
        {VK_FORMAT_R16_USCALED, VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16B16_USCALED, VK_FORMAT_R16G16B16A16_USCALED},
        {VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16_UNORM, VK_FORMAT_R16G16B16A16_UNORM}};
    unsigned count = attr.count;
    if (count < 1 || count > 4)
        return VK_FORMAT_UNDEFINED;
    int norm = attr.normalized ? 1 : 0;
    VkFormat format;
    switch (attr.format)
    {
    case VAF_Float:
        componentSize = 4;
        return floats[count - 1];
    case VAF_Byte:
        componentSize = 1;
        format = bytes[norm][count - 1];
        break;
    case VAF_UByte:
        componentSize = 1;
        format = ubytes[norm][count - 1];
        break;
    case VAF_Short:
        componentSize = 2;
        format = shorts[norm][count - 1];
        break;
    case VAF_UShort:
        componentSize = 2;
        format = ushorts[norm][count - 1];
        break;
    default:
        return VK_FORMAT_UNDEFINED;
    }
    if (count == 3)
    {
        VkFormatProperties properties;
        vkGetPhysicalDeviceFormatProperties(vk::physicalDevice, format, &properties);
        if (!(properties.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))
            // the four-component format of the same kind: vulkan_core.h has R8G8B8_* 14 before R8G8B8A8_*, and
            // R16G16B16_* 7 before R16G16B16A16_*
            format = (VkFormat)(format + (componentSize == 1 ? 14 : 7));
    }
    return format;
}

// the draw's vertex bindings and pipeline; false if it can't be drawn
bool BindForDraw(VkPrimitiveTopology topology)
{
    VKShader *shader = VKShader::activeShader;
    if (!shader)
        return false;
    vk::PrepareTextures(shader);
    vk::BeginRendering();
    uint32_t strides[VAT_MAX];
    VkFormat formats[VAT_MAX];
    VkBuffer buffers[VAT_MAX];
    VkDeviceSize offsets[VAT_MAX];
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        formats[i] = VK_FORMAT_UNDEFINED;
        strides[i] = 0;
        buffers[i] = VK_NULL_HANDLE;
        offsets[i] = 0;
        if (!(shader->attributeMask & (1u << i)))
            continue;
        const RQVertexAttributeDescription &attr = activeDesc.attributes[i];
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize base = 0;
        unsigned componentSize = 4;
        VkFormat format = attr.enabled ? AttributeFormat(attr, componentSize) : VK_FORMAT_UNDEFINED;
        if (format != VK_FORMAT_UNDEFINED)
        {
            if (attributeBuffers[i])
            {
                buffer = attributeBuffers[i]->buffer.buffer;
            }
            else if (VKVertexBuffer::curCPUBuffer)
            {
                if (cpuCopySerial != VKVertexBuffer::cpuSerial || cpuCopyFrame != vkFrameSerial)
                {
                    cpuCopy = vk::Allocate(VKVertexBuffer::curCPUSize + 16, 16);
                    memcpy(cpuCopy.mapped, VKVertexBuffer::curCPUBuffer, VKVertexBuffer::curCPUSize);
                    cpuCopySerial = VKVertexBuffer::cpuSerial;
                    cpuCopyFrame = vkFrameSerial;
                }
                buffer = cpuCopy.buffer;
                base = cpuCopy.offset;
            }
        }
        if (buffer)
        {
            formats[i] = format;
            strides[i] = attr.stride ? attr.stride : attr.count * componentSize;
            buffers[i] = buffer;
            offsets[i] = base + attr.offset;
        }
        else
        {
            // GL's current value of a disabled attribute
            static const float defaults[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            VKSlice slice = vk::Allocate(16, 16);
            memcpy(slice.mapped, i == VAT_Color ? vkConstantColor : defaults, 16);
            formats[i] = VK_FORMAT_R32G32B32A32_SFLOAT;
            strides[i] = 0;
            buffers[i] = slice.buffer;
            offsets[i] = slice.offset;
        }
    }
    if (!vk::PrepareDraw(shader, topology, strides, formats))
        return false;
    VkCommandBuffer cmd = vk::Cmd();
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        if (buffers[i])
            vkCmdBindVertexBuffers(cmd, i, 1, &buffers[i], &offsets[i]);
    }
    return true;
}

}  // namespace

RQVertexBuffer *RQVertexBuffer::RQ_BACKEND_MEMBER(Create)(const void *data, unsigned int size)
{
    VKVertexBuffer *ret = new VKVertexBuffer();
    curBuffer = ret;
    renderQueue->QueueCommand(rqVertexBufferCreate);
    {
        const VKVertexBuffer *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    ret->Update(data, size);
    return ret;
}

// RQES2Buffer.cpp's: the client-side vertices, which point into the render queue, copied to storage of their own
void RQVertexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (VKVertexBuffer::curCPUBuffer == NULL)
        return;
    if (VKVertexBuffer::safeCPUSize < VKVertexBuffer::curCPUSize)
    {
        if (VKVertexBuffer::safeCPUBuffer)
            free(VKVertexBuffer::safeCPUBuffer);
        VKVertexBuffer::safeCPUSize = VKVertexBuffer::curCPUSize * 4 / 3;
        VKVertexBuffer::safeCPUBuffer = malloc(VKVertexBuffer::safeCPUSize);
    }
    memcpy(VKVertexBuffer::safeCPUBuffer, VKVertexBuffer::curCPUBuffer, VKVertexBuffer::curCPUSize);
    VKVertexBuffer::curCPUBuffer = VKVertexBuffer::safeCPUBuffer;
}

void RQ_Command_rqVertexBufferCreate(char *&qData)
{
    RQ_PopFromQueue<VKVertexBuffer *>(qData);
}

void RQ_Command_rqVertexBufferSelect(char *&qData)
{
    VKVertexBuffer *buff = RQ_PopFromQueue<VKVertexBuffer *>(qData);
    curVertexBuffer = buff;
    if (buff)
        VKVertexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqVertexBufferUpdate(char *&qData)
{
    VKVertexBuffer *buff = RQ_PopFromQueue<VKVertexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        vk::DestroyBuffer(buff->buffer);
        vk::CreateStaticBuffer(buff->buffer, dataPtr, size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        buff->size = size;
    }
}

void RQ_Command_rqVertexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    const void *dataPtr = RQ_GetDataQueue(qData, size);
    VKVertexBuffer::curCPUBuffer = dataPtr;
    VKVertexBuffer::curCPUSize = size;
    VKVertexBuffer::cpuSerial++;
}

void RQ_Command_rqVertexBufferDelete(char *&qData)
{
    VKVertexBuffer *buff = RQ_PopFromQueue<VKVertexBuffer *>(qData);
    vk::DestroyBuffer(buff->buffer);
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        if (attributeBuffers[i] == buff)
            attributeBuffers[i] = NULL;
    }
    if (curVertexBuffer == buff)
        curVertexBuffer = NULL;
    delete buff;
}

RQIndexBuffer *RQIndexBuffer::RQ_BACKEND_MEMBER(Create)(RQIndexBufferFormat format, const void *data, unsigned int size)
{
    VKIndexBuffer *ret = new VKIndexBuffer(format);
    curBuffer = ret;
    renderQueue->QueueCommand(rqIndexBufferCreate);
    {
        const VKIndexBuffer *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    ret->Update(data, size);
    return ret;
}

void RQIndexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (VKIndexBuffer::curCPUBuffer == NULL)
        return;
    if (VKIndexBuffer::safeCPUSize < VKIndexBuffer::curCPUSize)
    {
        if (VKIndexBuffer::safeCPUBuffer)
            free(VKIndexBuffer::safeCPUBuffer);
        VKIndexBuffer::safeCPUSize = VKIndexBuffer::curCPUSize * 4 / 3;
        VKIndexBuffer::safeCPUBuffer = malloc(VKIndexBuffer::safeCPUSize);
    }
    memcpy(VKIndexBuffer::safeCPUBuffer, VKIndexBuffer::curCPUBuffer, VKIndexBuffer::curCPUSize);
    VKIndexBuffer::curCPUBuffer = VKIndexBuffer::safeCPUBuffer;
}

void RQ_Command_rqIndexBufferCreate(char *&qData)
{
    RQ_PopFromQueue<VKIndexBuffer *>(qData);
}

void RQ_Command_rqIndexBufferSelect(char *&qData)
{
    curIndexBuffer = RQ_PopFromQueue<VKIndexBuffer *>(qData);
    VKIndexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqIndexBufferUpdate(char *&qData)
{
    VKIndexBuffer *buff = RQ_PopFromQueue<VKIndexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        vk::DestroyBuffer(buff->buffer);
        vk::CreateStaticBuffer(buff->buffer, dataPtr, size, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        buff->size = size;
    }
}

void RQ_Command_rqIndexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    const void *dataPtr = RQ_GetDataQueue(qData, size);
    VKIndexBuffer::curCPUBuffer = dataPtr;
    VKIndexBuffer::curCPUSize = size;
}

void RQ_Command_rqIndexBufferDelete(char *&qData)
{
    VKIndexBuffer *buff = RQ_PopFromQueue<VKIndexBuffer *>(qData);
    vk::DestroyBuffer(buff->buffer);
    if (curIndexBuffer == buff)
        curIndexBuffer = NULL;
    delete buff;
}

RQVertexState *RQVertexState::RQ_BACKEND_MEMBER(Create)(RQVertexBuffer *vBuffer, RQIndexBuffer *iBuffer,
                                     RQVertexBufferDescription *usingDesc)
{
    VKVertexState *newState = new VKVertexState();
    renderQueue->QueueCommand(rqVertexStateCreate);
    renderQueue->QueueData(&newState, sizeof(newState));
    renderQueue->QueueData(&vBuffer, sizeof(vBuffer));
    renderQueue->QueueData(&iBuffer, sizeof(iBuffer));
    renderQueue->QueueData(usingDesc, sizeof(RQVertexBufferDescription));
    renderQueue->ApplyQueued();
    return newState;
}

// vertex states aren't used (RQC_VertexState is off), as on ES2: the commands only read their arguments
void RQ_Command_rqVertexStateCreate(char *&qData)
{
    RQ_PopFromQueue<VKVertexState *>(qData);
    RQ_PopFromQueue<VKVertexBuffer *>(qData);
    RQ_PopFromQueue<VKIndexBuffer *>(qData);
    RQ_GetFromQueue<RQVertexBufferDescription>(qData);
}

void RQ_Command_rqVertexStateApply(char *&qData)
{
    RQ_PopFromQueue<VKVertexState *>(qData);
}

void RQ_Command_rqVertexStateDelete(char *&qData)
{
    VKVertexState *state = RQ_PopFromQueue<VKVertexState *>(qData);
    delete state;
}

// RQES2Buffer.cpp's: an attribute takes the buffer selected now when it's (re)specified: when it changes, when the
// buffer has (force), or always for client-side vertices
void RQ_Command_rqSetVertexDescription(char *&qData)
{
    unsigned int force = RQ_PopFromQueue<unsigned int>(qData);
    const RQVertexBufferDescription &desc = *RQ_GetFromQueue<RQVertexBufferDescription>(qData);
    for (unsigned int i = 0; i < VAT_MAX; i++)
    {
        const RQVertexAttributeDescription &curAttr = desc.attributes[i];
        if (curAttr.enabled &&
            (activeDesc.attributes[i] != curAttr || force || VKVertexBuffer::curCPUBuffer || !activeDesc.attributes[i].enabled))
            attributeBuffers[i] = VKVertexBuffer::curCPUBuffer ? NULL : curVertexBuffer;
    }
    activeDesc = desc;
}

namespace {

VkPrimitiveTopology TopologyFromRQ(RQDrawMode mode)
{
    switch (mode)
    {
    case RDM_Tris:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case RDM_TriStrip:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case RDM_TriFan:
    case RDM_Quads:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    case RDM_Lines:
        return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case RDM_LineStrip:
        return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    }
    return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

}  // namespace

void RQ_Command_rqDrawIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
    u_native off = (u_native)RQ_PopFromQueue<char *>(qData);
    if (!count)
        return;
    // RQES2Buffer.cpp's quads: every quad from the same place, count bytes past the offset (Android's bug, kept)
    unsigned int first = mode == RDM_Quads ? 4 : count;
    VkBuffer indexBuffer;
    VkDeviceSize indexOffset;
    if (curIndexBuffer && !VKIndexBuffer::curCPUBuffer)
    {
        if (!curIndexBuffer->buffer.buffer)
            return;
        indexBuffer = curIndexBuffer->buffer.buffer;
        indexOffset = off + (mode == RDM_Quads ? count : 0);
    }
    else if (VKIndexBuffer::curCPUBuffer)
    {
        VKSlice slice = vk::Allocate(first * 2 + 4, 4);
        memcpy(slice.mapped, (const char *)VKIndexBuffer::curCPUBuffer + off + (mode == RDM_Quads ? count : 0),
               first * 2);
        indexBuffer = slice.buffer;
        indexOffset = slice.offset;
    }
    else
        return;
    if (!BindForDraw(TopologyFromRQ(mode)))
        return;
    VkCommandBuffer cmd = vk::Cmd();
    vkCmdBindIndexBuffer(cmd, indexBuffer, indexOffset & ~(VkDeviceSize)1, VK_INDEX_TYPE_UINT16);
    if (mode == RDM_Quads)
    {
        for (unsigned int i = 0; i < count; i += 4)
            vkCmdDrawIndexed(cmd, 4, 1, 0, 0, 0);
    }
    else
        vkCmdDrawIndexed(cmd, count, 1, 0, 0, 0);
}

void RQ_Command_rqDrawNonIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int first = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
    if (!count || !BindForDraw(TopologyFromRQ(mode)))
        return;
    VkCommandBuffer cmd = vk::Cmd();
    if (mode == RDM_Quads)
    {
        for (unsigned int i = 0; i < count; i += 4)
            vkCmdDraw(cmd, 4, 1, first + i, 0);
    }
    else
        vkCmdDraw(cmd, count, 1, first, 0);
}
