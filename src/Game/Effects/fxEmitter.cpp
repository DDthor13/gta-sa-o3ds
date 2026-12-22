#include "fxEmitter.h"
#include "fx.h"
#include "fxManager.h"
#include "fxSystem.h"
#include "fxUtils.h"
#include "../Core/Camera.h"
#include "../Core/General.h"
#include "../Core/Timer.h"
#include "../Maths/Maths.h"
#include "../Maths/Vector.h"
#include "../Renderer/Sprite.h"
#include "../Renderer/weather.h"
#include "../Vehicles/WaterLevel.h"
#ifdef PLATFORM_3DS
#include "fx_fill_3ds.h"
#endif
#include <math.h>
#include <stdlib.h>

// a LOD distance stored as fixed point. libGTASA's rows put all of each `x / 64.0f` (the load, the conversion and the
// multiply) at one column: a macro (#2777). real name unknown: named from what it does
#define FX_DIV64(x) ((x) / FX_LOD_SCALE)

// in the reverse of the original's .bss order, as the precompiled header lays out the last defined first
RwIm3DVertex *g_pVertex3d;
RwMatrix *g_pMatrix;
RwRaster *g_pRaster;
uint32 g_rwFlags;
int g_numTris;
int g_numVertices;

// The float literals left bare in this file are tuning (forces, speeds, distances, times, scales) and arithmetic, most
// used once with no meaning beyond it. Android's fxEmitter.cpp has 48 of their 48 values as literals too, and no name
// is known for them, so they stay numbers (#4452).

void RenderBegin(RwRaster *pRaster, RwMatrix *pMatrix, UInt32 rwFlags)
{
    void *currRaster;

    g_pRaster = pRaster;
    g_pMatrix = pMatrix;
    g_rwFlags = rwFlags;

    g_numTris = 0;
    g_numVertices = 0;

    g_pVertex3d = TempVertexBuffer.m_3d;

    RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &currRaster);

    if (currRaster != pRaster)
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER, pRaster);
}

void RenderAddTri(float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3, float u1,
                  float v1, float u2, float v2, float u3, float v3, Int32 r1, Int32 g1, Int32 b1, Int32 a1, Int32 r2,
                  Int32 g2, Int32 b2, Int32 a2, Int32 r3, Int32 g3, Int32 b3, Int32 a3)
{
    RwIm3DVertexSetPos(g_pVertex3d, x1, y1, z1);
    RwIm3DVertexSetRGBA(g_pVertex3d, r1, g1, b1, a1);
    g_pVertex3d++;
    g_numVertices++;

    RwIm3DVertexSetPos(g_pVertex3d, x2, y2, z2);
    RwIm3DVertexSetRGBA(g_pVertex3d, r2, g2, b2, a2);
    g_pVertex3d++;
    g_numVertices++;

    RwIm3DVertexSetPos(g_pVertex3d, x3, y3, z3);
    RwIm3DVertexSetRGBA(g_pVertex3d, r3, g3, b3, a3);
    g_pVertex3d++;
    g_numVertices++;

    if (g_pRaster)
    {
        RwIm3DVertexSetU(&g_pVertex3d[-3], u1);
        RwIm3DVertexSetV(&g_pVertex3d[-3], v1);
        RwIm3DVertexSetU(&g_pVertex3d[-2], u2);
        RwIm3DVertexSetV(&g_pVertex3d[-2], v2);
        RwIm3DVertexSetU(&g_pVertex3d[-1], u3);
        RwIm3DVertexSetV(&g_pVertex3d[-1], v3);
    }

    g_numTris++;

    if (g_numVertices >= TEMPBUFFERVERTSIZE - 3 || g_numTris >= 4095)
    {
        if (RwIm3DTransform(TempVertexBuffer.m_3d, g_numTris * 3, g_pMatrix, g_rwFlags))
        {
            RwIm3DRenderPrimitive(rwPRIMTYPETRILIST);
            RwIm3DEnd();
        }

        g_numTris = 0;
        g_numVertices = 0;

        g_pVertex3d = TempVertexBuffer.m_3d;
    }
}

void RenderEnd()
{
    if (g_numTris)
    {
        if (RwIm3DTransform(TempVertexBuffer.m_3d, g_numTris * 3, g_pMatrix, g_rwFlags))
        {
            RwIm3DRenderPrimitive(rwPRIMTYPETRILIST);
            RwIm3DEnd();
        }

        g_numTris = 0;
        g_numVertices = 0;

        g_pVertex3d = TempVertexBuffer.m_3d;
    }
}

static int g_quadNumVertices;
static int g_quadNumIndices;
static bool g_quadBatchOpen;
static bool g_quadStateValid;
static bool8 g_quadAlphaOn;
static RwBlendFunction g_quadSrcBlend;
static RwBlendFunction g_quadDstBlend;

static void RenderEndQuads()
{
    if (g_quadNumIndices)
    {
        if (RwIm3DTransform(TempVertexBuffer.m_3d, g_quadNumVertices, g_pMatrix, g_rwFlags))
        {
            RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TempBufferRenderIndexList, g_quadNumIndices);
            RwIm3DEnd();
        }

        g_quadNumVertices = 0;
        g_quadNumIndices = 0;
    }
}

// Keep particle quad batches open across adjacent emitters sharing render state.
void FxQuadBatchBegin()
{
    g_quadNumVertices = 0;
    g_quadNumIndices = 0;
    g_quadBatchOpen = true;
    g_quadStateValid = false;
}

void FxQuadBatchEnd()
{
    RenderEndQuads();
    g_quadBatchOpen = false;
    g_quadStateValid = false;
}

static inline void RenderSetQuadState(bool8 alphaOn, RwBlendFunction srcBlend, RwBlendFunction dstBlend,
                                      RwRaster *pRaster, RwMatrix *pMatrix, UInt32 rwFlags)
{
    if (g_quadStateValid && g_pRaster == pRaster && g_quadAlphaOn == alphaOn && g_quadSrcBlend == srcBlend &&
        g_quadDstBlend == dstBlend && g_pMatrix == pMatrix && g_rwFlags == rwFlags)
        return;

    RenderEndQuads();

    if (!g_quadStateValid || g_quadAlphaOn != alphaOn)
    {
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)(RwInt32)alphaOn);
        g_quadAlphaOn = alphaOn;
    }
    if (!g_quadStateValid || g_quadSrcBlend != srcBlend)
    {
        RwRenderStateSet(rwRENDERSTATESRCBLEND, (void *)srcBlend);
        g_quadSrcBlend = srcBlend;
    }
    if (!g_quadStateValid || g_quadDstBlend != dstBlend)
    {
        RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void *)dstBlend);
        g_quadDstBlend = dstBlend;
    }
    if (!g_quadStateValid)
    {
        void *currRaster = NULL;
        RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &currRaster);
        if (currRaster != pRaster)
            RwRenderStateSet(rwRENDERSTATETEXTURERASTER, pRaster);
    }
    else if (g_pRaster != pRaster)
    {
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER, pRaster);
    }

    g_pRaster = pRaster;
    g_pMatrix = pMatrix;
    g_rwFlags = rwFlags;
    g_quadStateValid = true;
}

// Submit billboard quads as 4 indexed vertices instead of 6 duplicated vertices.
static inline void RenderAddQuad(float tlX, float tlY, float tlZ, float brX, float brY, float brZ, float trX, float trY,
                                 float trZ, float blX, float blY, float blZ, Int32 r, Int32 g, Int32 b, Int32 a)
{
    if (g_quadNumVertices + 4 > TEMPBUFFERVERTSIZE || g_quadNumIndices + 6 > TEMPBUFFERINDEXSIZE)
        RenderEndQuads();

    RwImVertexIndex base = (RwImVertexIndex)g_quadNumVertices;
    RwIm3DVertex *v = &TempVertexBuffer.m_3d[g_quadNumVertices];

    RwIm3DVertexSetPos(&v[0], tlX, tlY, tlZ);
    RwIm3DVertexSetRGBA(&v[0], r, g, b, a);
    RwIm3DVertexSetPos(&v[1], brX, brY, brZ);
    RwIm3DVertexSetRGBA(&v[1], r, g, b, a);
    RwIm3DVertexSetPos(&v[2], trX, trY, trZ);
    RwIm3DVertexSetRGBA(&v[2], r, g, b, a);
    RwIm3DVertexSetPos(&v[3], blX, blY, blZ);
    RwIm3DVertexSetRGBA(&v[3], r, g, b, a);

    if (g_pRaster)
    {
        RwIm3DVertexSetU(&v[0], 0.0f);
        RwIm3DVertexSetV(&v[0], 0.0f);
        RwIm3DVertexSetU(&v[1], 1.0f);
        RwIm3DVertexSetV(&v[1], 1.0f);
        RwIm3DVertexSetU(&v[2], 1.0f);
        RwIm3DVertexSetV(&v[2], 0.0f);
        RwIm3DVertexSetU(&v[3], 0.0f);
        RwIm3DVertexSetV(&v[3], 1.0f);
    }

    RwImVertexIndex *idx = &TempBufferRenderIndexList[g_quadNumIndices];
    idx[0] = base;
    idx[1] = (RwImVertexIndex)(base + 1);
    idx[2] = (RwImVertexIndex)(base + 2);
    idx[3] = (RwImVertexIndex)(base + 1);
    idx[4] = base;
    idx[5] = (RwImVertexIndex)(base + 3);

    g_quadNumVertices += 4;
    g_quadNumIndices += 6;
}

#ifdef PLATFORM_3DS
// Compute viewport-clipped screen fraction using an isotropic bound for rotated or oriented particles.
static inline float ComputeParticleClippedScreens(float offsetRight, float offsetUp, float halfWidth, float halfHeight,
                                                  float maxX, float maxY, float midX, float midY, float effDepth,
                                                  float vwX, float vwY, bool unrotatedBillboard)
{
    if (unrotatedBillboard)
        return PortFxClippedQuadScreens(offsetRight + midX, offsetUp + midY, halfWidth, halfHeight, effDepth, vwX, vwY);

    const float iso = sqrtf(maxX * maxX + maxY * maxY);
    const float boundScreens = PortFxClippedQuadScreens(offsetRight, offsetUp, iso, iso, effDepth, vwX, vwY);
    if (boundScreens <= 0.0f)
        return 0.0f;
    const float fullScreens = PortFxQuadScreens(halfWidth, halfHeight, effDepth, vwX, vwY);
    return boundScreens < fullScreens ? boundScreens : fullScreens;
}
#endif

static inline bool IsParticleOutsideFrustum(const RwFrustumPlane *planes, const RwV3d &pos, float radius,
                                            float sideMargin)
{
    if (RwV3dDotProduct(&pos, &planes[1].plane.normal) - planes[1].plane.distance > radius)
        return true;
    if (RwV3dDotProduct(&pos, &planes[0].plane.normal) - planes[0].plane.distance > radius)
        return true;
    float sideRadius = radius + sideMargin;
    for (int p = 2; p < 6; p++)
    {
        if (RwV3dDotProduct(&pos, &planes[p].plane.normal) - planes[p].plane.distance > sideRadius)
            return true;
    }
    return false;
}

void RotateVecIntoVec(RwV3d *vecRes, RwV3d *vec, RwV3d *vecAlign)
{
    RwV3d vecTest;
    RwV3d vecOrth1, vecOrth2;

    vecTest.x = 0.4243f;
    vecTest.y = 0.5657f;
    vecTest.z = 0.7071f;

    RwV3dCrossProduct(&vecOrth1, vecAlign, &vecTest);
    RwV3dNormalize(&vecOrth1, &vecOrth1);
    RwV3dCrossProduct(&vecOrth2, vecAlign, &vecOrth1);

#ifdef PLATFORM_3DS
    // Multiply directly by the orthonormal basis instead of allocating a temporary RenderWare matrix.
    const float vx = vec->x;
    const float vy = vec->y;
    const float vz = vec->z;
    const float ax = vecAlign->x;
    const float ay = vecAlign->y;
    const float az = vecAlign->z;
    vecRes->x = vx * vecOrth1.x + vy * ax + vz * vecOrth2.x;
    vecRes->y = vx * vecOrth1.y + vy * ay + vz * vecOrth2.y;
    vecRes->z = vx * vecOrth1.z + vy * az + vz * vecOrth2.z;
#else
    RwMatrix *pMat = g_fxMan.FxRwMatrixCreate();

    pMat->right.x = vecOrth1.x;
    pMat->right.y = vecOrth1.y;
    pMat->right.z = vecOrth1.z;

    pMat->up.x = vecAlign->x;
    pMat->up.y = vecAlign->y;
    pMat->up.z = vecAlign->z;

    pMat->at.x = vecOrth2.x;
    pMat->at.y = vecOrth2.y;
    pMat->at.z = vecOrth2.z;

    pMat->pos.x = 0.0f;
    pMat->pos.y = 0.0f;
    pMat->pos.z = 0.0f;

    RwMatrixUpdate(pMat);

    RwV3dTransformVectors(vecRes, vec, 1, pMat);

    g_fxMan.FxRwMatrixDestroy(pMat);
#endif
}

void RotateVecAboutVec(RwV3d *vecRes, RwV3d *vec, RwV3d *axis, float angle)
{
    float c = CMaths::CosTabel(angle);
    float s = CMaths::SinTabel(angle);
    float t = 1.0f - c;

    float txx = t * axis->x * axis->x;
    float tyy = t * axis->y * axis->y;
    float tzz = t * axis->z * axis->z;

    float txy = t * axis->x * axis->y;
    float txz = t * axis->x * axis->z;
    float tyz = t * axis->y * axis->z;

    float sx = s * axis->x;
    float sy = s * axis->y;
    float sz = s * axis->z;

    float Ax = txx + c;
    float Ay = txy - sz;
    float Az = txz + sy;

    float Bx = txy + sz;
    float By = tyy + c;
    float Bz = tyz - sx;

    float Cx = txz - sy;
    float Cy = tyz + sx;
    float Cz = tzz + c;

    vecRes->x = vec->x * Ax + vec->y * Ay + vec->z * Az;
    vecRes->y = vec->x * Bx + vec->y * By + vec->z * Bz;
    vecRes->z = vec->x * Cx + vec->y * Cy + vec->z * Cz;
}

void *FxEmitterPrt_c::operator new[](size_t nSize)
{
    return g_fxMan.m_fxMemPool.GetMem(nSize, FX_MEM_ALIGN);
}

FxEmitterBP_c::FxEmitterBP_c()
{
    m_type = FX_PRIM_EMITTER;
#ifdef PLATFORM_3DS
    m_maxVisualRadius = 0.0f;
    m_coarseBoundsReady = false;
    m_canCoarseCull = false;
    m_isSelfLit = false;
    m_isFlamePriority = false;
    m_isSprayPriority = false;
#endif
}

#ifdef PLATFORM_3DS
// Precompute a conservative billboard radius for coarse frustum culling before RenderInfo evaluation.
void FxEmitterBP_c::ComputeCoarseBounds()
{
    m_coarseBoundsReady = true;
    m_canCoarseCull = false;
    m_isSelfLit = false;
    m_maxVisualRadius = 0.0f;

    bool hasSizeInfo = false;
    bool hasSpriteRect = false;
    float maxSizeX = 0.1f;
    float maxSizeY = 0.1f;
    float maxRectX = 0.5f;
    float maxRectY = 0.5f;

    for (int32 i = 0; i < m_fxInfoMan.m_numFxInfos; i++)
    {
        FxInfo_c *info = m_fxInfoMan.m_fxInfoPtrs[i];
        if (!info)
            continue;
        const uint16 type = info->m_type;
        if (!(type & FX_INFO_RENDER_GROUPS))
            continue;

        switch (type)
        {
        case FX_INFO_SIZE_DATA:
        {
            RenderInfo_t bounds;
            info->GetValue(0.0f, 0.0f, -1.0f, 1.0f, false, &bounds);
            const float sx = bounds.size.x + 0.5f * bounds.sizeBias.x;
            const float sy = bounds.size.y + 0.5f * bounds.sizeBias.y;
            if (!hasSizeInfo || sx > maxSizeX)
                maxSizeX = sx;
            if (!hasSizeInfo || sy > maxSizeY)
                maxSizeY = sy;
            hasSizeInfo = true;
            break;
        }
        case FX_INFO_SPRITERECT_DATA:
        {
            RenderInfo_t bounds;
            info->GetValue(0.0f, 0.0f, -1.0f, 1.0f, false, &bounds);
            const float ry = bounds.spriteRect.x > bounds.spriteRect.y ? bounds.spriteRect.x : bounds.spriteRect.y;
            const float rx = bounds.spriteRect.z > bounds.spriteRect.w ? bounds.spriteRect.z : bounds.spriteRect.w;
            if (!hasSpriteRect || rx > maxRectX)
                maxRectX = rx;
            if (!hasSpriteRect || ry > maxRectY)
                maxRectY = ry;
            hasSpriteRect = true;
            break;
        }
        case FX_INFO_SELFLIT_DATA:
            m_isSelfLit = true;
            break;
        case FX_INFO_COLOUR_DATA:
        case FX_INFO_ANIMTEX_DATA:
        case FX_INFO_COLOURRANGE_DATA:
        case FX_INFO_COLOURBRIGHT_DATA:
            break;
        default:
            // Disable coarse culling for trail, smoke, flat, directional, or heat-haze emitters.
            return;
        }
    }

    if (!hasSizeInfo)
        return;

    const float radius = maxSizeX * maxRectX + maxSizeY * maxRectY;
    if (radius > 0.0f)
    {
        m_maxVisualRadius = radius + 0.05f;
        m_canCoarseCull = true;
    }
}
#endif

FxEmitterBP_c::~FxEmitterBP_c()
{
}

void *FxEmitterBP_c::operator new(size_t nSize)
{
    return g_fxMan.m_fxMemPool.GetMem(nSize, FX_MEM_ALIGN);
}

// From here on in libGTASA's definition order (its fxEmitter.cpp:404-2179): the held functions then come out after
// RenderHeatHaze's run, and the scalar deleting destructors' copies among them, as the original's do (#3751)
FxPrim_c *FxEmitterBP_c::CreateInstance()
{
    FxEmitter_c *fxPrimPtr = new FxEmitter_c;
    return fxPrimPtr;
}

int32 FxEmitterBP_c::Update(float deltaTime)
{
    int32 numParticles;

    if ((numParticles = m_particleList.GetNumItems()) == 0)
    {
        return numParticles;
    }

    FxEmitterPrt_c *prtPtr = (FxEmitterPrt_c *)m_particleList.GetHead();
    while (prtPtr)
    {
        if (prtPtr->m_fxSysPtr->m_killStatus == FX_KILLED)
            prtPtr->m_fxSysPtr->m_killStatus = FX_KILL;

        if (prtPtr->m_fxSysPtr->m_playStatus != FX_PAUSED)
        {
            if (UpdateParticle(deltaTime, prtPtr))
            {
                FxEmitterPrt_c *nextPrtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);

                m_particleList.RemoveItem(prtPtr);

                g_fxMan.ReturnParticle(prtPtr);

                prtPtr = nextPrtPtr;
            }
            else
            {
                prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            }
        }
        else
        {
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
        }
    }

    return numParticles;
}

// a particle's smoke trail, a 25 fps frame (#4956): PC's one smoke particle each frame it's drawn
#define FX_TRAIL_SMOKE_PER_FRAME 1

// pos and the vecPos local are what gives this frame. The new raster is stored ahead of RenderBegin's call, as the
// original has it (Android stores it after).
void FxEmitterBP_c::Render(RwCamera *camPtr, uint32 txdHashKey, float brightness, bool8 doHeatHaze)
{
    bool8 hasHeatHazeInfo = IsFxInfoPresent(FX_INFO_HEATHAZE_DATA);

    if (doHeatHaze)
    {
        if (m_hasHeatHazeFxInfo)
        {
            RenderHeatHaze(camPtr, txdHashKey, brightness);
        }

        return;
    }

    if (hasHeatHazeInfo)
    {
        if (m_particleList.GetNumItems() > 0)
        {
            g_fxMan.m_foundHeatHazeInfo = true;
        }

        return;
    }

    if (m_particleList.GetNumItems() == 0)
    {
        return;
    }

#ifdef PLATFORM_3DS
    // Skip emitter setup and particle traversal once its priority tier is exhausted.
    const int emitterPriority = m_isFlamePriority   ? PORT_FX_FILL_PLAYER_FLAME
                                : m_isSprayPriority ? PORT_FX_FILL_SPRAY
                                                    : PORT_FX_FILL_NORMAL;
    if (PortFxFillExhausted(emitterPriority))
    {
        if (m_isFlamePriority)
            PortFxFlameLost(PORT_FX_FLAME_BUDGET, m_particleList.GetNumItems());
        return;
    }
    if (!m_coarseBoundsReady)
    {
        ComputeCoarseBounds();
    }
#endif

    static RwImVertexIndex axisVertexIndices[4];
    RwV3d prtUp, prtRight, prtAt;
    RwRaster *pRaster = RwTextureGetRaster(m_texturePtr);
    RwRaster *pNewRaster;

    if (m_particleList.GetNumItems() == 0)
    {
        return;
    }

    const bool8 alphaOn = m_alphaOn != 0;
    const RwBlendFunction srcBlend = alphaOn ? g_blendFunctions[m_srcBlendId] : g_blendFunctions[1];
    const RwBlendFunction dstBlend = alphaOn ? g_blendFunctions[m_dstBlendId] : g_blendFunctions[0];

    RwMatrix *camMat = RwFrameGetMatrix(RwCameraGetFrame(camPtr));
    const RwV3d camRight = camMat->right;
    const RwV3d camUp = camMat->up;
    const RwV3d camAt = camMat->at;
    // Precompute at x right once so 2D billboard rotation handles mirror handedness too.
    RwV3d camCross;
    RwV3dCrossProduct(&camCross, &camAt, &camRight);
    const RwFrustumPlane *frustumPlanes = camPtr->frustumPlanes;
#ifdef PLATFORM_3DS
    const RwV3d camPos = camMat->pos;
    const RwV2d *viewWindow = RwCameraGetViewWindow(camPtr);
#endif

    RwMatrix sysMat;
    FxSystem_c *lastSysPtr = NULL;
    FxEmitterPrt_c *prtPtr = (FxEmitterPrt_c *)m_particleList.GetHead();
    while (prtPtr)
    {
#ifdef PLATFORM_3DS
        if (PortFxFillExhausted(emitterPriority))
        {
            for (; m_isFlamePriority && prtPtr; prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr))
                PortFxFlameLost(PORT_FX_FLAME_BUDGET);
            break;
        }
        if (m_isFlamePriority)
        {
            const int prtEarlyPriority = (prtPtr->m_fxSysPtr && prtPtr->m_fxSysPtr->m_mustCreatePrts)
                                             ? PORT_FX_FILL_PLAYER_FLAME
                                             : PORT_FX_FILL_FLAME;
            if (PortFxFillExhausted(prtEarlyPriority))
            {
                PortFxFlameLost(PORT_FX_FLAME_BUDGET);
                if (!m_isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                    brightness = prtPtr->m_brightness * 0.01f;
                prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
                continue;
            }
        }
#endif
        RwV3d prtPos;

        if (prtPtr->m_localToSystem)
        {
            if (prtPtr->m_fxSysPtr != lastSysPtr)
            {
                prtPtr->m_fxSysPtr->GetCompositeMatrix(&sysMat);
                lastSysPtr = prtPtr->m_fxSysPtr;
            }

            RwV3dTransformPoints(&prtPos, &prtPtr->m_pos, 1, &sysMat);
        }
        else
        {
            prtPos = prtPtr->m_pos;
        }

#ifdef PLATFORM_3DS
        const float dx = prtPos.x - camPos.x;
        const float dy = prtPos.y - camPos.y;
        const float dz = prtPos.z - camPos.z;
        const float depth = dx * camAt.x + dy * camAt.y + dz * camAt.z;
        const float sideMargin = 0.06f * (depth > 0.0f ? depth : 0.0f) + 0.3f;
        if (m_canCoarseCull && IsParticleOutsideFrustum(frustumPlanes, prtPos, m_maxVisualRadius, sideMargin))
        {
            if (m_isFlamePriority)
                PortFxFlameLost(PORT_FX_FLAME_CULLED);
            if (!m_isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                brightness = prtPtr->m_brightness * 0.01f;
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
#endif

        RenderInfo_t renderInfo;
        m_fxInfoMan.ProcessRenderInfo(prtPtr->m_fxSysPtr->m_currTime, prtPtr->m_currLife / prtPtr->m_life, 0.0f,
                                      prtPtr->m_fxSysPtr->m_bpPtr->m_length, false, &renderInfo);

        // A fix of PC's own frame-rate dependence (#4956): a particle with a smoke trail (an explosion's debris)
        // leaves one smoke particle each frame it's drawn in PC, as often as at 25 fps here (fx.h); the particle's slot
        // spreads the frames
        if (renderInfo.smokeType > -1 &&
            FxParticlesThisFrame(FX_TRAIL_SMOKE_PER_FRAME, (uint32)(prtPtr - g_fxMan.m_emitterParticles)) > 0)
        {
#ifdef PLATFORM_3DS
            const float inv255 = 1.0f / 255.0f;
            float bright = CGeneral::GetRandomNumberInRange(-renderInfo.smokeBright, renderInfo.smokeBright) * inv255;

            FxPrtMult_c fxMults;
            fxMults.m_red = MIN(1.0f, renderInfo.smokeRed * inv255 + bright);
            fxMults.m_red = MAX(0.0f, fxMults.m_red);
            fxMults.m_green = MIN(1.0f, renderInfo.smokeGreen * inv255 + bright);
            fxMults.m_green = MAX(0.0f, fxMults.m_green);
            fxMults.m_blue = MIN(1.0f, renderInfo.smokeBlue * inv255 + bright);
            fxMults.m_blue = MAX(0.0f, fxMults.m_blue);
            fxMults.m_alpha = renderInfo.smokeAlpha * inv255;
#else
            float bright = CGeneral::GetRandomNumberInRange(-renderInfo.smokeBright, renderInfo.smokeBright) / 255.0f;

            FxPrtMult_c fxMults;
            // Each limit is MIN then MAX on two lines: libGTASA puts each colour's divide, add and vmin at the right-hand
            // side's first column (fxEmitter.cpp:701:20, 703:22, 705:21) and its vmax on the next line, a macro each.
            // With the constant first, as the original tests 1.0 < x, it stores 1.0 and skips the test against 0, or
            // pops the sum into the member and compares that with 0 from memory; Android's `MIN(x, 1.0f)` order doesn't
            fxMults.m_red = MIN(1.0f, renderInfo.smokeRed / 255.0f + bright);
            fxMults.m_red = MAX(0.0f, fxMults.m_red);
            fxMults.m_green = MIN(1.0f, renderInfo.smokeGreen / 255.0f + bright);
            fxMults.m_green = MAX(0.0f, fxMults.m_green);
            fxMults.m_blue = MIN(1.0f, renderInfo.smokeBlue / 255.0f + bright);
            fxMults.m_blue = MAX(0.0f, fxMults.m_blue);
            fxMults.m_alpha = renderInfo.smokeAlpha / 255.0f;
#endif
            fxMults.m_size = renderInfo.smokeSize;
            fxMults.m_rot = 1.0f;
            fxMults.m_life = renderInfo.smokeTime;

            CVector pos = prtPtr->m_pos;
            CVector vel(0.0f, 0.0f, 0.0f);
            g_fx.m_fxSysSmokeHuge->AddParticle(&pos, &vel, 0.0f, &fxMults, FX_NO_ZROT, FX_LIGHT_MULT_FULL,
                                                 FX_LIGHT_MULT_LIMIT, false);
        }

#ifdef PLATFORM_3DS
        const float invMultScale = 1.0f / FX_PRT_MULT_SCALE;
        renderInfo.size.x = renderInfo.size.x + (prtPtr->m_randR * invMultScale - 0.5f) * renderInfo.sizeBias.x;
        renderInfo.size.y = renderInfo.size.y + (prtPtr->m_randG * invMultScale - 0.5f) * renderInfo.sizeBias.y;
#else
        renderInfo.size.x = renderInfo.size.x + (prtPtr->m_randR / FX_PRT_MULT_SCALE - 0.5f) * renderInfo.sizeBias.x;
        renderInfo.size.y = renderInfo.size.y + (prtPtr->m_randG / FX_PRT_MULT_SCALE - 0.5f) * renderInfo.sizeBias.y;
#endif

        // statics in libGTASA's DWARF (849/850, plain floats, before the parameters), which mobile's fade folds
        // in. PC has no fade and doesn't read them (unused, they cost nothing under cl, nor as plain consts now)
        static float fadeAreaStart = 2.0f;
        static float fadeAreaEnd = 4.0f;

        if (prtPtr->m_multSize < FX_PRT_MULT_ONE)
        {
#ifdef PLATFORM_3DS
            renderInfo.size.x = renderInfo.size.x * (prtPtr->m_multSize * invMultScale);
            renderInfo.size.y = renderInfo.size.y * (prtPtr->m_multSize * invMultScale);
#else
            renderInfo.size.x = renderInfo.size.x * (prtPtr->m_multSize / FX_PRT_MULT_SCALE);
            renderInfo.size.y = renderInfo.size.y * (prtPtr->m_multSize / FX_PRT_MULT_SCALE);
#endif
        }

        RwV3d prevToCurrVec;
        if (renderInfo.trailId > FX_TRAIL_NONE)
        {
            if (renderInfo.trailId == FX_TRAIL_CAMERA_RELATIVE)
            {
                CVector vecCurrOffset = CVector(prtPtr->m_pos) - *(CVector *)&camMat->pos;
                // Accepted as readable (maintainer, 2026-11-24; was FAKEMATCH #2387).
                // vecPos isn't in the DWARF; CVector(prtPtr->m_pos) in place differs (81 bytes: the
                // velocity's address isn't shared). The product is Android's `CVector(m_vel) * step`: libGTASA inlines
                // operator*(const CVector &, float) on this declaration's line (732), and it's exact either way
                CVector vecPos = prtPtr->m_pos;
                CVector vecPrevOffset = vecPos - CVector(prtPtr->m_vel) * CTimer::GetTimeStepInSeconds();
                vecPrevOffset -= TheCamera.GetOldMatrix().GetTranslate();

                prevToCurrVec = (vecCurrOffset - vecPrevOffset) * renderInfo.trailTime;
            }
            else
            {
                RwV3d prevPos = prtPtr->m_pos;
                prevPos.x -= prtPtr->m_vel.x * renderInfo.trailTime;
                prevPos.y -= prtPtr->m_vel.y * renderInfo.trailTime;
                prevPos.z -= prtPtr->m_vel.z * renderInfo.trailTime;

                RwV3dSub(&prevToCurrVec, &prtPtr->m_pos, &prevPos);
            }

            float distToPrev = RwV3dLength(&prevToCurrVec);
            renderInfo.spriteRect.x = distToPrev;
            renderInfo.spriteRect.y = 0.0f;
        }

        // Cull off-frustum and fill-capped particles before orientation, color, and texture work.
        float maxTop = fabsf(renderInfo.size.y * renderInfo.spriteRect.x);
        float maxBot = fabsf(renderInfo.size.y * renderInfo.spriteRect.y);
        float maxLft = fabsf(renderInfo.size.x * renderInfo.spriteRect.z);
        float maxRgt = fabsf(renderInfo.size.x * renderInfo.spriteRect.w);
        float maxY = maxTop > maxBot ? maxTop : maxBot;
        float maxX = maxLft > maxRgt ? maxLft : maxRgt;
        float maxRadius = maxX + maxY;

#ifdef PLATFORM_3DS
        if (IsParticleOutsideFrustum(frustumPlanes, prtPos, maxRadius, sideMargin))
        {
            if (m_isFlamePriority)
                PortFxFlameLost(PORT_FX_FLAME_CULLED);
            if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                brightness = prtPtr->m_brightness * 0.01f;
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }

        // Skip zero-alpha particles before consuming per-frame screen-fill budget.
        float alpha = renderInfo.colour.alpha;
        if (prtPtr->m_multA < FX_PRT_MULT_ONE)
        {
            alpha = (prtPtr->m_multA * invMultScale) * alpha;
        }
        if (alphaOn && (renderInfo.colour.alpha == 0 || prtPtr->m_multA == 0 || (int)alpha == 0))
        {
            if (m_isFlamePriority)
                PortFxFlameLost(PORT_FX_FLAME_ALPHA);
            if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                brightness = prtPtr->m_brightness * 0.01f;
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }

        const float offsetRight = dx * camRight.x + dy * camRight.y + dz * camRight.z;
        const float offsetUp = dx * camUp.x + dy * camUp.y + dz * camUp.z;
        float halfWidth = fabsf(renderInfo.size.x * (renderInfo.spriteRect.z - renderInfo.spriteRect.w) * 0.5f);
        float halfHeight = fabsf(renderInfo.size.y * (renderInfo.spriteRect.x - renderInfo.spriteRect.y) * 0.5f);
        float midX = renderInfo.size.x * (renderInfo.spriteRect.z + renderInfo.spriteRect.w) * 0.5f;
        float midY = renderInfo.size.y * (renderInfo.spriteRect.x + renderInfo.spriteRect.y) * 0.5f;
        const bool unrotatedBillboard = renderInfo.trailId <= FX_TRAIL_NONE && !renderInfo.hasDir &&
                                        !renderInfo.isFlat && prtPtr->m_zRot == FX_PRT_NO_ZROT &&
                                        prtPtr->m_currRot == 0.0f;
        // Clamp effective depth for quads straddling the near plane instead of dropping them.
        const float effDepth = (!(depth > 0.05f) && depth + maxRadius > 0.05f) ? 0.25f : depth;
        float screens = ComputeParticleClippedScreens(offsetRight, offsetUp, halfWidth, halfHeight, maxX, maxY, midX,
                                                      midY, effDepth, viewWindow->x, viewWindow->y, unrotatedBillboard);
        if (screens <= 0.0f)
        {
            if (m_isFlamePriority)
                PortFxFlameLost(PORT_FX_FLAME_CLIPPED);
            if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                brightness = prtPtr->m_brightness * 0.01f;
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }

        bool fillTaken = false;
        if (m_isFlamePriority)
        {
            // Soft-clamp close flame and explosion quads inside the reserved fill tier.
            float unclampedScreens = PortFxQuadScreens(halfWidth, halfHeight, effDepth, viewWindow->x, viewWindow->y);
            if (effDepth > 0.05f && viewWindow->x > 0.0f && viewWindow->y > 0.0f)
            {
                float rawScreens = (halfWidth / (viewWindow->x * effDepth)) * (halfHeight / (viewWindow->y * effDepth));
                if (rawScreens > unclampedScreens)
                    unclampedScreens = rawScreens;
            }
            bool clamped = false;
            float flameScale = PortFxFlameScaleForCap(unclampedScreens, effDepth, &clamped);
            const int prtPriority = (prtPtr->m_fxSysPtr && prtPtr->m_fxSysPtr->m_mustCreatePrts)
                                        ? PORT_FX_FILL_PLAYER_FLAME
                                        : PORT_FX_FILL_FLAME;
            // Shrink flames past the share, those far from the player first.
            const float nearness = PortFxFlameNearness(prtPos.x, prtPos.y, prtPos.z);
            if (prtPriority == PORT_FX_FILL_FLAME)
                flameScale *= PortFxFlameFit(nearness);
            if (flameScale <= 0.0f)
            {
                PortFxFlameLost(PORT_FX_FLAME_CLIPPED);
                if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                    brightness = prtPtr->m_brightness * 0.01f;
                prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
                continue;
            }
            if (flameScale < 1.0f)
            {
                renderInfo.size.x *= flameScale;
                renderInfo.size.y *= flameScale;
                halfWidth *= flameScale;
                halfHeight *= flameScale;
                maxX *= flameScale;
                maxY *= flameScale;
                midX *= flameScale;
                midY *= flameScale;
                screens = ComputeParticleClippedScreens(offsetRight, offsetUp, halfWidth, halfHeight, maxX, maxY, midX,
                                                        midY, effDepth, viewWindow->x, viewWindow->y,
                                                        unrotatedBillboard);
                if (screens <= 0.0f)
                {
                    PortFxFlameLost(PORT_FX_FLAME_CLIPPED);
                    if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                        brightness = prtPtr->m_brightness * 0.01f;
                    prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
                    continue;
                }
            }
            fillTaken = PortFxFillTake(screens, false, prtPriority, clamped, nearness);
        }
        else
        {
            // The spray share draws quads of the player's spray that the smoke tier leaves out.
            const int tier = m_isSprayPriority ? PortFxSprayTier(screens) : PORT_FX_FILL_NORMAL;
            fillTaken = PortFxFillTake(screens, tier == PORT_FX_FILL_NORMAL, tier);
        }

        if (!fillTaken)
        {
            if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                brightness = prtPtr->m_brightness * 0.01f;
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
#else
        if (IsParticleOutsideFrustum(frustumPlanes, prtPos, maxRadius, 0.0f))
        {
            if (!renderInfo.isSelfLit && prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
                brightness = prtPtr->m_brightness * 0.01f;
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
#endif

        if (prtPtr->m_zRot != FX_PRT_NO_ZROT)
        {
            prtPtr->m_currRot = prtPtr->m_zRot * 2.0f;
        }

        while (prtPtr->m_currRot < 0.0f)
        {
            prtPtr->m_currRot += 360.0f;
        }

        while (prtPtr->m_currRot >= 360.0f)
        {
            prtPtr->m_currRot -= 360.0f;
        }

        if (renderInfo.trailId <= FX_TRAIL_NONE && !renderInfo.hasDir && !renderInfo.isFlat)
        {
            // Expand screen-aligned billboard rotation directly in the camera right/up basis.
            if (prtPtr->m_currRot > 0.0f)
            {
                float angle = prtPtr->m_currRot * (3.14159f / 180.0f);
                float c = CMaths::CosTabel(angle);
                float s = CMaths::SinTabel(angle);
                prtRight.x = c * camRight.x + s * camCross.x;
                prtRight.y = c * camRight.y + s * camCross.y;
                prtRight.z = c * camRight.z + s * camCross.z;
                prtUp.x = c * camCross.x - s * camRight.x;
                prtUp.y = c * camCross.y - s * camRight.y;
                prtUp.z = c * camCross.z - s * camRight.z;
            }
            else
            {
                prtRight = camRight;
                prtUp = camUp;
            }
        }
        else
        {
            RwV3d baseRight, baseUp;

            if (renderInfo.trailId > FX_TRAIL_NONE)
            {
                baseUp = prevToCurrVec;

                if (baseUp.x == 0.0f && baseUp.y == 0.0f && baseUp.z == 0.0f)
                {
                    baseUp.z = 1.0f;
                }
                else
                {
                    RwV3dNormalize(&baseUp, &baseUp);
                }

                RwV3d camToPrt;
                RwV3dSub(&camToPrt, &prtPtr->m_pos, &camMat->pos);
                RwV3dNormalize(&camToPrt, &camToPrt);
                RwV3dCrossProduct(&baseRight, &baseUp, &camToPrt);
                RwV3dCrossProduct(&prtAt, &baseUp, &baseRight);
            }
            else if (renderInfo.hasDir)
            {
                if (renderInfo.useVel)
                {
                    baseUp = prtPtr->m_vel;

                    if (baseUp.x == 0.0f && baseUp.y == 0.0f && baseUp.z == 0.0f)
                    {
                        baseUp.z = 1.0f;
                    }
                }
                else
                {
                    baseUp.x = renderInfo.dirVec.x;
                    baseUp.y = renderInfo.dirVec.y;
                    baseUp.z = renderInfo.dirVec.z;
                }

                RwV3dNormalize(&baseUp, &baseUp);

                RwV3d camToPrt;
                RwV3dSub(&camToPrt, &prtPos, &camMat->pos);
                RwV3dNormalize(&camToPrt, &camToPrt);
                RwV3dCrossProduct(&baseRight, &baseUp, &camToPrt);
                RwV3dCrossProduct(&prtAt, &baseUp, &baseRight);
            }
            else
            {
                baseRight = renderInfo.flatMat.right;
                baseUp = renderInfo.flatMat.up;
                prtAt = renderInfo.flatMat.at;
            }

            if (prtPtr->m_currRot > 0.0f)
            {
                RotateVecAboutVec(&prtRight, &baseRight, &prtAt, prtPtr->m_currRot * (3.14159f / 180.0f));
                RwV3dCrossProduct(&prtUp, &prtAt, &prtRight);
            }
            else
            {
                prtRight = baseRight;
                prtUp = baseUp;
            }
        }

        float red = renderInfo.colour.red;
        float green = renderInfo.colour.green;
        float blue = renderInfo.colour.blue;
#ifndef PLATFORM_3DS
        float alpha = renderInfo.colour.alpha;
#endif

        if (renderInfo.colId == FX_COLOUR_RANGE)
        {
#ifdef PLATFORM_3DS
            red = (renderInfo.colour2.red - red) * (prtPtr->m_randR * invMultScale) + red;
            green = (renderInfo.colour2.green - green) * (prtPtr->m_randG * invMultScale) + green;
            blue = (renderInfo.colour2.blue - blue) * (prtPtr->m_randB * invMultScale) + blue;
#else
            red = (renderInfo.colour2.red - red) * (prtPtr->m_randR / FX_PRT_MULT_SCALE) + red;
            green = (renderInfo.colour2.green - green) * (prtPtr->m_randG / FX_PRT_MULT_SCALE) + green;
            blue = (renderInfo.colour2.blue - blue) * (prtPtr->m_randB / FX_PRT_MULT_SCALE) + blue;
#endif
        }
        else if (renderInfo.colId == FX_COLOUR_BRIGHT)
        {
            float rand = prtPtr->m_randR / 128.0f - 1.0f;
            float offset = rand * renderInfo.colour2.alpha;
            red += offset;
            green += offset;
            blue += offset;

            if (0.0f > red)
            {
                red = 0.0f;
            }
            if (0.0f > green)
            {
                green = 0.0f;
            }
            if (0.0f > blue)
            {
                blue = 0.0f;
            }
            if (255.0f < red)
            {
                red = 255.0f;
            }
            if (255.0f < green)
            {
                green = 255.0f;
            }
            if (255.0f < blue)
            {
                blue = 255.0f;
            }
        }

        if (prtPtr->m_multR < FX_PRT_MULT_ONE)
        {
#ifdef PLATFORM_3DS
            red = (prtPtr->m_multR * invMultScale) * red;
#else
            red = (prtPtr->m_multR / FX_PRT_MULT_SCALE) * red;
#endif
        }

        if (prtPtr->m_multG < FX_PRT_MULT_ONE)
        {
#ifdef PLATFORM_3DS
            green = (prtPtr->m_multG * invMultScale) * green;
#else
            green = (prtPtr->m_multG / FX_PRT_MULT_SCALE) * green;
#endif
        }

        if (prtPtr->m_multB < FX_PRT_MULT_ONE)
        {
#ifdef PLATFORM_3DS
            blue = (prtPtr->m_multB * invMultScale) * blue;
#else
            blue = (prtPtr->m_multB / FX_PRT_MULT_SCALE) * blue;
#endif
        }

#ifndef PLATFORM_3DS
        if (prtPtr->m_multA < FX_PRT_MULT_ONE)
        {
            alpha = (prtPtr->m_multA / FX_PRT_MULT_SCALE) * alpha;
        }
#endif

        if (renderInfo.isSelfLit)
        {
            renderInfo.colour.red = red;
            renderInfo.colour.green = green;
            renderInfo.colour.blue = blue;
        }
        else
        {
            if (prtPtr->m_brightness <= FX_PRT_FULL_BRIGHTNESS)
            {
                brightness = prtPtr->m_brightness * 0.01f;
            }

            renderInfo.colour.red = red * brightness;
            renderInfo.colour.green = green * brightness;
            renderInfo.colour.blue = blue * brightness;
        }

        renderInfo.colour.alpha = alpha;

        pNewRaster = pRaster;
        if (renderInfo.hasAnimTextures)
        {
            if (renderInfo.currTexId == 1)
            {
                pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
            else if (renderInfo.currTexId == 2)
            {
                if (m_texturePtr2)
                    pNewRaster = RwTextureGetRaster(m_texturePtr2);
                else
                    pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
            else if (renderInfo.currTexId == 3)
            {
                if (m_texturePtr3)
                    pNewRaster = RwTextureGetRaster(m_texturePtr3);
                else
                    pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
            else if (renderInfo.currTexId == 4)
            {
                if (m_texturePtr4)
                    pNewRaster = RwTextureGetRaster(m_texturePtr4);
                else
                    pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
        }
        else
        {
            pNewRaster = RwTextureGetRaster(m_texturePtr);
        }

        pRaster = pNewRaster;
        RenderSetQuadState(alphaOn, srcBlend, dstBlend, pNewRaster, NULL, rwIM3D_VERTEXUV);

        RwV3d left, right, top, bottom;
        RwV3dScale(&top, &prtUp, renderInfo.size.y * renderInfo.spriteRect.x);
        RwV3dScale(&bottom, &prtUp, renderInfo.size.y * renderInfo.spriteRect.y);
        RwV3dScale(&left, &prtRight, renderInfo.size.x * renderInfo.spriteRect.z);
        RwV3dScale(&right, &prtRight, renderInfo.size.x * renderInfo.spriteRect.w);

        RenderAddQuad(prtPos.x + top.x + left.x, prtPos.y + top.y + left.y, prtPos.z + top.z + left.z,
                      prtPos.x + bottom.x + right.x, prtPos.y + bottom.y + right.y, prtPos.z + bottom.z + right.z,
                      prtPos.x + top.x + right.x, prtPos.y + top.y + right.y, prtPos.z + top.z + right.z,
                      prtPos.x + bottom.x + left.x, prtPos.y + bottom.y + left.y, prtPos.z + bottom.z + left.z,
                      renderInfo.colour.red, renderInfo.colour.green, renderInfo.colour.blue, renderInfo.colour.alpha);

        prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
    }

    if (!g_quadBatchOpen)
    {
        RenderEndQuads();
        g_quadStateValid = false;
    }
}

// The size update is Android's with brackets round the product. Each bracket is a node C2 gives a temporary, so it
// moves the numbers of the C2 temporaries made after it: the two triangles' shared bottom.x + right.x is tv1036 without
// them and tv1040 with them, and as a temporary's rank is its number times 64 (16 bits), that's 0x300 against 0x400,
// beside prtPos.x's 0x3a0 ($29): only the higher one is loaded first (opx, 2026-11-13, the logging compiler's commute lines).
void FxEmitterBP_c::RenderHeatHaze(RwCamera *camPtr, uint32 txdHashKey, float brightness)
{
    if (m_particleList.GetNumItems() == 0)
    {
        return;
    }

#ifdef PLATFORM_3DS
    if (PortFxFillExhausted(PORT_FX_FILL_HEATHAZE))
    {
        return;
    }
#endif

    static RwImVertexIndex axisVertexIndices[4];
    RwV3d prtUp, prtRight, prtAt;
    RwRaster *pRaster = RwTextureGetRaster(m_texturePtr);
    RwRaster *pNewRaster;

    if (m_particleList.GetNumItems() == 0)
    {
        return;
    }

    RwMatrix *camMat = RwFrameGetMatrix(RwCameraGetFrame(camPtr));
    const RwV3d camRight = camMat->right;
    const RwV3d camUp = camMat->up;
    const RwV3d camAt = camMat->at;
    RwV3d camCross;
    RwV3dCrossProduct(&camCross, &camAt, &camRight);
    const RwFrustumPlane *frustumPlanes = camPtr->frustumPlanes;
#ifdef PLATFORM_3DS
    const RwV3d camPos = camMat->pos;
    const RwV2d *viewWindow = RwCameraGetViewWindow(camPtr);
#endif

    RwMatrix sysMat;
    FxSystem_c *lastSysPtr = NULL;
    FxEmitterPrt_c *prtPtr = (FxEmitterPrt_c *)m_particleList.GetHead();
    while (prtPtr)
    {
#ifdef PLATFORM_3DS
        if (PortFxFillExhausted(PORT_FX_FILL_HEATHAZE))
            break;
#endif
        RwV3d prtPos;

        if (prtPtr->m_localToSystem)
        {
            if (prtPtr->m_fxSysPtr != lastSysPtr)
            {
                prtPtr->m_fxSysPtr->GetCompositeMatrix(&sysMat);
                lastSysPtr = prtPtr->m_fxSysPtr;
            }

            RwV3dTransformPoints(&prtPos, &prtPtr->m_pos, 1, &sysMat);
        }
        else
        {
            prtPos = prtPtr->m_pos;
        }

        RenderInfo_t renderInfo;
        m_fxInfoMan.ProcessRenderInfo(prtPtr->m_fxSysPtr->m_currTime, prtPtr->m_currLife / prtPtr->m_life, 0.0f,
                                      prtPtr->m_fxSysPtr->m_bpPtr->m_length, false, &renderInfo);

#ifdef PLATFORM_3DS
        const float invMultScale = 1.0f / FX_PRT_MULT_SCALE;
        renderInfo.size.x =
            renderInfo.size.x + (((prtPtr->m_randR * invMultScale) - 0.5f) * renderInfo.sizeBias.x);
        renderInfo.size.y =
            renderInfo.size.y + (((prtPtr->m_randG * invMultScale) - 0.5f) * renderInfo.sizeBias.y);

        if (prtPtr->m_multSize < FX_PRT_MULT_ONE)
        {
            renderInfo.size.x = renderInfo.size.x * (prtPtr->m_multSize * invMultScale);
            renderInfo.size.y = renderInfo.size.y * (prtPtr->m_multSize * invMultScale);
        }
#else
        renderInfo.size.x =
            renderInfo.size.x + (((prtPtr->m_randR / FX_PRT_MULT_SCALE) - 0.5f) * renderInfo.sizeBias.x);
        renderInfo.size.y =
            renderInfo.size.y + (((prtPtr->m_randG / FX_PRT_MULT_SCALE) - 0.5f) * renderInfo.sizeBias.y);

        if (prtPtr->m_multSize < FX_PRT_MULT_ONE)
        {
            renderInfo.size.x = renderInfo.size.x * (prtPtr->m_multSize / FX_PRT_MULT_SCALE);
            renderInfo.size.y = renderInfo.size.y * (prtPtr->m_multSize / FX_PRT_MULT_SCALE);
        }
#endif

        float maxTop = fabsf(renderInfo.size.y * renderInfo.spriteRect.x);
        float maxBot = fabsf(renderInfo.size.y * renderInfo.spriteRect.y);
        float maxLft = fabsf(renderInfo.size.x * renderInfo.spriteRect.z);
        float maxRgt = fabsf(renderInfo.size.x * renderInfo.spriteRect.w);
        float maxY = maxTop > maxBot ? maxTop : maxBot;
        float maxX = maxLft > maxRgt ? maxLft : maxRgt;
        float maxRadius = maxX + maxY;

#ifdef PLATFORM_3DS
        const float dx = prtPos.x - camPos.x;
        const float dy = prtPos.y - camPos.y;
        const float dz = prtPos.z - camPos.z;
        const float depth = dx * camAt.x + dy * camAt.y + dz * camAt.z;
        const float sideMargin = 0.06f * (depth > 0.0f ? depth : 0.0f) + 0.3f;
        if (IsParticleOutsideFrustum(frustumPlanes, prtPos, maxRadius, sideMargin))
        {
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
        const float offsetRight = dx * camRight.x + dy * camRight.y + dz * camRight.z;
        const float offsetUp = dx * camUp.x + dy * camUp.y + dz * camUp.z;
        float halfWidth = fabsf(renderInfo.size.x * (renderInfo.spriteRect.z - renderInfo.spriteRect.w) * 0.5f);
        float halfHeight = fabsf(renderInfo.size.y * (renderInfo.spriteRect.x - renderInfo.spriteRect.y) * 0.5f);
        float midX = renderInfo.size.x * (renderInfo.spriteRect.z + renderInfo.spriteRect.w) * 0.5f;
        float midY = renderInfo.size.y * (renderInfo.spriteRect.x + renderInfo.spriteRect.y) * 0.5f;
        const bool unrotatedBillboard = !renderInfo.hasDir && !renderInfo.isFlat &&
                                        prtPtr->m_zRot == FX_PRT_NO_ZROT && prtPtr->m_currRot == 0.0f;
        const float effDepth = (!(depth > 0.05f) && depth + maxRadius > 0.05f) ? 0.25f : depth;
        float screens = ComputeParticleClippedScreens(offsetRight, offsetUp, halfWidth, halfHeight, maxX, maxY, midX,
                                                      midY, effDepth, viewWindow->x, viewWindow->y, unrotatedBillboard);
        if (screens <= 0.0f)
        {
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
        // Soft-clamp close heat-haze masks inside their dedicated budget instead of dropping them.
        float unclampedScreens = PortFxQuadScreens(halfWidth, halfHeight, effDepth, viewWindow->x, viewWindow->y);
        if (effDepth > 0.05f && viewWindow->x > 0.0f && viewWindow->y > 0.0f)
        {
            float rawScreens = (halfWidth / (viewWindow->x * effDepth)) * (halfHeight / (viewWindow->y * effDepth));
            if (rawScreens > unclampedScreens)
                unclampedScreens = rawScreens;
        }
        bool clamped = false;
        float hazeScale = PortFxFlameScaleForCap(unclampedScreens, effDepth, &clamped);
        if (hazeScale <= 0.0f)
        {
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
        if (hazeScale < 1.0f)
        {
            renderInfo.size.x *= hazeScale;
            renderInfo.size.y *= hazeScale;
            halfWidth *= hazeScale;
            halfHeight *= hazeScale;
            maxX *= hazeScale;
            maxY *= hazeScale;
            midX *= hazeScale;
            midY *= hazeScale;
            maxRadius *= hazeScale;
            screens = ComputeParticleClippedScreens(offsetRight, offsetUp, halfWidth, halfHeight, maxX, maxY, midX,
                                                    midY, effDepth, viewWindow->x, viewWindow->y, unrotatedBillboard);
            if (screens <= 0.0f)
            {
                prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
                continue;
            }
        }
        if (!PortFxFillTake(screens, false, PORT_FX_FILL_HEATHAZE, clamped))
        {
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
#else
        if (IsParticleOutsideFrustum(frustumPlanes, prtPos, maxRadius, 0.0f))
        {
            prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
            continue;
        }
#endif

        if (prtPtr->m_zRot != FX_PRT_NO_ZROT)
        {
            prtPtr->m_currRot = prtPtr->m_zRot * 2.0f;
        }

        while (prtPtr->m_currRot < 0.0f)
        {
            prtPtr->m_currRot += 360.0f;
        }

        while (prtPtr->m_currRot >= 360.0f)
        {
            prtPtr->m_currRot -= 360.0f;
        }

        if (!renderInfo.hasDir && !renderInfo.isFlat)
        {
            if (prtPtr->m_currRot > 0.0f)
            {
                float angle = prtPtr->m_currRot * (3.14159f / 180.0f);
                float c = CMaths::CosTabel(angle);
                float s = CMaths::SinTabel(angle);
                prtRight.x = c * camRight.x + s * camCross.x;
                prtRight.y = c * camRight.y + s * camCross.y;
                prtRight.z = c * camRight.z + s * camCross.z;
                prtUp.x = c * camCross.x - s * camRight.x;
                prtUp.y = c * camCross.y - s * camRight.y;
                prtUp.z = c * camCross.z - s * camRight.z;
            }
            else
            {
                prtRight = camRight;
                prtUp = camUp;
            }
        }
        else
        {
            RwV3d baseRight, baseUp;

            if (renderInfo.hasDir)
            {
                if (renderInfo.useVel)
                {
                    baseUp = prtPtr->m_vel;
                }
                else
                {
                    baseUp.x = renderInfo.dirVec.x;
                    baseUp.y = renderInfo.dirVec.y;
                    baseUp.z = renderInfo.dirVec.z;
                }

                RwV3dNormalize(&baseUp, &baseUp);

                RwV3d camToPrt;
                RwV3dSub(&camToPrt, &prtPos, &camMat->pos);
                RwV3dNormalize(&camToPrt, &camToPrt);
                RwV3dCrossProduct(&baseRight, &baseUp, &camToPrt);
                RwV3dCrossProduct(&prtAt, &baseUp, &baseRight);
            }
            else
            {
                baseRight = renderInfo.flatMat.right;
                baseUp = renderInfo.flatMat.up;
                prtAt = renderInfo.flatMat.at;
            }

            if (prtPtr->m_currRot > 0.0f)
            {
                RotateVecAboutVec(&prtRight, &baseRight, &prtAt, prtPtr->m_currRot * (3.14159f / 180.0f));
                RwV3dCrossProduct(&prtUp, &prtAt, &prtRight);
            }
            else
            {
                prtRight = baseRight;
                prtUp = baseUp;
            }
        }

        renderInfo.colour.red = 0;
        renderInfo.colour.green = 0;
        renderInfo.colour.blue = 0;

        pNewRaster = pRaster;
        if (renderInfo.hasAnimTextures)
        {
            if (renderInfo.currTexId == 1)
            {
                pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
            else if (renderInfo.currTexId == 2)
            {
                if (m_texturePtr2)
                    pNewRaster = RwTextureGetRaster(m_texturePtr2);
                else
                    pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
            else if (renderInfo.currTexId == 3)
            {
                if (m_texturePtr3)
                    pNewRaster = RwTextureGetRaster(m_texturePtr3);
                else
                    pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
            else if (renderInfo.currTexId == 4)
            {
                if (m_texturePtr4)
                    pNewRaster = RwTextureGetRaster(m_texturePtr4);
                else
                    pNewRaster = RwTextureGetRaster(m_texturePtr);
            }
        }
        else
        {
            pNewRaster = RwTextureGetRaster(m_texturePtr);
        }

        pRaster = pNewRaster;
        RenderSetQuadState(true, rwBLENDSRCALPHA, rwBLENDONE, pNewRaster, NULL, rwIM3D_VERTEXUV);

        RwV3d left, right, top, bottom;
        RwV3dScale(&top, &prtUp, renderInfo.size.y * renderInfo.spriteRect.x);
        RwV3dScale(&bottom, &prtUp, renderInfo.size.y * renderInfo.spriteRect.y);
        RwV3dScale(&left, &prtRight, renderInfo.size.x * renderInfo.spriteRect.z);
        RwV3dScale(&right, &prtRight, renderInfo.size.x * renderInfo.spriteRect.w);

#ifdef PLATFORM_3DS
        const float tlX = prtPos.x + top.x + left.x;
        const float tlY = prtPos.y + top.y + left.y;
        const float tlZ = prtPos.z + top.z + left.z;
        const float brX = prtPos.x + bottom.x + right.x;
        const float brY = prtPos.y + bottom.y + right.y;
        const float brZ = prtPos.z + bottom.z + right.z;
        const float trX = prtPos.x + top.x + right.x;
        const float trY = prtPos.y + top.y + right.y;
        const float trZ = prtPos.z + top.z + right.z;
        const float blX = prtPos.x + bottom.x + left.x;
        const float blY = prtPos.y + bottom.y + left.y;
        const float blZ = prtPos.z + bottom.z + left.z;

        // Project drawn heat-haze corners into normalized screen bounds for post-effect culling.
        {
            const float cx[4] = {tlX, brX, trX, blX};
            const float cy[4] = {tlY, brY, trY, blY};
            const float cz[4] = {tlZ, brZ, trZ, blZ};
            const RwMatrix *viewMat = &camPtr->viewMatrix;
            const float nearZ = camPtr->nearPlane > 0.05f ? camPtr->nearPlane : 0.05f;
            float qMinX = 1.0f;
            float qMinY = 1.0f;
            float qMaxX = 0.0f;
            float qMaxY = 0.0f;
            bool straddlesNear = false;
            int inFront = 0;
            for (int c = 0; c < 4; c++)
            {
                const float vz = cx[c] * viewMat->right.z + cy[c] * viewMat->up.z + cz[c] * viewMat->at.z + viewMat->pos.z;
                if (vz <= nearZ)
                {
                    straddlesNear = true;
                    continue;
                }
                inFront++;
                const float recipZ = 1.0f / vz;
                const float sx =
                    (cx[c] * viewMat->right.x + cy[c] * viewMat->up.x + cz[c] * viewMat->at.x + viewMat->pos.x) * recipZ;
                const float sy =
                    (cx[c] * viewMat->right.y + cy[c] * viewMat->up.y + cz[c] * viewMat->at.y + viewMat->pos.y) * recipZ;
                if (inFront == 1)
                {
                    qMinX = qMaxX = sx;
                    qMinY = qMaxY = sy;
                }
                else
                {
                    if (sx < qMinX)
                        qMinX = sx;
                    if (sx > qMaxX)
                        qMaxX = sx;
                    if (sy < qMinY)
                        qMinY = sy;
                    if (sy > qMaxY)
                        qMaxY = sy;
                }
            }
            if (straddlesNear)
            {
                if (inFront > 0 || depth + maxRadius > nearZ)
                    PortFxHeatHazeRecordQuad(0.0f, 0.0f, 1.0f, 1.0f);
            }
            else if (inFront == 4)
            {
                PortFxHeatHazeRecordQuad(qMinX, qMinY, qMaxX, qMaxY);
            }
        }

        RenderAddQuad(tlX, tlY, tlZ, brX, brY, brZ, trX, trY, trZ, blX, blY, blZ,
                      renderInfo.colour.red, renderInfo.colour.green, renderInfo.colour.blue, renderInfo.colour.alpha);
#else
        RenderAddQuad(prtPos.x + top.x + left.x, prtPos.y + top.y + left.y, prtPos.z + top.z + left.z,
                      prtPos.x + bottom.x + right.x, prtPos.y + bottom.y + right.y, prtPos.z + bottom.z + right.z,
                      prtPos.x + top.x + right.x, prtPos.y + top.y + right.y, prtPos.z + top.z + right.z,
                      prtPos.x + bottom.x + left.x, prtPos.y + bottom.y + left.y, prtPos.z + bottom.z + left.z,
                      renderInfo.colour.red, renderInfo.colour.green, renderInfo.colour.blue, renderInfo.colour.alpha);
#endif

        prtPtr = (FxEmitterPrt_c *)m_particleList.GetNext(prtPtr);
    }

    if (!g_quadBatchOpen)
    {
        RenderEndQuads();
        g_quadStateValid = false;
    }
}

bool8 FxEmitterBP_c::UpdateParticle(float deltaTime, FxEmitterPrt_c *prtPtr)
{
    deltaTime = (prtPtr->m_fxSysPtr->m_timeMult_ui16 / FX_MULT_SCALE) * deltaTime;

    prtPtr->m_currLife += deltaTime;

    if (prtPtr->m_currLife >= prtPtr->m_life)
    {
        return true;
    }

    prtPtr->m_pos.x += prtPtr->m_vel.x * deltaTime;
    prtPtr->m_pos.y += prtPtr->m_vel.y * deltaTime;
    prtPtr->m_pos.z += prtPtr->m_vel.z * deltaTime;

    MovementInfo_t movementInfo;
    movementInfo.pos = prtPtr->m_pos;
    movementInfo.vel = prtPtr->m_vel;

    m_fxInfoMan.ProcessMovementInfo(prtPtr->m_fxSysPtr->m_currTime, prtPtr->m_currLife / prtPtr->m_life, deltaTime,
                                    prtPtr->m_fxSysPtr->m_bpPtr->m_length, false, &movementInfo);
    prtPtr->m_pos = movementInfo.pos;
    prtPtr->m_vel = movementInfo.vel;

    if (movementInfo.hasFloatInfo || movementInfo.hasUnderwaterInfo)
    {
        float waterLevel;
        bool8 waterFound =
            CWaterLevel::GetWaterLevel(prtPtr->m_pos.x, prtPtr->m_pos.y, prtPtr->m_pos.z, &waterLevel, true, NULL);

        if (movementInfo.hasFloatInfo && waterFound)
        {
            if (prtPtr->m_pos.z < waterLevel)
            {
                prtPtr->m_pos.z = waterLevel;
            }
        }

        if (movementInfo.hasUnderwaterInfo)
        {
            if (!waterFound || prtPtr->m_pos.z > waterLevel)
            {
                return true;
            }
        }
    }

    if ((movementInfo.rot[0] > 0.0f || movementInfo.rot[1] > 0.0f) &&
        (movementInfo.rot[2] > 0.0f || movementInfo.rot[3] > 0.0f))
    {
#ifdef PLATFORM_3DS
        const float invMultScale = 1.0f / FX_PRT_MULT_SCALE;
        if (prtPtr->m_randR < 128)
        {
            float d = prtPtr->m_randR * (1.0f / 128.0f);
            float rotSpeed = movementInfo.rot[0] + d * (movementInfo.rot[1] - movementInfo.rot[0]);
            float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot * invMultScale;
            prtPtr->m_currRot += rotFrame;
        }
        else
        {
            float d = (prtPtr->m_randR - 128.0f) * (1.0f / 128.0f);
            float rotSpeed = movementInfo.rot[2] + d * (movementInfo.rot[3] - movementInfo.rot[2]);
            float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot * invMultScale;
            prtPtr->m_currRot -= rotFrame;
        }
#else
        if (prtPtr->m_randR < 128)
        {
            float d = prtPtr->m_randR / 128.0f;
            float rotSpeed = movementInfo.rot[0] + d * (movementInfo.rot[1] - movementInfo.rot[0]);
            float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot / FX_PRT_MULT_SCALE;
            prtPtr->m_currRot += rotFrame;
        }
        else
        {
            float d = (prtPtr->m_randR - 128.0f) / 128.0f;
            float rotSpeed = movementInfo.rot[2] + d * (movementInfo.rot[3] - movementInfo.rot[2]);
            float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot / FX_PRT_MULT_SCALE;
            prtPtr->m_currRot -= rotFrame;
        }
#endif
    }
    else if (movementInfo.rot[0] > 0.0f || movementInfo.rot[1] > 0.0f)
    {
#ifdef PLATFORM_3DS
        const float invMultScale = 1.0f / FX_PRT_MULT_SCALE;
        float d = prtPtr->m_randR * invMultScale;
        float rotSpeed = movementInfo.rot[0] + d * (movementInfo.rot[1] - movementInfo.rot[0]);
        float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot * invMultScale;
#else
        float d = prtPtr->m_randR / FX_PRT_MULT_SCALE;
        float rotSpeed = movementInfo.rot[0] + d * (movementInfo.rot[1] - movementInfo.rot[0]);
        float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot / FX_PRT_MULT_SCALE;
#endif
        prtPtr->m_currRot += rotFrame;
    }
    else if (movementInfo.rot[2] > 0.0f || movementInfo.rot[3] > 0.0f)
    {
#ifdef PLATFORM_3DS
        const float invMultScale = 1.0f / FX_PRT_MULT_SCALE;
        float d = prtPtr->m_randR * invMultScale;
        float rotSpeed = movementInfo.rot[2] + d * (movementInfo.rot[3] - movementInfo.rot[2]);
        float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot * invMultScale;
#else
        float d = prtPtr->m_randR / FX_PRT_MULT_SCALE;
        float rotSpeed = movementInfo.rot[2] + d * (movementInfo.rot[3] - movementInfo.rot[2]);
        float rotFrame = deltaTime * rotSpeed * prtPtr->m_multRot / FX_PRT_MULT_SCALE;
#endif
        prtPtr->m_currRot -= rotFrame;
    }

    return false;
}

bool8 FxEmitterBP_c::IsFxInfoPresent(int32 type)
{
    for (int32 i = 0; i < m_fxInfoMan.m_numFxInfos; i++)
    {
        if (m_fxInfoMan.m_fxInfoPtrs[i]->m_type == type)
        {
            return true;
        }
    }

    return false;
}

bool8 FxEmitterBP_c::FreePrtFromPrim(FxSystem_c *pFxSys)
{
    FxEmitterPrt_c *pPrt = (FxEmitterPrt_c *)m_particleList.GetHead();

    while (pPrt)
    {
        FxEmitterPrt_c *pPrtNext = (FxEmitterPrt_c *)m_particleList.GetNext(pPrt);

        if (pPrt->m_fxSysPtr == pFxSys)
        {
#ifdef PLATFORM_3DS
            if (m_isFlamePriority)
                PortFxFlameLost(PORT_FX_FLAME_EVICTED);
#endif
            m_particleList.RemoveItem(pPrt);

            g_fxMan.ReturnParticle(pPrt);

            return true;
        }

        pPrt = pPrtNext;
    }

    return false;
}

bool8 FxEmitter_c::Init(FxPrimBP_c *fxPrimBPPtr, FxSystem_c *fxSysPtr)
{
    m_bpPtr = fxPrimBPPtr;
    m_fxSysPtr = fxSysPtr;

    m_particleCount = 0.0f;

    return true;
}

void FxEmitter_c::Update(float currTime, float deltaTime)
{
    if (m_enabled)
    {
        if (!m_fxSysPtr->m_stopParticleCreation)
        {
            CreateParticles(currTime, deltaTime);
        }
    }
}

void FxEmitter_c::Reset()
{
    m_particleCount = 0.0f;
}

void FxEmitter_c::AddParticle(RwV3d *pos, RwV3d *vel, float timeSince, FxPrtMult_c *fxMults, float zRot,
                              float brightness, bool8 createLocal)
{
    EmissionInfo_t emissionInfo;
    m_bpPtr->m_fxInfoMan.ProcessEmissionInfo(0.0f, 0.0f, m_fxSysPtr->m_bpPtr->m_length, m_fxSysPtr->m_useConstTime,
                                             &emissionInfo);

    RwMatrix *pWldMat = g_fxMan.FxRwMatrixCreate();
    RwMatrix *pCompositeMat = g_fxMan.FxRwMatrixCreate();
    RwMatrix *pOffsetMat = g_fxMan.FxRwMatrixCreate();

    RwMatrixSetIdentityMacro(pOffsetMat);
    pOffsetMat->pos.x = pos->x;
    pOffsetMat->pos.y = pos->y;
    pOffsetMat->pos.z = pos->z;
    RwMatrixUpdate(pOffsetMat);

    if (m_fxSysPtr->m_parentMat == NULL)
    {
        *pCompositeMat = *pOffsetMat;
    }
    else
    {
        RwMatrixMultiply(pCompositeMat, pOffsetMat, m_fxSysPtr->m_parentMat);
    }

    RwMatrix *pRwMat = g_fxMan.FxRwMatrixCreate();
    m_bpPtr->GetRWMatrix(pRwMat);
    RwMatrixMultiply(pWldMat, pRwMat, pCompositeMat);
    g_fxMan.FxRwMatrixDestroy(pRwMat);

    FxEmitterPrt_c *prtPtr = CreateParticle(&emissionInfo, pWldMat, vel, timeSince, fxMults, brightness, createLocal);
    if (prtPtr && zRot >= 0.0f)
    {
        prtPtr->m_zRot = zRot * 0.5f;
    }

    g_fxMan.FxRwMatrixDestroy(pOffsetMat);
    g_fxMan.FxRwMatrixDestroy(pCompositeMat);
    g_fxMan.FxRwMatrixDestroy(pWldMat);
}

void FxEmitter_c::AddParticle(RwMatrix *mat, RwV3d *vel, float timeSince, FxPrtMult_c *fxMults, float zRot,
                              float brightness, bool8 createLocal)
{
    EmissionInfo_t emissionInfo;
    m_bpPtr->m_fxInfoMan.ProcessEmissionInfo(0.0f, 0.0f, m_fxSysPtr->m_bpPtr->m_length, m_fxSysPtr->m_useConstTime,
                                             &emissionInfo);

    RwMatrix *pWldMat = g_fxMan.FxRwMatrixCreate();
    RwMatrix *pCompositeMat = g_fxMan.FxRwMatrixCreate();
    RwMatrix *pOffsetMat = g_fxMan.FxRwMatrixCreate();

    RwMatrixSetIdentityMacro(pOffsetMat);
    *pOffsetMat = *mat;
    RwMatrixUpdate(pOffsetMat);

    if (m_fxSysPtr->m_parentMat == NULL)
    {
        *pCompositeMat = *pOffsetMat;
    }
    else
    {
        RwMatrixMultiply(pCompositeMat, pOffsetMat, m_fxSysPtr->m_parentMat);
    }


    RwMatrix *pRwMat = g_fxMan.FxRwMatrixCreate();
    m_bpPtr->GetRWMatrix(pRwMat);
    RwMatrixMultiply(pWldMat, pRwMat, pCompositeMat);
    g_fxMan.FxRwMatrixDestroy(pRwMat);

    FxEmitterPrt_c *prtPtr = CreateParticle(&emissionInfo, pWldMat, vel, timeSince, fxMults, brightness, createLocal);
    if (prtPtr && zRot >= 0.0f)
    {
        prtPtr->m_zRot = zRot * 0.5f;
    }

    g_fxMan.FxRwMatrixDestroy(pOffsetMat);
    g_fxMan.FxRwMatrixDestroy(pCompositeMat);
    g_fxMan.FxRwMatrixDestroy(pWldMat);
}

void FxEmitter_c::CreateParticles(float currTime, float deltaTime)
{
    EmissionInfo_t emissionInfo;
    m_bpPtr->m_fxInfoMan.ProcessEmissionInfo(currTime, deltaTime, m_fxSysPtr->m_bpPtr->m_length,
                                             m_fxSysPtr->m_useConstTime, &emissionInfo);

    float rateMult = m_fxSysPtr->m_rateMult_ui16 / FX_MULT_SCALE;

    float fadeRatio;
    float lodStart = FX_DIV64(((FxEmitterBP_c *)m_bpPtr)->m_lodStart_ui16);
    float lodEnd = FX_DIV64(((FxEmitterBP_c *)m_bpPtr)->m_lodEnd_ui16);

    if (m_fxSysPtr->m_distToCam < lodStart)
    {
        fadeRatio = 1.0f;
    }
    else if (m_fxSysPtr->m_distToCam > lodEnd)
    {
        fadeRatio = 0.0f;
    }
    else if (lodEnd > lodStart)
    {
        fadeRatio = 1.0f - (m_fxSysPtr->m_distToCam - lodStart) / (lodEnd - lodStart);
    }
    else
    {
        // A fix of PC's own (#4427, castA). PC took the arm above here too: when an emitter's LOD start and end are
        // the same (effects.fxp's heat hazes, 10 and 10 m, fire_large's 15 and 15) and its system is exactly that far
        // from the camera, that's 0 / 0, a NaN fade, and m_particleCount became NaN. A NaN count never emits again
        // (no test or conversion below brings it back) until the emitter is reset, so a burning car's or a burning
        // ped's heat haze stopped for the rest of the fire. At that distance the fade is full, as the arm above gives
        // at lodStart
        fadeRatio = 1.0f;
    }

    m_particleCount += rateMult * (fadeRatio * emissionInfo.count);

    if (CWeather::Wind < emissionInfo.weather[0] || CWeather::Wind > emissionInfo.weather[1])
    {
        return;
    }

    if (CWeather::Rain < emissionInfo.weather[2] || CWeather::Rain > emissionInfo.weather[3])
    {
        return;
    }

    if (m_particleCount < 1.0f)
    {
        return;
    }

    RwMatrix *pWldMat = g_fxMan.FxRwMatrixCreate();
    RwMatrix *pCompositeMat = g_fxMan.FxRwMatrixCreate();

    RwMatrixUpdate(&m_fxSysPtr->m_offsetMat);

    if (m_fxSysPtr->m_parentMat == NULL)
    {
        *pCompositeMat = m_fxSysPtr->m_offsetMat;
    }
    else
    {
        RwMatrixMultiply(pCompositeMat, &m_fxSysPtr->m_offsetMat, m_fxSysPtr->m_parentMat);
    }

    RwMatrix *pRwMat = g_fxMan.FxRwMatrixCreate();
    m_bpPtr->GetRWMatrix(pRwMat);
    RwMatrixMultiply(pWldMat, pRwMat, pCompositeMat);
    g_fxMan.FxRwMatrixDestroy(pRwMat);

    for (int32 i = 0; i < (int32)m_particleCount; i++)
    {
        FxPrtMult_c fxMult;
        CreateParticle(&emissionInfo, pWldMat, NULL, (i / m_particleCount) * deltaTime, &fxMult, 1.2f,
                       m_fxSysPtr->m_createLocal);
    }

    m_particleCount -= (int32)m_particleCount;

    g_fxMan.FxRwMatrixDestroy(pCompositeMat);
    g_fxMan.FxRwMatrixDestroy(pWldMat);
}

FxEmitterPrt_c *FxEmitter_c::CreateParticle(EmissionInfo_t *emissionInfo, RwMatrix *wldMat, RwV3d *velOverride,
                                            float timeSince, FxPrtMult_c *fxMults, float brightness, bool8 createLocal)
{
    FxEmitterPrt_c *prtPtr = (FxEmitterPrt_c *)g_fxMan.GetParticle(FX_PRIM_EMITTER);

    if (prtPtr == NULL && m_fxSysPtr->m_mustCreatePrts)
    {
        g_fxMan.FreeUpParticle();
        prtPtr = (FxEmitterPrt_c *)g_fxMan.GetParticle(FX_PRIM_EMITTER);
    }

#ifdef PLATFORM_3DS
    if (((FxEmitterBP_c *)m_bpPtr)->m_isFlamePriority)
    {
        if (prtPtr)
            PortFxFlameEmitted();
        else
            PortFxFlameLost(PORT_FX_FLAME_NO_POOL);
    }
#endif
    if (prtPtr)
    {
        prtPtr->m_life =
            fxMults->m_life * (emissionInfo->life.x + FX_RAND_SIGNED() * emissionInfo->life.y);
        prtPtr->m_currLife = 0.0f;
        prtPtr->m_fxSysPtr = m_fxSysPtr;
        prtPtr->m_multR = fxMults->m_red * FX_PRT_MULT_SCALE;
        prtPtr->m_multG = fxMults->m_green * FX_PRT_MULT_SCALE;
        prtPtr->m_multB = fxMults->m_blue * FX_PRT_MULT_SCALE;
        prtPtr->m_multA = fxMults->m_alpha * FX_PRT_MULT_SCALE;
        prtPtr->m_multSize = fxMults->m_size * FX_PRT_MULT_SCALE;
        prtPtr->m_multRot = fxMults->m_rot * FX_PRT_MULT_SCALE;
        prtPtr->m_localToSystem = createLocal;
        prtPtr->m_randR = (0.0f + (rand() % 10000) * 0.0001f) * FX_PRT_MULT_SCALE;
        prtPtr->m_randG = (0.0f + (rand() % 10000) * 0.0001f) * FX_PRT_MULT_SCALE;
        prtPtr->m_randB = (0.0f + (rand() % 10000) * 0.0001f) * FX_PRT_MULT_SCALE;
        prtPtr->m_brightness = brightness * FX_PRT_BRIGHTNESS_SCALE;
        prtPtr->m_currRot =
            emissionInfo->rot[0] + (0.0f + (rand() % 10000) * 0.0001f) * (emissionInfo->rot[1] - emissionInfo->rot[0]);
        prtPtr->m_zRot = FX_PRT_NO_ZROT;

        if (prtPtr->m_localToSystem)
        {
            m_bpPtr->GetRWMatrix(wldMat);
        }

        float randX, randY, randZ;

#ifdef PLATFORM_3DS
        if (fabsf(emissionInfo->radius) >= 0.001f)
        {
            float scale;

            randX = FX_RAND_SIGNED();
            randY = FX_RAND_SIGNED();
            randZ = FX_RAND_SIGNED();
            const float lenSq = randX * randX + randY * randY + randZ * randZ;
            scale = lenSq > 0.0f ? (1.0f / sqrtf(lenSq)) : 0.0f;
            if (emissionInfo->radius >= 0.0f)
            {
                scale = (0.0f + (rand() % 10000) * 0.0001f) * scale;
            }

            randX *= scale * emissionInfo->radius;
            randY *= scale * emissionInfo->radius;
            randZ *= scale * emissionInfo->radius;
        }
#else
        if (fabs(emissionInfo->radius) >= (double)0.001f)
        {
            float scale;

            randX = FX_RAND_SIGNED();
            randY = FX_RAND_SIGNED();
            randZ = FX_RAND_SIGNED();
            if (emissionInfo->radius < 0.0f)
            {
                scale = 1.0 / sqrt(randX * randX + randY * randY + randZ * randZ);
            }
            else
            {
                scale = 1.0 / sqrt(randX * randX + randY * randY + randZ * randZ);
                scale = (0.0f + (rand() % 10000) * 0.0001f) * scale;
            }

            randX *= scale * emissionInfo->radius;
            randY *= scale * emissionInfo->radius;
            randZ *= scale * emissionInfo->radius;
        }
#endif
        else
        {
            randX = emissionInfo->sizeMin.x +
                    (0.0f + (rand() % 10000) * 0.0001f) * (emissionInfo->sizeMax.x - emissionInfo->sizeMin.x);
            randY = emissionInfo->sizeMin.y +
                    (0.0f + (rand() % 10000) * 0.0001f) * (emissionInfo->sizeMax.y - emissionInfo->sizeMin.y);
            randZ = emissionInfo->sizeMin.z +
                    (0.0f + (rand() % 10000) * 0.0001f) * (emissionInfo->sizeMax.z - emissionInfo->sizeMin.z);
        }

        randX += emissionInfo->pos.x;
        randY += emissionInfo->pos.y;
        randZ += emissionInfo->pos.z;

        prtPtr->m_pos.x = wldMat->pos.x + randX * wldMat->right.x + randY * wldMat->up.x + randZ * wldMat->at.x;
        prtPtr->m_pos.y = wldMat->pos.y + randX * wldMat->right.y + randY * wldMat->up.y + randZ * wldMat->at.y;
        prtPtr->m_pos.z = wldMat->pos.z + randX * wldMat->right.z + randY * wldMat->up.z + randZ * wldMat->at.z;

        if (velOverride)
        {
            prtPtr->m_vel = *velOverride;
        }
        else
        {
            float theta = (0.0f + (rand() % 10000) * 0.0001f) * 6.28318f;
            float phi =
                (0.0f + (rand() % 10000) * 0.0001f) *
                    (emissionInfo->angle.y * (3.14159f / 180.0f) - emissionInfo->angle.x * (3.14159f / 180.0f)) +
                emissionInfo->angle.x * (3.14159f / 180.0f);

            RwV3d vecLcl;
            RwV3d vecWld;

            float fSinPhi = CMaths::SinTabel(phi);

            vecLcl.x = fSinPhi * CMaths::CosTabel(theta);
            vecLcl.y = CMaths::CosTabel(phi);
            vecLcl.z = fSinPhi * CMaths::SinTabel(theta);

            RwV3d wldEmissionDir;
            RwV3d lclEmissionDir;

            if (emissionInfo->dir.x > 10.0f)
            {
                lclEmissionDir.x = prtPtr->m_pos.x;
                lclEmissionDir.y = prtPtr->m_pos.y;
                lclEmissionDir.z = prtPtr->m_pos.z;
            }
            else
            {
                lclEmissionDir.x = emissionInfo->dir.x;
                lclEmissionDir.y = emissionInfo->dir.y;
                lclEmissionDir.z = emissionInfo->dir.z;

                RwV3dNormalize(&lclEmissionDir, &lclEmissionDir);
            }

            RwV3dTransformVectors(&wldEmissionDir, &lclEmissionDir, 1, wldMat);

            RotateVecIntoVec(&vecWld, &vecLcl, &wldEmissionDir);

            float speed = emissionInfo->speed.x + FX_RAND_SIGNED() * emissionInfo->speed.y;
            prtPtr->m_vel.x = vecWld.x * speed;
            prtPtr->m_vel.y = vecWld.y * speed;
            prtPtr->m_vel.z = vecWld.z * speed;
        }

        prtPtr->m_vel.x += m_fxSysPtr->m_velAdd.x;
        prtPtr->m_vel.y += m_fxSysPtr->m_velAdd.y;
        prtPtr->m_vel.z += m_fxSysPtr->m_velAdd.z;

        ((FxEmitterBP_c *)m_bpPtr)->UpdateParticle(timeSince, prtPtr);

        m_bpPtr->m_particleList.AddItem(prtPtr);
    }

    return prtPtr;
}
