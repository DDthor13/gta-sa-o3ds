// PC: the Metal backend's buffers and draws (#4680), after rq/vulkan/RQVKBuffer.cpp (rq/es2/RQES2Buffer.cpp's
// commands). A buffer is made again when it's updated (shared memory, written by the CPU at once: a command buffer
// that drew with the old one keeps it alive), so a draw encoded before the update still reads the old one, as GL's
// would; client-side (CPU) vertices and indices, which point into the render queue, are copied into the frame's ring
// buffer at the draw. Each attribute is its own vertex buffer, at the buffer and offset GL's glVertexAttribPointer
// would have; one the shader reads that's disabled reads GL's current value (VAT_Color's glVertexAttrib4fv, else 0, 0,
// 0, 1) from a buffer that never steps. Metal has no triangle fans: RDM_TriFan and RDM_Quads become triangle lists.
#include <stdlib.h>
#include <string.h>

#include "RQMTL.h"

float mtlConstantColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};

namespace {

class MTLRQVertexBuffer : public RQVertexBuffer
{
public:
    id<MTLBuffer> buffer;
    unsigned int size = 0;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;
    static unsigned cpuSerial;
    ~MTLRQVertexBuffer() {}
};

const void *MTLRQVertexBuffer::curCPUBuffer;
unsigned int MTLRQVertexBuffer::curCPUSize;
void *MTLRQVertexBuffer::safeCPUBuffer;
unsigned int MTLRQVertexBuffer::safeCPUSize;
unsigned MTLRQVertexBuffer::cpuSerial;

class MTLRQIndexBuffer : public RQIndexBuffer
{
public:
    id<MTLBuffer> buffer;
    unsigned int size = 0;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;
    MTLRQIndexBuffer(RQIndexBufferFormat f)
        : RQIndexBuffer(f)
    {
    }
    ~MTLRQIndexBuffer() {}
};

const void *MTLRQIndexBuffer::curCPUBuffer;
unsigned int MTLRQIndexBuffer::curCPUSize;
void *MTLRQIndexBuffer::safeCPUBuffer;
unsigned int MTLRQIndexBuffer::safeCPUSize;

class MTLRQVertexState : public RQVertexState
{
public:
    ~MTLRQVertexState() {}
};

MTLRQVertexBuffer *curVertexBuffer;
MTLRQIndexBuffer *curIndexBuffer;
RQVertexBufferDescription activeDesc;
// each attribute's buffer as glVertexAttribPointer took it: a buffer, or NULL for the client-side vertices
MTLRQVertexBuffer *attributeBuffers[VAT_MAX];
// the client-side vertices' copy in this frame's ring
unsigned cpuCopySerial = ~0u, cpuCopyFrame = ~0u;
MTLSlice cpuCopy;

// GL's glVertexAttribPointer formats as Metal's vertex formats
MTLVertexFormat AttributeFormat(const RQVertexAttributeDescription &attr, unsigned &componentSize)
{
    static const MTLVertexFormat floats[4] = {MTLVertexFormatFloat, MTLVertexFormatFloat2, MTLVertexFormatFloat3,
                                              MTLVertexFormatFloat4};
    static const MTLVertexFormat bytes[2][4] = {
        {MTLVertexFormatChar, MTLVertexFormatChar2, MTLVertexFormatChar3, MTLVertexFormatChar4},
        {MTLVertexFormatCharNormalized, MTLVertexFormatChar2Normalized, MTLVertexFormatChar3Normalized,
         MTLVertexFormatChar4Normalized}};
    static const MTLVertexFormat ubytes[2][4] = {
        {MTLVertexFormatUChar, MTLVertexFormatUChar2, MTLVertexFormatUChar3, MTLVertexFormatUChar4},
        {MTLVertexFormatUCharNormalized, MTLVertexFormatUChar2Normalized, MTLVertexFormatUChar3Normalized,
         MTLVertexFormatUChar4Normalized}};
    static const MTLVertexFormat shorts[2][4] = {
        {MTLVertexFormatShort, MTLVertexFormatShort2, MTLVertexFormatShort3, MTLVertexFormatShort4},
        {MTLVertexFormatShortNormalized, MTLVertexFormatShort2Normalized, MTLVertexFormatShort3Normalized,
         MTLVertexFormatShort4Normalized}};
    static const MTLVertexFormat ushorts[2][4] = {
        {MTLVertexFormatUShort, MTLVertexFormatUShort2, MTLVertexFormatUShort3, MTLVertexFormatUShort4},
        {MTLVertexFormatUShortNormalized, MTLVertexFormatUShort2Normalized, MTLVertexFormatUShort3Normalized,
         MTLVertexFormatUShort4Normalized}};
    unsigned count = attr.count;
    if (count < 1 || count > 4)
        return MTLVertexFormatInvalid;
    int norm = attr.normalized ? 1 : 0;
    switch (attr.format)
    {
    case VAF_Float:
        componentSize = 4;
        return floats[count - 1];
    case VAF_Byte:
        componentSize = 1;
        return bytes[norm][count - 1];
    case VAF_UByte:
        componentSize = 1;
        return ubytes[norm][count - 1];
    case VAF_Short:
        componentSize = 2;
        return shorts[norm][count - 1];
    case VAF_UShort:
        componentSize = 2;
        return ushorts[norm][count - 1];
    default:
        return MTLVertexFormatInvalid;
    }
}

// the draw's vertex buffers and pipeline on the pass's encoder; nil if it can't be drawn
id<MTLRenderCommandEncoder> BindForDraw()
{
    MTLRQShader *shader = MTLRQShader::activeShader;
    if (!shader)
        return nil;
    unsigned strides[VAT_MAX];
    MTLVertexFormat formats[VAT_MAX];
    bool constant[VAT_MAX];
    __unsafe_unretained id<MTLBuffer> buffers[VAT_MAX];
    NSUInteger offsets[VAT_MAX];
    // the ring's slices first: the pass's encoder isn't touched by them
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        formats[i] = MTLVertexFormatInvalid;
        strides[i] = 0;
        constant[i] = false;
        buffers[i] = nil;
        offsets[i] = 0;
        if (!(shader->attributeMask & (1u << i)))
            continue;
        const RQVertexAttributeDescription &attr = activeDesc.attributes[i];
        __unsafe_unretained id<MTLBuffer> buffer = nil;
        NSUInteger base = 0;
        unsigned componentSize = 4;
        MTLVertexFormat format = attr.enabled ? AttributeFormat(attr, componentSize) : MTLVertexFormatInvalid;
        if (format != MTLVertexFormatInvalid)
        {
            if (attributeBuffers[i])
            {
                buffer = attributeBuffers[i]->buffer;
            }
            else if (MTLRQVertexBuffer::curCPUBuffer)
            {
                if (cpuCopySerial != MTLRQVertexBuffer::cpuSerial || cpuCopyFrame != mtl::FrameSerial())
                {
                    cpuCopy = mtl::Allocate(MTLRQVertexBuffer::curCPUSize + 16, 16);
                    memcpy(cpuCopy.mapped, MTLRQVertexBuffer::curCPUBuffer, MTLRQVertexBuffer::curCPUSize);
                    cpuCopySerial = MTLRQVertexBuffer::cpuSerial;
                    cpuCopyFrame = mtl::FrameSerial();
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
            MTLSlice slice = mtl::Allocate(16, 16);
            memcpy(slice.mapped, i == VAT_Color ? mtlConstantColor : defaults, 16);
            formats[i] = MTLVertexFormatFloat4;
            constant[i] = true;
            buffers[i] = slice.buffer;
            offsets[i] = slice.offset;
        }
    }
    id<MTLRenderCommandEncoder> encoder = mtl::Render();
    if (!mtl::PrepareDraw(shader, encoder, strides, formats, constant))
        return nil;
    for (unsigned i = 0; i < VAT_MAX; i++)
    {
        if (buffers[i])
            [encoder setVertexBuffer:buffers[i] offset:offsets[i] atIndex:i];
    }
    return encoder;
}

id<MTLBuffer> SharedBuffer(const void *data, unsigned int size)
{
    return [mtl::device newBufferWithBytes:data length:size options:MTLResourceStorageModeShared];
}

MTLPrimitiveType PrimitiveFromRQ(RQDrawMode mode)
{
    switch (mode)
    {
    case RDM_TriStrip:
        return MTLPrimitiveTypeTriangleStrip;
    case RDM_Lines:
        return MTLPrimitiveTypeLine;
    case RDM_LineStrip:
        return MTLPrimitiveTypeLineStrip;
    default:
        return MTLPrimitiveTypeTriangle;
    }
}

}  // namespace

RQVertexBuffer *RQVertexBuffer::RQ_BACKEND_MEMBER(Create)(const void *data, unsigned int size)
{
    MTLRQVertexBuffer *ret = new MTLRQVertexBuffer();
    curBuffer = ret;
    renderQueue->QueueCommand(rqVertexBufferCreate);
    {
        const MTLRQVertexBuffer *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    ret->Update(data, size);
    return ret;
}

// RQES2Buffer.cpp's: the client-side vertices, which point into the render queue, copied to storage of their own
void RQVertexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (MTLRQVertexBuffer::curCPUBuffer == NULL)
        return;
    if (MTLRQVertexBuffer::safeCPUSize < MTLRQVertexBuffer::curCPUSize)
    {
        if (MTLRQVertexBuffer::safeCPUBuffer)
            free(MTLRQVertexBuffer::safeCPUBuffer);
        MTLRQVertexBuffer::safeCPUSize = MTLRQVertexBuffer::curCPUSize * 4 / 3;
        MTLRQVertexBuffer::safeCPUBuffer = malloc(MTLRQVertexBuffer::safeCPUSize);
    }
    memcpy(MTLRQVertexBuffer::safeCPUBuffer, MTLRQVertexBuffer::curCPUBuffer, MTLRQVertexBuffer::curCPUSize);
    MTLRQVertexBuffer::curCPUBuffer = MTLRQVertexBuffer::safeCPUBuffer;
}

void RQ_Command_rqVertexBufferCreate(char *&qData)
{
    RQ_PopFromQueue<MTLRQVertexBuffer *>(qData);
}

void RQ_Command_rqVertexBufferSelect(char *&qData)
{
    MTLRQVertexBuffer *buff = RQ_PopFromQueue<MTLRQVertexBuffer *>(qData);
    curVertexBuffer = buff;
    if (buff)
        MTLRQVertexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqVertexBufferUpdate(char *&qData)
{
    MTLRQVertexBuffer *buff = RQ_PopFromQueue<MTLRQVertexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        buff->buffer = SharedBuffer(dataPtr, size);
        buff->size = size;
    }
}

void RQ_Command_rqVertexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    const void *dataPtr = RQ_GetDataQueue(qData, size);
    MTLRQVertexBuffer::curCPUBuffer = dataPtr;
    MTLRQVertexBuffer::curCPUSize = size;
    MTLRQVertexBuffer::cpuSerial++;
}

void RQ_Command_rqVertexBufferDelete(char *&qData)
{
    MTLRQVertexBuffer *buff = RQ_PopFromQueue<MTLRQVertexBuffer *>(qData);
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
    MTLRQIndexBuffer *ret = new MTLRQIndexBuffer(format);
    curBuffer = ret;
    renderQueue->QueueCommand(rqIndexBufferCreate);
    {
        const MTLRQIndexBuffer *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    ret->Update(data, size);
    return ret;
}

void RQIndexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (MTLRQIndexBuffer::curCPUBuffer == NULL)
        return;
    if (MTLRQIndexBuffer::safeCPUSize < MTLRQIndexBuffer::curCPUSize)
    {
        if (MTLRQIndexBuffer::safeCPUBuffer)
            free(MTLRQIndexBuffer::safeCPUBuffer);
        MTLRQIndexBuffer::safeCPUSize = MTLRQIndexBuffer::curCPUSize * 4 / 3;
        MTLRQIndexBuffer::safeCPUBuffer = malloc(MTLRQIndexBuffer::safeCPUSize);
    }
    memcpy(MTLRQIndexBuffer::safeCPUBuffer, MTLRQIndexBuffer::curCPUBuffer, MTLRQIndexBuffer::curCPUSize);
    MTLRQIndexBuffer::curCPUBuffer = MTLRQIndexBuffer::safeCPUBuffer;
}

void RQ_Command_rqIndexBufferCreate(char *&qData)
{
    RQ_PopFromQueue<MTLRQIndexBuffer *>(qData);
}

void RQ_Command_rqIndexBufferSelect(char *&qData)
{
    curIndexBuffer = RQ_PopFromQueue<MTLRQIndexBuffer *>(qData);
    MTLRQIndexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqIndexBufferUpdate(char *&qData)
{
    MTLRQIndexBuffer *buff = RQ_PopFromQueue<MTLRQIndexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        buff->buffer = SharedBuffer(dataPtr, size);
        buff->size = size;
    }
}

void RQ_Command_rqIndexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    const void *dataPtr = RQ_GetDataQueue(qData, size);
    MTLRQIndexBuffer::curCPUBuffer = dataPtr;
    MTLRQIndexBuffer::curCPUSize = size;
}

void RQ_Command_rqIndexBufferDelete(char *&qData)
{
    MTLRQIndexBuffer *buff = RQ_PopFromQueue<MTLRQIndexBuffer *>(qData);
    if (curIndexBuffer == buff)
        curIndexBuffer = NULL;
    delete buff;
}

RQVertexState *RQVertexState::RQ_BACKEND_MEMBER(Create)(RQVertexBuffer *vBuffer, RQIndexBuffer *iBuffer,
                                     RQVertexBufferDescription *usingDesc)
{
    MTLRQVertexState *newState = new MTLRQVertexState();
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
    RQ_PopFromQueue<MTLRQVertexState *>(qData);
    RQ_PopFromQueue<MTLRQVertexBuffer *>(qData);
    RQ_PopFromQueue<MTLRQIndexBuffer *>(qData);
    RQ_GetFromQueue<RQVertexBufferDescription>(qData);
}

void RQ_Command_rqVertexStateApply(char *&qData)
{
    RQ_PopFromQueue<MTLRQVertexState *>(qData);
}

void RQ_Command_rqVertexStateDelete(char *&qData)
{
    MTLRQVertexState *state = RQ_PopFromQueue<MTLRQVertexState *>(qData);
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
        if (curAttr.enabled && (activeDesc.attributes[i] != curAttr || force || MTLRQVertexBuffer::curCPUBuffer ||
                                !activeDesc.attributes[i].enabled))
            attributeBuffers[i] = MTLRQVertexBuffer::curCPUBuffer ? NULL : curVertexBuffer;
    }
    activeDesc = desc;
}

void RQ_Command_rqDrawIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
    u_native off = (u_native)RQ_PopFromQueue<char *>(qData);
    if (!count)
        return;
    // RQES2Buffer.cpp's quads: every quad from the same place, count bytes past the offset (Android's bug, kept)
    unsigned int first = mode == RDM_Quads ? 4 : count;
    off += mode == RDM_Quads ? count : 0;
    off &= ~(u_native)1;
    const unsigned short *indices;
    __unsafe_unretained id<MTLBuffer> indexBuffer = nil;
    if (curIndexBuffer && !MTLRQIndexBuffer::curCPUBuffer)
    {
        if (!curIndexBuffer->buffer || off + first * 2 > curIndexBuffer->buffer.length)
            return;
        indexBuffer = curIndexBuffer->buffer;
        indices = (const unsigned short *)((const char *)indexBuffer.contents + off);
    }
    else if (MTLRQIndexBuffer::curCPUBuffer)
        indices = (const unsigned short *)((const char *)MTLRQIndexBuffer::curCPUBuffer + off);
    else
        return;
    MTLSlice slice = {nil, 0, NULL};
    MTLIndexType type = MTLIndexTypeUInt16;
    unsigned drawCount = first;
    if (mode == RDM_TriFan || mode == RDM_Quads)
    {
        // the fan as a list: (0, i, i + 1)
        if (first < 3)
            return;
        drawCount = (first - 2) * 3;
        slice = mtl::Allocate(drawCount * 2 + 4, 4);
        unsigned short *list = (unsigned short *)slice.mapped;
        for (unsigned i = 1; i + 1 < first; i++)
        {
            *list++ = indices[0];
            *list++ = indices[i];
            *list++ = indices[i + 1];
        }
    }
    else if (!indexBuffer || (off & 3))
    {
        // client-side indices, or a buffer's at an offset Metal doesn't take: copied into the ring
        slice = mtl::Allocate(first * 2 + 4, 4);
        memcpy(slice.mapped, indices, first * 2);
    }
    id<MTLRenderCommandEncoder> encoder = BindForDraw();
    if (!encoder)
        return;
    MTLPrimitiveType primitive = PrimitiveFromRQ(mode);
    [encoder drawIndexedPrimitives:primitive
                        indexCount:drawCount
                         indexType:type
                       indexBuffer:slice.buffer ? slice.buffer : indexBuffer
                 indexBufferOffset:slice.buffer ? slice.offset : off
                     instanceCount:mode == RDM_Quads ? (count + 3) / 4 : 1];
}

void RQ_Command_rqDrawNonIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int first = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
    if (!count)
        return;
    if (mode == RDM_TriFan || mode == RDM_Quads)
    {
        // a fan (or each quad's four, a fan of its own) as a list of 32-bit indices
        unsigned triangles = 0;
        if (mode == RDM_TriFan)
            triangles = count >= 3 ? count - 2 : 0;
        else
            triangles = (count / 4) * 2;
        if (!triangles)
            return;
        MTLSlice slice = mtl::Allocate(triangles * 3 * 4, 4);
        unsigned *list = (unsigned *)slice.mapped;
        if (mode == RDM_TriFan)
        {
            for (unsigned i = 1; i + 1 < count; i++)
            {
                *list++ = first;
                *list++ = first + i;
                *list++ = first + i + 1;
            }
        }
        else
        {
            for (unsigned q = 0; q + 4 <= count; q += 4)
            {
                unsigned b = first + q;
                *list++ = b;
                *list++ = b + 1;
                *list++ = b + 2;
                *list++ = b;
                *list++ = b + 2;
                *list++ = b + 3;
            }
        }
        id<MTLRenderCommandEncoder> encoder = BindForDraw();
        if (!encoder)
            return;
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:triangles * 3
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:slice.buffer
                     indexBufferOffset:slice.offset];
        return;
    }
    id<MTLRenderCommandEncoder> encoder = BindForDraw();
    if (!encoder)
        return;
    [encoder drawPrimitives:PrimitiveFromRQ(mode) vertexStart:first vertexCount:count];
}
