#include <stdlib.h>
#include <string.h>
#include "RQES2.h"
#include "../RQTexture.h"
#include "../RQRenderTarget.h"
#include "../RQVector.h"
#include "../../../../OSWrapper/OS_BASE/LIB/LIBArray.h"
#include "../../../../OSWrapper/OS_BASE/OS/OSSystem.h"
#include "../../../../glue/renderer_glue.h"  // PC: rqTextureFromBackBuffer

// defined in src/texdb/batexdb_runtime.cpp
bool IsLowSpecDevice();
// defined in RQES2ATCConversion.cpp (PC: as it defines them, DXT1's, DXT3's and DXT5's converting in place, with no
// result: MSVC's names have the return type, which the Windows exe's link checks, #4688)
void ATCConvertFromDXT1(int w, int h, void *data);
void *ATCConvertFromDXT1A(int w, int h, void *data);
void ATCConvertFromDXT3(int w, int h, void *data);
void ATCConvertFromDXT5(int w, int h, void *data);
// defined in gl2toes2
void wrapped_glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height,
                                    GLsizei imageSize, const void *data);

struct ES2Resource
{
    unsigned int resourceSize;
    GLuint id;
};

class ES2ResourceContainer
{
public:
    OSArray<ES2Resource> availableResources;
    int maxUnusedSize;
    int curSize;

public:
    ES2ResourceContainer(unsigned int maxSize);
    GLuint GetResource(unsigned int size);
    void PutResource(GLuint id, unsigned int size);
    void Cleanup();

protected:
    virtual void DeleteResource(GLuint) = 0;
};

class ES2TextureContainer : public ES2ResourceContainer
{
public:
    ES2TextureContainer()
        : ES2ResourceContainer(0)
    {
    }

protected:
    virtual void DeleteResource(GLuint id) { glDeleteTextures(1, &id); }
};

// A pool of freed GL objects for reuse: an exact size match first, else one at most half as big again
GLuint ES2ResourceContainer::GetResource(unsigned int size)
{
    for (unsigned int i = 0; i < availableResources.n(); i++)
    {
        if (availableResources[i].resourceSize == size)
        {
            GLuint ret = availableResources[i].id;
            curSize -= size;
            availableResources.RemoveUnordered(i);
            return ret;
        }
    }
    for (unsigned int i = 0; i < availableResources.n(); i++)
    {
        if (availableResources[i].resourceSize > size && availableResources[i].resourceSize <= size * 3 / 2)
        {
            GLuint ret = availableResources[i].id;
            curSize -= availableResources[i].resourceSize;
            availableResources.RemoveUnordered(i);
            return ret;
        }
    }
    return 0;
}

// Resources of a quarter of the pool or more aren't kept; to make room, random ones are evicted
void ES2ResourceContainer::PutResource(GLuint id, unsigned int size)
{
    if (size >= maxUnusedSize / 4)
    {
        DeleteResource(id);
        return;
    }
    while (availableResources.n() && curSize + size > maxUnusedSize)
    {
        int toDelete = abs(rand()) % availableResources.n();
        curSize -= availableResources[toDelete].resourceSize;
        DeleteResource(availableResources[toDelete].id);
        availableResources.RemoveUnordered(toDelete);
    }
    curSize += size;
    ES2Resource newResource;
    newResource.resourceSize = size;
    newResource.id = id;
    availableResources.Add(newResource);
}

void ES2ResourceContainer::Cleanup()
{
    curSize = 0;
    for (int i = 0; i < availableResources.n(); i++)
        DeleteResource(availableResources[i].id);
    availableResources.Clear();
}

ES2ResourceContainer::ES2ResourceContainer(unsigned int maxSize)
    : maxUnusedSize(maxSize),
      curSize(0)
{
}

ES2TextureContainer es2TexPool;

void ES2InitTextures()
{
    es2TexPool.maxUnusedSize = IsLowSpecDevice() ? 0x100000 : 0x400000;
}

void RQ_Command_rqCleanup(char *&qData)
{
    es2TexPool.Cleanup();
}

RQTextureFormat GetES2TargetFormat(RQRenderTarget *forTarget)
{
    return forTarget->GetColorType() == TCT_RGB_565 ? TF_RGB_565 : TF_RGBA_8888;
}

class ES2Texture : public RQTexture
{
public:
    static GLuint curActiveTexture;
    static GLuint boundTextures[8];
    static GLuint activeTextures[3];
    GLuint texID;

    ES2Texture(RQTextureFormat f, unsigned int w, unsigned int h, bool mips)
        : RQTexture(f, w, h, mips),
          texID(0)
    {
    }
    ES2Texture(RQRenderTarget *forTarget, unsigned int w, unsigned int h)
        : RQTexture(GetES2TargetFormat(forTarget), w, h, false),
          texID(0)
    {
        target = forTarget;
    }
    virtual ~ES2Texture()
    {
        for (unsigned int i = 0; i < 8; i++)
        {
            if (boundTextures[i] == texID && boundTextures[i])
                BindTexture(0, i, true);
        }
        for (unsigned int i = 0; i < 3; i++)
        {
            if (activeTextures[i] == texID)
                activeTextures[i] = 0;
        }
        if (target)
            glDeleteTextures(1, &texID);
        else
            es2TexPool.PutResource(texID, GetTextureSize(width, height, format));
    }
    virtual void UploadMip(unsigned int mipLevel, const void *data)
    {
        unsigned int mipsize = GetMipSize(mipLevel);
        // The pixels go into the queue when they fit; else the queue gets the caller's pointer and is flushed, so
        // the render thread has read them before this returns. The data size word (0 for a pointer) tells
        // rqTextureMip which
        if (renderQueue->HasFree(mipsize + 64))
        {
            renderQueue->QueueCommand(rqTextureMip);
            {
                // the original's type (the DWARF's), though this is a texture
                const ES2Shader *send = (const ES2Shader *)this;
                renderQueue->QueueData(&send, sizeof(send));
            }
            {
                const unsigned int send = mipLevel;
                renderQueue->QueueData(&send, sizeof(send));
            }
            {
                const unsigned int send = mipsize;
                renderQueue->QueueData(&send, sizeof(send));
            }
            unsigned int oldSize = mipsize;
            if (mipsize & 3)
                mipsize = (mipsize + 3) & ~3;
            renderQueue->QueueData(&mipsize, sizeof(mipsize));
            renderQueue->QueueDataAligned(data, oldSize);
            renderQueue->ApplyQueued();
        }
        else
        {
            renderQueue->QueueCommand(rqTextureMip);
            {
                const ES2Texture *send = this;
                renderQueue->QueueData(&send, sizeof(send));
            }
            {
                const unsigned int send = mipLevel;
                renderQueue->QueueData(&send, sizeof(send));
            }
            {
                const unsigned int send = mipsize;
                renderQueue->QueueData(&send, sizeof(send));
            }
            {
                const unsigned int send = 0;
                renderQueue->QueueData(&send, sizeof(send));
            }
            renderQueue->QueueDataAligned(&data, sizeof(data));
            renderQueue->ApplyQueued();
            renderQueue->Flush();
        }
    }
    virtual void Select(unsigned int slot)
    {
        selected[slot] = this;
        renderQueue->QueueCommand(rqSelectTexture);
        {
            const ES2Texture *send = this;
            renderQueue->QueueData(&send, sizeof(send));
        }
        {
            const unsigned int send = slot;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
    }
    static void SetActiveTextureSlot(GLuint slotID)
    {
        if (curActiveTexture != slotID)
        {
            glActiveTexture(GL_TEXTURE0 + slotID);
            curActiveTexture = slotID;
        }
    }
    static void BindTexture(GLuint id, GLuint slotID, bool force)
    {
        if (force || boundTextures[slotID] != id)
        {
            SetActiveTextureSlot(slotID);
            glBindTexture(GL_TEXTURE_2D, id);
            boundTextures[slotID] = id;
        }
    }
    static void SetActiveTexture(GLuint id, GLuint slotID) { activeTextures[slotID] = id; }
    static void BindActiveTextures()
    {
        for (int i = 0; i < 3; i++)
        {
            if (activeTextures[i])
                BindTexture(activeTextures[i], i, false);
        }
    }
};

GLuint ES2Texture::curActiveTexture = 0xff;
GLuint ES2Texture::boundTextures[8] = {(GLuint)-1, (GLuint)-1, (GLuint)-1, (GLuint)-1,
                                       (GLuint)-1, (GLuint)-1, (GLuint)-1, (GLuint)-1};
GLuint ES2Texture::activeTextures[3];

void ES2BindActiveTextures()
{
    ES2Texture::BindActiveTextures();
}

RQTexture *RQTexture::RQ_BACKEND_MEMBER(Create)(RQTextureFormat f, unsigned int w, unsigned int h, bool mips)
{
    ES2Texture *ret = new ES2Texture(f, w, h, mips);
    renderQueue->QueueCommand(rqInitTexture);
    {
        const ES2Texture *send = ret;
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
        const ES2Texture *send = (ES2Texture *)toDelete;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

void RQ_Command_rqInitTexture(char *&qData)
{
    ES2Texture *tex = RQ_PopFromQueue<ES2Texture *>(qData);
    tex->texID = es2TexPool.GetResource(RQTexture::GetTextureSize(tex->GetWidth(), tex->GetHeight(), tex->GetFormat()));
    if (!tex->texID)
        glGenTextures(1, &tex->texID);
    // Unit 5 is a scratch unit for uploads and parameter changes, away from the 3 units draws use
    ES2Texture::BindTexture(tex->texID, 5, true);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (RQHasCap(RQC_Aniso))
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 2.0f);
}

void RQ_Command_rqDeleteTexture(char *&qData)
{
    ES2Texture *toDelete = RQ_PopFromQueue<ES2Texture *>(qData);
    delete toDelete;
}

void RQ_Command_rqSelectTexture(char *&qData)
{
    ES2Texture *tex = RQ_PopFromQueue<ES2Texture *>(qData);
    unsigned int slot = RQ_PopFromQueue<unsigned int>(qData);
    ES2Texture::SetActiveTexture(tex->texID, slot);
}

void RQ_Command_rqTextureMipMode(char *&qData)
{
    ES2Texture *tex = RQ_PopFromQueue<ES2Texture *>(qData);
    RQMipMode mode = (RQMipMode)RQ_PopFromQueue<unsigned int>(qData);
    ES2Texture::BindTexture(tex->texID, 5, true);
    switch (mode)
    {
    case MM_None:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        break;
    case MM_NearestLinear:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        break;
    case MM_LinearLinear:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        break;
    }
}

void RQ_Command_rqTextureAniso(char *&qData)
{
    ES2Texture *tex = RQ_PopFromQueue<ES2Texture *>(qData);
    RQAnisoMode anisoMode = (RQAnisoMode)RQ_PopFromQueue<unsigned int>(qData);
    ES2Texture::BindTexture(tex->texID, 5, true);
    switch (anisoMode)
    {
    case AM_Normal:
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 2.0f);
        break;
    case AM_High:
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 4.0f);
        break;
    }
}

void RQ_Command_rqTextureWrap(char *&qData)
{
    ES2Texture *tex = RQ_PopFromQueue<ES2Texture *>(qData);
    RQWrapMode wrapX = (RQWrapMode)RQ_PopFromQueue<unsigned int>(qData);
    RQWrapMode wrapY = (RQWrapMode)RQ_PopFromQueue<unsigned int>(qData);
    ES2Texture::BindTexture(tex->texID, 5, true);
    switch (wrapX)
    {
    case WM_Clamp:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        break;
    case WM_Repeat:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        break;
    }
    switch (wrapY)
    {
    case WM_Clamp:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        break;
    case WM_Repeat:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        break;
    }
}

struct ES2TexFormatInfo
{
    RQTextureFormat sanityCheck;
    bool isCompressed;
    GLenum format;
    GLenum type;
};

ES2TexFormatInfo formatTable[19] = {
    {TF_RGBA_8888, false, GL_RGBA, GL_UNSIGNED_BYTE},
    {TF_RGB_888, false, GL_RGB, GL_UNSIGNED_BYTE},
    {TF_RGB_565, false, GL_RGB, GL_UNSIGNED_SHORT_5_6_5},
    {TF_RGBA_5551, false, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1},
    {TF_RGBA_4444, false, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4},
    {TF_L_8, false, GL_LUMINANCE, GL_UNSIGNED_BYTE},
    {TF_LA_88, false, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE},
    {TF_DXT1, true, GL_RGB, GL_COMPRESSED_RGB_S3TC_DXT1_EXT},
    {TF_DXT1A, true, GL_RGBA, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT},
    {TF_DXT3, true, GL_RGBA, GL_COMPRESSED_RGBA_S3TC_DXT3_EXT},
    {TF_DXT5, true, GL_RGBA, GL_COMPRESSED_RGBA_S3TC_DXT5_EXT},
    {TF_ATC_NoAlpha, true, GL_RGB, GL_ATC_RGB_AMD},
    {TF_ATC_InterpAlpha, true, GL_RGBA, GL_ATC_RGBA_INTERPOLATED_ALPHA_AMD},
    {TF_ATC_ExplicitAlpha, true, GL_RGBA, GL_ATC_RGBA_EXPLICIT_ALPHA_AMD},
    {TF_PVR_2BPP_RGB, true, GL_RGB, GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG},
    {TF_PVR_2BPP_RGBA, true, GL_RGBA, GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG},
    {TF_PVR_4BPP_RGB, true, GL_RGB, GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG},
    {TF_PVR_4BPP_RGBA, true, GL_RGBA, GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG},
    {TF_ETC1, true, GL_RGB, GL_ETC1_RGB8_OES},
};

// PC: the mips' upload buffer (#5722). A streamed texture dictionary's conversion sometimes took 0.1-0.9 s on GL (never
// on Vulkan): the queue's thread was in the kernel for that long inside a glCompressedTexImage2D, and the main thread
// waited for it (UploadMip's flush, or the frame's Finish). Mesa copies each mip given from client memory through a
// staging buffer of its own, and now and then that needs a new 2 MB GTT buffer object, whose pages the kernel has to
// find in one piece: when memory is short or fragmented, it compacts memory first (seen: the thread running in the
// kernel and the system's compact_stall count going up in each stall; 14 of a drive's 195 GTT allocations took 5-30 ms
// and others up to 0.9 s, while none of its VRAM allocations took over 1 ms). Vulkan's backend copies mips through
// staging memory it allocated once (rq/vulkan/RQVKMemory.cpp), so it never stalled. Now GL's does too: a pixel unpack
// buffer made at the first upload, used as a ring of four parts, each part's reuse waiting on a fence set when the
// ring left it (a wait only while the GPU is three parts behind). The mip is copied into the ring and uploaded from
// it, the same bytes as before. A mip bigger than a part, or a context without GL ES 3.0's (or desktop GL 3.2's)
// buffer mapping and fences, is uploaded from client memory as before
namespace {

const unsigned kUploadPartSize = 4 * 1024 * 1024;
const unsigned kUploadParts = 4;

// GL ES 3.0's (gl3.h), which the ES 2 headers don't have; the functions are looked up, as RQES2Shader.cpp's are
const GLenum kPixelUnpackBuffer = 0x88EC;     // GL_PIXEL_UNPACK_BUFFER
const GLenum kStreamDraw = 0x88E0;            // GL_STREAM_DRAW
const GLbitfield kMapWrite = 0x0002;          // GL_MAP_WRITE_BIT
const GLbitfield kMapInvalidateRange = 0x0004;  // GL_MAP_INVALIDATE_RANGE_BIT
const GLbitfield kMapUnsynchronized = 0x0020;   // GL_MAP_UNSYNCHRONIZED_BIT
const GLenum kSyncGpuCommandsComplete = 0x9117;  // GL_SYNC_GPU_COMMANDS_COMPLETE
const GLbitfield kSyncFlushCommands = 0x00000001;  // GL_SYNC_FLUSH_COMMANDS_BIT
const GLenum kTimeoutExpired = 0x911B;        // GL_TIMEOUT_EXPIRED
typedef void *UploadSync;                     // GLsync
typedef void *(GL_APIENTRYP MapBufferRangeFunction)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
typedef GLboolean(GL_APIENTRYP UnmapBufferFunction)(GLenum);
typedef UploadSync(GL_APIENTRYP FenceSyncFunction)(GLenum, GLbitfield);
typedef GLenum(GL_APIENTRYP ClientWaitSyncFunction)(UploadSync, GLbitfield, unsigned long long);
typedef void(GL_APIENTRYP DeleteSyncFunction)(UploadSync);

struct UploadRing
{
    bool checked, on;
    GLuint buffer;
    unsigned part, offset;
    UploadSync fences[kUploadParts];
    MapBufferRangeFunction mapBufferRange;
    UnmapBufferFunction unmapBuffer;
    FenceSyncFunction fenceSync;
    ClientWaitSyncFunction clientWaitSync;
    DeleteSyncFunction deleteSync;
};
UploadRing uploadRing;

// GL ES 3.0 or later, or desktop GL 3.2 or later (the Windows exe's context)
bool UploadRingVersionOK()
{
    const char *version = (const char *)glGetString(GL_VERSION);
    if (!version)
        return false;
    int major = 0, minor = 0;
    if (strncmp(version, "OpenGL ES ", 10) == 0)
        return sscanf(version + 10, "%d.%d", &major, &minor) == 2 && major >= 3;
    return sscanf(version, "%d.%d", &major, &minor) == 2 && (major > 3 || (major == 3 && minor >= 2));
}

bool UploadRingOn()
{
    UploadRing &ring = uploadRing;
    if (ring.checked)
        return ring.on;
    ring.checked = true;
    if (!UploadRingVersionOK())
        return false;
    ring.mapBufferRange = (MapBufferRangeFunction)eglGetProcAddress("glMapBufferRange");
    ring.unmapBuffer = (UnmapBufferFunction)eglGetProcAddress("glUnmapBuffer");
    ring.fenceSync = (FenceSyncFunction)eglGetProcAddress("glFenceSync");
    ring.clientWaitSync = (ClientWaitSyncFunction)eglGetProcAddress("glClientWaitSync");
    ring.deleteSync = (DeleteSyncFunction)eglGetProcAddress("glDeleteSync");
    if (!ring.mapBufferRange || !ring.unmapBuffer || !ring.fenceSync || !ring.clientWaitSync || !ring.deleteSync)
        return false;
    glGenBuffers(1, &ring.buffer);
    glBindBuffer(kPixelUnpackBuffer, ring.buffer);
    glBufferData(kPixelUnpackBuffer, kUploadPartSize * kUploadParts, NULL, kStreamDraw);
    glBindBuffer(kPixelUnpackBuffer, 0);
    ring.on = true;
    return true;
}

// the mip's bytes copied into the ring, which is left bound with the copy's offset returned for the upload's pointer;
// false (nothing bound) when the mip goes from client memory
bool UploadRingCopy(const void *data, unsigned size, const void *&at)
{
    UploadRing &ring = uploadRing;
    if (size > kUploadPartSize || !UploadRingOn())
        return false;
    glBindBuffer(kPixelUnpackBuffer, ring.buffer);
    if (ring.offset + size > kUploadPartSize)
    {
        // the part is done with: a fence after its last upload, and the next part waited for if the GPU still reads it
        ring.fences[ring.part] = ring.fenceSync(kSyncGpuCommandsComplete, 0);
        ring.part = (ring.part + 1) % kUploadParts;
        ring.offset = 0;
        if (UploadSync fence = ring.fences[ring.part])
        {
            while (ring.clientWaitSync(fence, kSyncFlushCommands, 100000000ull) == kTimeoutExpired)
                ;
            ring.deleteSync(fence);
            ring.fences[ring.part] = NULL;
        }
    }
    unsigned offset = ring.part * kUploadPartSize + ring.offset;
    void *mapped = ring.mapBufferRange(kPixelUnpackBuffer, offset, size,
                                       kMapWrite | kMapInvalidateRange | kMapUnsynchronized);
    if (!mapped)
    {
        glBindBuffer(kPixelUnpackBuffer, 0);
        return false;
    }
    memcpy(mapped, data, size);
    ring.unmapBuffer(kPixelUnpackBuffer);
    ring.offset += (size + 255) & ~255u;
    at = (const void *)(size_t)offset;
    return true;
}

}  // namespace

void RQ_Command_rqTextureMip(char *&qData)
{
    ES2Texture *tex = RQ_PopFromQueue<ES2Texture *>(qData);
    unsigned int level = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int size = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int dataSize = RQ_PopFromQueue<unsigned int>(qData);
    const void *imgData;
    if (dataSize)
        imgData = RQ_GetDataQueue(qData, size);
    else
        imgData = RQ_PopFromQueueAligned<const void *>(qData);
    const void *queueData = imgData;
    ES2Texture::BindTexture(tex->texID, 5, true);
    unsigned int physX = RQMax(tex->GetWidth() >> level, 1u);
    unsigned int physY = RQMax(tex->GetHeight() >> level, 1u);
    ES2TexFormatInfo info = formatTable[tex->GetFormat()];
    if (info.isCompressed)
    {
        // DXT data is converted in place to ATC on GPUs with ATC (DXT1A to a new block with explicit alpha, twice
        // the size); with neither, wrapped_glCompressedTexImage2D converts it to a format the GPU has
        if (RQHasCap(RQC_ATC))
        {
            switch (tex->GetFormat())
            {
            case TF_DXT1:
                ATCConvertFromDXT1(physX, physY, (void *)imgData);
                info.type = GL_ATC_RGB_AMD;
                break;
            case TF_DXT1A:
                imgData = ATCConvertFromDXT1A(physX, physY, (void *)imgData);
                size *= 2;
                info.type = GL_ATC_RGBA_EXPLICIT_ALPHA_AMD;
                break;
            case TF_DXT3:
                ATCConvertFromDXT3(physX, physY, (void *)imgData);
                info.type = GL_ATC_RGBA_EXPLICIT_ALPHA_AMD;
                break;
            case TF_DXT5:
                ATCConvertFromDXT5(physX, physY, (void *)imgData);
                info.type = GL_ATC_RGBA_INTERPOLATED_ALPHA_AMD;
                break;
            default:
                break;
            }
        }
        if (!RQHasCap(RQC_DXT) && !RQHasCap(RQC_ATC) && tex->GetFormat() >= TF_DXT1 && tex->GetFormat() <= TF_DXT5)
            wrapped_glCompressedTexImage2D(GL_TEXTURE_2D, level, info.type, physX, physY, size, imgData);
        else
        {
            // the size of PVRTC 4bpp RGBA's mips is recomputed (8x8 at least) rather than taken from the queue
            if (info.type == GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG)
            {
                int newSize = (RQMax((int)physX, 8) * RQMax((int)physY, 8) * 4 + 7) / 8;
                size = newSize;
            }
            const void *from = imgData;
            bool ring = UploadRingCopy(imgData, size, from);
            glCompressedTexImage2D(GL_TEXTURE_2D, level, info.type, physX, physY, 0, size, from);
            if (ring)
                glBindBuffer(kPixelUnpackBuffer, 0);
        }
    }
    else
    {
        const void *from = imgData;
        bool ring = UploadRingCopy(imgData, size, from);
        glTexImage2D(GL_TEXTURE_2D, level, info.format, physX, physY, 0, info.format, info.type, from);
        if (ring)
            glBindBuffer(kPixelUnpackBuffer, 0);
    }
    if (queueData != imgData)
        free((void *)imgData);
}

class ES2RenderTarget : public RQRenderTarget
{
public:
    GLuint colorBuffer;
    GLuint depthBuffer;
    GLuint frameBuffer;
    static GLuint backBuffer;

    ES2RenderTarget(unsigned int width, unsigned int height, RQTargetColorType colorType, RQTargetDepthType depthType)
        : RQRenderTarget(colorType, depthType),
          colorBuffer(0),
          depthBuffer(0),
          frameBuffer(0)
    {
        targetTexture = new ES2Texture(this, width, height);
    }
    ES2RenderTarget(unsigned int width, unsigned int height, RQTargetColorType colorType, ES2RenderTarget *shared)
        : RQRenderTarget(colorType, shared->GetDepthType()),
          colorBuffer(0),
          depthBuffer(0),
          frameBuffer(0)
    {
        sharedDepth = shared;
        targetTexture = new ES2Texture(this, width, height);
    }
    static void ResolveBackBuffer()
    {
        if (backBuffer == (GLuint)-1)
        {
            GLuint currentBuffer;
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, (GLint *)&currentBuffer);
            backBuffer = currentBuffer;
        }
    }
};

GLuint ES2RenderTarget::backBuffer = (GLuint)-1;
static float curClearDepth = -1.0f;
static int curClearStencil = -1;
static ES2RenderTarget *currentTarget;

RQRenderTarget *RQRenderTarget::RQ_BACKEND_MEMBER(Create)(unsigned int width, unsigned int height, RQTargetColorType colorType,
                                       RQTargetDepthType depthType)
{
    ES2RenderTarget *ret = new ES2RenderTarget(width, height, colorType, depthType);
    renderQueue->QueueCommand(rqTargetCreate);
    {
        const ES2RenderTarget *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    return ret;
}

RQRenderTarget *RQRenderTarget::RQ_BACKEND_MEMBER(Create)(unsigned int width, unsigned int height, RQTargetColorType colorType,
                                       RQRenderTarget *sharedDepth)
{
    ES2RenderTarget *ret = new ES2RenderTarget(width, height, colorType, (ES2RenderTarget *)sharedDepth);
    renderQueue->QueueCommand(rqTargetCreate);
    {
        const ES2RenderTarget *send = ret;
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
            const ES2RenderTarget *send = (ES2RenderTarget *)toSelect;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
        // culling is turned off while a square target is selected, back on otherwise
        if (toSelect && toSelect->GetWidth() == toSelect->GetHeight())
        {
            renderQueue->QueueCommand(rqDisableCull);
            {
                const unsigned int send = 1;
                renderQueue->QueueData(&send, sizeof(send));
            }
            renderQueue->ApplyQueued();
        }
        else
        {
            renderQueue->QueueCommand(rqDisableCull);
            {
                const unsigned int send = 0;
                renderQueue->QueueData(&send, sizeof(send));
            }
            renderQueue->ApplyQueued();
        }
    }
}

void RQRenderTarget::RQ_BACKEND_MEMBER(Delete)(RQRenderTarget *toDelete)
{
    if (selected == toDelete)
    {
        renderQueue->QueueCommand(rqTargetSelect);
        {
            const ES2RenderTarget *send = NULL;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
        selected = NULL;
    }
    renderQueue->QueueCommand(rqTargetDelete);
    {
        const ES2RenderTarget *send = (ES2RenderTarget *)toDelete;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

// Smooth Gradients (#5614, ../../../../glue/smooth_glsl.h): the render targets' textures (the camera textures the post
// effects draw through and copy the back buffer into) are RGBA16 unorm while it has 16-bit targets, as the back
// buffer is (rwmbr_gl.cpp): unorm clamps at every write as PC's 8-bit targets do. A "565" target's texture had GL_RGB,
// whose alpha samples as 1: the swizzle keeps that. The live targets, so the row's change makes their textures again
#ifndef GL_RGBA16_EXT
#define GL_RGBA16_EXT 0x805B
#endif
#ifndef GL_TEXTURE_SWIZZLE_A
#define GL_TEXTURE_SWIZZLE_A 0x8E45
#endif
static bool targetsHighPrecision;
static OSArray<ES2RenderTarget *> liveTargets;

// the target's texture's storage (bound) at its size, 16 or 8 bits a channel
static void TargetTextureStorage(ES2RenderTarget *target, unsigned int width, unsigned int height)
{
    if (targetsHighPrecision)
    {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16_EXT, width, height, 0, GL_RGBA, GL_UNSIGNED_SHORT, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, target->GetColorType() == TCT_RGB_565 ? GL_ONE : GL_ALPHA);
    }
    else if (target->GetColorType() == TCT_RGB_565)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    else
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
}

void ES2TargetsSetHighPrecision(bool on)
{
    if (on == targetsHighPrecision)
        return;
    targetsHighPrecision = on;
    GLuint currentBuffer;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, (GLint *)&currentBuffer);
    for (unsigned int i = 0; i < liveTargets.n(); i++)
    {
        ES2RenderTarget *target = liveTargets[i];
        ES2Texture *texture = (ES2Texture *)target->GetTexture();
        ES2Texture::BindTexture(texture->texID, 5, true);
        if (!on)
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
        TargetTextureStorage(target, texture->GetWidth(), texture->GetHeight());
        // cleared, as a new target is
        glBindFramebuffer(GL_FRAMEBUFFER, target->frameBuffer);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, currentBuffer);
}

void RQ_Command_rqTargetCreate(char *&qData)
{
    ES2RenderTarget *target = RQ_PopFromQueue<ES2RenderTarget *>(qData);
    ES2Texture *texture = (ES2Texture *)target->GetTexture();
    const unsigned int width = texture->GetWidth();
    const unsigned int height = texture->GetHeight();
    ES2RenderTarget::ResolveBackBuffer();
    GLuint currentBuffer;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, (GLint *)&currentBuffer);
    if (!target->GetSharedDepth())
    {
        if (target->GetDepthType() != TDT_None)
        {
            glGenRenderbuffers(1, &target->depthBuffer);
            glBindRenderbuffer(GL_RENDERBUFFER, target->depthBuffer);
            switch (target->GetDepthType())
            {
            case TDT_LowAcc:
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);
                break;
            case TDT_HighAcc:
                if (RQHasCap(RQC_NonLinearZ))
                    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16_NONLINEAR_NV, width, height);
                else if (RQHasCap(RQC_Depth24))
                    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24_OES, width, height);
                else
                    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);
                break;
            default:
                break;
            }
        }
    }
    glGenRenderbuffers(1, &target->colorBuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, target->colorBuffer);
    if (target->GetColorType() == TCT_RGB_565 || !RQHasCap(RQC_RenderRGBA8))
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGB565, width, height);
    else
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8_OES, width, height);
    glGenFramebuffers(1, &target->frameBuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, target->frameBuffer);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, target->colorBuffer);
    if (target->GetSharedDepth())
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  ((ES2RenderTarget *)target->GetSharedDepth())->depthBuffer);
    else if (target->GetDepthType() != TDT_None)
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, target->depthBuffer);
    glGenTextures(1, &texture->texID);
    ES2Texture::BindTexture(texture->texID, 5, true);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    TargetTextureStorage(target, width, height);
    liveTargets.Add(target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->texID, 0);
    GLenum result = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, currentBuffer);
}

void RQ_Command_rqTargetSelect(char *&qData)
{
    ES2RenderTarget *target = RQ_PopFromQueue<ES2RenderTarget *>(qData);
    currentTarget = target;
    if (!target)
    {
        ES2RenderTarget::ResolveBackBuffer();
        glBindFramebuffer(GL_FRAMEBUFFER, ES2RenderTarget::backBuffer);
        glViewport(0, 0, OS_ScreenGetWidth(), OS_ScreenGetHeight());
    }
    else
    {
        glBindFramebuffer(GL_FRAMEBUFFER, target->frameBuffer);
        glViewport(0, 0, target->GetWidth(), target->GetHeight());
    }
}

void RQ_Command_rqTargetDelete(char *&qData)
{
    ES2RenderTarget *target = RQ_PopFromQueue<ES2RenderTarget *>(qData);
    for (unsigned int i = 0; i < liveTargets.n(); i++)
        if (liveTargets[i] == target)
        {
            liveTargets.Remove(i);
            break;
        }
    if (target->GetTexture())
        delete target->GetTexture();
    glDeleteFramebuffers(1, &target->frameBuffer);
    glDeleteRenderbuffers(1, &target->colorBuffer);
    glDeleteRenderbuffers(1, &target->depthBuffer);
    delete target;
}

// PC: CPostEffects::Render copies the camera into its front buffer each frame (RwRasterRenderFast). Android's driver
// copies on the CPU (basprigl.cpp's OpenGLLockAndCopyRasters): the camera read back a row at a time, each row a
// flush of the queue, then the texture uploaded again, which stalled the game on every frame (#4645). D3D9's copy is
// the device's, on the GPU: this blits the back buffer into the texture through a framebuffer of the port's
void RQTexture::RQ_BACKEND_MEMBER(CopyFromBackBuffer)(RQTexture *toTexture, const int rect[8])
{
    renderQueue->QueueCommand(rqTextureFromBackBuffer);
    {
        const ES2Texture *send = (ES2Texture *)toTexture;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->QueueData(rect, 8 * sizeof(int));
    renderQueue->ApplyQueued();
}

void RQ_Command_rqTextureFromBackBuffer(char *&qData)
{
    static GLuint copyFramebuffer;
    ES2Texture *texture = RQ_PopFromQueue<ES2Texture *>(qData);
    int rect[8];
    for (int i = 0; i < 8; i++)
        rect[i] = RQ_PopFromQueue<int>(qData);
    if (!copyFramebuffer)
        glGenFramebuffers(1, &copyFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, copyFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture->texID, 0);
    PortRendererBlitFromBackBuffer(rect[0], rect[1], rect[2], rect[3], rect[4], rect[5], rect[6], rect[7]);
    // the texture isn't kept attached: it may be deleted, or bound to be read
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    ES2RenderTarget::ResolveBackBuffer();
    glBindFramebuffer(GL_FRAMEBUFFER, currentTarget ? currentTarget->frameBuffer : ES2RenderTarget::backBuffer);
}

void RQ_Command_rqTargetViewport(char *&qData)
{
    int x = RQ_PopFromQueue<int>(qData);
    int y = RQ_PopFromQueue<int>(qData);
    unsigned int width = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int height = RQ_PopFromQueue<unsigned int>(qData);
    glViewport(x, y, width, height);
}

void RQ_Command_rqTargetScissor(char *&qData)
{
    int x = RQ_PopFromQueue<int>(qData);
    int y = RQ_PopFromQueue<int>(qData);
    unsigned int width = RQ_PopFromQueue<unsigned int>(qData);
    unsigned int height = RQ_PopFromQueue<unsigned int>(qData);
    // An empty rectangle turns the scissor test off; y counts from the top, GL's from the bottom
    if (x + y + width + height == 0)
        glDisable(GL_SCISSOR_TEST);
    else
    {
        int targetHeight = 0;
        if (currentTarget)
            targetHeight = currentTarget->GetHeight();
        else
            targetHeight = OS_ScreenGetHeight();
        glScissor(x, targetHeight - (y + height), width, height);
        glEnable(GL_SCISSOR_TEST);
    }
}

static RQVector curClearColor(-1.0f, -1.0f, -1.0f, -1.0f);

void RQ_Command_rqTargetClear(char *&qData)
{
    unsigned int flags = RQ_PopFromQueue<unsigned int>(qData);
    const RQVector *clearColor = RQ_GetFromQueue<RQVector>(qData);
    float clearDepth = RQ_PopFromQueue<float>(qData);
    int stencil = RQ_PopFromQueue<int>(qData);
    if (*clearColor != curClearColor)
    {
        curClearColor = *clearColor;
        glClearColor(clearColor->x, clearColor->y, clearColor->z, clearColor->w);
    }
    if (clearDepth != curClearDepth)
    {
        curClearDepth = clearDepth;
        glClearDepthf(clearDepth);
    }
    if (stencil != curClearStencil)
    {
        curClearStencil = stencil;
        glClearStencil(stencil);
    }
    unsigned int glFlags = 0;
    glFlags |= (flags & CC_Color) ? GL_COLOR_BUFFER_BIT : 0;
    glFlags |= (flags & CC_Depth) ? GL_DEPTH_BUFFER_BIT : 0;
    glFlags |= (flags & CC_Stencil) ? GL_STENCIL_BUFFER_BIT : 0;
    glClear(glFlags);
}
