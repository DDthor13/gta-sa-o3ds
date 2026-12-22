#ifndef GTASA_3DS_VEHICLE_BATCH_H
#define GTASA_3DS_VEHICLE_BATCH_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "world_layout_3ds.h"

// Eligibility, material grouping, and geometry transform helpers for vehicle panel batching.

#define PORT_VEH_TYPE_CAR 0
#define PORT_VEH_TYPE_HELI 3
#define PORT_VEH_MODEL_RHINO 432
#define PORT_VEH_MODEL_COMBINE 532

#define PORT_VEH_DT_DOOR_INTACT 0
#define PORT_VEH_DT_PANEL_INTACT 0

#define PORT_VEH_BATCH_MAX_DOORS 6
#define PORT_VEH_BATCH_MAX_PANELS 7
#define PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP 32

#define PORT_VEH_DOOR_BONNET 0
#define PORT_VEH_DOOR_BOOT 1
#define PORT_VEH_DOOR_FRONT_LEFT 2
#define PORT_VEH_DOOR_FRONT_RIGHT 3
#define PORT_VEH_DOOR_REAR_LEFT 4
#define PORT_VEH_DOOR_REAR_RIGHT 5

#define PORT_VEH_PANEL_FRONT_LEFT 0
#define PORT_VEH_PANEL_FRONT_RIGHT 1
#define PORT_VEH_PANEL_REAR_LEFT 2
#define PORT_VEH_PANEL_REAR_RIGHT 3
#define PORT_VEH_PANEL_WINDSCREEN 4
#define PORT_VEH_PANEL_FRONT_BUMPER 5
#define PORT_VEH_PANEL_REAR_BUMPER 6

// Geometry shading flag masks governing compatibility between chassis and merged vehicle panels.
#define PORT_VEH_BATCH_GEOM_FLAG_TEXTURED 0x00000004u
#define PORT_VEH_BATCH_GEOM_FLAG_PRELIT 0x00000008u
#define PORT_VEH_BATCH_GEOM_FLAG_NORMALS 0x00000010u
#define PORT_VEH_BATCH_GEOM_FLAG_LIGHT 0x00000020u
#define PORT_VEH_BATCH_GEOM_FLAG_MODULATE 0x00000040u
#define PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2 0x00000080u
#define PORT_VEH_BATCH_GEOM_FLAG_MASK 0x000000FCu
#define PORT_VEH_BATCH_GEOM_REQUIRED_MASK 0x00000070u
#define PORT_VEH_BATCH_GEOM_TEX_MASK 0x00000084u

#define PORT_VEH_NODE_CHASSIS 1
#define PORT_VEH_NODE_WHEEL_FIRST 2
#define PORT_VEH_NODE_WHEEL_LAST 7
#define PORT_VEH_NODE_DOOR_RF 8
#define PORT_VEH_NODE_DOOR_RR 9
#define PORT_VEH_NODE_DOOR_LF 10
#define PORT_VEH_NODE_DOOR_LR 11
#define PORT_VEH_NODE_BUMPFRONT 12
#define PORT_VEH_NODE_BUMPREAR 13
#define PORT_VEH_NODE_WING_RF 14
#define PORT_VEH_NODE_WING_LF 15
#define PORT_VEH_NODE_BONNET 16
#define PORT_VEH_NODE_BOOT 17
#define PORT_VEH_NODE_WINDSCREEN 18
#define PORT_VEH_NODE_EXHAUST 19
#define PORT_VEH_NODE_PANEL_FIRST 8
#define PORT_VEH_NODE_PANEL_LAST 19
#define PORT_VEH_NODE_HELI_PANEL_FIRST 8
#define PORT_VEH_NODE_HELI_PANEL_LAST 11
#define PORT_VEH_NODE_MISC_FIRST 20
#define PORT_VEH_NODE_MISC_LAST 24

#define PORT_VEH_PASS_ENVMAP1 0x01u
#define PORT_VEH_PASS_ENVMAP2 0x02u
#define PORT_VEH_PASS_SPECMAP 0x04u

// Keep uniform packed position scale above the shader normal floor for reflections and specular.
#define PORT_VEH_BATCH_MIN_POS_SCALE (1.0f / 512.0f)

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
    bool wrecked;
    float distSqFromCamera;
    float vehicleLod0Dist;
    float cullCompsDist;
    float angleWithHorizontal;
    bool hasDontRenderAlpha;
    bool hasAttachedUpgrade;
    bool chassisDoorSwinging;
    bool hasBouncingPanel;
    uint32_t bouncingNodeMask;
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

inline uint32_t PortVehicleBatchNodeBit(int hierId)
{
    return (hierId >= 0 && hierId < 32) ? (1u << hierId) : 0u;
}

inline uint32_t PortVehicleBatchPopcount32(uint32_t mask)
{
    uint32_t count = 0u;
    while (mask) {
        mask &= mask - 1u;
        count++;
    }
    return count;
}

inline bool PortVehicleBatchIsStaticPanelNode(int hierId)
{
    return hierId >= PORT_VEH_NODE_PANEL_FIRST && hierId <= PORT_VEH_NODE_PANEL_LAST;
}

inline bool PortVehicleBatchIsStaticPanelNodeForType(int hierId, int vehicleType)
{
    if (vehicleType == PORT_VEH_TYPE_HELI)
        return hierId >= PORT_VEH_NODE_HELI_PANEL_FIRST && hierId <= PORT_VEH_NODE_HELI_PANEL_LAST;
    if (vehicleType == PORT_VEH_TYPE_CAR)
        return hierId >= PORT_VEH_NODE_PANEL_FIRST && hierId <= PORT_VEH_NODE_PANEL_LAST;
    return false;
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

inline bool PortVehicleBatchIsDoorClosed(bool isClosed, float angle, float closedAngle)
{
    if (isClosed)
        return true;
    const float delta = angle - closedAngle;
    return delta <= 0.001f && delta >= -0.001f;
}

inline uint32_t PortVehicleBatchComputeIntactMask(const PortVehicleBatchEligibilityInput &in)
{
    if (in.vehicleType != PORT_VEH_TYPE_CAR && in.vehicleType != PORT_VEH_TYPE_HELI)
        return 0u;
    if (PortVehicleBatchIsModelMovableSpecial(in.modelIndex))
        return 0u;
    if (in.onlyRenderWheels || in.fadeOut || in.wrecked || in.clumpAlpha != 255)
        return 0u;
    if (in.hasAttachedUpgrade || in.chassisDoorSwinging)
        return 0u;
    if (in.bouncingNodeMask == 0u && in.hasBouncingPanel)
        return 0u;
    if (in.vehicleLod0Dist <= 0.0f || in.distSqFromCamera >= in.vehicleLod0Dist)
        return 0u;

    uint32_t mask = PortVehicleBatchNodeBit(PORT_VEH_NODE_CHASSIS);

    if (in.doorStatus[PORT_VEH_DOOR_FRONT_RIGHT] == PORT_VEH_DT_DOOR_INTACT &&
        in.doorClosed[PORT_VEH_DOOR_FRONT_RIGHT])
        mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_RF);
    if (in.doorStatus[PORT_VEH_DOOR_REAR_RIGHT] == PORT_VEH_DT_DOOR_INTACT &&
        in.doorClosed[PORT_VEH_DOOR_REAR_RIGHT])
        mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_RR);
    if (in.doorStatus[PORT_VEH_DOOR_FRONT_LEFT] == PORT_VEH_DT_DOOR_INTACT &&
        in.doorClosed[PORT_VEH_DOOR_FRONT_LEFT])
        mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_LF);
    if (in.doorStatus[PORT_VEH_DOOR_REAR_LEFT] == PORT_VEH_DT_DOOR_INTACT &&
        in.doorClosed[PORT_VEH_DOOR_REAR_LEFT])
        mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_DOOR_LR);

    // Helicopters only batch chassis and cabin doors; rotors and control surfaces stay separate.
    if (in.vehicleType == PORT_VEH_TYPE_CAR) {
        if (in.doorStatus[PORT_VEH_DOOR_BONNET] == PORT_VEH_DT_DOOR_INTACT &&
            in.doorClosed[PORT_VEH_DOOR_BONNET])
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_BONNET);
        if (in.doorStatus[PORT_VEH_DOOR_BOOT] == PORT_VEH_DT_DOOR_INTACT &&
            in.doorClosed[PORT_VEH_DOOR_BOOT])
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_BOOT);
        if (in.panelStatus[PORT_VEH_PANEL_FRONT_BUMPER] == PORT_VEH_DT_PANEL_INTACT)
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_BUMPFRONT);
        if (in.panelStatus[PORT_VEH_PANEL_REAR_BUMPER] == PORT_VEH_DT_PANEL_INTACT)
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_BUMPREAR);
        if (in.panelStatus[PORT_VEH_PANEL_FRONT_RIGHT] == PORT_VEH_DT_PANEL_INTACT)
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_WING_RF);
        if (in.panelStatus[PORT_VEH_PANEL_FRONT_LEFT] == PORT_VEH_DT_PANEL_INTACT)
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_WING_LF);
        if (in.panelStatus[PORT_VEH_PANEL_WINDSCREEN] == PORT_VEH_DT_PANEL_INTACT)
            mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_WINDSCREEN);
        mask |= PortVehicleBatchNodeBit(PORT_VEH_NODE_EXHAUST);
    }

    mask &= ~in.bouncingNodeMask;
    if ((mask & PortVehicleBatchNodeBit(PORT_VEH_NODE_CHASSIS)) == 0u)
        return 0u;
    if (PortVehicleBatchPopcount32(mask) < 2u)
        return 0u;
    return mask;
}

inline bool PortVehicleBatchIsEligible(const PortVehicleBatchEligibilityInput &in)
{
    return PortVehicleBatchComputeIntactMask(in) != 0u;
}

inline uint32_t PortVehicleBatchCanonicalGeomFlags(uint32_t geomFlags)
{
    const uint32_t req = geomFlags & PORT_VEH_BATCH_GEOM_REQUIRED_MASK;
    const uint32_t tex = (geomFlags & PORT_VEH_BATCH_GEOM_TEX_MASK) ? PORT_VEH_BATCH_GEOM_FLAG_TEXTURED : 0u;
    return req | tex;
}

inline bool PortVehicleBatchGeomFlagsCompatible(uint32_t panelGeomFlags, uint32_t chassisGeomFlags)
{
    if (PortVehicleBatchCanonicalGeomFlags(panelGeomFlags) !=
        PortVehicleBatchCanonicalGeomFlags(chassisGeomFlags))
        return false;
    // Panels may omit prelit or second UVs relative to chassis, never add missing flags.
    if ((panelGeomFlags & ~chassisGeomFlags) &
        (PORT_VEH_BATCH_GEOM_FLAG_PRELIT | PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2))
        return false;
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
    if ((maskedFlags & PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2) == 0u)
        activePass &= (uint8_t)(~PORT_VEH_PASS_ENVMAP2);

    key.geomFlags = PortVehicleBatchCanonicalGeomFlags(maskedFlags);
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
        key.effectiveColor = baseColorRGBA;
    } else {
        key.effectiveColor = (baseColorRGBA & 0xFF000000u) | (uint32_t)paintRole;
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

inline uint8_t PortVehicleBatchColorAlpha(uint32_t rgba)
{
    return (uint8_t)(rgba >> 24);
}

inline bool PortVehicleBatchCanMergeMesh(const PortVehicleBatchMeshInput &mesh, uint32_t chassisGeomFlags)
{
    if (!mesh.opaque)
        return false;
    if (!PortVehicleBatchGeomFlagsCompatible(mesh.geomFlags, chassisGeomFlags))
        return false;
    if ((mesh.key.passMask & PORT_VEH_PASS_ENVMAP2) &&
        ((mesh.geomFlags & PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2) !=
         (chassisGeomFlags & PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2)))
        return false;
    return true;
}

inline bool PortVehicleBatchCanMergeAlphaMesh(const PortVehicleBatchMeshInput &mesh, uint32_t chassisGeomFlags)
{
    if (mesh.opaque)
        return false;
    const uint8_t alpha = PortVehicleBatchColorAlpha(mesh.key.effectiveColor);
    if (alpha == 0u || alpha == 255u)
        return false;
    if (!PortVehicleBatchGeomFlagsCompatible(mesh.geomFlags, chassisGeomFlags))
        return false;
    if ((mesh.key.passMask & PORT_VEH_PASS_ENVMAP2) &&
        ((mesh.geomFlags & PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2) !=
         (chassisGeomFlags & PORT_VEH_BATCH_GEOM_FLAG_TEXTURED2)))
        return false;
    return true;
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

inline int PortVehicleBatchPlanAlphaGroups(const PortVehicleBatchMeshInput *meshes, int numMeshes,
                                           uint32_t chassisGeomFlags, int *outGroupForMesh,
                                           PortVehicleBatchGroupPlan *outGroups, int maxGroups)
{
    int numGroups = 0;
    for (int i = 0; i < numMeshes; i++) {
        outGroupForMesh[i] = -1;
        if (!PortVehicleBatchCanMergeAlphaMesh(meshes[i], chassisGeomFlags))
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

inline bool PortVehicleBatchGroupKeyLess(const PortVehicleBatchMaterialKey &a, uint32_t origA,
                                         const PortVehicleBatchMaterialKey &b, uint32_t origB)
{
    if (a.passMask != b.passMask)
        return a.passMask < b.passMask;
    if (a.envTexturePtr != b.envTexturePtr)
        return a.envTexturePtr < b.envTexturePtr;
    if (a.texturePtr != b.texturePtr)
        return a.texturePtr < b.texturePtr;
    return origA < origB;
}

inline uint32_t PortVehicleBatchComputeAlphaMask(uint32_t activeOpaqueMask, uint32_t dontRenderAlphaMask)
{
    return activeOpaqueMask & ~dontRenderAlphaMask;
}

inline bool PortVehicleBatchShouldSkipPanelAtomic(uint32_t panelBit, uint32_t activeOpaqueMask,
                                                  uint32_t activeAlphaMask, bool hasUnmergedMeshes,
                                                  bool hasMergedAlpha)
{
    if ((activeOpaqueMask & panelBit) == 0u || hasUnmergedMeshes)
        return false;
    if (hasMergedAlpha && (activeAlphaMask & panelBit) == 0u)
        return false;
    return true;
}

inline bool PortVehicleBatchFinalizePackBounds(const float minP[3], const float maxP[3], bool hasUV,
                                               const float minU[2], const float maxU[2], PortWorldPackTransform *out)
{
    PortWorldPackIdentity(out);
    const float MAX_POS_HALF = 512.0f;
    const float MAX_UV_HALF = 256.0f;
    const float INV_SHORT = 1.0f / 32767.0f;

    float uniformScale = PORT_VEH_BATCH_MIN_POS_SCALE;
    for (int a = 0; a < 3; a++) {
        if (!PortWorldPackFinite(minP[a]) || !PortWorldPackFinite(maxP[a]) || maxP[a] < minP[a])
            return false;
        const float half = 0.5f * (maxP[a] - minP[a]);
        if (!PortWorldPackFinite(half) || half > MAX_POS_HALF)
            return false;
        out->posOffset[a] = 0.5f * (minP[a] + maxP[a]);
        const float axisScale = half * INV_SHORT;
        if (axisScale > uniformScale)
            uniformScale = axisScale;
    }
    out->posScale[0] = uniformScale;
    out->posScale[1] = uniformScale;
    out->posScale[2] = uniformScale;

    if (hasUV) {
        for (int a = 0; a < 2; a++) {
            if (!PortWorldPackFinite(minU[a]) || !PortWorldPackFinite(maxU[a]) || maxU[a] < minU[a]) {
                PortWorldPackIdentity(out);
                return false;
            }
            const float half = 0.5f * (maxU[a] - minU[a]);
            if (!PortWorldPackFinite(half) || half > MAX_UV_HALF) {
                PortWorldPackIdentity(out);
                return false;
            }
            out->uvOffset[a] = 0.5f * (minU[a] + maxU[a]);
            out->uvScale[a] = half > 0.0f ? half * INV_SHORT : 0.0f;
        }
    } else {
        out->uvOffset[0] = out->uvOffset[1] = 0.0f;
        out->uvScale[0] = out->uvScale[1] = 0.0f;
    }
    out->packed = true;
    return true;
}

inline bool PortVehicleBatchComputePackBounds(const float *positions, unsigned posStrideFloats, const float *texCoords,
                                              unsigned uvStrideFloats, uint32_t count, PortWorldPackTransform *out)
{
    if (!PortWorldPackBounds(positions, posStrideFloats, texCoords, uvStrideFloats, count, out))
        return false;
    float uniformScale = PORT_VEH_BATCH_MIN_POS_SCALE;
    for (int a = 0; a < 3; a++) {
        if (out->posScale[a] > uniformScale)
            uniformScale = out->posScale[a];
    }
    out->posScale[0] = uniformScale;
    out->posScale[1] = uniformScale;
    out->posScale[2] = uniformScale;
    return true;
}

// Everything one vehicle mesh draw takes from its material, after the paint rules.
struct PortVehicleMeshLook {
    const void *texture;
    const void *envTexture;
    uint32_t color;
    uint32_t envScales;
    float surfaceAmbient;
    float surfaceDiffuse;
    float specularity;
    uint8_t envShininess;
    uint8_t passMask;
    // The material already moved its scrolling map this frame.
    bool envScrolled;
    bool glass;
    bool vertexAlpha;
};

inline bool PortVehicleMeshLookEqual(const PortVehicleMeshLook &a, const PortVehicleMeshLook &b)
{
    return a.color == b.color && a.texture == b.texture && a.passMask == b.passMask && a.glass == b.glass &&
           a.vertexAlpha == b.vertexAlpha && a.surfaceAmbient == b.surfaceAmbient &&
           a.surfaceDiffuse == b.surfaceDiffuse && a.specularity == b.specularity && a.envTexture == b.envTexture &&
           a.envScrolled == b.envScrolled && a.envScales == b.envScales && a.envShininess == b.envShininess;
}

// Triangle lists stored back to back draw as one; strips would gain bridging triangles.
inline bool PortVehicleMeshJoins(bool list, uint32_t firstIndex, uint32_t numIndices, bool nextList,
                                 uint32_t nextFirstIndex)
{
    return list && nextList && numIndices % 3 == 0 && firstIndex + numIndices == nextFirstIndex;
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
void PortVehiclePanelBatchPrepare(RpClump *clump, uint32_t intactPanelMask);
void PortVehiclePanelBatchActivatePrepared(RpClump *clump);
void PortVehiclePanelBatchEnd();
bool PortVehiclePanelBatchIsActive();
bool PortVehiclePanelBatchSkipAtomic(RpAtomic *atomic);
RwResEntry *PortVehiclePanelBatchGetRenderEntry(RpAtomic *atomic);
void PortVehiclePanelBatchGetMeshRanges(RpAtomic *atomic, int *outOpaqueBegin, int *outOpaqueEnd, int *outAlphaBegin,
                                        int *outAlphaEnd);
bool PortVehiclePanelBatchBucketActive(RwResEntry *batchEntry, int mesh);
bool PortVehiclePanelBatchHasUnmergedMeshes(RpAtomic *atomic);
bool PortVehiclePanelBatchHasDeferredAlpha(RpAtomic *atomic);
void PortVehiclePanelBatchSetDeferAlpha(bool defer);
void PortVehiclePanelBatchBeginAlphaOnly();
void PortVehiclePanelBatchEndAlphaOnly();
bool PortVehiclePanelBatchIsAlphaOnly();
bool PortVehiclePanelBatchShouldSkipMesh(RpAtomic *atomic, int mesh);
void PortVehiclePanelBatchInitMaterialRegistry();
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
