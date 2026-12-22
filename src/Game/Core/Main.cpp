#include <stdio.h>
#include <string.h>
#include <rwcore.h>
#include <rpworld.h>
#include "Camera.h"
#include "Game.h"
#include "Pad.h"
#include "TimeCycle.h"
#include "Timer.h"
#include "World.h"
#include "player.h"
#include "../Audio/AudioEngine.h"
#include "../FrontEnd/Frontend.h"
#include "../Maths/Maths.h"
#include "../Maths/Rect.h"
#include "../Peds/PlayerPed.h"
#include "../Renderer/Draw.h"
#include "../Renderer/color.h"
#include "../Renderer/pointlights.h"
#include "../Renderer/Sprite.h"
#include "../Renderer/sprite2d.h"
#include "../RwStuff/setup.h"
#include "../skeleton/skeleton.h"
#include "../Control/replay.h"
#ifdef PLATFORM_3DS
#include "bottom_ui_3ds.h"
#include "update_stage_3ds.h"
#include "frame_split_3ds.h"
#include "render_stage_3ds.h"
#include "fx_fill_3ds.h"
#include "repeatable_3ds.h"
#include "startup_3ds.h"
#include "draw_passes_3ds.h"
#include "command_parts_3ds.h"
#include "progress_screen_3ds.h"
#include "render_hooks_3ds.h"
#include "../Collision/ColAccel.h"
#else
#define PORT_UPDATE(stage, statement) statement
#define PORT_UPDATE_BEGIN(name, stage)
#define PORT_UPDATE_END(name)
#define PORT_UPDATE_PART(stage, statement) statement
#define PORT_RENDER(stage, statement) statement
#define PORT_FX_CLASS(cls, statement) statement
#define PORT_RENDER_BEGIN(name, stage)
#define PORT_RENDER_END(name)
#define PORT_RENDER_BASE(stage)
#endif
#include "../FrontEnd/loadingscreen.h"
#include "../Renderer/specialfx.h"
#include "../Pipes/PC_PlantsMgr.h"
#include "Renderer.h"
#include "../RwStuff/TxdStore.h"
#include "../Renderer/weather.h"

#include "../Renderer/2DEffect.h"
#include "../Renderer/birds.h"
#include "../Pipes/CarFXRenderer.h"
#include "../Renderer/clouds.h"
#include "../Collision/CollisionPlugin.h"
#include "../Renderer/Coronas.h"
#include "../Pipes/CustomBuildingRenderer.h"
#include "../Control/darkel.h"
#include "Debug.h"
#include "../Renderer/font.h"
#include "../Control/garages.h"
#include "../Renderer/glass.h"
#include "../Vehicles/Heli.h"
#include "../FrontEnd/hud.h"
#include "../Text/messages.h"
#include "../Renderer/fluff.h"
#include "../Control/onsctime.h"
#include "../Control/pickups.h"
#include "../Peds/PopCycle.h"
#include "../Renderer/PostEffects.h"
#include "../Renderer/RealTimeShadow.h"
#include "ropes.h"
#include "../Renderer/Shadows.h"
#include "../Renderer/skidmarks.h"
#include "../Control/script.h"
// credits.h after script.h: CHeli's and CTheScripts' search-light counts (53d590/a0), then CCredits::Render (53d5b0)
#include "../Renderer/credits.h"
#include "user.h"
#include "../Control/record.h"
#include "../RwStuff/VisibilityPlugins.h"
#include "../Renderer/watercannon.h"
#include "../Vehicles/WaterLevel.h"
#include "../Weapons/WeaponEffects.h"
#include "../Objects/BreakObject.h"
#include "../Effects/fx.h"
#include "../RwStuff/handy.h"
#include "../RwStuff/lights.h"
#include "../RwStuff/PipelinePlugin.h"
#include <rpskin.h>
#include <rtanim.h>
#include <rphanim.h>
#include <rpmatfx.h>
#include <rpuvanim.h>
#include <rpanisot.h>
#include <rtbmp.h>

class CWeapon_ { public: };
class CWorldPeds { public: };

// Direct3D 9's d3d9.h (the Windows SDK's) for Terminate3D's device, its gamma ramp and D3DSGR_CALIBRATE; the
// original's file has none of its IIDs (no <initguid.h>)
#include <d3d9.h>

// savedGamma, the gamma ramp that was in use before the game changed it, and bGammaSaved, whether it has
#include "../win/osw.h"

#include "../RwStuff/NodeNamePlugin.h"
#include "../Animation/RpAnimBlend.h"
#include "Init_overlay.h"
#include "../win/event.h"
#include "../RwStuff/RwCam.h"
#include "../win/protCheck.h"
#include "../Renderer/StencilShadows.h"

// Main.cpp's own values. Real names unknown: Android has the literals (PC's Idle and scope borders aren't Android's).
// RenderScene's black borders around the sniper's and the rocket launcher's first-person scopes, in 640x448 units from
// the screen's centre: the clear area's half width, the sniper's half height, and the rocket's top and bottom
#define SCOPE_CLEAR_HALF_WIDTH 210.0f  // real name unknown
#define SNIPER_SCOPE_CLEAR_HALF_HEIGHT 210.0f  // real name unknown
#define ROCKET_SCOPE_CLEAR_TOP 180.0f  // real name unknown
#define ROCKET_SCOPE_CLEAR_BOTTOM 170.0f  // real name unknown
// DoFade: the fade in after a load's wait, and the fade rectangle's overlap past each screen edge
#define LOAD_FADE_IN_TIME 3.0f  // real name unknown
#define FADE_RECT_MARGIN 5  // real name unknown
// Idle: the least time (ms) between two frames
#define MIN_FRAME_TIME 14  // real name unknown
// The numbers left bare here (#4452) are Android's literals too: PI / 360.0f takes half the field of view in radians,
// 1.0f / 16777216.0f is the 24-bit z buffer's unit, the 255s are full alpha and white fog, the horizon band is 4.0f
// wide, the shadows' 0.25f, the motion blur's 150, version 78 and the buffers' sizes

// Android's order (Main.cpp:112-125); under the precompiled header cl writes them last defined first, which is where
// the original has them (b72c28-b72c88)
// real name unknown: nothing reads it, and Android has nothing there; named from its place ahead of SkipAllMPEGs (was
// unk_b72c78)
uint8 MainUnusedBss[16];
RwBool SkipAllMPEGs;
extern "C" bool8 g_bUsingAnimViewer;
bool8 g_bUsingAnimViewer;
float gHorZ;
CRGBA gColourTop;
CRGBA gColourBottom;
uint16 version_number;
char version_name[64];
// real name unknown: two bytes of 1 nothing reads, with no Android or libGTASA counterpart; named from their place,
// first in Main.cpp's .data, ahead of NewTileRendererCB's statics (was 8cd4d0). They follow LoadMonitor.cpp's copy of
// the movie tool's table, so they're Main.cpp's or LoadMonitor.cpp's; nothing says which
uint8 MainUnusedData[2] = {1, 1};
#include "../SaveLoad/GenericGameStorage.h"

bool DoRWStuffStartOfFrame_Horizon(Int16 TopRed, Int16 TopGreen, Int16 TopBlue, Int16 BottomRed, Int16 BottomGreen,
                                   Int16 BottomBlue, Int16 alpha);

// PC-only stubs with no name or use in any source (was FAKEMATCH #2912; closed as unimprovable, maintainer 2026-11-19)
// EmptyMainFunction2 and EmptyMainFunction3 are written as free functions with
// invented names:
// nothing in the exe refers to any of them, so their class, names and parameters are unknown, and only their addresses
// put them here. The first, 53d480, is Draw.h's CDraw::InitialiseFog (called from somewhere in Main.cpp)
void EmptyMainFunction2() // real name unknown: an empty function nothing calls (was sub_53D5D0)
{
}

void EmptyMainFunction3() // real name unknown: an empty function nothing calls (was sub_53D5E0)
{
}

void IdleThread(void *pData)
{
    while (true)
        ;
}

void CreateIdleThread()
{
}

RwBool RwGrabScreen(RwCamera *camera, RwChar *filename)
{
    char temp[255];
    RwImage *pImage = RsGrabScreen(camera);
    RwBool rt = TRUE;

    if (pImage)
    {
        strcpy(temp, filename);

        if (!RtBMPImageWrite(pImage, temp))
            rt = FALSE;

        RwImageDestroy(pImage);

        return rt;
    }
    return FALSE;
}

// Android returns ms_bTakePhoto as it is; the original normalises it (test al, al / setne al), as this form does
bool TakeJPegPhoto(RwCamera *pCamera)
{
    if (CWeapon::ms_bTakePhoto)
        return true;
    return false;
}

bool DoRWStuffStartOfFrame(Int16 TopRed, Int16 TopGreen, Int16 TopBlue, Int16 BottomRed, Int16 BottomGreen,
                           Int16 BottomBlue, Int16 alpha)
{
    CDraw::CalculateAspectRatio();
    CRGBA ColourTop;
    CRGBA ColourBottom;

    CFont::SetAlphaFade(255.0f);

    ColourTop.red = TopRed;
    ColourTop.green = TopGreen;
    ColourTop.blue = TopBlue;
    ColourTop.alpha = alpha;
    ColourBottom.red = BottomRed;
    ColourBottom.green = BottomGreen;
    ColourBottom.blue = BottomBlue;
    ColourBottom.alpha = alpha;

    float ViewWindow = CMaths::Tan(CDraw::GetFOV() * (PI / 360.0f));

    CameraSize(Scene.camera, NULL, ViewWindow, CDraw::GetAspectRatio());

    CVisibilityPlugins::SetRenderWareCamera(Scene.camera);

    RwCameraClear(Scene.camera, (RwRGBA *)&ColourTop, rwCAMERACLEARZ);

    if (!RsCameraBeginUpdate(Scene.camera))
        return false;

    CSprite2d::InitPerFrame();

    if (alpha != 0)
    {
        CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth, RsGlobal.screenHeight), ColourBottom, ColourBottom,
                            ColourTop, ColourTop);
    }

    return true;
}

// ViewWindow's product is bracketed whole: without, cl loads the aspect ratio ahead of the fld and pushes it before the
// fptan (7 bytes). With it, Android's and the DWARF's form (the tangent in ViewWindow's initialiser, inlined at 1169)
// matches: cl folds the one-use float into CameraSize's argument past CalculateAspectRatio (fm-b5, #2808). libGTASA has
// one column on the line (1169:51, the multiply), which a bracket shifts like any other character
bool DoRWStuffStartOfFrame_Horizon(Int16 TopRed, Int16 TopGreen, Int16 TopBlue, Int16 BottomRed, Int16 BottomGreen,
                                   Int16 BottomBlue, Int16 alpha)
{
    // Accepted as the original's: UB, a bracket libGTASA's columns can't see
    // (maintainer, 2026-11-20, #3296; was FAKEMATCH #2808).
    // The whole-product bracket. libGTASA's one column on 1169 is the multiply at 51; with the
    // original's tab, Android's unbracketed text puts it at 49 and this bracket at 50, so nothing backs it. Without it
    // (or with `(CDraw::GetFOV()) *`, which would put the multiply at 51) it's 7 bytes off at +18
    float ViewWindow = CMaths::Tan((CDraw::GetFOV() * (PI / 360.0f)));

    CDraw::CalculateAspectRatio();

    CameraSize(Scene.camera, NULL, ViewWindow, CDraw::GetAspectRatio());

    CVisibilityPlugins::SetRenderWareCamera(Scene.camera);

    // RV: libGTASA declares CRGBA clearColor (DWARF line 1188, the sky-top colour mobile clears with); declared, it
    // calls PC's out-of-line CRGBA::CRGBA(r, g, b, a) (7170c0), and PC's function makes no such call (it clears with
    // gColourTop), so PC's source didn't have it
    RwCameraClear(Scene.camera, (RwRGBA *)&gColourTop, rwCAMERACLEARZ | rwCAMERACLEARSTENCIL);

    PORT_UPDATE_BEGIN(sync, PORT_UPDATE_OTHER_FRAME_SYNC);
#ifdef PLATFORM_3DS
    PORT_FRAME_SPLIT_MAIN(true);
#endif
    if (!RsCameraBeginUpdate(Scene.camera))
        return false;
#ifdef PLATFORM_3DS
    PORT_FRAME_SPLIT_MAIN(false);
#endif
    PORT_UPDATE_END(sync);

    DefinedState();
    TheCamera.UpdateViewMatrix();

    PORT_RENDER(PORT_RENDER_SKY, CClouds::RenderSkyPolys());

    return true;
}

void PrintMetrics()
{
}

void DoRWStuffEndOfFrame()
{
    CDebug::DebugDisplayTextBuffer();

    FlushObrsPrintfs();

    RwCameraEndUpdate(Scene.camera);

    RsCameraShowRaster(Scene.camera);
}


RwBool PluginAttach()
{
    if (!RpWorldPluginAttach())
        return FALSE;

    if (!RpSkinPluginAttach())
        return FALSE;

    if (!RtAnimInitialize())
        return FALSE;

    if (!RpHAnimPluginAttach())
        return FALSE;

    if (!NodeNamePluginAttach())
        return FALSE;

    if (!CVisibilityPlugins::PluginAttach())
        return FALSE;

    if (!RpAnimBlendPluginAttach())
        return FALSE;

    if (!CTxdStore::PluginAttach())
        return FALSE;

    if (!RpMatFXPluginAttach())
        return FALSE;

    if (!RpUVAnimPluginAttach())
        return FALSE;

    if (!CCustomBuildingRenderer::PluginAttach())
        return FALSE;

    if (!CCarFXRenderer::RegisterPlugins())
        return FALSE;

    RpAnisotPluginAttach();

    if (!BreakablePluginAttach())
        return FALSE;

    if (!CCollisionPlugin::PluginAttach())
        return FALSE;

    if (!C2dEffect::PluginAttach())
        return FALSE;

    if (!PipelinePluginAttach())
        return FALSE;

#ifdef PLATFORM_3DS
    if (!PortRenderRegisterPlugins())
        return FALSE;
#endif

    return TRUE;
}

void Terminate3D(void *param)
{
    CGame::ShutdownRenderWare();

    if (bGammaSaved)
    {
        IDirect3DDevice9 *pDevice = (IDirect3DDevice9 *)RwD3D9GetCurrentD3DDevice();
        if (pDevice)
            pDevice->SetGammaRamp(0, D3DSGR_CALIBRATE, &savedGamma);
        bGammaSaved = false;
    }

    RsRwTerminate();
}

RwCamera *NewTileRendererCB(RwCamera *camera, RwInt32 x, RwInt32 y, void *data)
{
#ifdef PLATFORM_3DS
    // Classify unbracketed sky-tile immediate draws as clouds when rendering the horizon.
    PortFxClassScope portFxClass(PORT_FX_CLOUD);
#endif
    RwCamera *SaveCamera = Scene.camera;
    Scene.camera = camera;
    CDraw::CalculateAspectRatio();

    RpWorld *CamTileWorld = RpWorldAddCamera(Scene.world, Scene.camera);

    UInt8 alpha;
    CVisibilityPlugins::SetRenderWareCamera(Scene.camera);

    RwCameraClear(Scene.camera, (RwRGBA *)&gColourTop, rwCAMERACLEARZ | rwCAMERACLEARSTENCIL);

    RsCameraBeginUpdate(Scene.camera);

    gHorZ = CSprite::CalcHorizonCoors();

    if (gHorZ < 0.0f)
    {
        gColourTop.red = CTimeCycle::GetFogRed();
        gColourTop.green = CTimeCycle::GetFogGreen();
        gColourTop.blue = CTimeCycle::GetFogBlue();
        gColourTop.alpha = 255;
        gColourBottom.red = CTimeCycle::GetFogRed();
        gColourBottom.green = CTimeCycle::GetFogGreen();
        gColourBottom.blue = CTimeCycle::GetFogBlue();
        gColourBottom.alpha = 255;

        CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth, RsGlobal.screenHeight), gColourBottom,
                            gColourBottom, gColourTop, gColourTop);
    }
    else if (gHorZ > RsGlobal.screenHeight)
    {
        gColourTop.red = CTimeCycle::GetSkyTopRed();
        gColourTop.green = CTimeCycle::GetSkyTopGreen();
        gColourTop.blue = CTimeCycle::GetSkyTopBlue();
gColourTop.alpha = 255;
        gColourBottom.red = CTimeCycle::GetSkyBottomRed();
        gColourBottom.green = CTimeCycle::GetSkyBottomGreen();
        gColourBottom.blue = CTimeCycle::GetSkyBottomBlue();
gColourBottom.alpha = 255;

        CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth, gHorZ), gColourBottom, gColourBottom, gColourTop,
                            gColourTop);
    }
    else
    {
        if (y == 1)
        {
            gColourTop.red = CTimeCycle::GetSkyTopRed();
            gColourTop.green = CTimeCycle::GetSkyTopGreen();
            gColourTop.blue = CTimeCycle::GetSkyTopBlue();
gColourTop.alpha = 255;
            gColourBottom.red = CTimeCycle::GetSkyBottomRed();
            gColourBottom.green = CTimeCycle::GetSkyBottomGreen();
            gColourBottom.blue = CTimeCycle::GetSkyBottomBlue();
gColourBottom.alpha = 255;

            CSprite2d::DrawRect(CRect(0.0f, -RsGlobal.screenHeight, RsGlobal.screenWidth,
                                      gHorZ + 4.0f < RsGlobal.screenWidth ? gHorZ + 4.0f : RsGlobal.screenWidth),
                                gColourBottom, gColourBottom, gColourTop, gColourTop);
        }
        else
        {
            gColourTop.red = CTimeCycle::GetSkyTopRed();
            gColourTop.green = CTimeCycle::GetSkyTopGreen();
            gColourTop.blue = CTimeCycle::GetSkyTopBlue();
gColourTop.alpha = 255;
            gColourBottom.red = CTimeCycle::GetSkyBottomRed();
            gColourBottom.green = CTimeCycle::GetSkyBottomGreen();
            gColourBottom.blue = CTimeCycle::GetSkyBottomBlue();
gColourBottom.alpha = 255;

            CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth,
                                      gHorZ + 4.0f < RsGlobal.screenWidth ? gHorZ + 4.0f : RsGlobal.screenWidth),
                                gColourBottom, gColourBottom, gColourTop, gColourTop);
        }

        gColourTop.red = CTimeCycle::GetFogRed();
        gColourTop.green = CTimeCycle::GetFogGreen();
        gColourTop.blue = CTimeCycle::GetFogBlue();
        gColourBottom.red = CTimeCycle::GetFogRed();
        gColourBottom.green = CTimeCycle::GetFogGreen();
        gColourBottom.blue = CTimeCycle::GetFogBlue();
    }

    DefinedState();

    RwCameraSetFarClipPlane(Scene.camera, CTimeCycle::GetFarClip());
    Scene.camera->fogPlane = CTimeCycle::GetFogStart();

    PORT_FX_CLASS(PORT_FX_OTHER, CMovingThings::Render_BeforeClouds());

    PORT_FX_CLASS(PORT_FX_CLOUD, CClouds::Render());

    PORT_FX_CLASS(PORT_FX_WORLD, CRenderer::RenderRoads());

    PORT_FX_CLASS(PORT_FX_LIGHT, CCoronas::RenderReflections());

    DefinedState();

    RwCameraSetFarClipPlane(Scene.camera, CTimeCycle::GetFarClip());
    Scene.camera->fogPlane = CTimeCycle::GetFogStart();

    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEFOGTYPE, (void *)rwFOGTYPELINEAR);
    RwRenderStateSet(rwRENDERSTATEFOGCOLOR, (void *)RWRGBALONG(CTimeCycle::GetFogRed(), CTimeCycle::GetFogGreen(),
                                                               CTimeCycle::GetFogBlue(), 255));

    PORT_FX_CLASS(PORT_FX_WORLD, CRenderer::RenderEverythingBarRoads());

#ifdef PLATFORM_3DS
    PORT_FX_CLASS(PORT_FX_BEAM, CVehicle::FlushDeferredHeadLightBeams());
#endif

    DefinedState();

    PORT_FX_CLASS(PORT_FX_WATER, CWaterLevel::RenderWater());

    // the function's statics in libGTASA's DWARF: gDegreeShadowZBufferFix (1993; was gBufferFixAmount, which is
    // RenderScene's) and smallestZUnit (1994), unused by mobile's code; PC reads them at 8cd4d8 and 8cd4d4
    static float gDegreeShadowZBufferFix = 2.0f;
    static float smallestZUnit = 1.0f / 16777216.0f;
    {
        float shadowZ = smallestZUnit * gDegreeShadowZBufferFix;
        float clipNearOld = RwCameraGetNearClipPlane(Scene.camera);
        float clipFarOld = RwCameraGetFarClipPlane(Scene.camera);
        float z = TheCamera.Cams[TheCamera.ActiveCam].Front.z;
        z = z > 0.0f ? 0.0f : -z;
        float n = (shadowZ + (shadowZ * 0.25f - shadowZ) * z) * (clipFarOld - clipNearOld);

        RwCameraSetNearClipPlane(Scene.camera, clipNearOld + n);
        RwCameraSetFarClipPlane(Scene.camera, clipFarOld + n);

        CShadows::UpdateStaticShadows();
        if (!CMirrors::bRenderingReflection)
            PORT_FX_CLASS(PORT_FX_GROUND, CShadows::RenderStaticShadows());
        if (!CMirrors::bRenderingReflection)
            PORT_FX_CLASS(PORT_FX_GROUND, CShadows::RenderStoredShadows());

        RwCameraSetNearClipPlane(Scene.camera, clipNearOld);
        RwCameraSetFarClipPlane(Scene.camera, clipFarOld);
    }

    PORT_FX_CLASS(PORT_FX_OTHER, CBirds::Render());
    PORT_FX_CLASS(PORT_FX_OTHER, CGlass::Render());
    PORT_FX_CLASS(PORT_FX_WATER, CWaterCannons::Render());
    PORT_FX_CLASS(PORT_FX_OTHER, CSpecialFX::Render());
    PORT_FX_CLASS(PORT_FX_OTHER, CRopes::Render());
    PORT_FX_CLASS(PORT_FX_OTHER, CVehicleRecording::Render());

    if (CHeli::GetNumberOfHeliSearchLights() || CTheScripts::GetNumberOfSearchLights())
    {
        CHeli::Pre_SearchLightCone();
        CHeli::RenderAllHeliSearchLights();
        CTheScripts::RenderAllSearchLights();
        CHeli::Post_SearchLightCone();
    }

    PORT_FX_CLASS(PORT_FX_GROUND, CSkidmarks::Render());

    PORT_FX_CLASS(PORT_FX_OTHER, CWeaponEffects::Render());
    PORT_FX_CLASS(PORT_FX_LIGHT, CPointLights::RenderFogEffect());
    PORT_FX_CLASS(PORT_FX_OTHER, CMovingThings::Render());

    PORT_FX_CLASS(PORT_FX_PARTICLE, g_fx.Render(TheCamera.m_pRwCamera, false));

    RwCameraEndUpdate(Scene.camera);

    RpWorldRemoveCamera(Scene.world, Scene.camera);

    Scene.camera = SaveCamera;

    return camera;
}

char *GetLevelSplashScreen(int32 level)
{
    static char *splashScreens[4] = {NULL, "splash1", "splash2", "splash3"};

    return splashScreens[level];
}

void LoadingScreen(const char *pMsg, const char *pMsg2, const char *pSplashName)
{
#ifdef PLATFORM_3DS
    PortStartupMark(pMsg ? (pMsg2 ? pMsg2 : pMsg) : NULL);
    if (PortProgressScreenActive())
    {
        PortLoadProgressLoadingScreen(pMsg, pMsg2, CColAccel::isCacheSaving());
        return;
    }
#endif
    if (pMsg)
        CLoadingScreen::SetLoadingBarMsg(pMsg, pMsg2);

    CLoadingScreen::NewChunkLoaded();
}

void PrintRwUsageInfo()
{
}

void MemoryCardVersionCheck()
{
}

void TheGame()
{
    printf("Into TheGame!!!\n");

    CTimer::Initialise();

    CGame::Initialise("DATA\\GTA.DAT");

    LoadingScreen("Starting Game", NULL, NULL);
}

void RenderScene()
{
    bool bUnderWater = CWeather::UnderWaterness > 0.0f;

    // statics of the function in libGTASA's DWARF (3278, 3283), not of the file; mobile's code doesn't use them
    static float gBufferFixAmount = 2.0f;
    static float smallestZUnit = 1.0f / 16777216.0f;

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);

    if (CMirrors::TypeOfMirror == CMirrors::MIRTYPE_NONE)
    {
        PORT_RENDER_BEGIN(sky, PORT_RENDER_SKY);
        PORT_FX_CLASS(PORT_FX_OTHER, CMovingThings::Render_BeforeClouds());
        PORT_FX_CLASS(PORT_FX_CLOUD, CClouds::Render());
        PORT_RENDER_END(sky);
    }

    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEGOURAUD);

    PORT_RENDER(PORT_RENDER_SKY, DoRWRenderHorizon());

    PORT_RENDER(PORT_RENDER_LISTS, CRenderer::RenderRoads());

    PORT_RENDER(PORT_RENDER_CORONAS, CCoronas::RenderReflections());

    PORT_RENDER(PORT_RENDER_LISTS, CRenderer::RenderEverythingBarRoads());

    PORT_RENDER(PORT_RENDER_EFFECTS, g_breakMan.Render(false));

#ifdef PLATFORM_3DS
    if (PortDrawPassOn(PORT_PASS_ALPHA))
#endif
    PORT_RENDER(PORT_RENDER_ALPHA, CRenderer::RenderFadingInUnderwaterEntities());

#ifdef PLATFORM_3DS
    // Flush deferred vehicle headlight beams before water and transparent windows render over them.
    PORT_RENDER(PORT_RENDER_ALPHA, CVehicle::FlushDeferredHeadLightBeams());
#endif

    if (!bUnderWater)
    {
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
        PORT_RENDER(PORT_RENDER_WATER, CWaterLevel::RenderWater());
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);
    }

#ifdef PLATFORM_3DS
    if (PortDrawPassOn(PORT_PASS_ALPHA))
#endif
    PORT_RENDER(PORT_RENDER_ALPHA, CRenderer::RenderFadingInEntities());

#ifdef PLATFORM_3DS
    PORT_RENDER(PORT_RENDER_ALPHA, CVehicle::FlushDeferredHeadLightBeams());
    PORT_RENDER(PORT_RENDER_PART_TAIL, PortRenderPartTail(PORT_PART_AFTER_ALPHA));
#endif

    if (!CMirrors::bRenderingReflection)
    {
        float zFix = smallestZUnit * gBufferFixAmount;
        float clipNearOld = RwCameraGetNearClipPlane(Scene.camera);
        float lookDownAmount = TheCamera.Cams[TheCamera.ActiveCam].Front.z;
        lookDownAmount = lookDownAmount > 0.0f ? 0.0f : -lookDownAmount;
        float n = (zFix + (zFix * 0.25f - zFix) * lookDownAmount) * (RwCameraGetFarClipPlane(Scene.camera) - clipNearOld);

        RwCameraEndUpdate(Scene.camera);
        RwCameraSetNearClipPlane(Scene.camera, clipNearOld + n);
        RwCameraBeginUpdate(Scene.camera);

        PORT_RENDER_BEGIN(shadows, PORT_RENDER_SHADOWS);
        CShadows::UpdateStaticShadows();
        // Fix from SilentPatch (MIT, by Silent): the static and stored shadows are drawn with the alpha test off. PC
        // leaves it on, and the shadow functions set its reference to 0, so a pixel needs some alpha: the light patches
        // the fires and the pickups store (SHAD_TYPE_ADDITIVE) carry their light in the colour, with a brightness, the
        // vertices' alpha, of 0, so every pixel of them was thrown away and the glow on the ground never showed
        void *alphaTestFunction;
        RwRenderStateGet(rwRENDERSTATEALPHATESTFUNCTION, &alphaTestFunction);
        RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, (void *)rwALPHATESTFUNCTIONALWAYS);
        CShadows::RenderStaticShadows();
        CShadows::RenderStoredShadows();
        RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, alphaTestFunction);
        PORT_RENDER_END(shadows);

        RwCameraEndUpdate(Scene.camera);
        RwCameraSetNearClipPlane(Scene.camera, clipNearOld);
        RwCameraBeginUpdate(Scene.camera);
    }

    PORT_RENDER(PORT_RENDER_EFFECTS, g_breakMan.Render(true));

#ifdef PLATFORM_3DS
    if (PortDrawPassOn(PORT_PASS_GRASS))
#endif
    PORT_RENDER(PORT_RENDER_GRASS, CPlantMgr::Render());

#ifdef PLATFORM_3DS
    PORT_RENDER(PORT_RENDER_PART_TAIL, PortRenderPartTail(PORT_PART_AFTER_GRASS));
#endif

    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);

    if (CMirrors::TypeOfMirror == CMirrors::MIRTYPE_NONE)
    {
        PORT_RENDER(PORT_RENDER_SKY, CClouds::RenderBottomFromHeight());
        PORT_RENDER(PORT_RENDER_EFFECTS, PORT_FX_CLASS(PORT_FX_WEATHER, CWeather::RenderRainStreaks()));
        PORT_RENDER(PORT_RENDER_CORONAS, CCoronas::RenderSunReflection());
    }

    if (bUnderWater)
    {
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
        PORT_RENDER(PORT_RENDER_WATER, CWaterLevel::RenderWater());
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLBACK);
    }

    PORT_RENDER(PORT_RENDER_SHADOWS, RenderStencilShadows());
}

void RenderDebugShit()
{
}

void RenderEffects()
{
    PORT_RENDER_BEGIN(effects, PORT_RENDER_EFFECTS);
    PORT_FX_CLASS(PORT_FX_OTHER, CBirds::Render());

    PORT_FX_CLASS(PORT_FX_GROUND, CSkidmarks::Render());

    PORT_FX_CLASS(PORT_FX_OTHER, CRopes::Render());

    PORT_FX_CLASS(PORT_FX_OTHER, CGlass::Render());

    PORT_FX_CLASS(PORT_FX_OTHER, CMovingThings::Render());
    PORT_RENDER_END(effects);

    PORT_RENDER(PORT_RENDER_ALPHA, CVisibilityPlugins::RenderReallyDrawLastObjects());

    PORT_RENDER(PORT_RENDER_CORONAS, CCoronas::Render());

    PORT_RENDER(PORT_RENDER_PARTICLES, g_fx.Render(TheCamera.m_pRwCamera, false));

    PORT_RENDER(PORT_RENDER_EFFECTS, PORT_FX_CLASS(PORT_FX_WATER, CWaterCannons::Render()));

    PORT_RENDER(PORT_RENDER_WATER, CWaterLevel::RenderWaterFog());

    PORT_RENDER_BEGIN(clouds, PORT_RENDER_SKY);
    CClouds::MovingFogRender();
    CClouds::VolumetricCloudsRender();
    PORT_RENDER_END(clouds);

    PORT_RENDER_BEGIN(lights, PORT_RENDER_EFFECTS);
    if (CHeli::GetNumberOfHeliSearchLights() || CTheScripts::GetNumberOfSearchLights())
    {
        CHeli::Pre_SearchLightCone();
        CHeli::RenderAllHeliSearchLights();
        CTheScripts::RenderAllSearchLights();
        CHeli::Post_SearchLightCone();
    }

    PORT_FX_CLASS(PORT_FX_OTHER, CWeaponEffects::Render());

    if (CReplay::Mode != REPLAY_MODE_PLAYBACK && !CPad::GetPad(0)->IsDisabled())
        FindPlayerPed()->DrawTriangleForMouseRecruitPed();

    PORT_FX_CLASS(PORT_FX_OTHER, CSpecialFX::Render());
    PORT_FX_CLASS(PORT_FX_OTHER, CVehicleRecording::Render());

    PORT_FX_CLASS(PORT_FX_LIGHT, CPointLights::RenderFogEffect());
    PORT_RENDER_END(lights);

    PORT_RENDER(PORT_RENDER_ALPHA, CRenderer::RenderFirstPersonVehicle());

#ifdef PLATFORM_3DS
    PORT_RENDER(PORT_RENDER_PART_TAIL, PortRenderEnd3D());
#endif
    PORT_RENDER(PORT_RENDER_POST, CPostEffects::Render());
}

// the scaled sizes go through SCALE_HUD_X and SCALE_HUD_Y: written out as `h / 2 + 170.0f * (h / 448.0f)`, cl does each sum's fiadd
// after the first argument's push, and the macro's brackets round the product put it where the original has it
void Render2dStuff()
{
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDINVSRCALPHA);
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);

    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);

    PORT_RENDER_BEGIN(messages, PORT_RENDER_MESSAGES);
    CPopCycle::Display();

    // the pickups' text (#4427, cost1): PC printed it here, so it took the font settings it doesn't set itself (the edge,
    // the drop shadow, the alpha fade, the slant...) as they stand here. It's printed below now, after the HUD, so it
    // gets them as they stand here, not as the HUD's last text left them (a dark, outlined, opaque price over a property
    // for sale, from #5573 on)
    const CFontDetails PickUpTextFont = CFont::GetDetails();

    // the cutscene borders: PC left them out with its Widescreen row on, whose 16:9 world already looked letterboxed;
    // the Hor+ world (#5554) keeps 4:3's height, so they're always drawn
    if (TheCamera.m_WideScreenOn)
    {
        TheCamera.DrawBordersForWideScreen();
    }

    eWeaponType weaponType;
    CPed *pPed = FindPlayerPed();
    if (pPed)
        weaponType = pPed->GetWeapon()->m_eWeaponType;

    Int16 mode = TheCamera.Cams[TheCamera.ActiveCam].Mode;
    bool bFirstPersonWeapon = false;
    if (mode == CCam::MODE_SNIPER || mode == CCam::MODE_SNIPER_RUNABOUT || mode == CCam::MODE_ROCKETLAUNCHER ||
        mode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT || mode == CCam::MODE_CAMERA ||
        mode == CCam::MODE_HELICANNON_1STPERSON)
        bFirstPersonWeapon = true;

    if ((weaponType == WEAPONTYPE_SNIPERRIFLE || weaponType == WEAPONTYPE_ROCKET) && bFirstPersonWeapon)
    {
        CRGBA black(0, 0, 0, 255);

        if (weaponType == WEAPONTYPE_ROCKET)
        {
            CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth,
                                      HUD_CENTER_Y(ROCKET_SCOPE_CLEAR_TOP)),
                                black);
            CSprite2d::DrawRect(CRect(0.0f, RsGlobal.screenHeight / 2 + SCALE_HUD_Y(ROCKET_SCOPE_CLEAR_BOTTOM),
                                      RsGlobal.screenWidth, RsGlobal.screenHeight),
                                black);
        }
        else
        {
            CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth,
                                      HUD_CENTER_Y(SNIPER_SCOPE_CLEAR_HALF_HEIGHT)),
                                black);
            CSprite2d::DrawRect(CRect(0.0f, RsGlobal.screenHeight / 2 + SCALE_HUD_Y(SNIPER_SCOPE_CLEAR_HALF_HEIGHT),
                                      RsGlobal.screenWidth, RsGlobal.screenHeight),
                                black);
        }
        CSprite2d::DrawRect(CRect(0.0f, 0.0f, RsGlobal.screenWidth / 2 - SCALE_HUD_X(SCOPE_CLEAR_HALF_WIDTH),
                                  RsGlobal.screenHeight),
                            black);
        CSprite2d::DrawRect(CRect(RsGlobal.screenWidth / 2 + SCALE_HUD_X(SCOPE_CLEAR_HALF_WIDTH), 0.0f,
                                  RsGlobal.screenWidth, RsGlobal.screenHeight),
                            black);
    }

    // Widescreen (#5554): the HUD and the rest of the 2D, laid out on PC's stretched 640 x 448 screen, are drawn as a
    // 4:3 screen in the middle (CSprite2d's 2D transform), as the menus are. The cutscene borders and the scopes' black
    // surround above cover the screen. Inside it, the scripts' full-screen rectangles
    // (CTheScripts::DrawScriptSpritesAndRectangles), the video and lift cameras' overlays and the camera's flash
    // (CSpecialFX::Render2DFXs) still do
    // HUD Aspect and HUD Scale (CSprite2d::SetHudAnchor, CHud::Draw): the text here is placed from a corner or the
    // middle as the HUD's is; the special effects stay in the plain box
    CSprite2d::BeginCentred43();

    CSprite2d::SetHudAnchor(CSprite2d::HUD_ANCHOR_LEFT, CSprite2d::HUD_ANCHOR_TOP);
    CReplay::Display();

    CSprite2d::SetHudAnchor(CSprite2d::HUD_ANCHOR_CENTRE, CSprite2d::HUD_ANCHOR_TOP);
    AudioEngine.DisplayRadioStationName();
    PORT_RENDER_END(messages);

    CHud::Draw();

    CSprite2d::ClearHudAnchor();
    PORT_RENDER_BEGIN(messages2, PORT_RENDER_MESSAGES);
    CSpecialFX::Render2DFXs();
    CUserDisplay::OnscnTimer.ProcessForDisplay();
    CMessages::Display(true);
    CSprite2d::SetHudAnchor(CSprite2d::HUD_ANCHOR_RIGHT, CSprite2d::HUD_ANCHOR_TOP);
    CDarkel::DrawMessages();
    CSprite2d::SetHudAnchor(CSprite2d::HUD_ANCHOR_CENTRE, CSprite2d::HUD_ANCHOR_MIDDLE);
    CGarages::PrintMessages();
    PORT_RENDER_END(messages2);
    PORT_RENDER(PORT_RENDER_TEXT, RenderFontBuffer());

    CSprite2d::EndCentred43();

    // the pickups' text is placed on the 3D picture, which fills the screen, so it's drawn outside the transform. PC
    // printed it first, under the rest of this function's text, all drawn here at the end; it's now over that text. It
    // gets the font settings PC printed it with (above), and the settings the HUD left are back for what follows
    const CFontDetails HudFont = CFont::GetDetails();
    CFont::SetDetails(PickUpTextFont);
    CPickups::RenderPickUpText();
    PORT_RENDER(PORT_RENDER_TEXT, RenderFontBuffer());
    CFont::SetDetails(HudFont);
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
    PortTestDrawIm2DLines();
#endif
}

void drawMenu()
{
    if (FrontEndMenuManager.m_field5c)
    {
        // Widescreen (#5554): the front end is laid out on PC's stretched 640 x 448 screen, and is drawn
        // as a 4:3 screen in the middle, black at the sides (CSprite2d::ScreenX; the mouse is taken back through it in
        // CMenuManager::UserInput). Its text is drawn before the transform ends, so ahead of the fade
        const float scale = CDraw::GetWideScreenScale();
        if (scale > 1.0f)
            CSprite2d::DrawRect(CRect(-5.0f, -5.0f, RsGlobal.screenWidth + 5, RsGlobal.screenHeight + 5),
                                CRGBA(0, 0, 0, 255));
        CSprite2d::BeginCentred43();
        FrontEndMenuManager.DrawFrontEnd();
        if (scale > 1.0f)
        {
            RenderFontBuffer();
            CSprite2d::EndCentred43();
            // what the menus draw past the stretched screen's edges (the map screen's sea beyond its window) lands at
            // the sides now: they're black again
            const float side = RsGlobal.screenWidth * (1.0f - 1.0f / scale) * 0.5f;
            CSprite2d::DrawRect(CRect(-5.0f, -5.0f, side, RsGlobal.screenHeight + 5), CRGBA(0, 0, 0, 255));
            CSprite2d::DrawRect(CRect(RsGlobal.screenWidth - side, -5.0f, RsGlobal.screenWidth + 5,
                                      RsGlobal.screenHeight + 5),
                                CRGBA(0, 0, 0, 255));
        }
    }
}

void Render2dStuffAfterFade()
{
    // Widescreen (#5554): drawn as a 4:3 screen in the middle, as Render2dStuff's HUD
    CSprite2d::BeginCentred43();
    PORT_RENDER_BEGIN(afterFade, PORT_RENDER_AFTER_FADE);
    CHud::DrawAfterFade();

    CMessages::Display(false);
    PORT_RENDER_END(afterFade);
    PORT_RENDER(PORT_RENDER_TEXT, RenderFontBuffer());
    CSprite2d::EndCentred43();
    CCredits::Render();
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
    PortTestDrawCue();
#endif
}

// libGTASA's DWARF declares MultiPlayerMapDatFiles (4739, no location), as Android's text does. With no parameters
// its DIE's place can't tell a removed static from a local (#3549). This exe has no table of map .dat names that an
// initialised static would leave (an uninitialised one cl drops too), so it's written as Android's unused local
void InitialiseGame()
{
    char *MultiPlayerMapDatFiles[8];

    version_number = 78;

    // Main.obj's copy of InitialiseFog (53d480) shows some code in Main.cpp called it, but an empty inline's call
    // leaves no bytes, so nothing shows where: this call may not be the original's, only one that gives its copy
    CDraw::InitialiseFog();

    CGame::Initialise("DATA\\GTA.DAT");

    AudioEngine.Restart();

    if (FrontEndMenuManager.WantsToLoad)
    {
        FrontEndMenuManager.m_WantsToRestartGame = true;
    }
}

void DoFade()
{
#ifdef PLATFORM_3DS
    PortFxClassScope portFxClass(PORT_FX_POST);
#endif
    if (TIMER_PAUSED)
        return;

    if (JustLoadedDontFadeInYet == true)
    {
        TimeStartedCountingForFade = CTimer::GetTimeInMilliseconds();
        JustLoadedDontFadeInYet = false;
    }

    if (StillToFadeOut == true)
    {
        if (CTimer::GetTimeInMilliseconds() - TimeStartedCountingForFade > TimeToStayFadedBeforeFadeOut)
        {
            StillToFadeOut = false;
            TheCamera.Fade(LOAD_FADE_IN_TIME, CCamera::FADE_IN);
            TheCamera.ProcessFade();
            TheCamera.ProcessMusicFade();
        }
        else
        {
            TheCamera.SetFadeColour(0, 0, 0);
            TheCamera.Fade(0.0f, CCamera::FADE_OUT);
            TheCamera.ProcessFade();
        }
    }

    if (CDraw::FadeValue != 0)
    {
        CRGBA FadeColour;
        Int32 FadeVal32 = CDraw::FadeValue;
        CRect ScreenRect;

        if (TheCamera.m_FadeTargetIsSplashScreen)
            FadeVal32 = 0;

        if (FadeVal32 == 0)
        {
            FadeColour.alpha = 0;
            FadeColour.blue = 0;
            FadeColour.green = 0;
            FadeColour.red = 0;
        }
        else
        {
            FadeColour.red = CDraw::FadeRed * FadeVal32 / FadeVal32;
            FadeColour.green = CDraw::FadeGreen * FadeVal32 / FadeVal32;
            FadeColour.blue = CDraw::FadeBlue * FadeVal32 / FadeVal32;
            FadeColour.alpha = FadeVal32 < 0 ? 0 : FadeVal32;
        }

        ScreenRect.left = -FADE_RECT_MARGIN;
        ScreenRect.right = RsGlobal.screenWidth + FADE_RECT_MARGIN;
        ScreenRect.top = -FADE_RECT_MARGIN;
        ScreenRect.bottom = RsGlobal.screenHeight + FADE_RECT_MARGIN;

        CSprite2d::DrawRect(ScreenRect, FadeColour);
    }
}

void FrontendIdle()
{
#ifdef PLATFORM_3DS
    PortRenderSetStereoContext(false, false);
#endif
    CDraw::CalculateAspectRatio();
    CTimer::Update();
    CSprite2d::SetRecipNearClip();
    CSprite2d::InitPerFrame();
    CFont::InitPerFrame();
    CPad::UpdatePads();

    if (FrontEndMenuManager.m_field33)
        FrontEndMenuManager.m_field5c = true;

    FrontEndMenuManager.Process();

    if (RsGlobal.quit)
        return;

    AudioEngine.Service();

    float ViewWindow = CMaths::Tan(CDraw::GetFOV() * (PI / 360.0f));
    CameraSize(Scene.camera, NULL, ViewWindow, CDraw::GetAspectRatio());
    CVisibilityPlugins::SetRenderWareCamera(Scene.camera);
    RwCameraClear(Scene.camera, (RwRGBA *)&gColourTop, rwCAMERACLEARZ);
    if (!RsCameraBeginUpdate(Scene.camera))
        return;

    DefinedState();

    PORT_FX_CLASS(PORT_FX_HUD, drawMenu());

    PORT_FX_CLASS(PORT_FX_HUD, SecuromStateDisplay());

    DoFade();
    Render2dStuffAfterFade();
    PORT_FX_CLASS(PORT_FX_HUD, RenderFontBuffer());
#ifdef PLATFORM_3DS
    PORT_RENDER(PORT_RENDER_BOTTOM, PortBottomUiRender());
#endif
    DoRWStuffEndOfFrame();
}

void Idle(void *param)
{
    // A fix of PC's own frame pacing (#4932, GTA_FIXES: docs/decompiling.md). GetCurrentTimeInMilleseconds is the time
    // since the last CTimer::Update, not a clock, so PC's test below compares it with the previous frame's length:
    // after a long frame it passes at once (the unsigned difference wraps), after a short one it waits that frame's
    // length and MIN_FRAME_TIME more. The frames alternate, 1 ms and 15 ms with the frame limiter off (the follow
    // camera then jumps 6 cm back and forth each frame, as its time step goes 0.05 and 0.75), 33 and 47 ms with it
    // on (25 fps, not 30). Here there's no wait: the main loop (osw.cpp's, osw_linux.cpp's WaitForFrameLimit) starts
    // the frames at the menu's frame limit on a real clock, or at once when it's uncapped

    CTimer::Update();

    CSprite2d::InitPerFrame();
    CFont::InitPerFrame();

    CPointLights::InitForFrame();

    CGame::Process();

#ifdef PLATFORM_3DS
    {
        bool inInterior = CGame::currArea != AREA_MAIN_MAP;
        Int16 camMode = TheCamera.Cams[TheCamera.ActiveCam].Mode;
        bool closeAim = camMode == CCam::MODE_AIMING || camMode == CCam::MODE_AIMWEAPON ||
                        camMode == CCam::MODE_AIMWEAPON_FROMCAR || camMode == CCam::MODE_AIMWEAPON_ATTACHED ||
                        camMode == CCam::MODE_1STPERSON || camMode == CCam::MODE_1STPERSON_RUNABOUT ||
                        camMode == CCam::MODE_M16_1STPERSON || camMode == CCam::MODE_M16_1STPERSON_RUNABOUT ||
                        camMode == CCam::MODE_SNIPER || camMode == CCam::MODE_SNIPER_RUNABOUT ||
                        camMode == CCam::MODE_ROCKETLAUNCHER || camMode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT ||
                        camMode == CCam::MODE_ROCKETLAUNCHER_HS || camMode == CCam::MODE_ROCKETLAUNCHER_RUNABOUT_HS ||
                        camMode == CCam::MODE_HELICANNON_1STPERSON || camMode == CCam::MODE_CAMERA;
        PortRenderSetStereoContext(inInterior, closeAim);
    }
    if (!PortRepeatable())
#endif
        PORT_UPDATE(PORT_UPDATE_AUDIO, AudioEngine.Service());

    PORT_UPDATE(PORT_UPDATE_OTHER_LIGHTS, SetLightsWithTimeOfDayColour(Scene.world));

    if (param == NULL)
        return;

    if (!FrontEndMenuManager.m_field5c && TheCamera.GetScreenFadeStatus() != DARK_SCREEN)
    {
        RwV2d pos;
        pos.x = RsGlobal.screenWidth * 0.5f;
        pos.y = RsGlobal.screenHeight * 0.5f;
        RsMouseSetPos(&pos);

        PORT_UPDATE(PORT_UPDATE_VISIBLE, CRenderer::ConstructRenderList());
#ifdef PLATFORM_3DS
        // Checksum the completed render list outside the visibility timer scope.
        PORT_UPDATE(PORT_UPDATE_OTHER_CHECKS, CRenderer::PortSumRenderList());
#endif

        PORT_UPDATE(PORT_UPDATE_PRERENDER, CRenderer::PreRender());
        PORT_UPDATE(PORT_UPDATE_PRERENDER, CWorld::ProcessPedsAfterPreRender());
#ifdef PLATFORM_3DS
        // Sync ped root frames after PreRender finishes all pedestrian bone updates.
        PORT_UPDATE(PORT_UPDATE_OTHER_PED_ROOTS, PORT_UPDATE_PART(PORT_UPDATE_SHADOW_SYNC, CWorld::PortSyncPedRoots()));
#endif

        PORT_RENDER_BASE(PORT_RENDER_RT_SHADOWS);
        PORT_UPDATE(PORT_UPDATE_SHADOWS, PORT_UPDATE_PART(PORT_UPDATE_SHADOW_REAL, g_realTimeShadowMan.Update()));
        PORT_RENDER_BASE(PORT_RENDER_SETUP);

        PORT_UPDATE_BEGIN(begin, PORT_UPDATE_OTHER_BEGIN);
        CMirrors::BeforeMainRender();

        if (CWeather::LightningFlash)
        {
            CTimeCycle::SetFogRed(255);
            CTimeCycle::SetFogGreen(255);
            CTimeCycle::SetFogBlue(255);
            if (!DoRWStuffStartOfFrame_Horizon(255, 255, 255, 255, 255, 255, 255))
                return;
        }
        else
        {
            if (!DoRWStuffStartOfFrame_Horizon(
                    CTimeCycle::m_CurrentColours.m_nSkyTopRed, CTimeCycle::m_CurrentColours.m_nSkyTopGreen,
                    CTimeCycle::m_CurrentColours.m_nSkyTopBlue, CTimeCycle::m_CurrentColours.m_nSkyBottomRed,
                    CTimeCycle::m_CurrentColours.m_nSkyBottomGreen, CTimeCycle::m_CurrentColours.m_nSkyBottomBlue, 255))
                return;
        }

        PORT_UPDATE_END(begin);

        DefinedState();

        RwCameraSetFarClipPlane(Scene.camera, CTimeCycle::GetFarClip());
#ifdef PLATFORM_3DS
        CDraw::SetFarClipZ(CTimeCycle::GetFarClip());
#endif
        Scene.camera->fogPlane = CTimeCycle::GetFogStart();

        PORT_FX_CLASS(PORT_FX_POST, CMirrors::RenderMirrorBuffer());
        PORT_RENDER_BASE(PORT_RENDER_OTHER);

#ifdef PLATFORM_3DS
        // Dispatch Core 2 skinning jobs before RenderScene draws animated character meshes.
        PORT_RENDER(PORT_RENDER_SKIN_QUEUE, CRenderer::PortQueueSkinJobs());
#endif

        RenderScene();

        PORT_RENDER(PORT_RENDER_ALPHA, CVisibilityPlugins::RenderWeaponPedsForPC());
        CVisibilityPlugins::ResetWeaponPedsForPC();

#ifdef PLATFORM_3DS
        if (PortDrawPassOn(PORT_PASS_EFFECTS))
#endif
        RenderEffects();
#ifdef PLATFORM_3DS
        PORT_FRAME_SPLIT_RESOLVE();
#endif

        if ((TheCamera.GetBlurType() == 0 || TheCamera.GetBlurType() == 2) && TheCamera.m_ScreenReductionPercentage > 0.0f)
            TheCamera.SetMotionBlurAlpha(150);

        PORT_RENDER(PORT_RENDER_POST, TheCamera.RenderMotionBlur());

#ifdef PLATFORM_3DS
        PORT_RENDER(PORT_RENDER_PART_TAIL, PortRenderPartTail(PORT_PART_BEFORE_2D));
#endif

        PORT_RENDER(PORT_RENDER_HUD, Render2dStuff());
    }
    else
    {
        CDraw::CalculateAspectRatio();
        CameraSize(Scene.camera, NULL, CMaths::Tan(CDraw::GetFOV() * (PI / 360.0f)), CDraw::GetAspectRatio());
        CVisibilityPlugins::SetRenderWareCamera(Scene.camera);
        RwCameraClear(Scene.camera, (RwRGBA *)&gColourTop, rwCAMERACLEARZ);
        if (!RsCameraBeginUpdate(Scene.camera))
            return;
        // A fix of PC's own (#4427, GTA_FIXES: the wiki's Fixes page). A static shadow that nobody stored in a frame
        // is freed only by RenderScene's CShadows::UpdateStaticShadows, and a dark screen skips RenderScene. Through
        // an entry exit's transition, a death or a mission's fade, the last area's static shadows (mostly street
        // lights' pools, by then far from the camera) kept their poly bunches. The new area's shadows, stored by the
        // first drawn frame's PreRender before RenderScene freed the old ones, were refused or cut short, and a
        // shadow cut short stays cut short while it's stored in the same place. A dark frame frees them as a drawn
        // frame does; the permanent shadows that CGame::Process stored this frame stay
        if (TheCamera.GetScreenFadeStatus() == DARK_SCREEN)
            CShadows::UpdateStaticShadows();
    }

    PORT_RENDER_BEGIN(hud, PORT_RENDER_HUD);
    PORT_FX_CLASS(PORT_FX_HUD, drawMenu());

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)NULL);
    DoFade();

    Render2dStuffAfterFade();
#ifndef PLATFORM_3DS
    CCredits::Render();
#endif
    PORT_RENDER_END(hud);
#ifdef PLATFORM_3DS
    PORT_RENDER(PORT_RENDER_BOTTOM, PortBottomUiRender());
#endif

    PORT_RENDER(PORT_RENDER_END, DoRWStuffEndOfFrame());
}

void DiscordPresenceProcess();  // port/linux/platform/discord_presence.cpp's: Discord Rich Presence (#5599)
void DiscordPresenceShutdown();

RsEventStatus AppEventHandler(RsEvent event, void *param)
{
    switch (event)
    {
    case rsINITIALIZE:
        CGame::InitialiseOnceBeforeRW();
        return RsInitialize() ? rsEVENTPROCESSED : rsEVENTERROR;

    case rsCAMERASIZE:
    {
        float ViewWindow = CMaths::Tan(CDraw::GetFOV() * (PI / 360.0f));
#ifdef PLATFORM_3DS
        CameraSize(Scene.camera, (RwRect *)param, ViewWindow, CDraw::CalculateAspectRatio());
#else
        CameraSize(Scene.camera, (RwRect *)param, ViewWindow, DEFAULT_ASPECTRATIO);
#endif
        return rsEVENTPROCESSED;
    }

    case rsRWINITIALIZE:
    {
        RwBool rt = Initialise3D(param);
        return rt ? rsEVENTPROCESSED : rsEVENTERROR;
    }

    case rsRWTERMINATE:
        Terminate3D(param);
        return rsEVENTPROCESSED;

    case rsTERMINATE:
        DiscordPresenceShutdown();  // the activity cleared from the player's Discord profile
        CGame::FinalShutdown();
        return rsEVENTPROCESSED;

    case rsPLUGINATTACH:
        return PluginAttach() ? rsEVENTPROCESSED : rsEVENTERROR;

    case rsINPUTDEVICEATTACH:
        AttachInputDevices();
        return rsEVENTPROCESSED;

    case rsIDLE:
        DiscordPresenceProcess();
        Idle(param);
        return rsEVENTPROCESSED;

    case rsFRONTENDIDLE:
        DiscordPresenceProcess();
        FrontendIdle();
        return rsEVENTPROCESSED;

    case rsACTIVATE:
        return rsEVENTPROCESSED;

    default:
        return rsEVENTNOTPROCESSED;
    }
}
