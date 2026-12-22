// New 3DS vehicle environment-map, specular, and panel-batch custom pipeline.
#include "Pipes/MBR/CustomCarEnvMapPipeline.h"
#include "Pipes/MBR/CustomPipelinesCommon.h"
#include "Maths/Vector.h"
#include "RwStuff/PipelinePlugin.h"
#include "plugin/matfx/effectPipes.h"
#include <math.h>
#include <string.h>
#include <stddef.h>
#include "Effects/fx.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Renderer/clouds.h"
#include "RwStuff/lights.h"
#include "RwStuff/VisibilityPlugins.h"

#include "renderer/glue/custompipes.h"
#include "command_parts_3ds.h"
#include "counters_3ds.h"
#include "vehicle_batch_3ds.h"
#include "vehicle_pipe_3ds.h"
#include "vfx_settings_3ds.h"

#define SPECMAPPIPEDATAPTRPTR(_material) \
    ((CustomSpecMapPipeMaterialData **)((uint8 *)(_material) + CCustomCarEnvMapPipeline::ms_specularMapPluginOffset))
#define SPECMAPPIPEDATAPTR(_material) (*SPECMAPPIPEDATAPTRPTR(_material))

int32 CCustomCarEnvMapPipeline::ms_envMapPluginOffset = -1;
int32 CCustomCarEnvMapPipeline::ms_envMapAtmPluginOffset = -1;
int32 CCustomCarEnvMapPipeline::ms_specularMapPluginOffset = -1;
float CCustomCarEnvMapPipeline::m_EnvMapLightingMult = 1.0f;
CustomSpecMapPipeMaterialDataPool *CCustomCarEnvMapPipeline::m_gSpecMapPipeMatDataPool;
CustomEnvMapPipeAtomicDataPool *CCustomCarEnvMapPipeline::m_gEnvMapPipeAtmDataPool;
CustomEnvMapPipeMaterialDataPool *CCustomCarEnvMapPipeline::m_gEnvMapPipeMatDataPool;
RxPipeline *CCustomCarEnvMapPipeline::ObjPipeline;
CustomEnvMapPipeMaterialData CCustomCarEnvMapPipeline::fakeEnvMapPipeMatData;

namespace {

// Directional specular light updated each frame by CClouds::RenderHorizon.
struct SpecularLightState
{
    RwV3d Direction;
    RwRGBAReal Diffuse;
    RwRGBAReal Ambient;
    RwRGBAReal Specular;
};

SpecularLightState specularLight;

// Precomputed sector widths and reciprocals indexed by raw CompressedFloat8 byte.
float s_envSectorSize[256];
float s_envInvSectorSize[256];
bool s_envSectorLutReady = false;

void InitEnvSectorLut()
{
    if (s_envSectorLutReady)
        return;

    for (int32 i = 0; i < 256; i++)
    {
        const CompressedFloat8 cf = (CompressedFloat8)(uint8)i;
        const float sector = DecompressTranslationFloat8(cf) * 50.0f;
        s_envSectorSize[i] = sector;
        s_envInvSectorSize[i] = (cf != 0) ? (1.0f / sector) : 0.0f;
    }
    s_envSectorLutReady = true;
}

const RwMatrix *GetAtomicEnvLtm(RpAtomic *pAtomic, const RwMatrix **ppCachedLtm)
{
    if (!*ppCachedLtm)
    {
        RpClump *currentClump = RpAtomicGetClump(pAtomic);
        if (currentClump)
            *ppCachedLtm = RwFrameGetLTM(RpClumpGetFrame(currentClump));
        else
            *ppCachedLtm = RwFrameGetLTM(RpAtomicGetFrame(pAtomic));
    }
    return *ppCachedLtm;
}

RwBool D3D9GetTransScaleVector(CustomEnvMapPipeMaterialData *pEnvMatData, const RwMatrix *atomicLtm, RwV2d *outVec)
{
    const uint8 idxX = (uint8)pEnvMatData->cfEnvTransSclX;
    const uint8 idxY = (uint8)pEnvMatData->cfEnvTransSclY;
    const float WIDTH_OF_SECTOR = s_envSectorSize[idxX];
    const float DEPTH_OF_SECTOR = s_envSectorSize[idxY];
    const float fInvWidth = s_envInvSectorSize[idxX];
    const float fInvDepth = s_envInvSectorSize[idxY];
    const RwV3d &MapPos = atomicLtm->pos;

    outVec->x = -((MapPos.x - WIDTH_OF_SECTOR * (int)(MapPos.x * fInvWidth)) * fInvWidth);
    outVec->y = -((MapPos.y - DEPTH_OF_SECTOR * (int)(MapPos.y * fInvDepth)) * fInvDepth);

    return TRUE;
}

bool CalculateEnvMapTransScale(const RwMatrix *atomicLtm, CustomEnvMapPipeMaterialData *pEnvMatData,
                               CustomEnvMapPipeAtomicData *pAtomicData, RwV2d *outVec)
{
    const uint8 idxX = (uint8)pEnvMatData->cfEnvTransSclX;
    const uint8 idxY = (uint8)pEnvMatData->cfEnvTransSclY;
    const float WIDTH_OF_SECTOR = s_envSectorSize[idxX];
    const float DEPTH_OF_SECTOR = s_envSectorSize[idxY];
    const float fInvWidth = s_envInvSectorSize[idxX];
    const float fInvDepth = s_envInvSectorSize[idxY];
    RwV3d MapPos = atomicLtm->pos;
    float fOffsetU = pAtomicData->fOffsetU;
    uint16 nFrame = (uint16)RWSRCGLOBAL(renderFrame);

    if (pEnvMatData->nCurrentRenderFrame != nFrame)
    {
        pEnvMatData->nCurrentRenderFrame = nFrame;

        int32 nSectorY = fInvDepth * MapPos.y;
        int32 nSectorX = fInvWidth * MapPos.x;

        // Each sector fraction counts up across odd sectors and down across even ones.
        float fU = (nSectorX & 1) ? CMaths::Abs((nSectorX * WIDTH_OF_SECTOR - MapPos.x) * fInvWidth)
                                  : 1.0f - CMaths::Abs((nSectorX * WIDTH_OF_SECTOR - MapPos.x) * fInvWidth);
        float fV = (nSectorY & 1) ? CMaths::Abs((nSectorY * DEPTH_OF_SECTOR - MapPos.y) * fInvDepth)
                                  : 1.0f - CMaths::Abs((nSectorY * DEPTH_OF_SECTOR - MapPos.y) * fInvDepth);
        float fDist = fV + fU;

        float fPrevX = pAtomicData->fPrevMapPosX;
        float fPrevY = pAtomicData->fPrevMapPosY;

        int32 nPrevSectorY = fInvDepth * fPrevY;
        int32 nPrevSectorX = fInvWidth * fPrevX;

        fU = (nPrevSectorX & 1) ? CMaths::Abs((nPrevSectorX * WIDTH_OF_SECTOR - fPrevX) * fInvWidth)
                                : 1.0f - CMaths::Abs((nPrevSectorX * WIDTH_OF_SECTOR - fPrevX) * fInvWidth);
        fV = (nPrevSectorY & 1) ? CMaths::Abs((nPrevSectorY * DEPTH_OF_SECTOR - fPrevY) * fInvDepth)
                                : 1.0f - CMaths::Abs((nPrevSectorY * DEPTH_OF_SECTOR - fPrevY) * fInvDepth);
        float fPrevDist = fV + fU;

        CVector vecMove(MapPos.x - fPrevX, MapPos.y - fPrevY, 0.0f);

        bool bBackwards = false;
        if (vecMove.MagnitudeSqr() > 0.0f)
        {
            CVector vecForward(atomicLtm->up);

            vecMove.Normalise();
            vecForward.Normalise();

            if (DotProduct(vecForward, vecMove) < 0.0f)
                bBackwards = true;
        }

        if (bBackwards)
        {
            fOffsetU -= CMaths::Abs(fPrevDist - fDist);
            if (fOffsetU < 0.0f)
                fOffsetU += 1.0f;
        }
        else
        {
            fOffsetU += CMaths::Abs(fPrevDist - fDist);
            if (fOffsetU >= 1.0f)
                fOffsetU -= 1.0f;
        }

        pAtomicData->fOffsetU = fOffsetU;
        pAtomicData->fPrevMapPosX = MapPos.x;
        pAtomicData->fPrevMapPosY = MapPos.y;
    }

    RwV3d vecAt = atomicLtm->at;
    float fV = vecAt.x + vecAt.y;

    fV = MIN(fV, 0.1f);
    fV = MAX(fV, 0.0f);

    if (vecAt.z < 0.0f)
        fV = 1.0f - fV;

    outVec->x = -fOffsetU;
    outVec->y = fV;

    return true;
}

// Identify unreplaced vehicle paint and light placeholder RGB markers.
bool IsVehicleMatColMarker(RwRGBA color)
{
    switch (*(RwUInt32 *)&color & 0xFFFFFF)
    {
    case 0x3CFF:
    case 0xAFFF:
    case 0xFF3C:
    case 0xFFB9:
    case 0xAF00FF:
    case 0xC8FF00:
    case 0xFF00FF:
    case 0xFFFF00:
        return true;
    default:
        return false;
    }
}

struct CustomCarRenderContext
{
    RpAtomic *atomic;
    bool bScorched;
    RwBool lighting;
    bool allowEnvMap1;
    bool allowEnvMap2;
    bool allowSpecMap;
    bool hidesZeroAlpha;
    float fLightingMult;
    float envMap2Blend;
    const RwMatrix *atomicLtm;
    bool env1TransValid;
    uint8 env1TransSclX;
    uint8 env1TransSclY;
    RwV2d env1TransScale;
    bool env2AtomicValid;
    CustomEnvMapPipeAtomicData *env2AtomicData;
    bool env2TransValid;
    uint16 env2RenderFrame;
    RwV2d env2TransScale;
    bool applySpec;
    RwV3d specToLight;
    RwRGBAReal specCol;
    float specColorDefault[3];
    float specColorGlass[3];
    bool passActive;
    bool env1ScaleValid;
    uint8 env1ScaleXByte;
    uint8 env1ScaleYByte;
    RwReal env1HalfScaleX;
    RwReal env1NegHalfScaleY;
    RwReal env1OffsetU;
    RwReal env1OffsetV;
    bool env1ShininessValid;
    uint8 env1ShininessByte;
    RwReal env1Coeff;
};

// Colour a lit vehicle material is drawn with, and whether it is treated as glass.
RwRGBA GetPaintColor(const CustomCarRenderContext &ctx, RwRGBA color, bool *isGlass)
{
    *isGlass = false;
    if (!ctx.lighting)
        return color;
    if (IsVehicleMatColMarker(color))
    {
        color.red = color.green = color.blue = 0;
    }
    else if (!ctx.bScorched && color.alpha > 0 && color.alpha < 255)
    {
        *isGlass = true;
        // Keep vehicle glass tinted cool sky-slate and cleanly translucent above exterior alpha ref 100.
        if (color.red < 58)
            color.red = 58;
        if (color.green < 78)
            color.green = 78;
        if (color.blue < 104)
            color.blue = 104;
        if (color.alpha < 112)
            color.alpha = 112;
        else if (color.alpha > 144)
            color.alpha = 144;
    }
    else if (!ctx.bScorched && color.alpha == 255)
    {
        // Lift near-black vehicle paints slightly so body panels hold shading detail.
        if (color.red < 22)
            color.red = 22;
        if (color.green < 22)
            color.green = 22;
        if (color.blue < 22)
            color.blue = 22;
    }
    return color;
}

void GetMeshLook(RwResEntry *repEntry, const CustomCarRenderContext &ctx, RwInt32 mesh, PortVehicleMeshLook *look)
{
    RpMaterial *pMaterial = PortPipeGetMeshMaterial(repEntry, mesh);
    const uint32 passMask = CARFX_GET_PASS_CFG(pMaterial);
    const RwRGBA color = GetPaintColor(ctx, pMaterial->color, &look->glass);
    memcpy(&look->color, &color, sizeof(look->color));
    look->texture = pMaterial->texture;
    look->surfaceAmbient = pMaterial->surfaceProps.ambient;
    look->surfaceDiffuse = pMaterial->surfaceProps.diffuse;
    look->vertexAlpha = PortPipeGetMeshVertexAlpha(repEntry, mesh) != FALSE;
    look->passMask = 0;
    look->envTexture = NULL;
    look->envScales = 0;
    look->envShininess = 0;
    look->envScrolled = false;
    look->specularity = 0.0f;
    if (ctx.allowEnvMap2 && (passMask & CARFX_ENVMAP2_PASS_BIT))
    {
        look->passMask |= CARFX_ENVMAP2_PASS_BIT;
        const CustomEnvMapPipeMaterialData *pEnvMatData = ENVMAPPIPEDATAPTR(pMaterial);
        look->envTexture = pEnvMatData->pEnvTexture;
        look->envScales = (uint32)(uint8)pEnvMatData->cfEnvTransSclX << 16 |
                          (uint32)(uint8)pEnvMatData->cfEnvTransSclY << 24;
        look->envScrolled = pEnvMatData->nCurrentRenderFrame == (uint16)RWSRCGLOBAL(renderFrame);
    }
    else if (ctx.allowEnvMap1 && (passMask & CARFX_ENVMAP1_PASS_BIT))
    {
        const CustomEnvMapPipeMaterialData *pEnvMatData = ENVMAPPIPEDATAPTR(pMaterial);
        look->passMask |= CARFX_ENVMAP1_PASS_BIT;
        look->envTexture = pEnvMatData->pEnvTexture;
        look->envScales = (uint32)(uint8)pEnvMatData->cfEnvScaleX | (uint32)(uint8)pEnvMatData->cfEnvScaleY << 8 |
                          (uint32)(uint8)pEnvMatData->cfEnvTransSclX << 16 |
                          (uint32)(uint8)pEnvMatData->cfEnvTransSclY << 24;
        look->envShininess = pEnvMatData->cfShininess;
    }
    const CustomSpecMapPipeMaterialData *pSpecMatData =
        ctx.applySpec && ctx.allowSpecMap && (passMask & CARFX_SPECMAP_PASS_BIT) ? SPECMAPPIPEDATAPTR(pMaterial) : NULL;
    if (pSpecMatData)
    {
        look->passMask |= CARFX_SPECMAP_PASS_BIT;
        look->specularity = pSpecMatData->fSpecularity;
    }
}

// Draws count neighbouring meshes that share the look of the first.
void RenderCustomCarMesh(RwResEntry *repEntry, CustomCarRenderContext &ctx, RwInt32 mesh, RwInt32 count,
                         RwUInt32 flags)
{
    RpMaterial *pMaterial = PortPipeGetMeshMaterial(repEntry, mesh);
    const uint32 passMask = CARFX_GET_PASS_CFG(pMaterial);
    const bool bEnvMap1 = ctx.allowEnvMap1 && ((passMask & CARFX_ENVMAP1_PASS_BIT) != 0);
    const bool bEnvMap2 = ctx.allowEnvMap2 && ((passMask & CARFX_ENVMAP2_PASS_BIT) != 0);
    const bool bSpecMap = ctx.allowSpecMap && ((passMask & CARFX_SPECMAP_PASS_BIT) != 0);

    const RwRGBA savedColor = pMaterial->color;
    bool isGlass;
    const RwRGBA paintColor = GetPaintColor(ctx, savedColor, &isGlass);

    if (ctx.applySpec || bEnvMap1 || bEnvMap2)
    {
        float specColor[3];
        const float *pSpecColor = NULL;
        RwReal fPower = 0.0f;
        if (ctx.applySpec)
        {
            CustomSpecMapPipeMaterialData *pSpecMatData = bSpecMap ? SPECMAPPIPEDATAPTR(pMaterial) : NULL;
            if (pSpecMatData)
            {
                float fSpecular = ctx.fLightingMult * pSpecMatData->fSpecularity * 2.0f;
                if (fSpecular > 1.0f)
                    fSpecular = 1.0f;
                fPower = pSpecMatData->fSpecularity * 42.0f;
                if (fPower < 18.0f)
                    fPower = 18.0f;
                else if (fPower > 48.0f)
                    fPower = 48.0f;
                specColor[0] = ctx.specCol.red * fSpecular;
                specColor[1] = ctx.specCol.green * fSpecular;
                specColor[2] = ctx.specCol.blue * fSpecular;
                pSpecColor = specColor;
            }
            else if (isGlass)
            {
                pSpecColor = ctx.specColorGlass;
                fPower = 22.0f;
            }
            else
            {
                pSpecColor = ctx.specColorDefault;
                fPower = 28.0f;
            }
        }

        RwTexture *envTex = NULL;
        RwBool envFromUV1 = FALSE;
        RwReal envU[4];
        RwReal envV[4];
        RwReal envW[4];
        RwReal envCoeff = 0.0f;
        RwReal envBlend = 0.0f;

        if (bEnvMap2)
        {
            CustomEnvMapPipeMaterialData *pEnvMatData = ENVMAPPIPEDATAPTR(pMaterial);
            RwV2d transScale = {0.0f, 0.0f};
            if (!ctx.env2AtomicValid)
            {
                ctx.env2AtomicData = CCustomCarEnvMapPipeline::AllocEnvMapPipeAtomicData(ctx.atomic);
                ctx.env2AtomicValid = true;
            }
            if (ctx.env2AtomicData)
            {
                const uint16 curFrame = (uint16)RWSRCGLOBAL(renderFrame);
                if (ctx.env2TransValid && ctx.env2RenderFrame == curFrame &&
                    pEnvMatData->nCurrentRenderFrame == curFrame)
                {
                    transScale = ctx.env2TransScale;
                }
                else
                {
                    CalculateEnvMapTransScale(GetAtomicEnvLtm(ctx.atomic, &ctx.atomicLtm), pEnvMatData,
                                              ctx.env2AtomicData, &transScale);
                    ctx.env2TransScale = transScale;
                    ctx.env2RenderFrame = curFrame;
                    ctx.env2TransValid = true;
                }
                // The other meshes of the run would find the atomic moved already and add nothing.
                for (RwInt32 i = 1; i < count; i++)
                    ENVMAPPIPEDATAPTR(PortPipeGetMeshMaterial(repEntry, mesh + i))->nCurrentRenderFrame = curFrame;
            }

            envTex = pEnvMatData->pEnvTexture;
            envFromUV1 = TRUE;
            envU[0] = 1.0f;
            envU[1] = 0.0f;
            envU[2] = transScale.x;
            envU[3] = 0.0f;
            envV[0] = 0.0f;
            envV[1] = 1.0f;
            envV[2] = transScale.y;
            envV[3] = 0.0f;
            envW[0] = 0.0f;
            envW[1] = 0.0f;
            envW[2] = 0.0f;
            envW[3] = 1.0f;
            envBlend = ctx.envMap2Blend;
        }
        else if (bEnvMap1)
        {
            CustomEnvMapPipeMaterialData *pEnvMatData = ENVMAPPIPEDATAPTR(pMaterial);
            const uint8 transX = (uint8)pEnvMatData->cfEnvTransSclX;
            const uint8 transY = (uint8)pEnvMatData->cfEnvTransSclY;
            if (!ctx.env1TransValid || ctx.env1TransSclX != transX || ctx.env1TransSclY != transY)
            {
                D3D9GetTransScaleVector(pEnvMatData, GetAtomicEnvLtm(ctx.atomic, &ctx.atomicLtm), &ctx.env1TransScale);
                ctx.env1TransSclX = transX;
                ctx.env1TransSclY = transY;
                ctx.env1OffsetU = 0.5f + ctx.env1TransScale.x;
                ctx.env1OffsetV = 0.5f + ctx.env1TransScale.y;
                ctx.env1TransValid = true;
            }
            const uint8 scaleXByte = (uint8)pEnvMatData->cfEnvScaleX;
            const uint8 scaleYByte = (uint8)pEnvMatData->cfEnvScaleY;
            if (!ctx.env1ScaleValid || ctx.env1ScaleXByte != scaleXByte || ctx.env1ScaleYByte != scaleYByte)
            {
                ctx.env1HalfScaleX = pEnvMatData->GetfEnvScaleX() * 0.5f;
                ctx.env1NegHalfScaleY = -(pEnvMatData->GetfEnvScaleY() * 0.5f);
                ctx.env1ScaleXByte = scaleXByte;
                ctx.env1ScaleYByte = scaleYByte;
                ctx.env1ScaleValid = true;
            }

            // Use linear sphere-map coords so grazing normals never divide by zero.
            envTex = pEnvMatData->pEnvTexture;
            envFromUV1 = FALSE;
            envU[0] = ctx.env1HalfScaleX;
            envU[1] = 0.0f;
            envU[2] = 0.0f;
            envU[3] = ctx.env1OffsetU;
            envV[0] = 0.0f;
            envV[1] = ctx.env1NegHalfScaleY;
            envV[2] = 0.0f;
            envV[3] = ctx.env1OffsetV;
            envW[0] = 0.0f;
            envW[1] = 0.0f;
            envW[2] = 0.0f;
            envW[3] = 1.0f;

            const uint8 shininessByte = pEnvMatData->cfShininess;
            if (!ctx.env1ShininessValid || ctx.env1ShininessByte != shininessByte)
            {
                int32 shininess = (int32)(pEnvMatData->GetfShininess() * ctx.fLightingMult * ENVMAP_SHININESS_SCALE);
                if (shininess > 255)
                    shininess = 255;
                ctx.env1Coeff = (RwUInt8)shininess * (1.0f / 255.0f);
                ctx.env1ShininessByte = shininessByte;
                ctx.env1ShininessValid = true;
            }
            envCoeff = ctx.env1Coeff;
        }

        PortVehiclePipeSetMeshPass(&ctx.passActive, envTex, envFromUV1, envU, envV, envW, envCoeff, envBlend,
                                   ctx.applySpec, &ctx.specToLight, pSpecColor, fPower);
    }
    else if (ctx.passActive)
    {
        PortVehiclePipeClearPass(&ctx.passActive);
    }

    pMaterial->color = paintColor;
    PortPipeDrawMeshRun(repEntry, mesh, count, flags);

    pMaterial->color = savedColor;
}

// Which meshes of an entry one pass over it draws, by material alpha.
enum CarMeshFilter
{
    CAR_MESHES_ALL,
    CAR_MESHES_OPAQUE,
    CAR_MESHES_BLENDED
};

bool IsCarMeshDrawn(RwResEntry *repEntry, const CustomCarRenderContext &ctx, RwInt32 mesh, bool batched,
                    CarMeshFilter filter)
{
    if (batched ? !PortVehiclePanelBatchBucketActive(repEntry, (int)mesh)
                : PortVehiclePanelBatchShouldSkipMesh(ctx.atomic, (int)mesh))
        return false;
    const RpMaterial *pMaterial = PortPipeGetMeshMaterial(repEntry, mesh);
    if (!pMaterial)
        return false;
    return filter == CAR_MESHES_ALL || (pMaterial->color.alpha == 255) == (filter == CAR_MESHES_OPAQUE);
}

void RenderCustomCarMeshes(RwResEntry *repEntry, CustomCarRenderContext &ctx, RwInt32 begin, RwInt32 end,
                           RwUInt32 flags, bool batched, CarMeshFilter filter)
{
    PortVehicleMeshLook looks[2];
    int current = 0;
    bool known = false;
    RwInt32 mesh = begin;
    while (mesh < end)
    {
        PortVehicleMeshLook &look = looks[current];
        if (!known)
        {
            if (!IsCarMeshDrawn(repEntry, ctx, mesh, batched, filter))
            {
                mesh++;
                continue;
            }
            GetMeshLook(repEntry, ctx, mesh, &look);
        }
        known = false;
        // Still rotors keep alpha 0. Scrolling maps advance when drawn, so those stay.
        if (ctx.hidesZeroAlpha && PortVehicleBatchColorAlpha(look.color) == 0 &&
            !(look.passMask & CARFX_ENVMAP2_PASS_BIT))
        {
            PortCountersVehicleSaved(PORT_VEHICLE_SAVED_HIDDEN);
            mesh++;
            continue;
        }
        RwInt32 count = 1;
        while (mesh + count < end && IsCarMeshDrawn(repEntry, ctx, mesh + count, batched, filter))
        {
            GetMeshLook(repEntry, ctx, mesh + count, &looks[current ^ 1]);
            known = !PortVehicleMeshLookEqual(look, looks[current ^ 1]);
            if (known)
                break;
            count++;
        }
        RenderCustomCarMesh(repEntry, ctx, mesh, count, flags);
        mesh += count;
        // The mesh that ended the run starts the next one.
        if (known)
            current ^= 1;
    }
}

RwTexture *GetFXMatEnvTexture(RpMaterial *pMaterial)
{
    if (!pMaterial)
        return NULL;

    rpMatFXMaterialData *pMaterialData = *MATFXMATERIALGETDATA(pMaterial);
    return pMaterialData->data[rpSECONDPASS].data.envMap.texture;
}

}  // namespace

CCustomCarEnvMapPipeline::CCustomCarEnvMapPipeline()
{
}

CCustomCarEnvMapPipeline::~CCustomCarEnvMapPipeline()
{
}

RpMaterial *CCustomCarEnvMapPipeline::CustomPipeMaterialSetup(RpMaterial *pMaterial, void *__unused__)
{
    CARFX_SET_PASS_CFG(pMaterial, 0);

    const RpMatFXMaterialFlags effects = RpMatFXMaterialGetEffects(pMaterial);
    if (effects == rpMATFXEFFECTENVMAP)
        SetFxEnvTexture(pMaterial, NULL);

    uint32 passMask = 0;

    if (GetFxEnvShininess(pMaterial) != 0.0f)
    {
        RwTexture *pEnvMapTex = GetFxEnvTexture(pMaterial);
        if (pEnvMapTex)
        {
            if (IsTextureUsingEnvMap2FX(GetFxEnvTexture(pMaterial)))
                passMask = CARFX_ENVMAP2_PASS_BIT;
            else
                passMask = CARFX_ENVMAP1_PASS_BIT;
        }
    }

    if (GetFxSpecSpecularity(pMaterial) != 0.0f && GetFxSpecTexture(pMaterial))
        passMask |= CARFX_SPECMAP_PASS_BIT;

    uint32 matPassMask = CARFX_GET_PASS_CFG(pMaterial);
    matPassMask &= ~CARFX_PASS_BITS;
    matPassMask |= passMask;
    CARFX_SET_PASS_CFG(pMaterial, matPassMask);

    RwTexture *pTex = RpMaterialGetTexture(pMaterial);
    const char *pTexName = pTex ? RwTextureGetName(pTex) : NULL;
    RwRGBA matCol = *RpMaterialGetColor(pMaterial);
    const uint32 rgb = ((uint32)matCol.red) | ((uint32)matCol.green << 8) | ((uint32)matCol.blue << 16);
    uint8 paintRole = PORT_VEH_PAINT_NONE;
    if (rgb == VEHICLE_MATCOL_PRIMARY)
        paintRole = PORT_VEH_PAINT_PRIMARY;
    else if (rgb == VEHICLE_MATCOL_SECONDARY)
        paintRole = PORT_VEH_PAINT_SECONDARY;
    else if (rgb == VEHICLE_MATCOL_TERTIARY)
        paintRole = PORT_VEH_PAINT_TERTIARY;
    else if (rgb == VEHICLE_MATCOL_QUATERNARY)
        paintRole = PORT_VEH_PAINT_QUATERNARY;
    else if (pTex)
    {
        RwTexture *pLightsTex = vehicleTxd ? RwTexDictionaryFindNamedTexture(vehicleTxd, "vehiclelights128") : NULL;
        if ((pLightsTex && pTex == pLightsTex) || (pTexName && _stricmp(pTexName, "vehiclelights128") == 0))
        {
            if (rgb == VEHICLE_MATCOL_LIGHT_FRONT_LEFT)
                paintRole = PORT_VEH_LIGHT_FRONT_LEFT;
            else if (rgb == VEHICLE_MATCOL_LIGHT_FRONT_RIGHT)
                paintRole = PORT_VEH_LIGHT_FRONT_RIGHT;
            else if (rgb == VEHICLE_MATCOL_LIGHT_REAR_LEFT)
                paintRole = PORT_VEH_LIGHT_REAR_LEFT;
            else if (rgb == VEHICLE_MATCOL_LIGHT_REAR_RIGHT)
                paintRole = PORT_VEH_LIGHT_REAR_RIGHT;
        }
    }

    uint8 texRole = PORT_VEH_TEX_REGULAR;
    if (pTexName)
    {
        if (pTexName[0] == '#')
            texRole = PORT_VEH_TEX_REMAP;
        else if (strcmp(pTexName, "vehiclegrunge256") == 0)
            texRole = PORT_VEH_TEX_DIRT;
        else if (_stricmp("carplate", pTexName) == 0)
            texRole = PORT_VEH_TEX_PLATE;
        else if (_stricmp("carpback", pTexName) == 0)
            texRole = PORT_VEH_TEX_PLATEBACK;
    }

    uint32 baseColorRGBA = 0;
    memcpy(&baseColorRGBA, &matCol, sizeof(baseColorRGBA));
    PortVehiclePanelBatchRegisterMaterial(pMaterial, paintRole, texRole, (uint8)passMask, baseColorRGBA,
                                          pMaterial->surfaceProps.ambient, pMaterial->surfaceProps.diffuse, pTex);

    return pMaterial;
}

RpAtomic *CCustomCarEnvMapPipeline::CustomPipeAtomicSetup(RpAtomic *pAtomic)
{
    RpGeometry *pGeometry = RpAtomicGetGeometry(pAtomic);

    RpGeometryForAllMaterials(pGeometry, CustomPipeMaterialSetup, NULL);
    pAtomic->pipeline = ObjPipeline;
    SetPipelineID(pAtomic, CUSTOM_CAR_ENVMAP_PIPE_ID);

    return pAtomic;
}

void CCustomCarEnvMapPipeline::CustomPipeRenderCB(RwResEntry *repEntry, void *object, RwUInt8 type, RwUInt32 flags)
{
    CustomCarRenderContext ctx;
    ctx.atomic = (RpAtomic *)object;
    const RwUInt32 geometryFlags = RpGeometryGetFlags(RpAtomicGetGeometry(ctx.atomic));
    const int32 atomicId = CVisibilityPlugins::GetAtomicId(ctx.atomic);
    const bool bNoExtraPasses =
        (atomicId & (VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES_LOD | VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)) != 0;
    // Skip specular passes on blown-up vehicles whose directional light is disabled.
    ctx.bScorched = (atomicId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES) && !(RpLightGetFlags(pDirect) & rpLIGHTLIGHTATOMICS);
    ctx.lighting = PortPipeLightingEnabled();
    ctx.fLightingMult = m_EnvMapLightingMult * 1.85f;
    const bool stereoActive = PortRenderStereoActive();
    const bool matfxEnvOn = PortVfxGetMatFxEnv() && !stereoActive;
    ctx.allowEnvMap1 = !bNoExtraPasses && matfxEnvOn;
    ctx.allowEnvMap2 = ctx.allowEnvMap1 && ((geometryFlags & rpGEOMETRYTEXTURED2) != 0);
    ctx.allowSpecMap = !stereoActive && !ctx.bScorched && (!bNoExtraPasses || g_fx.GetFxQuality() >= FX_QUALITY_HIGH);
    ctx.hidesZeroAlpha = PortRenderHidesZeroAlpha() && (flags & rpGEOMETRYMODULATEMATERIALCOLOR) != 0 &&
                         (ctx.lighting || (flags & rpGEOMETRYPRELIT) != 0);
    int32 env2Shininess = (int32)(ctx.fLightingMult * 24.0f);
    if (env2Shininess > 255)
        env2Shininess = 255;
    ctx.envMap2Blend = (RwUInt8)env2Shininess * (1.0f / 255.0f);
    ctx.atomicLtm = NULL;
    ctx.env1TransValid = false;
    ctx.env2AtomicValid = false;
    ctx.env2AtomicData = NULL;
    ctx.env2TransValid = false;
    ctx.passActive = false;
    ctx.env1ScaleValid = false;
    ctx.env1ShininessValid = false;
    ctx.applySpec = ctx.lighting && !ctx.bScorched && !stereoActive;
    if (ctx.applySpec)
    {
        RwV3d specDir = specularLight.Direction;
        if (specDir.x == 0.0f && specDir.y == 0.0f && specDir.z == 0.0f)
        {
            specDir.x = 0.5f;
            specDir.y = 0.5f;
            specDir.z = -0.70710678f;
        }
        ctx.specToLight.x = -specDir.x;
        ctx.specToLight.y = -specDir.y;
        ctx.specToLight.z = -specDir.z;

        ctx.specCol = specularLight.Specular;
        if (ctx.specCol.red <= 0.0f && ctx.specCol.green <= 0.0f && ctx.specCol.blue <= 0.0f)
        {
            ctx.specCol.red = 0.65f;
            ctx.specCol.green = 0.65f;
            ctx.specCol.blue = 0.65f;
            ctx.specCol.alpha = 1.0f;
        }
        ctx.specColorDefault[0] = ctx.specCol.red * 0.25f;
        ctx.specColorDefault[1] = ctx.specCol.green * 0.25f;
        ctx.specColorDefault[2] = ctx.specCol.blue * 0.25f;
        ctx.specColorGlass[0] = ctx.specCol.red * 0.45f;
        ctx.specColorGlass[1] = ctx.specCol.green * 0.45f;
        ctx.specColorGlass[2] = ctx.specCol.blue * 0.45f;
    }

    RwResEntry *batchEntry = PortVehiclePanelBatchGetRenderEntry(ctx.atomic);
    const bool batchAlphaOnly = batchEntry && PortVehiclePanelBatchIsAlphaOnly();
    int opaqueBegin = 0;
    int opaqueEnd = 0;
    int alphaBegin = 0;
    int alphaEnd = 0;
    if (batchEntry)
    {
        PortVehiclePanelBatchGetMeshRanges(ctx.atomic, &opaqueBegin, &opaqueEnd, &alphaBegin, &alphaEnd);
        RenderCustomCarMeshes(batchEntry, ctx, opaqueBegin, opaqueEnd, flags, true, CAR_MESHES_ALL);
    }

    const bool drawRepEntry = !batchAlphaOnly && (!batchEntry || PortVehiclePanelBatchHasUnmergedMeshes(ctx.atomic));
    const bool splitRepAlpha = drawRepEntry && alphaEnd > alphaBegin;
    const RwInt32 numMeshes = PortPipeGetNumMeshes(repEntry);
    if (drawRepEntry)
        RenderCustomCarMeshes(repEntry, ctx, 0, numMeshes, flags, false,
                              splitRepAlpha ? CAR_MESHES_OPAQUE : CAR_MESHES_ALL);
    if (batchEntry && alphaEnd > alphaBegin)
        RenderCustomCarMeshes(batchEntry, ctx, alphaBegin, alphaEnd, flags, true, CAR_MESHES_ALL);
    if (splitRepAlpha)
        RenderCustomCarMeshes(repEntry, ctx, 0, numMeshes, flags, false, CAR_MESHES_BLENDED);

    if (ctx.passActive)
        PortVehiclePipeClearPass(&ctx.passActive);
}

RxPipeline *CCustomCarEnvMapPipeline::CreateCustomD3D9ObjPipe()
{
    return PortPipeCreateAtomicPipe(CUSTOM_CAR_ENVMAP_PIPE_ID, CustomPipeRenderCB, TRUE);
}

RwBool CCustomCarEnvMapPipeline::CreatePipe()
{
    ObjPipeline = CreateCustomD3D9ObjPipe();
    if (!ObjPipeline)
        return FALSE;

    memset(&specularLight, 0, sizeof(specularLight));
    InitEnvSectorLut();

    m_gEnvMapPipeMatDataPool =
        new CustomEnvMapPipeMaterialDataPool(NUM_ENVMAP_PIPE_MATERIAL_DATA, "CustomEnvMapPipeMatDataPool");
    m_gEnvMapPipeAtmDataPool =
        new CustomEnvMapPipeAtomicDataPool(NUM_ENVMAP_PIPE_ATOMIC_DATA, "CustomEnvMapPipeAtmDataPool");
    m_gSpecMapPipeMatDataPool =
        new CustomSpecMapPipeMaterialDataPool(NUM_SPECMAP_PIPE_MATERIAL_DATA, "CustomSpecMapPipeMaterialDataPool");
    PortVehiclePanelBatchInitMaterialRegistry();

    return TRUE;
}

void CCustomCarEnvMapPipeline::DestroyPipe()
{
    PortVehiclePanelBatchClearMaterialRegistry();
    delete m_gEnvMapPipeMatDataPool;
    m_gEnvMapPipeMatDataPool = NULL;

    delete m_gEnvMapPipeAtmDataPool;
    m_gEnvMapPipeAtmDataPool = NULL;

    delete m_gSpecMapPipeMatDataPool;
    m_gSpecMapPipeMatDataPool = NULL;

    if (ObjPipeline)
    {
        RxPipelineDestroy(ObjPipeline);
        ObjPipeline = NULL;
    }
}

// Update the car pipeline's directional specular light from the world's direct light.
void CClouds::RenderHorizon()
{
    memset(&specularLight, 0, sizeof(specularLight));

    RwMatrix *pMatrix = RwFrameGetMatrix(RpLightGetFrame(pDirect));
    CVector dir = pMatrix->at;
    dir.Normalise();
    specularLight.Direction.x = dir.x;
    specularLight.Direction.y = dir.y;
    specularLight.Direction.z = dir.z;

    specularLight.Diffuse.red = 0.0f;
    specularLight.Diffuse.green = 0.0f;
    specularLight.Diffuse.blue = 0.0f;
    specularLight.Diffuse.alpha = 1.0f;
    specularLight.Ambient.red = 0.0f;
    specularLight.Ambient.green = 0.0f;
    specularLight.Ambient.blue = 0.0f;
    specularLight.Ambient.alpha = 1.0f;
    specularLight.Specular.red = 0.65f;
    specularLight.Specular.green = 0.65f;
    specularLight.Specular.blue = 0.65f;
    specularLight.Specular.alpha = 1.0f;
}

void CCustomCarEnvMapPipeline::SetFxEnvTexture(RpMaterial *pMaterial, RwTexture *fxTexture)
{
    CustomEnvMapPipeMaterialData *pData = DuplicateCustomEnvMapPipeMaterialData(ENVMAPPIPEDATAPTRPTR(pMaterial));
    if (!pData)
        return;

    if (!fxTexture)
    {
        pData->pEnvTexture = GetFXMatEnvTexture(pMaterial);

        if (pData->pEnvTexture == NULL || pData->GetfShininess() == 0.0f)
        {
            m_gEnvMapPipeMatDataPool->Delete(pData);
            CustomEnvMapPipeMaterialData **ppData = ENVMAPPIPEDATAPTRPTR(pMaterial);
            *ppData = &fakeEnvMapPipeMatData;
            pData = *ppData;
        }
    }
    else
    {
        pData->pEnvTexture = fxTexture;
    }

    RwTexture *pTexture = pData->pEnvTexture;
    if (pTexture)
    {
        RwTextureSetAddressing(pTexture, rwTEXTUREADDRESSWRAP);
        RwTextureSetFilterMode(pTexture, rwFILTERLINEAR);
    }
}

RwTexture *CCustomCarEnvMapPipeline::GetFxEnvTexture(RpMaterial *pMaterial)
{
    CustomEnvMapPipeMaterialData *pData = ENVMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return NULL;

    return pData->pEnvTexture;
}

void CCustomCarEnvMapPipeline::SetFxEnvScale(RpMaterial *pMaterial, float envScaleX, float envScaleY)
{
    CustomEnvMapPipeMaterialData *pData = DuplicateCustomEnvMapPipeMaterialData(ENVMAPPIPEDATAPTRPTR(pMaterial));
    if (!pData)
        return;

    pData->SetfEnvScaleX(envScaleX);
    pData->SetfEnvScaleY(envScaleY);
}

float CCustomCarEnvMapPipeline::GetFxEnvScaleX(RpMaterial *pMaterial)
{
    CustomEnvMapPipeMaterialData *pData = ENVMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return 0.0f;

    return pData->GetfEnvScaleX();
}

float CCustomCarEnvMapPipeline::GetFxEnvScaleY(RpMaterial *pMaterial)
{
    CustomEnvMapPipeMaterialData *pData = ENVMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return 0.0f;

    return pData->GetfEnvScaleY();
}

void CCustomCarEnvMapPipeline::SetFxEnvTransScl(RpMaterial *pMaterial, float envTransX, float envTransY)
{
    CustomEnvMapPipeMaterialData *pData = DuplicateCustomEnvMapPipeMaterialData(ENVMAPPIPEDATAPTRPTR(pMaterial));
    if (!pData)
        return;

    pData->SetfEnvTransSclX(envTransX);
    pData->SetfEnvTransSclY(envTransY);
}

float CCustomCarEnvMapPipeline::GetFxEnvTransSclX(RpMaterial *pMaterial)
{
    CustomEnvMapPipeMaterialData *pData = ENVMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return 0.0f;

    return pData->GetfEnvTransSclX();
}

float CCustomCarEnvMapPipeline::GetFxEnvTransSclY(RpMaterial *pMaterial)
{
    CustomEnvMapPipeMaterialData *pData = ENVMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return 0.0f;

    return pData->GetfEnvTransSclY();
}

void CCustomCarEnvMapPipeline::SetFxEnvShininess(RpMaterial *pMaterial, float envShininess)
{
    CustomEnvMapPipeMaterialData *pData = DuplicateCustomEnvMapPipeMaterialData(ENVMAPPIPEDATAPTRPTR(pMaterial));
    if (pData)
        pData->SetfShininess(envShininess);
}

// Allocate a private pooled material record before mutating shared default settings.
CustomEnvMapPipeMaterialData *
CCustomCarEnvMapPipeline::DuplicateCustomEnvMapPipeMaterialData(CustomEnvMapPipeMaterialData **ppData)
{
    CustomEnvMapPipeMaterialData *pData = *ppData;

    if (pData == &fakeEnvMapPipeMatData)
    {
        *ppData = m_gEnvMapPipeMatDataPool->New();
        if (!*ppData)
            return NULL;
        pData = *ppData;
        *pData = fakeEnvMapPipeMatData;
    }

    return pData;
}

float CCustomCarEnvMapPipeline::GetFxEnvShininess(RpMaterial *pMaterial)
{
    CustomEnvMapPipeMaterialData *pData = ENVMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return 0.0f;

    return pData->GetfShininess();
}

void CCustomCarEnvMapPipeline::SetFxSpecTexture(RpMaterial *pMaterial, RwTexture *customTexture)
{
    CustomSpecMapPipeMaterialData *pData = SPECMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return;

    if (customTexture)
    {
        if (pData->pSpecularTexture)
        {
            RwTextureDestroy(pData->pSpecularTexture);
            pData->pSpecularTexture = NULL;
        }

        pData->pSpecularTexture = customTexture;
        RwTextureAddRef(customTexture);
    }

    RwTexture *pSpecTexture = pData->pSpecularTexture;
    if (pSpecTexture)
    {
        RwTextureSetAddressing(pSpecTexture, rwTEXTUREADDRESSWRAP);
        RwTextureSetFilterMode(pSpecTexture, rwFILTERLINEAR);
    }
}

RwTexture *CCustomCarEnvMapPipeline::GetFxSpecTexture(RpMaterial *pMaterial)
{
    CustomSpecMapPipeMaterialData *pData = SPECMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return NULL;

    return pData->pSpecularTexture;
}

void CCustomCarEnvMapPipeline::SetFxSpecSpecularity(RpMaterial *pMaterial, float specularity)
{
    CustomSpecMapPipeMaterialData *pData = SPECMAPPIPEDATAPTR(pMaterial);
    if (pData)
        pData->fSpecularity = specularity;
}

float CCustomCarEnvMapPipeline::GetFxSpecSpecularity(RpMaterial *pMaterial)
{
    CustomSpecMapPipeMaterialData *pData = SPECMAPPIPEDATAPTR(pMaterial);
    if (!pData)
        return 0.0f;

    return pData->fSpecularity;
}

RwBool CCustomCarEnvMapPipeline::RegisterPlugin()
{
    ms_envMapPluginOffset =
        RpMaterialRegisterPlugin(sizeof(CustomEnvMapPipeMaterialData *), rwID_CUSTOMENVMAPMATPLUGIN,
                                 pluginEnvMatConstructorCB, pluginEnvMatDestructorCB, pluginEnvMatCopyConstructorCB);
    if (ms_envMapPluginOffset < 0)
        return FALSE;

    if (RpMaterialRegisterPluginStream(rwID_CUSTOMENVMAPMATPLUGIN, pluginEnvMatStreamReadCB, pluginEnvMatStreamWriteCB,
                                       pluginEnvMatStreamGetSizeCB) < 0)
    {
        ms_envMapPluginOffset = -1;
        return FALSE;
    }

    SetCustomEnvMapPipeMaterialDataDefaults(&fakeEnvMapPipeMatData);

    ms_envMapAtmPluginOffset =
        RpAtomicRegisterPlugin(sizeof(CustomEnvMapPipeAtomicData *), rwID_CUSTOMENVMAPATMPLUGIN,
                               pluginEnvAtmConstructorCB, pluginEnvAtmDestructorCB, pluginEnvAtmCopyConstructorCB);
    if (ms_envMapAtmPluginOffset < 0)
        return FALSE;

    ms_specularMapPluginOffset =
        RpMaterialRegisterPlugin(sizeof(CustomSpecMapPipeMaterialData *), rwID_CUSTOMSPECMAPMATPLUGIN,
                                 pluginSpecMatConstructorCB, pluginSpecMatDestructorCB, pluginSpecMatCopyConstructorCB);
    if (ms_specularMapPluginOffset < 0)
        return FALSE;

    if (RpMaterialRegisterPluginStream(rwID_CUSTOMSPECMAPMATPLUGIN, pluginSpecMatStreamReadCB, pluginSpecMatStreamWriteCB,
                                       pluginSpecMatStreamGetSizeCB) < 0)
    {
        ms_specularMapPluginOffset = -1;
        return FALSE;
    }

    return TRUE;
}

void CCustomCarEnvMapPipeline::SetCustomEnvMapPipeMaterialDataDefaults(CustomEnvMapPipeMaterialData *pData)
{
    pData->SetfEnvScaleX(1.0f);
    pData->SetfEnvScaleY(1.0f);
    pData->SetfEnvTransSclX(1.0f);
    pData->SetfEnvTransSclY(1.0f);
    pData->SetfShininess(1.0f);
    pData->pEnvTexture = NULL;
    pData->nCurrentRenderFrame = 0;
}

void *CCustomCarEnvMapPipeline::pluginEnvMatConstructorCB(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    CustomEnvMapPipeMaterialData **ppData = (CustomEnvMapPipeMaterialData **)((uint8 *)object + offsetInObject);
    *ppData = &fakeEnvMapPipeMatData;
    return object;
}

void *CCustomCarEnvMapPipeline::pluginEnvMatDestructorCB(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    PortVehiclePanelBatchUnregisterMaterial((RpMaterial *)object);
    CustomEnvMapPipeMaterialData **ppData = (CustomEnvMapPipeMaterialData **)((uint8 *)object + offsetInObject);
    CustomEnvMapPipeMaterialData *pData = *ppData;

    if (pData != &fakeEnvMapPipeMatData && pData)
    {
        m_gEnvMapPipeMatDataPool->Delete(pData);
        *ppData = NULL;
        return object;
    }

    return object;
}

void *CCustomCarEnvMapPipeline::pluginEnvMatCopyConstructorCB(void *dstObject, const void *srcObject,
                                                              RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    CustomEnvMapPipeMaterialData **ppSrcData = (CustomEnvMapPipeMaterialData **)((uint8 *)srcObject + offsetInObject);
    CustomEnvMapPipeMaterialData **ppDstData = (CustomEnvMapPipeMaterialData **)((uint8 *)dstObject + offsetInObject);

    CustomEnvMapPipeMaterialData *pSrcData = *ppSrcData;
    CustomEnvMapPipeMaterialData *pDstData = *ppDstData;

    if (!pSrcData)
        return dstObject;

    if (!pDstData)
    {
        CustomEnvMapPipeMaterialData *pNew = m_gEnvMapPipeMatDataPool->New();
        *ppDstData = pNew;
        if (!pNew)
        {
            *ppDstData = &fakeEnvMapPipeMatData;
            return dstObject;
        }
        pDstData = pNew;
    }

    // Preserve original game copy length matching the registered pointer slot size.
    memcpy(pDstData, pSrcData, sizeInObject);
    return dstObject;
}

void CopyCustomEnvMapPipeMaterialDataDiskToMem(CustomEnvMapPipeMaterialDiskData *pDiskData,
                                               CustomEnvMapPipeMaterialData *pMemData)
{
    pMemData->SetfEnvScaleX(pDiskData->fEnvScaleX);
    pMemData->SetfEnvScaleY(pDiskData->fEnvScaleY);
    pMemData->SetfEnvTransSclX(pDiskData->fEnvTransSclX);
    pMemData->SetfEnvTransSclY(pDiskData->fEnvTransSclY);
    pMemData->SetfShininess(pDiskData->fShininess);
    pMemData->pEnvTexture = pDiskData->pEnvTexture;
    pMemData->nCurrentRenderFrame = 0;
}

void CopyCustomEnvMapPipeMaterialDataMemToDisk(CustomEnvMapPipeMaterialData *pMemData,
                                               CustomEnvMapPipeMaterialDiskData *pDiskData)
{
    pDiskData->fEnvScaleX = pMemData->GetfEnvScaleX();
    pDiskData->fEnvScaleY = pMemData->GetfEnvScaleY();
    pDiskData->fEnvTransSclX = pMemData->GetfEnvTransSclX();
    pDiskData->fEnvTransSclY = pMemData->GetfEnvTransSclY();
    pDiskData->fShininess = pMemData->GetfShininess();
    pDiskData->pEnvTexture = pMemData->pEnvTexture;
}

#define ENVMAP_DISK_DATA_SIZE sizeof(CustomEnvMapPipeMaterialDiskData)
static_assert(sizeof(CustomEnvMapPipeMaterialDiskData) == 24, "PC disk data layout");

RwStream *CCustomCarEnvMapPipeline::pluginEnvMatStreamReadCB(RwStream *stream, RwInt32 binaryLength, void *object,
                                                             RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    CustomEnvMapPipeMaterialDiskData tempDiskData;
    RwStreamRead(stream, &tempDiskData, binaryLength);

    CustomEnvMapPipeMaterialData **ppData = (CustomEnvMapPipeMaterialData **)((uint8 *)object + offsetInObject);

    CustomEnvMapPipeMaterialData tempData;
    CopyCustomEnvMapPipeMaterialDataDiskToMem(&tempDiskData, &tempData);

    if (IsCustomEnvMapPipeMaterialDataDefault(&tempData))
    {
        *ppData = &fakeEnvMapPipeMatData;
    }
    else
    {
        CustomEnvMapPipeMaterialData *pData = m_gEnvMapPipeMatDataPool->New();
        *ppData = pData;
        if (pData == NULL)
        {
            *ppData = &fakeEnvMapPipeMatData;
            return stream;
        }
        *pData = tempData;
    }

    return stream;
}

RwStream *CCustomCarEnvMapPipeline::pluginEnvMatStreamWriteCB(RwStream *stream, RwInt32 binaryLength,
                                                              const void *object, RwInt32 offsetInObject,
                                                              RwInt32 sizeInObject)
{
    CustomEnvMapPipeMaterialData **ppData = (CustomEnvMapPipeMaterialData **)((uint8 *)object + offsetInObject);
    CustomEnvMapPipeMaterialData *pData = *ppData;
    CustomEnvMapPipeMaterialDiskData diskData;

    CopyCustomEnvMapPipeMaterialDataMemToDisk(pData, &diskData);
    RwStreamWrite(stream, &diskData, binaryLength);
    return stream;
}

RwInt32 CCustomCarEnvMapPipeline::pluginEnvMatStreamGetSizeCB(const void *object, RwInt32 offsetInObject,
                                                              RwInt32 sizeInObject)
{
    if (!object)
        return 0;

    return ENVMAP_DISK_DATA_SIZE;
}

void CCustomCarEnvMapPipeline::SetCustomEnvMapPipeAtomicDataDefaults(CustomEnvMapPipeAtomicData *pData)
{
    pData->fOffsetU = 0.0f;
    pData->fPrevMapPosY = 0.0f;
    pData->fPrevMapPosX = 0.0f;
}

CustomEnvMapPipeAtomicData *CCustomCarEnvMapPipeline::AllocEnvMapPipeAtomicData(RpAtomic *pAtomic)
{
    CustomEnvMapPipeAtomicData **ppData = (CustomEnvMapPipeAtomicData **)((uint8 *)pAtomic + ms_envMapAtmPluginOffset);
    CustomEnvMapPipeAtomicData *pData = *ppData;

    if (pData == NULL)
    {
        *ppData = m_gEnvMapPipeAtmDataPool->New();
        if (*ppData == NULL)
            return NULL;
        pData = *ppData;
        SetCustomEnvMapPipeAtomicDataDefaults(pData);
    }

    return pData;
}

void *CCustomCarEnvMapPipeline::pluginEnvAtmConstructorCB(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    CustomEnvMapPipeAtomicData **ppData = (CustomEnvMapPipeAtomicData **)((uint8 *)object + offsetInObject);
    *ppData = NULL;
    return object;
}

void *CCustomCarEnvMapPipeline::pluginEnvAtmDestructorCB(void *object, RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    CustomEnvMapPipeAtomicData **ppData = (CustomEnvMapPipeAtomicData **)((uint8 *)object + offsetInObject);
    CustomEnvMapPipeAtomicData *pData = *ppData;

    if (pData)
    {
        m_gEnvMapPipeAtmDataPool->Delete(pData);
        *ppData = NULL;
    }

    return object;
}

void *CCustomCarEnvMapPipeline::pluginEnvAtmCopyConstructorCB(void *dstObject, const void *srcObject,
                                                              RwInt32 offsetInObject, RwInt32 sizeInObject)
{
    CustomEnvMapPipeAtomicData **ppSrcData = (CustomEnvMapPipeAtomicData **)((uint8 *)srcObject + offsetInObject);
    CustomEnvMapPipeAtomicData **ppDstData = (CustomEnvMapPipeAtomicData **)((uint8 *)dstObject + offsetInObject);

    CustomEnvMapPipeAtomicData *pSrcData = *ppSrcData;
    CustomEnvMapPipeAtomicData *pDstData = *ppDstData;

    if (!pSrcData)
        return dstObject;

    if (!pDstData)
    {
        CustomEnvMapPipeAtomicData *pNew = m_gEnvMapPipeAtmDataPool->New();
        *ppDstData = pNew;
        if (!pNew)
            return dstObject;
        pDstData = pNew;
    }

    // Preserve original game copy length matching the registered pointer slot size.
    memcpy(pDstData, pSrcData, sizeInObject);
    return dstObject;
}

void *CCustomCarEnvMapPipeline::pluginSpecMatConstructorCB(void *object, int offsetInObject, int sizeInObject)
{
    CustomSpecMapPipeMaterialData **ppExtData = SPECMAPPIPEDATAPTRPTR(object);
    *ppExtData = NULL;
    return object;
}

void *CCustomCarEnvMapPipeline::pluginSpecMatDestructorCB(void *object, int offsetInObject, int sizeInObject)
{
    CustomSpecMapPipeMaterialData **ppExtData = SPECMAPPIPEDATAPTRPTR(object);
    CustomSpecMapPipeMaterialData *pExtData = *ppExtData;

    if (pExtData)
    {
        if (pExtData->pSpecularTexture)
        {
            RwTextureDestroy(pExtData->pSpecularTexture);
            pExtData->pSpecularTexture = NULL;
        }

        m_gSpecMapPipeMatDataPool->Delete(pExtData);
        *ppExtData = NULL;
    }

    return object;
}

void *CCustomCarEnvMapPipeline::pluginSpecMatCopyConstructorCB(void *dstObject, const void *srcObject,
                                                               int offsetInObject, int sizeInObject)
{
    CustomSpecMapPipeMaterialData *pSrcData = SPECMAPPIPEDATAPTR(srcObject);
    CustomSpecMapPipeMaterialData **ppDstData = SPECMAPPIPEDATAPTRPTR(dstObject);
    CustomSpecMapPipeMaterialData *pDstData = *ppDstData;

    if (pSrcData)
    {
        if (!pDstData)
        {
            pDstData = m_gSpecMapPipeMatDataPool->New();
            *ppDstData = pDstData;
            if (!pDstData)
                return dstObject;
        }

        pDstData->fSpecularity = pSrcData->fSpecularity;
        pDstData->pSpecularTexture = pSrcData->pSpecularTexture;
        if (pDstData->pSpecularTexture)
            RwTextureAddRef(pDstData->pSpecularTexture);
    }

    return dstObject;
}

RwStream *CCustomCarEnvMapPipeline::pluginSpecMatStreamReadCB(RwStream *pStream, RwInt32 len, void *pData,
                                                              RwInt32 offset, RwInt32 size)
{
    CustomSpecMapPipeMaterialData **ppExtData = SPECMAPPIPEDATAPTRPTR(pData);
    CustomSpecMapPipeMaterialData *pExtData;

    CustomSpecMapPipeMaterialDiskData diskData;
    RwStreamRead(pStream, &diskData, len);

    if (diskData.fSpecularity != 0.0f)
    {
        RwTexture *specTex = RwTextureRead(diskData.cName, NULL);
        if (specTex)
        {
            pExtData = m_gSpecMapPipeMatDataPool->New();
            *ppExtData = pExtData;
            if (pExtData)
            {
                pExtData->pSpecularTexture = specTex;
                pExtData->fSpecularity = diskData.fSpecularity;
            }
            return pStream;
        }
        return pStream;
    }

    return pStream;
}

RwStream *CCustomCarEnvMapPipeline::pluginSpecMatStreamWriteCB(RwStream *pStream, RwInt32 len, const void *pData,
                                                               RwInt32 offset, RwInt32 size)
{
    CustomSpecMapPipeMaterialData *pExtData = SPECMAPPIPEDATAPTR(pData);
    CustomSpecMapPipeMaterialDiskData diskData = {0.0f};

    if (pExtData)
    {
        diskData.fSpecularity = pExtData->fSpecularity;
        if (pExtData->pSpecularTexture)
            strncpy(diskData.cName, pExtData->pSpecularTexture->name, sizeof(diskData.cName));
    }

    RwStreamWrite(pStream, &diskData, len);

    return pStream;
}

RwInt32 CCustomCarEnvMapPipeline::pluginSpecMatStreamGetSizeCB(const void *pData, RwInt32 offset, RwInt32 size)
{
    if (ms_specularMapPluginOffset != -1)
        return sizeof(CustomSpecMapPipeMaterialDiskData);
    else
        return -1;
}
