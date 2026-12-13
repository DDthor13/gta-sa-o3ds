// Built with -fshort-enums, as libctru is
#include "ctru_abi_3ds.h"

// task-5.11: fails if the -fshort-enums property is lost
PORT_ABI_CHECK(lib_enum_view, __ARM_SIZEOF_MINIMAL_ENUM == 1);

DVLE_s *PortShaderEntry(DVLB_s *dvlb, unsigned index)
{
    if (!dvlb || index >= dvlb->numDVLE)
        return NULL;
    return &dvlb->DVLE[index];
}

// task-55: RGBA8 right-eye target sharing primary depth buffer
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

// task-62: offscreen render target backed by a VRAM texture
C3D_RenderTarget *PortRenderTargetCreateFromTex(C3D_Tex *tex, int depth16)
{
    if (!tex || !tex->data)
        return NULL;
    if (depth16)
        return C3D_RenderTargetCreateFromTex(tex, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
    return C3D_RenderTargetCreateFromTex(tex, GPU_TEXFACE_2D, 0, -1);
}
