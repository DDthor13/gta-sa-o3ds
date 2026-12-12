#include <stdlib.h>
#include "RQES2.h"
#include "../RQBuffer.h"

bool invalidateActiveAttribs;

GLenum RQVertexAttrFormatToGL(RQVertexAttributeFormat f)
{
    switch (f)
    {
    case VAF_Float:
        return GL_FLOAT;
    case VAF_Byte:
        return GL_BYTE;
    case VAF_UByte:
        return GL_UNSIGNED_BYTE;
    case VAF_Short:
        return GL_SHORT;
    case VAF_UShort:
        return GL_UNSIGNED_SHORT;
    }
    return 0;
}

class ES2VertexBuffer : public RQVertexBuffer
{
public:
    unsigned int size;
    GLuint bufferId;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;

    ES2VertexBuffer()
        : size(0),
          bufferId(0)
    {
    }
    ~ES2VertexBuffer() {}

    void SetData(const void *data, unsigned int withSize)
    {
        size = withSize;
        glBufferData(GL_ARRAY_BUFFER, withSize, data, GL_STATIC_DRAW);
    }
};

const void *ES2VertexBuffer::curCPUBuffer;
unsigned int ES2VertexBuffer::curCPUSize;
void *ES2VertexBuffer::safeCPUBuffer;
unsigned int ES2VertexBuffer::safeCPUSize;

RQVertexBuffer *RQVertexBuffer::RQ_BACKEND_MEMBER(Create)(const void *data, unsigned int size)
{
    ES2VertexBuffer *ret = new ES2VertexBuffer();
    curBuffer = ret;
    renderQueue->QueueCommand(rqVertexBufferCreate);
    {
        const ES2VertexBuffer *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    ret->Update(data, size);
    return ret;
}

extern RQVertexBufferDescription activeDesc;

// A client-side (CPU) buffer points into the render queue; SetSafe copies it to storage of its own (grown to 4/3 of
// what's needed) so it stays valid for later draws
void RQVertexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (ES2VertexBuffer::curCPUBuffer == NULL)
        return;

    if (ES2VertexBuffer::safeCPUSize < ES2VertexBuffer::curCPUSize)
    {
        if (ES2VertexBuffer::safeCPUBuffer)
            free(ES2VertexBuffer::safeCPUBuffer);
        ES2VertexBuffer::safeCPUSize = ES2VertexBuffer::curCPUSize * 4 / 3;
        ES2VertexBuffer::safeCPUBuffer = malloc(ES2VertexBuffer::safeCPUSize);
    }
    memcpy(ES2VertexBuffer::safeCPUBuffer, ES2VertexBuffer::curCPUBuffer, ES2VertexBuffer::curCPUSize);
    ES2VertexBuffer::curCPUBuffer = ES2VertexBuffer::safeCPUBuffer;
    // PC: GL's attributes keep the pointers rqSetVertexDescription gave them, into the queue, which the flush that
    // called this is about to reuse. A draw queued after the flush (the description before it, the draw after) read
    // its vertices from there: as they were while the main thread hadn't yet written over them, else whatever commands
    // it had written since (#4741, seen with a stalled queue thread). They follow the copy, while no GPU buffer is
    // bound (a buffer's attributes are set again when its draw's description comes: bufferChanged)
    GLint bound = 0;
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &bound);
    if (bound != 0)
        return;
    for (unsigned int i = 0; i < VAT_MAX; i++)
    {
        const RQVertexAttributeDescription &attr = activeDesc.attributes[i];
        if (attr.enabled)
            glVertexAttribPointer(i, attr.count, RQVertexAttrFormatToGL(attr.format), attr.normalized, attr.stride,
                                  (const char *)ES2VertexBuffer::curCPUBuffer + attr.offset);
    }
}

void RQ_Command_rqVertexBufferCreate(char *&qData)
{
    ES2VertexBuffer *buff = RQ_PopFromQueue<ES2VertexBuffer *>(qData);
    glGenBuffers(1, &buff->bufferId);
    glBindBuffer(GL_ARRAY_BUFFER, buff->bufferId);
}

void RQ_Command_rqVertexBufferSelect(char *&qData)
{
    ES2VertexBuffer *buff = RQ_PopFromQueue<ES2VertexBuffer *>(qData);
    if (buff)
    {
        glBindBuffer(GL_ARRAY_BUFFER, buff->bufferId);
        ES2VertexBuffer::curCPUBuffer = NULL;
    }
    else
        glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void RQ_Command_rqVertexBufferUpdate(char *&qData)
{
    ES2VertexBuffer *buff = RQ_PopFromQueue<ES2VertexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        buff->SetData(dataPtr, size);
    }
}

void RQ_Command_rqVertexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    const void *dataPtr = RQ_GetDataQueue(qData, size);
    ES2VertexBuffer::curCPUBuffer = dataPtr;
    ES2VertexBuffer::curCPUSize = size;
}

void RQ_Command_rqVertexBufferDelete(char *&qData)
{
    ES2VertexBuffer *buff = RQ_PopFromQueue<ES2VertexBuffer *>(qData);
    glDeleteBuffers(1, &buff->bufferId);
    buff->bufferId = 0;
    delete buff;
}

class ES2IndexBuffer : public RQIndexBuffer
{
public:
    unsigned int size;
    GLuint bufferId;
    static const void *curCPUBuffer;
    static unsigned int curCPUSize;
    static void *safeCPUBuffer;
    static unsigned int safeCPUSize;

    ES2IndexBuffer(RQIndexBufferFormat f)
        : RQIndexBuffer(f),
          size(0),
          bufferId(0)
    {
    }
    ~ES2IndexBuffer() {}

    void SetData(const void *data, unsigned int withSize)
    {
        size = withSize;
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, withSize, data, GL_STATIC_DRAW);
    }
};

const void *ES2IndexBuffer::curCPUBuffer;
unsigned int ES2IndexBuffer::curCPUSize;
void *ES2IndexBuffer::safeCPUBuffer;
unsigned int ES2IndexBuffer::safeCPUSize;

RQIndexBuffer *RQIndexBuffer::RQ_BACKEND_MEMBER(Create)(RQIndexBufferFormat format, const void *data, unsigned int size)
{
    ES2IndexBuffer *ret = new ES2IndexBuffer(format);
    curBuffer = ret;
    renderQueue->QueueCommand(rqIndexBufferCreate);
    {
        const ES2IndexBuffer *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    ret->Update(data, size);
    return ret;
}

void RQIndexBuffer::RQ_BACKEND_MEMBER(SetSafe)()
{
    if (ES2IndexBuffer::curCPUBuffer == NULL)
        return;

    if (ES2IndexBuffer::safeCPUSize < ES2IndexBuffer::curCPUSize)
    {
        if (ES2IndexBuffer::safeCPUBuffer)
            free(ES2IndexBuffer::safeCPUBuffer);
        ES2IndexBuffer::safeCPUSize = ES2IndexBuffer::curCPUSize * 4 / 3;
        ES2IndexBuffer::safeCPUBuffer = malloc(ES2IndexBuffer::safeCPUSize);
    }
    memcpy(ES2IndexBuffer::safeCPUBuffer, ES2IndexBuffer::curCPUBuffer, ES2IndexBuffer::curCPUSize);
    ES2IndexBuffer::curCPUBuffer = ES2IndexBuffer::safeCPUBuffer;
}

void RQ_Command_rqIndexBufferCreate(char *&qData)
{
    ES2IndexBuffer *buff = RQ_PopFromQueue<ES2IndexBuffer *>(qData);
    glGenBuffers(1, &buff->bufferId);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buff->bufferId);
}

void RQ_Command_rqIndexBufferSelect(char *&qData)
{
    ES2IndexBuffer *buff = RQ_PopFromQueue<ES2IndexBuffer *>(qData);
    if (buff)
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buff->bufferId);
    else
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    ES2IndexBuffer::curCPUBuffer = NULL;
}

void RQ_Command_rqIndexBufferUpdate(char *&qData)
{
    ES2IndexBuffer *buff = RQ_PopFromQueue<ES2IndexBuffer *>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    if (size)
    {
        const void *dataPtr = RQ_GetDataQueue(qData, size);
        buff->SetData(dataPtr, size);
    }
}

void RQ_Command_rqIndexBufferCPU(char *&qData)
{
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    const void *dataPtr = RQ_GetDataQueue(qData, size);
    ES2IndexBuffer::curCPUBuffer = dataPtr;
    ES2IndexBuffer::curCPUSize = size;
}

void RQ_Command_rqIndexBufferDelete(char *&qData)
{
    ES2IndexBuffer *buff = RQ_PopFromQueue<ES2IndexBuffer *>(qData);
    glDeleteBuffers(1, &buff->bufferId);
    buff->bufferId = 0;
    delete buff;
}

class ES2VertexState : public RQVertexState
{
public:
    GLuint vaoId;

    ES2VertexState()
        : vaoId(0)
    {
    }
    ~ES2VertexState() {}
};

RQVertexState *RQVertexState::RQ_BACKEND_MEMBER(Create)(RQVertexBuffer *vBuffer, RQIndexBuffer *iBuffer,
                                     RQVertexBufferDescription *usingDesc)
{
    ES2VertexState *newState = new ES2VertexState();
    renderQueue->QueueCommand(rqVertexStateCreate);
    renderQueue->QueueData(&newState, sizeof(newState));
    renderQueue->QueueData(&vBuffer, sizeof(vBuffer));
    renderQueue->QueueData(&iBuffer, sizeof(iBuffer));
    renderQueue->QueueData(usingDesc, sizeof(RQVertexBufferDescription));
    renderQueue->ApplyQueued();
    return newState;
}

// Vertex states (vertex array objects) aren't implemented on ES2: these commands only read their arguments
void RQ_Command_rqVertexStateCreate(char *&qData)
{
    ES2VertexState *state = RQ_PopFromQueue<ES2VertexState *>(qData);
    ES2VertexBuffer *vBuffer = RQ_PopFromQueue<ES2VertexBuffer *>(qData);
    ES2IndexBuffer *iBuffer = RQ_PopFromQueue<ES2IndexBuffer *>(qData);
    const RQVertexBufferDescription &desc = *RQ_GetFromQueue<RQVertexBufferDescription>(qData);
}

void RQ_Command_rqVertexStateApply(char *&qData)
{
    ES2VertexState *state = RQ_PopFromQueue<ES2VertexState *>(qData);
}

void RQ_Command_rqVertexStateDelete(char *&qData)
{
    ES2VertexState *state = RQ_PopFromQueue<ES2VertexState *>(qData);
    delete state;
}

RQVertexBufferDescription activeDesc;

void RQ_Command_rqSetVertexDescription(char *&qData)
{
    unsigned int force = RQ_PopFromQueue<unsigned int>(qData) + invalidateActiveAttribs;
    const RQVertexBufferDescription &desc = *RQ_GetFromQueue<RQVertexBufferDescription>(qData);

    for (unsigned int i = 0; i < VAT_MAX; i++)
    {
        const RQVertexAttributeDescription &curAttr = desc.attributes[i];
        if (curAttr.enabled)
        {
            if (!activeDesc.attributes[i].enabled || invalidateActiveAttribs)
                glEnableVertexAttribArray(i);
            if (activeDesc.attributes[i] != curAttr || force || ES2VertexBuffer::curCPUBuffer)
                glVertexAttribPointer(i, curAttr.count, RQVertexAttrFormatToGL(curAttr.format), curAttr.normalized,
                                      curAttr.stride, (const char *)ES2VertexBuffer::curCPUBuffer + curAttr.offset);
        }
        else if (activeDesc.attributes[i].enabled || invalidateActiveAttribs)
            glDisableVertexAttribArray(i);
    }

    activeDesc = desc;
    invalidateActiveAttribs = false;
}

void RQ_Command_rqDrawIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);
    u_native off = (u_native)RQ_PopFromQueue<char *>(qData);
    GLvoid *offset = (char *)ES2IndexBuffer::curCPUBuffer + off;

    ES2BindActiveTextures();

    if (mode == RDM_TriStrip && ES2IndexBuffer::curCPUBuffer && ES2VertexBuffer::curCPUBuffer && RQHasCap(RQC_IsMali))
    {
        // unused attributes still need a valid pointer
        unsigned int stride = activeDesc.attributes[VAT_Position].stride;
        for (unsigned int i = 0; i < VAT_MAX; i++)
        {
            const RQVertexAttributeDescription &curAttr = activeDesc.attributes[i];
            if (!curAttr.enabled)
            {
                glVertexAttribPointer(i, 3, GL_FLOAT, GL_FALSE, stride, ES2VertexBuffer::curCPUBuffer);
                glDisableVertexAttribArray(i);
            }
        }
    }

    switch (mode)
    {
    case RDM_Tris:
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT, offset);
        break;
    case RDM_TriStrip:
        glDrawElements(GL_TRIANGLE_STRIP, count, GL_UNSIGNED_SHORT, offset);
        break;
    case RDM_TriFan:
        glDrawElements(GL_TRIANGLE_FAN, count, GL_UNSIGNED_SHORT, offset);
        break;
    case RDM_Quads:
        // original bug: every quad is drawn from the same place, count bytes past offset, instead of quad i's indices
        for (unsigned int i = 0; i < count; i += 4)
            glDrawElements(GL_TRIANGLE_FAN, 4, GL_UNSIGNED_SHORT, (char *)offset + count);
        break;
    case RDM_Lines:
        glDrawElements(GL_LINES, count, GL_UNSIGNED_SHORT, offset);
        break;
    case RDM_LineStrip:
        glDrawElements(GL_LINE_STRIP, count, GL_UNSIGNED_SHORT, offset);
        break;
    }
}

void RQ_Command_rqDrawNonIndexed(char *&qData)
{
    RQDrawMode mode = (RQDrawMode)RQ_PopFromQueue<unsigned int>(qData);
    unsigned int first = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int count = RQ_PopFromQueue<unsigned int>(qData);

    ES2BindActiveTextures();

    switch (mode)
    {
    case RDM_Tris:
        glDrawArrays(GL_TRIANGLES, first, count);
        break;
    case RDM_TriStrip:
        glDrawArrays(GL_TRIANGLE_STRIP, first, count);
        break;
    case RDM_TriFan:
        glDrawArrays(GL_TRIANGLE_FAN, first, count);
        break;
    case RDM_Quads:
        for (unsigned int i = 0; i < count; i += 4)
            glDrawArrays(GL_TRIANGLE_FAN, first + i, 4);
        break;
    case RDM_Lines:
        glDrawArrays(GL_LINES, first, count);
        break;
    case RDM_LineStrip:
        glDrawArrays(GL_LINE_STRIP, first, count);
        break;
    }
}
