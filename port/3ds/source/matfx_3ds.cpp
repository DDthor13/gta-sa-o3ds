// MatFX environment-map pass setup for world and building atomics:
// - env map passes draw when MatFxEnv toggle is enabled
// - dual passes stay base-only and are logged once
#include <rwcore.h>
#include <rpworld.h>
#include <rpmatfx.h>

#include <stdio.h>
#include <string.h>

#include "Pipes/MBR/CustomCarEnvMapPipeline.h"
#include "Pipes/MBR/CustomPipelinesCommon.h"
#include "diagnostics_3ds.h"
#include "pipeline_3ds.h"
#include "render_3ds.h"

namespace {

bool envLogged;
bool dualLogged;
bool buildingEnvActiveLogged;
bool worldEnvActiveLogged;

void Log(const char *pass, RpMaterial *material)
{
    RwTexture *texture = RpMaterialGetTexture(material);
    char detail[96];
    snprintf(detail, sizeof(detail), "matfx %s pass skipped: %s", pass, texture ? RwTextureGetName(texture) : "-");
    PortDiagEvent("renderer", detail);
}

void LogActive(bool &logged, const char *kind, RwTexture *envTexture)
{
    if (logged)
        return;
    logged = true;
    char detail[96];
    snprintf(detail, sizeof(detail), "matfx %s env map active: %s", kind,
             envTexture ? RwTextureGetName(envTexture) : "-");
    PortDiagEvent("renderer", detail);
}

RpMaterial *NoteMaterial(RpMaterial *material, void *)
{
    switch (RpMatFXMaterialGetEffects(material)) {
    case rpMATFXEFFECTENVMAP:
    case rpMATFXEFFECTBUMPENVMAP:
        if (!envLogged) {
            envLogged = true;
            Log("env map", material);
        }
        break;
    case rpMATFXEFFECTDUAL:
    case rpMATFXEFFECTDUALUVTRANSFORM:
        if (!dualLogged) {
            dualLogged = true;
            Log("dual", material);
        }
        break;
    default:
        break;
    }
    return material;
}

RpMaterial *CheckMaterialEnvMap(RpMaterial *material, void *data)
{
    bool *found = (bool *)data;
    if (*found)
        return material;
    if (CBMATFX_GET_PASS_CFG(material) & CBMATFX_ENVMAP_PASS_BIT) {
        *found = true;
        return material;
    }
    RpMatFXMaterialFlags fx = RpMatFXMaterialGetEffects(material);
    if ((fx == rpMATFXEFFECTENVMAP || fx == rpMATFXEFFECTBUMPENVMAP) && RpMatFXMaterialGetEnvMapTexture(material))
        *found = true;
    return material;
}

}  // namespace

void PortMatFXSkipped(RpAtomic *atomic)
{
    if (envLogged && dualLogged)
        return;
    if (!RpMatFXAtomicQueryEffects(atomic))
        return;
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (geometry)
        RpGeometryForAllMaterials(geometry, NoteMaterial, NULL);
}

bool PortMatFXHasEnvMap(const RpGeometry *geometry)
{
    if (!geometry)
        return false;
    bool found = false;
    RpGeometryForAllMaterials((RpGeometry *)geometry, CheckMaterialEnvMap, &found);
    return found;
}

bool PortMatFXSetupPass(PortAtomicRender render, bool matfxAtomic, RpMaterial *material, PortRenderPass *out)
{
    if (!material || !out)
        return false;
    if (render == PORT_ATOMIC_RENDER_BUILDING || render == PORT_ATOMIC_RENDER_BUILDING_DN) {
        if (!(CBMATFX_GET_PASS_CFG(material) & CBMATFX_ENVMAP_PASS_BIT))
            return false;
        CustomEnvMapPipeMaterialData *data = ENVMAPPIPEDATAPTR(material);
        if (!data || !data->pEnvTexture || !RwTextureGetRaster(data->pEnvTexture))
            return false;
        if (render == PORT_ATOMIC_RENDER_BUILDING_DN) {
            memset(out, 0, sizeof(*out));
            out->envTexture = data->pEnvTexture;
            out->envNormal = true;
            out->envU[0] = 1.0f;
            out->envV[1] = 1.0f;
            out->envW[3] = 1.0f;
            out->diffuseEnv = true;
            LogActive(buildingEnvActiveLogged, "building-dn", data->pEnvTexture);
            return true;
        }
        int32 shininess = (int32)(data->GetfShininess() * ENVMAP_SHININESS_SCALE);
        if (shininess > 255)
            shininess = 255;
        if (shininess <= 0)
            return false;
        memset(out, 0, sizeof(*out));
        out->envTexture = data->pEnvTexture;
        out->envNormal = true;
        out->envU[0] = 1.0f;
        out->envV[1] = 1.0f;
        out->envW[3] = 1.0f;
        out->coefficient = (RwUInt8)shininess / 255.0f;
        LogActive(buildingEnvActiveLogged, "building", data->pEnvTexture);
        return true;
    }
    if (!matfxAtomic)
        return false;
    RpMatFXMaterialFlags fx = RpMatFXMaterialGetEffects(material);
    if (fx != rpMATFXEFFECTENVMAP && fx != rpMATFXEFFECTBUMPENVMAP)
        return false;
    RwTexture *envTexture = RpMatFXMaterialGetEnvMapTexture(material);
    RwReal coef = RpMatFXMaterialGetEnvMapCoefficient(material);
    if (!envTexture || !RwTextureGetRaster(envTexture) || coef <= 0.0f)
        return false;
    static const RwMatrix texMat = {{0.5f, 0.0f, 0.0f}, 0, {0.0f, -0.5f, 0.0f}, 0,
                                    {0.0f, 0.0f, 1.0f}, 0, {0.5f, 0.5f, 0.0f},  0};
    RwMatrix result;
    const RwMatrix *transform = &texMat;
    RwFrame *envFrame = RpMatFXMaterialGetEnvMapFrame(material);
    RwCamera *camera = RwCameraGetCurrentCamera();
    if (envFrame && camera) {
        const RwMatrix *camMtx = RwFrameGetLTM(RwCameraGetFrame(camera));
        const RwMatrix *envMtx = RwFrameGetLTM(envFrame);
        RwMatrix invMtx;
        RwMatrix tmpMtx;
        RwMatrixInvert(&invMtx, envMtx);
        RwMatrixMultiply(&tmpMtx, &invMtx, camMtx);
        RwV3dNegate(&tmpMtx.right, &tmpMtx.right);
        tmpMtx.flags = 0;
        tmpMtx.pos.x = tmpMtx.pos.y = tmpMtx.pos.z = 0.0f;
        RwMatrixMultiply(&result, &tmpMtx, &texMat);
        transform = &result;
    }
    memset(out, 0, sizeof(*out));
    out->envTexture = envTexture;
    out->envNormal = true;
    out->envU[0] = transform->right.x;
    out->envU[1] = transform->up.x;
    out->envU[2] = transform->at.x;
    out->envU[3] = transform->pos.x;
    out->envV[0] = transform->right.y;
    out->envV[1] = transform->up.y;
    out->envV[2] = transform->at.y;
    out->envV[3] = transform->pos.y;
    out->envW[3] = 1.0f;
    out->coefficient = coef > 1.0f ? 1.0f : coef;
    LogActive(worldEnvActiveLogged, "world", envTexture);
    return true;
}
