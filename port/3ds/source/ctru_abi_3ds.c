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
