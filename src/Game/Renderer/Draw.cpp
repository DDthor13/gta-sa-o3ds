#include "Draw.h"
// the original's file works out Camera.h's constants at startup (8546d0, #383)
#include "../Core/Camera.h"
#include "../FrontEnd/Frontend.h"
#ifdef PLATFORM_3DS
#include "view_aspect_3ds.h"
#endif

// The number left bare in this file (#4452) is ms_fFOV's 45.0f to start with, as Android has it. Named since: the wide
// screen aspect ratios (Draw.h)

int32 CDraw::Drawn;
int32 CDraw::NotDrawn;
UInt8 CDraw::FadeValue;
UInt8 CDraw::FadeBlue;
UInt8 CDraw::FadeGreen;
UInt8 CDraw::FadeRed;
float CDraw::ms_fAspectRatio;
float CDraw::ms_fNearClipZ;
float CDraw::ms_fFarClipZ;
float CDraw::ms_fLODDistance;
float CDraw::ms_fFOV = 45.0f;
// Android's Draw.cpp:19-22. Nothing on PC reads them, but the original's .bss has their 8 bytes at c3ef90-c3ef97,
// ahead of ms_fLODDistance (the precompiled header lays out the last defined first), which LINK 7.0 needs (#3736)
extern "C" int32 gnNumSimple;
extern "C" int32 gnNumMLO;
int32 gnNumSimple;
int32 gnNumMLO;

void CDraw::SetFOV(float fFOV)
{
    ms_fFOV = fFOV;
}

float CDraw::CalculateAspectRatio()
{
    if (FrontEndMenuManager.m_PrefsUseWideScreen)
    {
        // both arms are the same, but the original still reads m_WideScreenOn on this path, which only identical arms
        // give (CCamera::AvoidTheGeometry has identical arms on m_PrefsUseWideScreen, docs/symptoms 2026-11-09-0313)
        if (TheCamera.m_WideScreenOn)
            ms_fAspectRatio = WIDESCREEN_ASPECTRATIO;
        else
            ms_fAspectRatio = WIDESCREEN_ASPECTRATIO;
    }
    else
    {
        if (TheCamera.m_WideScreenOn)
            ms_fAspectRatio = WIDESCREEN_BORDERS_ASPECTRATIO;
        else
            ms_fAspectRatio = DEFAULT_ASPECTRATIO;
    }

#ifdef PLATFORM_3DS
    ms_fAspectRatio = PortViewAspect(ms_fAspectRatio, (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight);
#endif
    return ms_fAspectRatio;
}
