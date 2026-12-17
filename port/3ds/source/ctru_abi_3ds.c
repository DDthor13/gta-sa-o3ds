// Built with -fshort-enums, as libctru is
#include "ctru_abi_3ds.h"

#include <stdlib.h>

typedef struct {
    gxCmdQueue_s gxQueue;
} PortC3dContextGxHead;

extern PortC3dContextGxHead __C3D_Context;

// Compile-time check failing if the required -fshort-enums ABI flag is lost.
PORT_ABI_CHECK(lib_enum_view, __ARM_SIZEOF_MINIMAL_ENUM == 1);

DVLE_s *PortShaderEntry(DVLB_s *dvlb, unsigned index)
{
    if (!dvlb || index >= dvlb->numDVLE)
        return NULL;
    return &dvlb->DVLE[index];
}

// Create an RGBA8 right-eye render target sharing the primary target's depth buffer.
C3D_RenderTarget *PortRenderTargetCreateSharedDepth(C3D_RenderTarget *primary)
{
    if (!primary || !primary->frameBuf.depthBuf)
        return NULL;
    C3D_RenderTarget *target =
        C3D_RenderTargetCreate(primary->frameBuf.width, primary->frameBuf.height,
                               primary->frameBuf.colorFmt, -1);
    if (!target)
        return NULL;
    C3D_FrameBufDepth(&target->frameBuf, primary->frameBuf.depthBuf, primary->frameBuf.depthFmt);
    target->ownsDepth = false;
    return target;
}

// Create an offscreen render target backed by a VRAM texture with optional depth.
C3D_RenderTarget *PortRenderTargetCreateFromTex(C3D_Tex *tex, int depth16)
{
    if (!tex || !tex->data)
        return NULL;
    if (depth16)
        return C3D_RenderTargetCreateFromTex(tex, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
    return C3D_RenderTargetCreateFromTex(tex, GPU_TEXFACE_2D, 0, -1);
}

// Grow citro3d's GX command queue capacity while idle so stereo replay never stalls.
bool PortC3dGrowGxQueue(unsigned int newMaxEntries)
{
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    if (newMaxEntries == 0 || newMaxEntries > 0xffffu)
        return false;
    if (newMaxEntries <= queue->maxEntries)
        return true;
    if (queue->numEntries != 0 || !queue->entries)
        return false;
    gxCmdEntry_s *grown = (gxCmdEntry_s *)realloc(queue->entries, (size_t)newMaxEntries * sizeof(gxCmdEntry_s));
    if (!grown)
        return false;
    queue->entries = grown;
    queue->maxEntries = (u16)newMaxEntries;
    return true;
}
