// Partial: declarations are added as decompiled units need them.
#pragma once

#include "RQBackendNames.h"

#include <string.h>
#include "RQEnums.h"

struct RQVertexAttributeDescription
{
    bool enabled;
    bool normalized;
    unsigned int count;
    unsigned int stride;
    unsigned int offset;
    RQVertexAttributeFormat format;
    RQVertexAttributeDescription()
        : enabled(false)
    {
    }
    bool operator!=(const RQVertexAttributeDescription &other) const
    {
        return memcmp(this, &other, sizeof(RQVertexAttributeDescription)) != 0;
    }
};

struct RQVertexBufferDescription
{
    RQVertexAttributeDescription attributes[VAT_MAX];
    // the bodies are from their users (emu_glEndInternal)
    void SetAttribute(RQVertexAttributeType type, unsigned int count, RQVertexAttributeFormat format, bool norm,
                      unsigned int stride, unsigned int offset)
    {
        attributes[type].enabled = true;
        attributes[type].count = count;
        attributes[type].format = format;
        attributes[type].normalized = norm;
        attributes[type].stride = stride;
        attributes[type].offset = offset;
    }
    void DisableAttribute(RQVertexAttributeType type) { attributes[type].enabled = false; }
    bool operator!=(const RQVertexBufferDescription &other) const
    {
        return memcmp(this, &other, sizeof(RQVertexBufferDescription)) != 0;
    }
};

class RQVertexBuffer
{
public:
    static RQVertexBuffer *curBuffer;

protected:
    virtual ~RQVertexBuffer() {}

public:
    void Update(const void *data, unsigned int size);
    static RQVertexBuffer *RQ_BACKEND_MEMBER(Create)(const void *data, unsigned int size);
    static void Set(RQVertexBuffer *buffer);
    static void Set(const void *data, unsigned int size, void (*QueueCPUData)());
    static void Delete(RQVertexBuffer *toDelete);
    static void RQ_BACKEND_MEMBER(SetSafe)();
};

class RQIndexBuffer
{
public:
    static RQIndexBuffer *curBuffer;

protected:
    RQIndexBufferFormat format;
    RQIndexBuffer(RQIndexBufferFormat withFormat)
        : format(withFormat)
    {
    }
    virtual ~RQIndexBuffer() {}

public:
    void Update(const void *data, unsigned int size);
    static RQIndexBuffer *RQ_BACKEND_MEMBER(Create)(RQIndexBufferFormat format, const void *data, unsigned int size);
    static void Set(RQIndexBuffer *buffer);
    static void Set(const void *data, unsigned int size);
    static void Delete(RQIndexBuffer *toDelete);
    static void RQ_BACKEND_MEMBER(SetSafe)();
};

class RQVertexState
{
public:
    static RQVertexState *curState;

protected:
    virtual ~RQVertexState() {}

public:
    static RQVertexState *RQ_BACKEND_MEMBER(Create)(RQVertexBuffer *vBuffer, RQIndexBuffer *iBuffer, RQVertexBufferDescription *usingDesc);
    static void Delete(RQVertexState *state);
    static void Apply(RQVertexState *state);
};

// defined in RQBuffer.cpp
void RQSetDescription(const RQVertexBufferDescription &desc);
