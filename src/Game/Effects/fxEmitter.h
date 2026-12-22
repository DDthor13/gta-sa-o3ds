// Partial: declarations are added as decompiled units need them.
#pragma once

#include "fxPrim.h"

class FxSystem_c;

// FxEmitterPrt_c's packed values: the multipliers and random values in 255ths (FX_PRT_MULT_ONE is 1), the brightness
// in percent, and m_zRot's none. Real names unknown: Android has the literals
#define FX_PRT_MULT_ONE 255  // real name unknown
#define FX_PRT_MULT_SCALE 255.0f  // real name unknown
#define FX_PRT_BRIGHTNESS_SCALE 100.0f  // real name unknown
#define FX_PRT_FULL_BRIGHTNESS 100  // real name unknown
#define FX_PRT_NO_ZROT 255  // real name unknown
// FxEmitterBP_c's LOD distances (m_lodStart_ui16, m_lodEnd_ui16) are in 64ths. Real name unknown
#define FX_LOD_SCALE 64.0f  // real name unknown

// 0x3c bytes (FxManager_c::Init's new[])
class FxEmitterPrt_c : public Particle_c
{
    // FxManager_c::DestroyFxSystem checks which system a particle belongs to
    friend class FxManager_c;
    friend class FxSystem_c;
    friend class FxEmitterBP_c;
    friend class FxEmitter_c;

    float m_life;
    float m_currLife;
    RwV3d m_pos;
    RwV3d m_vel;
    FxSystem_c *m_fxSysPtr;
    // FxPrtMult_c's multipliers in 255ths (255: 1, left out when rendering)
    uint8 m_multR;
    uint8 m_multG;
    uint8 m_multB;
    uint8 m_multA;
    uint8 m_multSize;
    uint8 m_multRot;
    uint8 m_randR;
    uint8 m_randG;
    uint8 m_randB;
    uint8 m_brightness;  // percent (above 100: the system's brightness instead)
    uint8 m_zRot;  // in 2-degree steps; 255: none (m_currRot runs free)
    bool8 m_localToSystem;
    float m_currRot;
public:
    static void *operator new[](size_t nSize);
};

class FxEmitterBP_c : public FxPrimBP_c
{
    // FxSystemBP_c::Load sets the flat and heat haze flags; FxEmitter_c reads the LOD distances
    friend class FxSystemBP_c;
    friend class FxEmitter_c;

    uint16 m_lodStart_ui16;
    uint16 m_lodEnd_ui16;
    bool8 m_hasFlatFxInfo;
    bool8 m_hasHeatHazeFxInfo;
#ifdef PLATFORM_3DS
    float m_maxVisualRadius;
    bool8 m_coarseBoundsReady;
    bool8 m_canCoarseCull;
    bool8 m_isSelfLit;
    bool8 m_isFlamePriority;
    bool8 m_isSprayPriority;
    void ComputeCoarseBounds();
#endif
public:
    FxEmitterBP_c();
    virtual ~FxEmitterBP_c();
    static void *operator new(size_t nSize);
    virtual bool8 Load(s_native fileId, int32 version, FxName32_t *textureInfo);
    virtual bool8 LoadTextures(FxName32_t *textureInfo, int32 version);
    virtual FxPrim_c *CreateInstance();
    virtual int32 Update(float deltaTime);
    virtual void Render(RwCamera *camPtr, uint32 txdHashKey, float brightness, bool8 doHeatHaze);
    void RenderHeatHaze(RwCamera *camPtr, uint32 txdHashKey, float brightness);
    virtual bool8 FreePrtFromPrim(FxSystem_c *pFxSys);
    bool8 UpdateParticle(float deltaTime, FxEmitterPrt_c *prtPtr);
    bool8 IsFxInfoPresent(int32 type);
};

// No constructor or destructor declared: libGTASA's DWARF has both implicit (at the class, fxEmitter.h:173), and the
// original's implicit constructor copy comes at its first user's place, CreateInstance's (4a1920)
class FxEmitter_c : public FxPrim_c
{
    float m_particleCount;

private:
    virtual bool8 Init(FxPrimBP_c *fxPrimBPPtr, FxSystem_c *fxSysPtr);
    virtual void Update(float currTime, float deltaTime);
    virtual void Reset();
    virtual void AddParticle(RwV3d *pos, RwV3d *vel, float timeSince, FxPrtMult_c *fxMults, float zRot,
                             float brightness, bool8 createLocal);
    virtual void AddParticle(RwMatrix *mat, RwV3d *vel, float timeSince, FxPrtMult_c *fxMults, float zRot,
                             float brightness, bool8 createLocal);
    void CreateParticles(float currTime, float deltaTime);
    FxEmitterPrt_c *CreateParticle(EmissionInfo_t *emissionInfo, RwMatrix *wldMat, RwV3d *velOverride, float timeSince,
                                   FxPrtMult_c *fxMults, float brightness, bool8 createLocal);
};

// defined in fxEmitter.cpp; that this header declares them is unconfirmed
void RenderBegin(RwRaster *pRaster, RwMatrix *pMatrix, UInt32 rwFlags);
void RenderAddTri(float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3, float u1,
                  float v1, float u2, float v2, float u3, float v3, int32 r1, int32 g1, int32 b1, int32 a1, int32 r2,
                  int32 g2, int32 b2, int32 a2, int32 r3, int32 g3, int32 b3, int32 a3);
void RenderEnd();
