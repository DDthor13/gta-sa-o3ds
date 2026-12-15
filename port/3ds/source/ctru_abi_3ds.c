// Built with -fshort-enums, as libctru is
#include "ctru_abi_3ds.h"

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

// Read framebuffer color and depth buffer pointers under libctru short-enum layout.
void PortRenderTargetGetBuffers(C3D_RenderTarget *target, void **colorOut, void **depthOut)
{
    if (colorOut)
        *colorOut = target ? target->frameBuf.colorBuf : NULL;
    if (depthOut)
        *depthOut = target ? target->frameBuf.depthBuf : NULL;
}

// Check whether a render target owns a dedicated depth buffer under short enums.
bool PortRenderTargetHasOwnDepth(const C3D_RenderTarget *target)
{
    return target != NULL && target->ownsDepth && target->frameBuf.depthBuf != NULL;
}
