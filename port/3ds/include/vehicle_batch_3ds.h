#ifndef GTASA_3DS_VEHICLE_BATCH_H
#define GTASA_3DS_VEHICLE_BATCH_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Eligibility, material grouping, and geometry transform helpers for vehicle panel batching.

#define PORT_VEH_TYPE_CAR 0
#define PORT_VEH_MODEL_RHINO 432
#define PORT_VEH_MODEL_COMBINE 532

#define PORT_VEH_DT_DOOR_INTACT 0
#define PORT_VEH_DT_PANEL_INTACT 0

#define PORT_VEH_BATCH_MAX_DOORS 6
#define PORT_VEH_BATCH_MAX_PANELS 7
#define PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP 32

// Shading geometry flags that must match between chassis and merged panels.
#define PORT_VEH_BATCH_GEOM_FLAG_MASK 0x000000FCu

#define PORT_VEH_NODE_CHASSIS 1
#define PORT_VEH_NODE_WHEEL_FIRST 2
#define PORT_VEH_NODE_WHEEL_LAST 7
#define PORT_VEH_NODE_PANEL_FIRST 8
#define PORT_VEH_NODE_PANEL_LAST 19
#define PORT_VEH_NODE_MISC_FIRST 20
#define PORT_VEH_NODE_MISC_LAST 24

#define PORT_VEH_PASS_ENVMAP1 0x01u
#define PORT_VEH_PASS_ENVMAP2 0x02u
#define PORT_VEH_PASS_SPECMAP 0x04u

enum PortVehicleMatPaintRole {
    PORT_VEH_PAINT_NONE = 0,
    PORT_VEH_PAINT_PRIMARY,
    PORT_VEH_PAINT_SECONDARY,
    PORT_VEH_PAINT_TERTIARY,
    PORT_VEH_PAINT_QUATERNARY,
    PORT_VEH_LIGHT_FRONT_LEFT,
    PORT_VEH_LIGHT_FRONT_RIGHT,
    PORT_VEH_LIGHT_REAR_LEFT,
    PORT_VEH_LIGHT_REAR_RIGHT
};

enum PortVehicleMatTexRole {
    PORT_VEH_TEX_REGULAR = 0,
    PORT_VEH_TEX_DIRT,
    PORT_VEH_TEX_PLATE,
    PORT_VEH_TEX_PLATEBACK,
    PORT_VEH_TEX_REMAP
};

struct PortVehicleBatchEligibilityInput {
    int vehicleType;
    int modelIndex;
    bool onlyRenderWheels;
    int clumpAlpha;
    bool fadeOut;
    float distSqFromCamera;
    float vehicleLod0Dist;
    float cullCompsDist;
    float angleWithHorizontal;
    bool hasDontRenderAlpha;
    bool hasAttachedUpgrade;
    bool chassisDoorSwinging;
    bool hasBouncingPanel;
    int doorStatus[PORT_VEH_BATCH_MAX_DOORS];
    bool doorClosed[PORT_VEH_BATCH_MAX_DOORS];
    int panelStatus[PORT_VEH_BATCH_MAX_PANELS];
};

struct PortVehicleBatchMaterialKey {
    uintptr_t texturePtr;
    uintptr_t envTexturePtr;
    uintptr_t specTexturePtr;
    uint32_t effectiveColor;
    uint32_t geomFlags;
    uint32_t ambientBits;
    uint32_t diffuseBits;
    uint32_t specularityBits;
    uint8_t paintRole;
    uint8_t texRole;
    uint8_t passMask;
    uint8_t envScaleX;
    uint8_t envScaleY;
    uint8_t envTransScaleX;
    uint8_t envTransScaleY;
    uint8_t envShininess;
};

struct PortVehicleBatchMeshInput {
    bool opaque;
    uint32_t geomFlags;
    uint32_t numTriangles;
    PortVehicleBatchMaterialKey key;
};

struct PortVehicleBatchGroupPlan {
    int repMeshIndex;
    uint32_t totalTriangles;
    PortVehicleBatchMaterialKey key;
};

struct PortVehicleBatchStats {
    uint32_t builtBatches;
    uint32_t liveBatches;
    size_t totalLinearBytes;
    uint32_t frameBatchedVehicles;
    uint32_t frameSourceDraws;
    uint32_t frameEmittedDraws;
};

inline bool PortVehicleBatchIsStaticPanelNode(int hierId)
{
    return hierId >= PORT_VEH_NODE_PANEL_FIRST && hierId <= PORT_VEH_NODE_PANEL_LAST;
}

inline bool PortVehicleBatchIsMovingNode(int hierId)
{
    return (hierId >= PORT_VEH_NODE_WHEEL_FIRST && hierId <= PORT_VEH_NODE_WHEEL_LAST) ||
           (hierId >= PORT_VEH_NODE_MISC_FIRST && hierId <= PORT_VEH_NODE_MISC_LAST);
}

inline bool PortVehicleBatchIsModelMovableSpecial(int modelIndex)
{
    return modelIndex == PORT_VEH_MODEL_RHINO || modelIndex == PORT_VEH_MODEL_COMBINE;
}

inline bool PortVehicleBatchIsComponentCullingActive(float distSq, float cullCompsDist, float angleWithHoriz)
{
    return distSq > cullCompsDist && angleWithHoriz < 0.2f;
}

inline bool PortVehicleBatchIsDoorClosed(bool isClosed, float angle, float closedAngle)
{
    if (isClosed)
        return true;
    const float delta = angle - closedAngle;
    return delta <= 0.001f && delta >= -0.001f;
}

inline bool PortVehicleBatchIsEligible(const PortVehicleBatchEligibilityInput &in)
{
    if (in.vehicleType != PORT_VEH_TYPE_CAR)
        return false;
    if (PortVehicleBatchIsModelMovableSpecial(in.modelIndex))
        return false;
    if (in.onlyRenderWheels || in.fadeOut || in.clumpAlpha != 255)
        return false;
    if (in.hasDontRenderAlpha || in.hasAttachedUpgrade)
        return false;
    if (in.chassisDoorSwinging || in.hasBouncingPanel)
        return false;
    if (in.vehicleLod0Dist <= 0.0f || in.distSqFromCamera >= in.vehicleLod0Dist)
        return false;
    if (PortVehicleBatchIsComponentCullingActive(in.distSqFromCamera, in.cullCompsDist, in.angleWithHorizontal))
        return false;
    for (int i = 0; i < PORT_VEH_BATCH_MAX_DOORS; i++) {
        if (in.doorStatus[i] != PORT_VEH_DT_DOOR_INTACT || !in.doorClosed[i])
            return false;
    }
    for (int i = 0; i < PORT_VEH_BATCH_MAX_PANELS; i++) {
        if (in.panelStatus[i] != PORT_VEH_DT_PANEL_INTACT)
            return false;
    }
    return true;
}

inline bool PortVehicleBatchIsLightRole(uint8_t paintRole)
{
    return paintRole >= PORT_VEH_LIGHT_FRONT_LEFT && paintRole <= PORT_VEH_LIGHT_REAR_RIGHT;
}

inline uint32_t PortVehicleBatchFloatBits(float value)
{
    if (value == 0.0f)
        return 0u;
    uint32_t bits = 0u;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

inline PortVehicleBatchMaterialKey PortVehicleBatchMakeMaterialKey(
    uintptr_t liveTexturePtr, uintptr_t baseTexturePtr, uintptr_t envTexturePtr, uintptr_t specTexturePtr,
    uint32_t baseColorRGBA, uint32_t geomFlags, float baseAmbient, float baseDiffuse, float specularity,
    uint8_t paintRole, uint8_t texRole, uint8_t rawPassMask, uint8_t envScaleX, uint8_t envScaleY,
    uint8_t envTransScaleX, uint8_t envTransScaleY, uint8_t envShininess)
{
    PortVehicleBatchMaterialKey key;
    memset(&key, 0, sizeof(key));

    const uint32_t maskedFlags = geomFlags & PORT_VEH_BATCH_GEOM_FLAG_MASK;
    uint8_t activePass = rawPassMask & (PORT_VEH_PASS_ENVMAP1 | PORT_VEH_PASS_ENVMAP2 | PORT_VEH_PASS_SPECMAP);
    if ((maskedFlags & 0x80u) == 0u)
        activePass &= (uint8_t)(~PORT_VEH_PASS_ENVMAP2);

    key.geomFlags = maskedFlags;
    key.ambientBits = PortVehicleBatchFloatBits(baseAmbient);
    key.diffuseBits = PortVehicleBatchFloatBits(baseDiffuse);
    key.paintRole = paintRole;
    key.texRole = texRole;
    key.passMask = activePass;

    // Canonicalize dynamic texture slots so shared clump edits preserve batch identity.
    if (PortVehicleBatchIsLightRole(paintRole) || texRole == PORT_VEH_TEX_DIRT || texRole == PORT_VEH_TEX_PLATE ||
        texRole == PORT_VEH_TEX_PLATEBACK) {
        key.texturePtr = 0u;
    } else if (texRole == PORT_VEH_TEX_REMAP) {
        key.texturePtr = baseTexturePtr;
    } else {
        key.texturePtr = liveTexturePtr;
    }

    if (paintRole == PORT_VEH_PAINT_NONE) {
        key.effectiveColor = baseColorRGBA | 0xFF000000u;
    } else {
        key.effectiveColor = 0xFF000000u | (uint32_t)paintRole;
    }

    if (activePass & (PORT_VEH_PASS_ENVMAP1 | PORT_VEH_PASS_ENVMAP2)) {
        key.envTexturePtr = envTexturePtr;
        key.envTransScaleX = envTransScaleX;
        key.envTransScaleY = envTransScaleY;
        if (activePass & PORT_VEH_PASS_ENVMAP1) {
            key.envScaleX = envScaleX;
            key.envScaleY = envScaleY;
            key.envShininess = envShininess;
        }
    }

    if (activePass & PORT_VEH_PASS_SPECMAP) {
        key.specTexturePtr = specTexturePtr;
        key.specularityBits = PortVehicleBatchFloatBits(specularity);
    }

    return key;
}

inline bool PortVehicleBatchMaterialKeyEqual(const PortVehicleBatchMaterialKey &a,
                                             const PortVehicleBatchMaterialKey &b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

inline bool PortVehicleBatchCanMergeMesh(const PortVehicleBatchMeshInput &mesh, uint32_t chassisGeomFlags)
{
    if (!mesh.opaque)
        return false;
    return (mesh.geomFlags & PORT_VEH_BATCH_GEOM_FLAG_MASK) == (chassisGeomFlags & PORT_VEH_BATCH_GEOM_FLAG_MASK);
}

inline int PortVehicleBatchPlanGroups(const PortVehicleBatchMeshInput *meshes, int numMeshes,
                                      uint32_t chassisGeomFlags, int *outGroupForMesh,
                                      PortVehicleBatchGroupPlan *outGroups, int maxGroups)
{
    int numGroups = 0;
    for (int i = 0; i < numMeshes; i++) {
        outGroupForMesh[i] = -1;
        if (!PortVehicleBatchCanMergeMesh(meshes[i], chassisGeomFlags))
            continue;
        int found = -1;
        for (int g = 0; g < numGroups; g++) {
            if (PortVehicleBatchMaterialKeyEqual(outGroups[g].key, meshes[i].key)) {
                found = g;
                break;
            }
        }
        if (found < 0) {
            if (numGroups >= maxGroups)
                return -1;
            found = numGroups++;
            outGroups[found].repMeshIndex = i;
            outGroups[found].totalTriangles = 0;
            outGroups[found].key = meshes[i].key;
        }
        outGroupForMesh[i] = found;
        outGroups[found].totalTriangles += meshes[i].numTriangles;
    }
    return numGroups;
}

inline float PortVehicleBatchMatrixDeterminant3x3(const float m[4][3])
{
    const float c0 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    const float c1 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
    const float c2 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    return m[0][0] * c0 + m[0][1] * c1 + m[0][2] * c2;
}

inline void PortVehicleBatchTransformPoint(const float m[4][3], const float in[3], float out[3])
{
    const float x = in[0];
    const float y = in[1];
    const float z = in[2];
    out[0] = x * m[0][0] + y * m[1][0] + z * m[2][0] + m[3][0];
    out[1] = x * m[0][1] + y * m[1][1] + z * m[2][1] + m[3][1];
    out[2] = x * m[0][2] + y * m[1][2] + z * m[2][2] + m[3][2];
}

inline void PortVehicleBatchTransformNormal(const float m[4][3], const float in[3], float out[3])
{
    // Transform covectors by cofactor rows to remain exact under non-uniform scaling.
    const float r0x = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    const float r0y = m[1][2] * m[2][0] - m[1][0] * m[2][2];
    const float r0z = m[1][0] * m[2][1] - m[1][1] * m[2][0];

    const float r1x = m[2][1] * m[0][2] - m[2][2] * m[0][1];
    const float r1y = m[2][2] * m[0][0] - m[2][0] * m[0][2];
    const float r1z = m[2][0] * m[0][1] - m[2][1] * m[0][0];

    const float r2x = m[0][1] * m[1][2] - m[0][2] * m[1][1];
    const float r2y = m[0][2] * m[1][0] - m[0][0] * m[1][2];
    const float r2z = m[0][0] * m[1][1] - m[0][1] * m[1][0];

    const float nx = in[0] * r0x + in[1] * r1x + in[2] * r2x;
    const float ny = in[0] * r0y + in[1] * r1y + in[2] * r2y;
    const float nz = in[0] * r0z + in[1] * r1z + in[2] * r2z;
    const float lenSq = nx * nx + ny * ny + nz * nz;
    if (lenSq > 1e-12f) {
        const float invLen = 1.0f / sqrtf(lenSq);
        out[0] = nx * invLen;
        out[1] = ny * invLen;
        out[2] = nz * invLen;
    } else {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 0.0f;
    }
}

struct RpAtomic;
struct RpClump;
struct RpMaterial;
struct RwResEntry;
struct RwTexture;

void PortVehiclePanelBatchSetEnabled(bool enabled);
bool PortVehiclePanelBatchEnabled();
void PortVehiclePanelBatchPrepare(RpClump *clump, bool eligible);
void PortVehiclePanelBatchActivatePrepared(RpClump *clump);
void PortVehiclePanelBatchEnd();
bool PortVehiclePanelBatchIsActive();
bool PortVehiclePanelBatchSkipAtomic(RpAtomic *atomic);
RwResEntry *PortVehiclePanelBatchGetRenderEntry(RpAtomic *atomic);
bool PortVehiclePanelBatchShouldSkipMesh(RpAtomic *atomic, int mesh);
void PortVehiclePanelBatchRegisterMaterial(RpMaterial *material, uint8_t paintRole, uint8_t texRole,
                                           uint8_t basePassMask, uint32_t baseColorRGBA, float baseAmbient,
                                           float baseDiffuse, RwTexture *baseTexture);
void PortVehiclePanelBatchUnregisterMaterial(RpMaterial *material);
void PortVehiclePanelBatchClearMaterialRegistry();
bool PortVehicleBatchViewQuery(RpClump *clump, int *outAlpha, float *outDistSq, float *outLod0Dist,
                               float *outCullCompsDist, float *outAngleHoriz);
void PortVehiclePanelBatchGetStats(PortVehicleBatchStats *out);
void PortVehiclePanelBatchResetFrameStats();

#endif
