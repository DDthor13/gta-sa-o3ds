// Partial: declarations are added as decompiled units need them.
#pragma once

#include <rwcore.h>
#include "../Core/dma.h"
#include "../Maths/Vector.h"

class CEntity;

struct CFlareDefinition
{
    float Position;
    float Size;
    Int16 RedMult;
    Int16 GreenMult;
    Int16 BlueMult;
    Int16 IntensityMult;
    Int16 Sprite;
};

// 0x3c bytes: CCoronas::Init clears the Identifiers 0x3c apart
class CRegisteredCorona
{
public:
    CVector Coordinates;  // 0x0
    u_native Identifier;  // 0xc
    RwTexture *pTex;  // 0x10
    float Size;  // 0x14
    float NormalAngle;  // 0x18
    float Range;  // 0x1c
    float PullTowardsCam;  // 0x20
    float HeightAboveGround;  // 0x24
    float FadeSpeed;  // 0x28
    UInt8 Red;  // 0x2c
    UInt8 Green;  // 0x2d
    UInt8 Blue;  // 0x2e
    UInt8 Intensity;  // 0x2f
    UInt8 FadedIntensity;  // 0x30
    UInt8 RegisteredThisFrame;  // 0x31
    UInt8 FlareType;  // 0x32
    UInt8 ReflectionType;  // 0x33
    UInt8 LOSCheck : 1;  // 0x34
    UInt8 OffScreen : 1;
    UInt8 JustCreated;  // 0x35
    UInt8 NeonFade : 1;  // 0x36
    UInt8 OnlyFromBelow : 1;
    UInt8 bHasValidHeightAboveGround : 1;
    UInt8 WhiteCore : 1;
    UInt8 bIsAttachedToEntity : 1;
    CEntity *pEntityAttachedTo;  // 0x38
    void Update();
};

// libGTASA's DWARF name, from an anonymous enum inside CCoronas (a define here, as an enum constant would cost every
// including unit a symbol)
#define MAX_NUM_CORONAS 64
// a lens flare's flicker is drawn once for every 40 ms of the game clock (#4956): PC's frame at its 25 fps, where PC
// draws it once a frame
#define CORONA_FLARE_FLICKER_FRAME_MS 40
// The coronas' IDs are usually their owner's address; these two small ones are the sun's. The DWARF's names, from an
// anonymous enum of Coronas.h (SPECIALCORONA_NONE to SPECIALCORONA_SUNMOON)
#define SPECIALCORONA_SUNCORE 1
#define SPECIALCORONA_SUNCORONA 2

// gpCoronaTexture's slots, one per CORONATYPE_ up to CORONATYPE_NONE, and the length of the sprite names Init reads
// them by. Real names unknown: Android has the literals
#define NUM_CORONA_TEXTURES 10  // real name unknown
#define CORONA_SPRITE_NAME_LEN 26  // real name unknown
// SunFlareDef's and HeadLightsFlareDef's size (an entry with Sprite 0 ends each list). Real name unknown
#define MAX_NUM_FLARE_DEFINITIONS 27  // real name unknown

// CCoronas::Update's camera look bits: when they change, the coronas take their new brightness at once for this many
// frames. Real names unknown: Android has the literals
#define CORONA_CAMLOOK_LEFT 1  // real name unknown
#define CORONA_CAMLOOK_RIGHT 2  // real name unknown
#define CORONA_CAMLOOK_BEHIND 4  // real name unknown
#define CORONA_CAMLOOK_BEHIND_DIRECTION 8  // real name unknown
#define CORONA_BRIGHTNESS_CHANGE_FRAMES 3  // real name unknown
// LightsMult: the visible sun's corona dims it to the least, at this rate per time step, and it comes back to 1 at the
// slower rate. Real names unknown
#define CORONA_LIGHTSMULT_MIN 0.6f  // real name unknown
#define CORONA_LIGHTSMULT_DIM_RATE 0.06f  // real name unknown
#define CORONA_LIGHTSMULT_RECOVER_RATE 0.03f  // real name unknown

// GetDayNightBalance's minutes since midnight: full night until 6:00, day from 7:00 to 20:00, full night again from
// 21:00, fading in between. Real names unknown: Android has the literals
#define DAYNIGHT_NIGHT_END_MINUTES 360.0f  // real name unknown
#define DAYNIGHT_DAY_START_MINUTES 420.0f  // real name unknown
#define DAYNIGHT_DAY_END_MINUTES 1200.0f  // real name unknown
#define DAYNIGHT_NIGHT_START_MINUTES 1260.0f  // real name unknown

// RenderReflections: how far down a corona's ground is looked for, the greatest height above it that is still
// reflected, the reflections' greatest range and their brightness at ground level. Real names unknown
#define CORONA_GROUND_TEST_DEPTH (-1000.0f)  // real name unknown
#define CORONA_REFLECTION_MAX_HEIGHT 20.0f  // real name unknown
#define CORONA_REFLECTION_MAX_RANGE 55.0f  // real name unknown
#define CORONA_REFLECTION_BRIGHTNESS 230.0f  // real name unknown

// RenderSunReflection: FadeVectorLocation's fade distance past a place's range, how far out the sun's reflection on the
// sea starts, and its segments. Real names unknown
#define SUN_REFLECTION_FADE_DIST 100.0f  // real name unknown
#define SUN_REFLECTION_DIST 40.0f  // real name unknown
#define NUM_SUN_REFLECTION_SEGMENTS 20  // real name unknown

// RegisterCorona's neon fade: a neon corona isn't drawn nearer than this, and fades in up to the far distance. Real
// names unknown
#define CORONA_NEON_FADE_NEAR_DIST 35.0f  // real name unknown
#define CORONA_NEON_FADE_FAR_DIST 50.0f  // real name unknown

// DoSunAndMoon: the sun's distance as a share of the far clip plane, its core's and corona's size per CTimeCycle sun
// size, their range, and the screen position that marks the sun as off screen. Real names unknown
#define SUN_DIST_FARCLIP_MULT 0.95f  // real name unknown
#define SUN_CORE_SIZE_MULT 27.335f  // real name unknown
#define SUN_CORONA_SIZE_MULT 60.0f  // real name unknown
#define SUN_CORONA_RANGE 999999.88f  // real name unknown
#define SUN_SCREEN_OFFSCREEN 1000000.0f  // real name unknown

// RegisterCorona's usual arguments: the pull towards the camera and the fade speed. Real names unknown: Android has
// the literals
#define CORONA_DEFAULT_PULL_TOWARDS_CAM 1.5f  // real name unknown
#define CORONA_DEFAULT_FADE_SPEED 15.0f  // real name unknown

// what CEntity::ProcessLightsForEntity adds to the entity's address (with the light's number) for the corona of the
// sun's glare on a light. Real name unknown: Android has the literal
#define ENTITY_LIGHT_SUN_GLARE_CORONA_ID_OFFSET 33  // real name unknown

class CCoronas
{
public:
    // The DWARF's (anonymous, in the original's Coronas.h at lines 92, 94, 95, 102 and 104)
    enum
    {
        CORONATYPE_SHINYSTAR,
        CORONATYPE_HEADLIGHT,
        CORONATYPE_MOON,
        CORONATYPE_REFLECTION,
        CORONATYPE_HEADLIGHTLINE,
        CORONATYPE_HEX,
        CORONATYPE_CIRCLE,
        CORONATYPE_RING,
        CORONATYPE_STREAK,
        CORONATYPE_TORUS,
        CORONATYPE_NONE,
    };
    enum
    {
        FLARETYPE_NONE,
        FLARETYPE_SUN,
        FLARETYPE_HEADLIGHTS,
    };
    enum
    {
        LOSCHECK_OFF,
        LOSCHECK_ON,
    };
    enum
    {
        CORREFL_NONE,
        CORREFL_SIMPLE,
    };
    enum
    {
        TRAIL_OFF,
        TRAIL_ON,
    };

    // PC has one float here, where Android has LightsMult and ScreenMult: CCoronas::Update and CRegisteredCorona::Update
    // do to it what Android's do to ScreenMult, and lights.cpp and CTimeCycle::CalcColoursForPoint read it as LightsMult
    static float LightsMult;
    static float SunScreenX;
    static float SunScreenY;
    static bool SunBlockedByClouds;
    static Int32 bChangeBrightnessImmediately;
    static UInt32 MoonSize;
    static Int32 NumCoronas;
    static CRegisteredCorona aCoronas[MAX_NUM_CORONAS];
    static void Update();
    static void Render();
    static void RenderReflections();
    static void RenderOutGeometryBufferForReflections();
    static void RenderSunReflection();
    static void Init();
    static void Shutdown();
    static void RegisterCorona(u_native ID, CEntity *pAttachedToEntity, UInt8 R, UInt8 G, UInt8 B, UInt8 Intensity,
                               const CVector &Coors, float Size, float Range, UInt8 CoronaType, UInt8 FlareType,
                               UInt8 ReflType, UInt8 LOSCheck, UInt8 UsesTrails, float fNormalAngle, bool bNeonFade,
                               float ArgPullTowardsCam, bool bFullBrightAtStart, float FadeSpeed, bool bOnlyFromBelow,
                               bool bWhiteCore);
    static void RegisterCorona(u_native ID, CEntity *pAttachedToEntity, UInt8 R, UInt8 G, UInt8 B, UInt8 Intensity,
                               const CVector &Coors, float Size, float Range, RwTexture *pCoronaTex, UInt8 FlareType,
                               UInt8 ReflType, UInt8 LOSCheck, UInt8 UsesTrails, float fNormalAngle, bool bNeonFade,
                               float ArgPullTowardsCam, bool bFullBrightAtStart, float FadeSpeed, bool bOnlyFromBelow,
                               bool bWhiteCore);
    static void UpdateCoronaCoors(u_native ID, const CVector &Coors, float Range, float fNormalAngle);
    static void DoSunAndMoon();
    // libGTASA's DWARF declares this (Coronas.h:142); no libGTASA unit defines it
    static Int32 NumFreeCoronas();
};

// defined in Coronas.cpp
extern RwTexture *gpCoronaTexture[NUM_CORONA_TEXTURES];
