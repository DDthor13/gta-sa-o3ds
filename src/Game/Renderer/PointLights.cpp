#include "pointlights.h"

#include <rwcore.h>

#include "../Collision/ColPoint.h"
#include "../Core/Camera.h"
#include "../Core/World.h"
#include "../Maths/Maths.h"
#include "../RwStuff/setup.h"
#include "../Animation/CutsceneMgr.h"
#include "../Core/Timer.h"
#include "Sprite.h"
#include "clouds.h"
#include "weather.h"

#include "../RwStuff/lights.h"
#ifdef PLATFORM_3DS
#include "../Core/Entity.h"
#include "../Core/Game.h"
#include "../skeleton/skeleton.h"
#include "command_parts_3ds.h"
#include "fx_fill_3ds.h"
#include "vfx_settings_3ds.h"
// Limit per-billboard and per-frame additive fog screen fill to bound PICA200 overdraw.
static const float PORT3DS_FOG_BILLBOARD_MAX_SCREENS = 0.35f;
static const float PORT3DS_FOG_FRAME_MAX_SCREENS = 2.5f;
#endif

CRegisteredPointLight CPointLights::aLights[NUM_POINTLIGHTS];
CVector CPointLights::aCachedMapReads[NUM_CACHED_MAP_READS];
Int32 CPointLights::NextCachedValue;
Int32 CPointLights::NumLights;
float CPointLights::aCachedMapReadResults[NUM_CACHED_MAP_READS];

// Android's is a static const. The original's is a global (?FogSizes@@3PAMA: not const) at the start of this file's
// .data (8d5068)
float FogSizes[8] = {1.3f, 2.0f, 1.7f, 2.0f, 1.4f, 2.1f, 1.5f, 2.3f};

// The float literals left bare in this file are tuning (forces, speeds, distances, times, scales) and arithmetic, most
// used once with no meaning beyond it. Android's PointLights.cpp has 27 of their 27 values as literals too, and no name
// is known for them, so they stay numbers (#4452).

void CPointLights::Init()
{
    Int32 C;

    NextCachedValue = 0;

    for (C = 0; C < NUM_CACHED_MAP_READS; C++)
    {
        aCachedMapReads[C] = CVector(0.0f, 0.0f, 0.0f);
        aCachedMapReadResults[C] = 0.0f;
    }
}

void CPointLights::AddLight(UInt8 Type, CVector Coors, CVector Dir, float Range, float Red, float Green, float Blue,
                            UInt8 FogEffect, bool bCastsShadowFromPlayerCarAndPed, CEntity *pArgCastingEntity)
{
    float DiffX, DiffY, Distance, Mult;

    DiffX = Coors.x - TheCamera.GetPosition().x;
    if (DiffX < Range + POINTLIGHT_CAMERA_MARGIN && DiffX > -(Range + POINTLIGHT_CAMERA_MARGIN))
    {
        DiffY = Coors.y - TheCamera.GetPosition().y;
        if (DiffY < Range + POINTLIGHT_CAMERA_MARGIN && DiffY > -(Range + POINTLIGHT_CAMERA_MARGIN))
        {
            if (NumLights < NUM_POINTLIGHTS)
            {
                const float rangeWithMargin = Range + POINTLIGHT_CAMERA_MARGIN;
                const float DiffZ = Coors.z - TheCamera.GetPosition().z;
                const float DistSq = DiffX * DiffX + DiffY * DiffY + DiffZ * DiffZ;
                if (DistSq < rangeWithMargin * rangeWithMargin)
                {
                    aLights[NumLights].Type = Type;
                    aLights[NumLights].FogEffect = FogEffect;
                    aLights[NumLights].Coors = Coors;
                    aLights[NumLights].Dir = Dir;
                    aLights[NumLights].Range = Range;
                    aLights[NumLights].m_fRangeSq = Range * Range;
                    aLights[NumLights].m_fInvRange = Range > 0.0f ? (1.0f / Range) : 0.0f;
                    aLights[NumLights].bCastsShadowFromPlayerCarAndPed = bCastsShadowFromPlayerCarAndPed;
                    aLights[NumLights].pCastingEntity = pArgCastingEntity;

                    const float fullRange = 0.75f * rangeWithMargin;
                    if (DistSq < fullRange * fullRange)
                    {
                        aLights[NumLights].Red = Red;
                        aLights[NumLights].Green = Green;
                        aLights[NumLights].Blue = Blue;
                    }
                    else
                    {
                        Distance = CMaths::Sqrt(DistSq);
                        Mult = 1.0f - (Distance / rangeWithMargin - 0.75f) * 4.0f;
                        aLights[NumLights].Red = Mult * Red;
                        aLights[NumLights].Green = Mult * Green;
                        aLights[NumLights].Blue = Mult * Blue;
                    }
                    NumLights++;
                }
            }
        }
    }
}

// PC: no MultNorm, the total takes a third of each colour, and the falloff is flat up to half the range. The deltas
// and the normalised direction are Android's separate floats (DeltaX/Y/Z, DirX/Y/Z), not a CVector: the original has
// them above Range, Multiplier and Distance and below LightMult, which a 12-byte local can't be, as cl packs the frame
// by size first (docs/decompiling.md#the-stack-frame), and each Dir takes its Delta's slot.
float CPointLights::GenerateLightsAffectingObject(const CVector *pCoors, float *pPointLightsTotal, CEntity *pEntity)
{
    float Range, DeltaX, DeltaY, DeltaZ, Distance, Multiplier;
    float LightMult, DistScaled, RDistance, DirX, DirY, DirZ, DotPr;
    Int16 Light;

    LightMult = 1.0f;

#ifdef PLATFORM_3DS
    // Match active extra directional light budget to hardware shader and fragment lighting limits.
    const bool directLit =
        pDirect && (RpLightGetFlags(pDirect) & rpLIGHTLIGHTATOMICS) &&
        (pDirect->color.red > 0.0001f || pDirect->color.green > 0.0001f || pDirect->color.blue > 0.0001f);
    Int32 maxExtra;
    if (CGame::currArea != AREA_MAIN_MAP)
        maxExtra = NUM_EXTRA_DIRECTIONALS;
    else if (pEntity && pEntity->GetIsTypePed() && PortVfxGetFragLighting() && !PortRenderStereoActive())
        maxExtra = directLit ? 1 : 2;
    else
        maxExtra = 2;

    PortExtraDirectionalLight best[NUM_EXTRA_DIRECTIONALS];
    Int32 numBest = 0;
    Int32 lowestIdx = 0;
    float lowestStrength = 0.0f;

    for (Light = 0; Light < NumLights; Light++)
    {
        const CRegisteredPointLight &pl = aLights[Light];
        if (pl.Type == PLTYPE_ONLYFOGEFFECT_ALWAYS || pl.Type == PLTYPE_ONLYFOGEFFECT)
            continue;

        Range = pl.Range;
        DeltaX = pl.Coors.x - pCoors->x;
        if (DeltaX <= -Range || DeltaX >= Range)
            continue;
        DeltaY = pl.Coors.y - pCoors->y;
        if (DeltaY <= -Range || DeltaY >= Range)
            continue;
        DeltaZ = pl.Coors.z - pCoors->z;
        if (DeltaZ <= -Range || DeltaZ >= Range)
            continue;

        float DistSq = DeltaX * DeltaX + DeltaY * DeltaY + DeltaZ * DeltaZ;
        if (DistSq >= pl.m_fRangeSq)
            continue;

        if (pl.Type == PLTYPE_ANTILIGHT)
        {
            Distance = CMaths::Sqrt(DistSq);
            LightMult = CMaths::MultNorm(LightMult, Distance * pl.m_fInvRange);
            continue;
        }

        const bool isDir = (pl.Type == PLTYPE_DIRECTIONAL && pl.pCastingEntity != pEntity);
        const float maxRGB = CMaths::Max(CMaths::Max(pl.Red, pl.Green), pl.Blue);
        float negDot = 0.0f;

        if (!pPointLightsTotal)
        {
            if (maxRGB <= 0.0f)
                continue;
            if (numBest >= maxExtra && maxRGB <= lowestStrength)
                continue;
            if (isDir)
            {
                negDot = -(DeltaX * pl.Dir.x + DeltaY * pl.Dir.y + DeltaZ * pl.Dir.z);
                if (negDot <= 0.0f || 4.0f * negDot * negDot <= DistSq)
                    continue;
            }
        }

        Distance = CMaths::Sqrt(DistSq);
        DistScaled = Distance * pl.m_fInvRange;
        if (pPointLightsTotal)
        {
            Multiplier = 1.0f - DistScaled;
            *pPointLightsTotal += Multiplier * (pl.Red + pl.Green + pl.Blue) * (1.0f / 3.0f);
            if (maxRGB <= 0.0f)
                continue;
            if (numBest >= maxExtra && maxRGB <= lowestStrength)
                continue;
            if (isDir)
            {
                negDot = -(DeltaX * pl.Dir.x + DeltaY * pl.Dir.y + DeltaZ * pl.Dir.z);
                if (negDot <= 0.0f || 4.0f * negDot * negDot <= DistSq)
                    continue;
            }
        }

        if (Distance == 0.0f)
            continue;

        Multiplier = DistScaled < 0.5f ? 1.0f : (1.0f - (DistScaled - 0.5f) * 2.0f);
        if (Multiplier <= 0.0f)
            continue;
        if (numBest >= maxExtra && maxRGB * Multiplier <= lowestStrength)
            continue;

        RDistance = 1.0f / Distance;
        if (isDir)
        {
            DotPr = negDot * RDistance;
            Multiplier = CMaths::MultNorm(Multiplier, CMaths::Max(0.0f, CMaths::MultNorm(DotPr - 0.5f, 2.0f)));
            if (Multiplier <= 0.0f)
                continue;
        }

        float ourStrength = maxRGB * Multiplier;
        if (numBest >= maxExtra && ourStrength <= lowestStrength)
            continue;

        DirX = CMaths::MultNorm(DeltaX, RDistance);
        DirY = CMaths::MultNorm(DeltaY, RDistance);
        DirZ = CMaths::MultNorm(DeltaZ, RDistance);

        Int32 slot = (numBest < maxExtra) ? (numBest++) : lowestIdx;
        best[slot].dirX = DirX;
        best[slot].dirY = DirY;
        best[slot].dirZ = DirZ;
        best[slot].red = CMaths::MultNorm(pl.Red, Multiplier);
        best[slot].green = CMaths::MultNorm(pl.Green, Multiplier);
        best[slot].blue = CMaths::MultNorm(pl.Blue, Multiplier);
        best[slot].strength = ourStrength;

        if (numBest == maxExtra)
        {
            lowestIdx = 0;
            lowestStrength = best[0].strength;
            for (Int32 c = 1; c < maxExtra; c++)
            {
                if (best[c].strength < lowestStrength)
                {
                    lowestStrength = best[c].strength;
                    lowestIdx = c;
                }
            }
        }
    }

    PortSetExtraDirectionalLights(best, numBest);

    return LightMult;
#else
    for (Light = 0; Light < NumLights; Light++)
    {
        if (aLights[Light].Type != PLTYPE_ONLYFOGEFFECT_ALWAYS && aLights[Light].Type != PLTYPE_ONLYFOGEFFECT)
        {
            Range = aLights[Light].Range;
            DeltaX = aLights[Light].Coors.x - pCoors->x;
            if (DeltaX > -Range && DeltaX < Range)
            {
                DeltaY = aLights[Light].Coors.y - pCoors->y;
                if (DeltaY > -Range && DeltaY < Range)
                {
                    DeltaZ = aLights[Light].Coors.z - pCoors->z;
                    if (DeltaZ > -Range && DeltaZ < Range)
                    {
                        float DistSq = DeltaX * DeltaX + DeltaY * DeltaY + DeltaZ * DeltaZ;
                        if (DistSq < aLights[Light].m_fRangeSq)
                        {
                            Distance = CMaths::Sqrt(DistSq);
                            if (aLights[Light].Type == PLTYPE_ANTILIGHT)
                            {
                                // The division is in both arms, where Android works DistScaled out once ahead of the
                                // test (#2164): the original's line table (libGTASA.so) has its one vdiv at line 0,
                                // between the distance test (PointLights.cpp:179) and the type test (181), which r15c
                                // clang gives two divisions hoisted out of the arms and not one of its own statement.
                                // Here the frame wants the extra reference to Range and Distance (Range below
                                // Multiplier, Distance below the deltas), and cl merges the two into the one ahead of the
                                // jump (docs/symptoms/2026-11-13-0710-code-cl-merges-*)
                                LightMult = CMaths::MultNorm(LightMult, Distance * aLights[Light].m_fInvRange);
                            }
                            else
                            {
                                DistScaled = Distance * aLights[Light].m_fInvRange;
                                if (pPointLightsTotal)
                                {
                                    Multiplier = 1.0f - DistScaled;
                                    *pPointLightsTotal += Multiplier * aLights[Light].Red * (1.0f / 3.0f);
                                    *pPointLightsTotal += Multiplier * aLights[Light].Green * (1.0f / 3.0f);
                                    *pPointLightsTotal += Multiplier * aLights[Light].Blue * (1.0f / 3.0f);
                                }

                                if (DistScaled < 0.5f)
                                    Multiplier = 1.0f;
                                else
                                    Multiplier = 1.0f - (DistScaled - 0.5f) * 2.0f;

                                if (Distance != 0.0f)
                                {
                                    RDistance = 1.0f / Distance;
                                    DirX = CMaths::MultNorm(DeltaX, RDistance);
                                    DirY = CMaths::MultNorm(DeltaY, RDistance);
                                    DirZ = CMaths::MultNorm(DeltaZ, RDistance);

                                    if (aLights[Light].Type == PLTYPE_DIRECTIONAL &&
                                        aLights[Light].pCastingEntity != pEntity)
                                    {
                                        // libGTASA's DotPr has no location: the negation folds into the subtraction
                                        // below, and only with `-(` do 223's columns (66, 69) and 224's (97) put both
                                        // statements at one column. Line 224 inlines MultNorm(x, 2.0f), Max(0.0f, x)
                                        // and MultNorm(Multiplier, x), the order their parameters' locations give.
                                        DotPr = -(CMaths::MultNorm(DirX, aLights[Light].Dir.x) +
                                                  CMaths::MultNorm(DirY, aLights[Light].Dir.y) +
                                                  CMaths::MultNorm(DirZ, aLights[Light].Dir.z));
                                        Multiplier = CMaths::MultNorm(
                                            Multiplier, CMaths::Max(0.0f, CMaths::MultNorm(DotPr - 0.5f, 2.0f)));
                                    }

                                    if (Multiplier > 0.0f)
                                    {
                                        // The colour is MultNorm's first argument: libGTASA's `a` holds it (231-233)
                                        AddAnExtraDirectionalLight(Scene.world, DirX, DirY, DirZ,
                                                                   CMaths::MultNorm(aLights[Light].Red, Multiplier),
                                                                   CMaths::MultNorm(aLights[Light].Green, Multiplier),
                                                                   CMaths::MultNorm(aLights[Light].Blue, Multiplier));
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    return LightMult;
#endif
}

float CPointLights::GetLightMultiplier(const CVector *pCoors)
{
    float DeltaX, DeltaY, DeltaZ;
    float Range, Multiplier;
    float Distance, DistScaled;
    float lightMult = 1.0f;
    float lightTotal = 0.0f;
    Int16 Light;

    for (Light = 0; Light < NumLights; Light++)
    {
        if (aLights[Light].Type != PLTYPE_ONLYFOGEFFECT_ALWAYS && aLights[Light].Type != PLTYPE_ONLYFOGEFFECT)
        {
            Range = aLights[Light].Range;
            DeltaX = aLights[Light].Coors.x - pCoors->x;
            if (DeltaX > -Range && DeltaX < Range)
            {
                DeltaY = aLights[Light].Coors.y - pCoors->y;
                if (DeltaY > -Range && DeltaY < Range)
                {
                    DeltaZ = aLights[Light].Coors.z - pCoors->z;
                    if (DeltaZ > -Range && DeltaZ < Range)
                    {
                        float DistSq = DeltaX * DeltaX + DeltaY * DeltaY + DeltaZ * DeltaZ;
                        if (DistSq < aLights[Light].m_fRangeSq)
                        {
                            Distance = CMaths::Sqrt(DistSq);
                            DistScaled = Distance * aLights[Light].m_fInvRange;
                            if (aLights[Light].Type == PLTYPE_ANTILIGHT)
                            {
                                lightMult *= DistScaled;
                            }
                            else
                            {
                                Multiplier = 1.0f - DistScaled;

                                lightTotal += Multiplier * aLights[Light].Red * (1.0f / 3.0f);
                                lightTotal += Multiplier * aLights[Light].Green * (1.0f / 3.0f);
                                lightTotal += Multiplier * aLights[Light].Blue * (1.0f / 3.0f);
                            }
                        }
                    }
                }
            }
        }
    }

    return lightTotal + lightMult;
}

void CPointLights::RemoveLightsAffectingObject()
{
    RemoveExtraDirectionalLights(Scene.world);
}

static inline void BeginFogEffectRender(bool &bRenderStateSet)
{
    if (!bRenderStateSet)
    {
        RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
        RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)rwBLENDONE);
        RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)rwBLENDONE);
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpCloudTex[0]));
        CSprite::InitSpriteBuffer();
        bRenderStateSet = true;
    }
}

// PC's is older than Android's: the coordinates are cut to 16 bits and rounded down with a %, the sprite's index comes
// from the shifted coordinates with its low bit as the test, and the light type is tested with ifs. X, Y and Index
// are each loop nest's own (the original has them in other slots in the two), and the directional light's second
// differences are stored in DiffX and DiffY again, where Android has DiffX2 and DiffY2: the original has one slot
// for both
// The directional light's ground height reads TestColPoint's m_vecPosition directly: libGTASA's DWARF lists no CColPoint
// accessor among the function's inlined calls (a reference getter can leave none, so it doesn't prove it). Through
// GetPosition() the point light's squared camera distance loads its x term's factors the other way round, as one
// local-class symbol more (the getter's `this`) moves its C2 numbers (getpos3, 2026-11-14)
// The locals are libGTASA's DWARF's, at its scopes: EndPoint and ScreenCoors (line 367) and decreaseFogTexBanding (377,
// const 0 throughout, so any use it had folded away; declared and never read here). EndPoint assigned rather than built
// in its block costs cl one front-end temporary, which the unused local and the DWARF's lack of a float copy of
// LoopX/LoopY balance (crG, docs/symptoms/2026-11-20-0248-address-taken-*)
void CPointLights::RenderFogEffect()
{
    CVector EndPoint, ScreenCoors;
    float MinX, MaxX, MinY, MaxY;
#ifndef PLATFORM_3DS
    float RelX, RelY;
#endif
    float RelZ, Dot, I;
    float LengthRelSqr, LengthSideSqr, LengthRel;
    float CamDist;
    float OurFoggyness;
#ifndef PLATFORM_3DS
    CColPoint TestColPoint;
    CEntity *TestEntity;
#endif
    uint32 decreaseFogTexBanding = 0;
    float EFFECTSIZERADIUS;

    if (CCutsceneMgr::IsCutsceneRunning() || NumLights <= 0)
        return;

    bool bRenderStateSet = false;
    const CVector &camPos = TheCamera.GetPosition();
    const uint32 timeMs = CTimer::GetTimeInMilliseconds();
#ifdef PLATFORM_3DS
    const CVector camForward = TheCamera.GetForward();
    const float dirFogRot = (timeMs & 8191) * (6.28f / 8192.0f);
    float fogFrameScreens = 0.0f;
    // Reuse directional fog ground samples within one frame without polluting static streetlamp cache.
    struct DirFogGroundSample
    {
        int32 x;
        int32 y;
        float startZ;
        float groundZ;
        bool hit;
    };
    DirFogGroundSample dirGroundCache[16];
    int32 dirGroundCount = 0;
    int32 dirGroundNext = 0;
#endif

    for (int32 Light = 0; Light < NumLights; Light++)
    {
#ifdef PLATFORM_3DS
        // Stop evaluating remaining lights once the frame fog fill budget is exhausted.
        if (fogFrameScreens >= PORT3DS_FOG_FRAME_MAX_SCREENS)
            break;
#endif
        if (aLights[Light].FogEffect == FOGEFF_ON || aLights[Light].FogEffect == FOGEFF_ALWAYS)
        {
            if (aLights[Light].FogEffect == FOGEFF_ON)
            {
                OurFoggyness = CWeather::Foggyness;
                EFFECTSIZERADIUS = POINTLIGHT_FOG_RADIUS;
            }
            else
            {
                OurFoggyness = POINTLIGHT_FOG_ALWAYS_FOGGYNESS;
                EFFECTSIZERADIUS = POINTLIGHT_FOG_ALWAYS_RADIUS;
            }

            if (OurFoggyness != 0.0f)
            {
                if (aLights[Light].Type == PLTYPE_DIRECTIONAL)
                {
#ifdef PLATFORM_3DS
                    const CVector &lightCoors = aLights[Light].Coors;
                    const CVector &lightDir = aLights[Light].Dir;
                    // Match AddLight's 35-meter headlight fade distance to prevent premature fog pop-out.
                    const float maxDirCamDist = 35.0f + POINTLIGHT_DIRECTIONAL_FOG_LENGTH;
                    const float lightCamDx = lightCoors.x - camPos.x;
                    const float lightCamDy = lightCoors.y - camPos.y;
                    if (lightCamDx * lightCamDx + lightCamDy * lightCamDy > maxDirCamDist * maxDirCamDist)
                        continue;

                    EndPoint = lightCoors + lightDir * POINTLIGHT_DIRECTIONAL_FOG_LENGTH;
                    const float startFwd = DotProduct(lightCoors - camPos, camForward);
                    const float endFwd = DotProduct(EndPoint - camPos, camForward);
                    if (startFwd < -7.5f && endFwd < -7.5f)
                        continue;

                    if (EndPoint.x < lightCoors.x)
                    {
                        MinX = EndPoint.x;
                        MaxX = lightCoors.x;
                    }
                    else
                    {
                        MinX = lightCoors.x;
                        MaxX = EndPoint.x;
                    }
                    if (EndPoint.y < lightCoors.y)
                    {
                        MinY = EndPoint.y;
                        MaxY = lightCoors.y;
                    }
                    else
                    {
                        MinY = lightCoors.y;
                        MaxY = EndPoint.y;
                    }

                    MinX -= 5.0f;
                    MaxX += 5.0f;
                    MinY -= 5.0f;
                    MaxY += 5.0f;

                    const float rayStartZ = lightCoors.z + 10.0f;
                    const float invDirFogLength = 1.0f / POINTLIGHT_DIRECTIONAL_FOG_LENGTH;
                    const float dirFogIntensityScale = OurFoggyness * 50.0f;

                    const int32 startGridX = (Int16)MinX / POINTLIGHT_DIRECTIONAL_FOG_GRID;
                    const int32 startX = startGridX * POINTLIGHT_DIRECTIONAL_FOG_GRID;
                    const int32 endX = (Int16)MaxX + POINTLIGHT_DIRECTIONAL_FOG_GRID;
                    const int32 startGridY = (Int16)MinY / POINTLIGHT_DIRECTIONAL_FOG_GRID;
                    const int32 startY = startGridY * POINTLIGHT_DIRECTIONAL_FOG_GRID;
                    const int32 endY = (Int16)MaxY + POINTLIGHT_DIRECTIONAL_FOG_GRID;

                    for (int32 LoopX = startX, gridX = startGridX; LoopX <= endX;
                         LoopX += POINTLIGHT_DIRECTIONAL_FOG_GRID, gridX++)
                    {
                        if (fogFrameScreens >= PORT3DS_FOG_FRAME_MAX_SCREENS)
                            break;
                        const float relX = (float)LoopX - lightCoors.x;
                        const float relXSqr = relX * relX;
                        const float relXDot = relX * lightDir.x;

                        for (int32 LoopY = startY, gridY = startGridY; LoopY <= endY;
                             LoopY += POINTLIGHT_DIRECTIONAL_FOG_GRID, gridY++)
                        {
                            if (fogFrameScreens >= PORT3DS_FOG_FRAME_MAX_SCREENS)
                                break;
                            Int16 RandomKey = (Int16)((gridX ^ gridY) & 15);
                            if (RandomKey & 1)
                            {
                                RandomKey >>= 1;

                                const float relY = (float)LoopY - lightCoors.y;
                                const float relXYDot = relXDot + relY * lightDir.y;
                                const float relXYSqr = relXSqr + relY * relY;
                                if (relXYDot > 0.0f && relXYDot < POINTLIGHT_DIRECTIONAL_FOG_LENGTH &&
                                    relXYSqr - relXYDot * relXYDot < 25.0f)
                                {
                                    float groundZ = 0.0f;
                                    bool groundHit = false;
                                    bool foundCached = false;
                                    for (int32 c = 0; c < dirGroundCount; c++)
                                    {
                                        if (dirGroundCache[c].x == LoopX && dirGroundCache[c].y == LoopY &&
                                            CMaths::Abs(dirGroundCache[c].startZ - rayStartZ) < 0.5f)
                                        {
                                            groundZ = dirGroundCache[c].groundZ;
                                            groundHit = dirGroundCache[c].hit;
                                            foundCached = true;
                                            break;
                                        }
                                    }
                                    if (!foundCached)
                                    {
                                        CColPoint dirColPoint;
                                        CEntity *dirHitEntity;
                                        groundHit = CWorld::ProcessVerticalLine(
                                            CVector((float)LoopX, (float)LoopY, rayStartZ),
                                            rayStartZ - POINTLIGHT_GROUND_TEST_DEPTH, dirColPoint, dirHitEntity, true,
                                            false, false, false, true, false, NULL);
                                        if (groundHit)
                                            groundZ = dirColPoint.GetPosition().z;
                                        dirGroundCache[dirGroundNext].x = LoopX;
                                        dirGroundCache[dirGroundNext].y = LoopY;
                                        dirGroundCache[dirGroundNext].startZ = rayStartZ;
                                        dirGroundCache[dirGroundNext].groundZ = groundZ;
                                        dirGroundCache[dirGroundNext].hit = groundHit;
                                        dirGroundNext = (dirGroundNext + 1) & 15;
                                        if (dirGroundCount < 16)
                                            dirGroundCount++;
                                    }
                                    if (groundHit)
                                    {
                                        const float sampleZ = groundZ + 1.3f;
                                        RelZ = sampleZ - lightCoors.z;
                                        Dot = relXYDot + RelZ * lightDir.z;
                                        if (Dot > 0.0f && Dot < POINTLIGHT_DIRECTIONAL_FOG_LENGTH)
                                        {
                                            LengthRelSqr = relXYSqr + RelZ * RelZ;
                                            LengthSideSqr = LengthRelSqr - Dot * Dot;

                                            if (LengthSideSqr < 25.0f)
                                            {
                                                LengthRel = CMaths::Sqrt(LengthRelSqr);
                                                const float dotNorm = Dot * invDirFogLength;
                                                I = (Dot / LengthRel) * dirFogIntensityScale;
                                                I *= 1.0f - dotNorm * dotNorm;
                                                I *= 1.0f - LengthSideSqr * (1.0f / 25.0f);

                                                float ScaleX, ScaleY;
                                                if (CSprite::CalcScreenCoors(
                                                        CVector((float)LoopX, (float)LoopY, sampleZ), &ScreenCoors,
                                                        &ScaleX, &ScaleY, true, true))
                                                {
                                                    float fogSizeX = FogSizes[RandomKey] * ScaleX;
                                                    float fogSizeY = FogSizes[RandomKey] * ScaleY;
                                                    float fogScreens = PortFxScreenQuadScreens(
                                                        ScreenCoors.x, ScreenCoors.y, fogSizeX, fogSizeY,
                                                        (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight);
                                                    if (fogScreens > 0.0f &&
                                                        fogScreens <= PORT3DS_FOG_BILLBOARD_MAX_SCREENS &&
                                                        fogFrameScreens + fogScreens <= PORT3DS_FOG_FRAME_MAX_SCREENS)
                                                    {
                                                        BeginFogEffectRender(bRenderStateSet);
                                                        fogFrameScreens += fogScreens;
                                                        const float RecipZ = 1.0f / ScreenCoors.z;
                                                        CSprite::RenderBufferedOneXLUSprite_Rotate_Aspect(
                                                            ScreenCoors.x, ScreenCoors.y, ScreenCoors.z, fogSizeX,
                                                            fogSizeY, I * aLights[Light].Red, I * aLights[Light].Green,
                                                            I * aLights[Light].Blue, I, RecipZ, dirFogRot, 255);
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
#else
                    EndPoint = aLights[Light].Coors + aLights[Light].Dir * POINTLIGHT_DIRECTIONAL_FOG_LENGTH;

                    if (EndPoint.x < aLights[Light].Coors.x)
                    {
                        MinX = EndPoint.x;
                        MaxX = aLights[Light].Coors.x;
                    }
                    else
                    {
                        MinX = aLights[Light].Coors.x;
                        MaxX = EndPoint.x;
                    }
                    if (EndPoint.y < aLights[Light].Coors.y)
                    {
                        MinY = EndPoint.y;
                        MaxY = aLights[Light].Coors.y;
                    }
                    else
                    {
                        MinY = aLights[Light].Coors.y;
                        MaxY = EndPoint.y;
                    }

                    MinX -= 5.0f;
                    MaxX += 5.0f;
                    MinY -= 5.0f;
                    MaxY += 5.0f;

                    for (int32 LoopX = (Int16)MinX - (Int16)MinX % POINTLIGHT_DIRECTIONAL_FOG_GRID;
                         LoopX <= (Int16)MaxX + POINTLIGHT_DIRECTIONAL_FOG_GRID;
                         LoopX += POINTLIGHT_DIRECTIONAL_FOG_GRID)
                    {
                        for (int32 LoopY = (Int16)MinY - (Int16)MinY % POINTLIGHT_DIRECTIONAL_FOG_GRID;
                             LoopY <= (Int16)MaxY + POINTLIGHT_DIRECTIONAL_FOG_GRID;
                             LoopY += POINTLIGHT_DIRECTIONAL_FOG_GRID)
                        {
                            Int16 RandomKey = ((LoopX >> 2) ^ (LoopY >> 2)) & 15;
                            if (RandomKey & 1)
                            {
                                RandomKey >>= 1;

                                RelX = LoopX - aLights[Light].Coors.x;
                                RelY = LoopY - aLights[Light].Coors.y;
                                Dot = RelX * aLights[Light].Dir.x + RelY * aLights[Light].Dir.y;
                                if (Dot > 0.0f && Dot < POINTLIGHT_DIRECTIONAL_FOG_LENGTH &&
                                    RelX * RelX + RelY * RelY - Dot * Dot < 25.0f)
                                {
                                    CVector WorldCoors(LoopX, LoopY, aLights[Light].Coors.z + 10.0f);
                                    if (CWorld::ProcessVerticalLine(WorldCoors,
                                                                    WorldCoors.z - POINTLIGHT_GROUND_TEST_DEPTH,
                                                                    TestColPoint, TestEntity, true, false, false, false,
                                                                    true, false, NULL))
                                    {
                                        WorldCoors.z = TestColPoint.GetPosition().z + 1.3f;

                                        RelX = LoopX - aLights[Light].Coors.x;
                                        RelY = LoopY - aLights[Light].Coors.y;
                                        RelZ = WorldCoors.z - aLights[Light].Coors.z;
                                        Dot = RelX * aLights[Light].Dir.x + RelY * aLights[Light].Dir.y +
                                               RelZ * aLights[Light].Dir.z;
                                        if (Dot > 0.0f && Dot < POINTLIGHT_DIRECTIONAL_FOG_LENGTH)
                                        {
                                            LengthRelSqr = RelX * RelX + RelY * RelY + RelZ * RelZ;
                                            LengthSideSqr = LengthRelSqr - Dot * Dot;

                                            if (LengthSideSqr < 25.0f)
                                            {
                                                LengthRel = CMaths::Sqrt(LengthRelSqr);
                                                I = Dot / LengthRel * OurFoggyness * 50.0f;
                                                I *= 1.0f - (Dot / POINTLIGHT_DIRECTIONAL_FOG_LENGTH) *
                                                                (Dot / POINTLIGHT_DIRECTIONAL_FOG_LENGTH);
                                                I *= 1.0f - LengthSideSqr * (1.0f / 25.0f);

                                                float ScaleX, ScaleY;
                                                if (CSprite::CalcScreenCoors(CVector(LoopX, LoopY, WorldCoors.z),
                                                                             &ScreenCoors, &ScaleX, &ScaleY, true,
                                                                             true))
                                                {
                                                    BeginFogEffectRender(bRenderStateSet);
                                                    const float RecipZ = 1.0f / ScreenCoors.z;
                                                    CSprite::RenderBufferedOneXLUSprite_Rotate_Aspect(
                                                        ScreenCoors.x, ScreenCoors.y, ScreenCoors.z,
                                                        FogSizes[RandomKey] * ScaleX, FogSizes[RandomKey] * ScaleY,
                                                        I * aLights[Light].Red, I * aLights[Light].Green,
                                                        I * aLights[Light].Blue, I, RecipZ,
                                                        (timeMs & 8191) * (6.28f / 8192.0f), 255);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
#endif
                }
                else if (aLights[Light].Type == PLTYPE_POINTLIGHT || aLights[Light].Type == PLTYPE_ONLYFOGEFFECT ||
                         aLights[Light].Type == PLTYPE_ONLYFOGEFFECT_ALWAYS)
                {
                    // Skip vertical raycasts and cache entries for lights outside maximum fog range.
                    const float maxLightCamDist =
                        POINTLIGHT_FOG_CAMERA_DIST + EFFECTSIZERADIUS + POINTLIGHT_FOG_GRID;
                    const float lightX = aLights[Light].Coors.x;
                    const float lightY = aLights[Light].Coors.y;
                    const float lightCamDx = lightX - camPos.x;
                    const float lightCamDy = lightY - camPos.y;
                    if (lightCamDx * lightCamDx + lightCamDy * lightCamDy >= maxLightCamDist * maxLightCamDist)
                        continue;

                    float ZVal;
                    if (ProcessVerticalLineUsingCache(aLights[Light].Coors, &ZVal))
                    {
                        MinX = lightX - EFFECTSIZERADIUS;
                        MaxX = EFFECTSIZERADIUS + lightX;
                        MinY = lightY - EFFECTSIZERADIUS;
                        MaxY = EFFECTSIZERADIUS + lightY;

                        const float effectSizeRadiusSqr = EFFECTSIZERADIUS * EFFECTSIZERADIUS;
                        const float invEffectSizeRadiusSqr = 1.0f / effectSizeRadiusSqr;
                        const float camDistMaxSqr = POINTLIGHT_FOG_CAMERA_DIST * POINTLIGHT_FOG_CAMERA_DIST;
                        const float camDistFullSqr = POINTLIGHT_FOG_FULL_CAMERA_DIST * POINTLIGHT_FOG_FULL_CAMERA_DIST;
                        const float invCamDistFull = 1.0f / POINTLIGHT_FOG_FULL_CAMERA_DIST;
                        const float fogIntensityScale = OurFoggyness * 37.0f;

                        const int32 startGridX = (Int16)MinX / POINTLIGHT_FOG_GRID;
                        const int32 startX = startGridX * POINTLIGHT_FOG_GRID;
                        const int32 endX = (Int16)MaxX + POINTLIGHT_FOG_GRID;
                        const int32 startGridY = (Int16)MinY / POINTLIGHT_FOG_GRID;
                        const int32 startY = startGridY * POINTLIGHT_FOG_GRID;
                        const int32 endY = (Int16)MaxY + POINTLIGHT_FOG_GRID;

                        for (int32 LoopX = startX, gridX = startGridX; LoopX <= endX;
                             LoopX += POINTLIGHT_FOG_GRID, gridX++)
                        {
#ifdef PLATFORM_3DS
                            if (fogFrameScreens >= PORT3DS_FOG_FRAME_MAX_SCREENS)
                                break;
#endif
                            const float diffLightX = (float)LoopX - lightX;
                            const float diffLightXSqr = diffLightX * diffLightX;
                            const float diffCamX = (float)LoopX - camPos.x;
                            const float diffCamXSqr = diffCamX * diffCamX;

                            for (int32 LoopY = startY, gridY = startGridY; LoopY <= endY;
                                 LoopY += POINTLIGHT_FOG_GRID, gridY++)
                            {
#ifdef PLATFORM_3DS
                                if (fogFrameScreens >= PORT3DS_FOG_FRAME_MAX_SCREENS)
                                    break;
#endif
                                Int16 RandomKey = (Int16)((gridX ^ gridY) & 15);
                                if (RandomKey & 1)
                                {
                                    RandomKey >>= 1;

                                    const float diffLightY = (float)LoopY - lightY;
                                    const float distSqr = diffLightXSqr + diffLightY * diffLightY;
                                    if (distSqr < effectSizeRadiusSqr)
                                    {
                                        const float diffCamY = (float)LoopY - camPos.y;
                                        const float camDistSqr = diffCamXSqr + diffCamY * diffCamY;
                                        if (camDistSqr < camDistMaxSqr)
                                        {
                                            if (camDistSqr < camDistFullSqr)
                                                I = 1.0f;
                                            else
                                            {
                                                CamDist = CMaths::Sqrt(camDistSqr);
                                                I = 1.0f - (CamDist - POINTLIGHT_FOG_FULL_CAMERA_DIST) * invCamDistFull;
                                            }

                                            I *= fogIntensityScale * (1.0f - distSqr * invEffectSizeRadiusSqr);

                                            float ScaleX, ScaleY;
                                            if (CSprite::CalcScreenCoors(CVector(LoopX, LoopY, ZVal + 1.6f),
                                                                         &ScreenCoors, &ScaleX, &ScaleY, true, true))
                                            {
#ifdef PLATFORM_3DS
                                                float fogSizeX = FogSizes[RandomKey] * ScaleX;
                                                float fogSizeY = FogSizes[RandomKey] * ScaleY * 0.7f;
                                                float fogScreens = PortFxScreenQuadScreens(
                                                    ScreenCoors.x, ScreenCoors.y, fogSizeX, fogSizeY,
                                                    (float)RsGlobal.screenWidth, (float)RsGlobal.screenHeight);
                                                if (fogScreens > 0.0f &&
                                                    fogScreens <= PORT3DS_FOG_BILLBOARD_MAX_SCREENS &&
                                                    fogFrameScreens + fogScreens <= PORT3DS_FOG_FRAME_MAX_SCREENS)
                                                {
                                                    BeginFogEffectRender(bRenderStateSet);
                                                    fogFrameScreens += fogScreens;
                                                    const float RecipZ = 1.0f / ScreenCoors.z;
                                                    CSprite::RenderBufferedOneXLUSprite_Rotate_Aspect(
                                                        ScreenCoors.x, ScreenCoors.y, ScreenCoors.z, fogSizeX, fogSizeY,
                                                        I * aLights[Light].Red, I * aLights[Light].Green,
                                                        I * aLights[Light].Blue, I, RecipZ,
                                                        ((timeMs + RandomKey * 2300) & 32767) * (6.28f / 32768.0f), 255);
                                                }
#else
                                                BeginFogEffectRender(bRenderStateSet);
                                                const float RecipZ = 1.0f / ScreenCoors.z;
                                                CSprite::RenderBufferedOneXLUSprite_Rotate_Aspect(
                                                    ScreenCoors.x, ScreenCoors.y, ScreenCoors.z,
                                                    FogSizes[RandomKey] * ScaleX,
                                                    FogSizes[RandomKey] * ScaleY * 0.7f, I * aLights[Light].Red,
                                                    I * aLights[Light].Green, I * aLights[Light].Blue, I, RecipZ,
                                                    ((timeMs + RandomKey * 2300) & 32767) * (6.28f / 32768.0f), 255);
#endif
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if (bRenderStateSet)
        CSprite::FlushSpriteBuffer();
}

bool CPointLights::ProcessVerticalLineUsingCache(CVector Coors, float *pResult)
{
    for (int32 C = 0; C < NUM_CACHED_MAP_READS; C++)
    {
        if (aCachedMapReads[C] == Coors)
        {
            *pResult = aCachedMapReadResults[C];
            return true;
        }
    }

    CColPoint TestColPoint;
    CEntity *TestEntity;

    if (CWorld::ProcessVerticalLine(Coors, Coors.z - POINTLIGHT_GROUND_TEST_DEPTH, TestColPoint, TestEntity, true,
                                    false, false, false, true, false, NULL))
    {
        aCachedMapReads[NextCachedValue] = Coors;
        aCachedMapReadResults[NextCachedValue] = TestColPoint.GetPosition().z;
        NextCachedValue = (NextCachedValue + 1) % NUM_CACHED_MAP_READS;
        *pResult = TestColPoint.GetPosition().z;
        return true;
    }

    return false;
}
