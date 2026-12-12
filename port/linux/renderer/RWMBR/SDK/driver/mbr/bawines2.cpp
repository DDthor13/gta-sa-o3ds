#include "baintogl.h"
#include "../common/barwtyp.h"
#include "../../os/mbr/ostypes.h"
#include "../../rq/RenderQueue.h"
#include "../../rq/RQRenderTarget.h"
#include "../../src/baraster.h"
#include "../../src/plcore/badevice.h"
#include "../../src/plcore/batype.h"
#include "../../../../OSWrapper/OS_BASE/OS/OSSystem.h"
#include "../../../../glue/renderer_glue.h"

extern "C" int PortSmoothGradients(void);  // Frontend_PC.cpp's: Display Setup > Advanced's Smooth Gradients row

// defined in Code/Core/Main.cpp
extern "C" int skipFrame;

// defined in baintogl.cpp
RwBool _rwOpenGLOpen();
void _rwOpenGLClose();
// defined in barstate.cpp
void _rwOpenGLRenderStateClose();
void _rwOpenGLSetInitialRenderState();
// defined in bantexgl.cpp
void _rwSetES2TextureType(RwPlatformID withId);
// defined in baim2dgl.cpp
void _rwOpenGLIm2DOpen(RwDevice *device);
// defined in bastdogl.cpp
void _rwOpenGLSetStandards(RwStandardFunc *funcs, RwInt32 numFuncs);
// defined in bautilgl.cpp
RwInt32 _rwOpenGLGetMaxSupportedTextureSize();
// defined in gl2toes2/EmuRenderTarget.cpp
int emu_IsAltRenderTarget();
void emu_SwapAltRenderTarget();
void emu_BindAltRenderTarget();
// defined in gl2toes2/ImplArrays.cpp
void emu_ArraysProcessQueue(unsigned char flush);

static RwBool OpenGLLoadExtensions()
{
    if (RQHasCap(RQC_PVR))
    {
        _rwSetES2TextureType(rwID_ES2_PVR);
    }

    if (RQHasCap(RQC_ATC))
    {
        _rwSetES2TextureType(rwID_ES2_ATC);
    }

    if (RQHasCap(RQC_DXT))
    {
        _rwSetES2TextureType(rwID_ES2_DXT);
    }

    return TRUE;
}

static void *_rwGLRasterContextCtor(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    // unused: the DWARF lists rasExt with no location, and the function is a bare return (the line table puts it
    // nine lines further down, so the extension's initialisation was compiled out)
    _rwGlRasterExt *rasExt = RASTEREXTFROMRASTER(object);

    return object;
}

RwBool _rwDeviceRegisterPlugin()
{
    RasterExtOffset =
        RwRasterRegisterPlugin(sizeof(_rwGlRasterExt), rwID_DEVICEMODULE, _rwGLRasterContextCtor, NULL, NULL);

    if (RasterExtOffset < 0)
    {
        return FALSE;
    }

    return TRUE;
}

RwBool _rwOpenGLSystem(RwInt32 request, void *pOut, void *pInOut, RwInt32 nIn)
{
    // PC: the video modes are the window layer's, and the device has a subsystem (psSelectDevice reads both)
    RwBool portResult;
    if (PortDeviceSystem(request, pOut, pInOut, nIn, &portResult))
        return portResult;

    switch (request)
    {
    case rwDEVICESYSTEMGETNUMMODES:
    {
        RwInt32 *npOut = (RwInt32 *)pOut;

        *npOut = 1;
        return TRUE;
    }

    case rwDEVICESYSTEMGETMODE:
    case rwDEVICESYSTEMGETCURRENTSUBSYSTEM:
        *(RwInt32 *)pOut = 0;
        return TRUE;

    case rwDEVICESYSTEMGETMODEINFO:
    {
        RwVideoMode *mode = (RwVideoMode *)pOut;

        if (nIn != 0)
        {
            return FALSE;
        }

        mode->width = OS_ScreenGetWidth();
        mode->height = OS_ScreenGetHeight();
        mode->depth = 32;
        mode->flags = rwVIDEOMODEEXCLUSIVE;
        return TRUE;
    }

    case rwDEVICESYSTEMUSEMODE:
    case rwDEVICESYSTEMFOCUS:
    case rwDEVICESYSTEMINITPIPELINE:
    case rwDEVICESYSTEMINITIATESTOP:
        return TRUE;

    case rwDEVICESYSTEMREGISTER:
    {
        RwDevice *device = (RwDevice *)pOut;
        RwMemoryFunctions *memFuncs = (RwMemoryFunctions *)pInOut;

        *device = *_rwDeviceGetHandle();

        _rwOpenGLIm2DOpen(device);

        dgGGlobals.memFuncs = memFuncs;
        return TRUE;
    }

    case rwDEVICESYSTEMOPEN:
        if (!_rwOpenGLOpen())
        {
            return FALSE;
        }
        return TRUE;

    case rwDEVICESYSTEMCLOSE:
        _rwOpenGLClose();
        return TRUE;

    case rwDEVICESYSTEMSTART:
        OpenGLLoadExtensions();
        _rwOpenGLSetInitialRenderState();
        return TRUE;

    case rwDEVICESYSTEMSTOP:
        _rwOpenGLRenderStateClose();
        return TRUE;

    case rwDEVICESYSTEMGETMAXTEXTURESIZE:
        *(RwInt32 *)pOut = _rwOpenGLGetMaxSupportedTextureSize();
        return TRUE;

    case rwDEVICESYSTEMSTANDARDS:
        _rwOpenGLSetStandards((RwStandardFunc *)pOut, nIn);
        return TRUE;

    case rwDEVICESYSTEMGETID:
        // rwID_PCOGL, spelled as a number: this unit's DWARF only meets RwPlatformID later, in OpenGLLoadExtensions
        *(RwUInt16 *)pOut = 2;
        return TRUE;

    default:
        break;
    }

    return FALSE;
}

RwBool _rwOpenGLRasterShowRaster(void *raster, void *dev, RwInt32 in)
{
    if (emu_IsAltRenderTarget())
    {
        emu_SwapAltRenderTarget();
    }

    renderQueue->Finish();

    if (skipFrame == 0)
    {
        // PC: the swap waits for the refresh as the flip asks (#4654), or presents to a mailbox (GTA_FIXES'
        // PORT_RASTERFLIPMAILBOX, platform.h); Android's ignored the flags
        PortRendererSetSwapFlags(in);
        // Display Setup > Advanced's Smooth Gradients (#5614): the backend takes it at this swap
        PortRendererSetSmoothGradients(PortSmoothGradients() != 0);
        renderQueue->QueueCommand(rqSwapBuffers);
        renderQueue->ApplyQueued();
    }
    else
    {
        skipFrame--;
    }

    emu_ArraysProcessQueue(FALSE);

    if (emu_IsAltRenderTarget())
    {
        emu_BindAltRenderTarget();
    }
    else
    {
        RQRenderTarget::Select(NULL, true);
    }

    return TRUE;
}

RwInt32 _rwOpenGLGetEngineWindowHeight()
{
    return OS_ScreenGetHeight();
}

RwInt32 _rwOpenGLGetEngineZBufferDepth()
{
    return 16;
}

RwBool _rwOpenGLSelectStencilBufferDepth(RwUInt8 depth)
{
    return TRUE;
}

RwBool _rwOpenGLGetStencilBufferDepth(RwUInt8 *depth)
{
    *depth = 8;
    return TRUE;
}
