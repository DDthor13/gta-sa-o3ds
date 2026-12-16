// Vehicle panel batching: merges intact panels with chassis geometry per model.
#include <3ds.h>

#include <rwcore.h>
#include <rpworld.h>
#include <rpskin.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "pipeline_internal_3ds.h"
#include "render_3ds.h"
#include "vehicle_batch_3ds.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Pipes/MBR/CustomCarEnvMapPipeline.h"
#include "Pipes/MBR/CustomPipelinesCommon.h"
#include "Renderer/HierarchyIds.h"
#include "RwStuff/NodeNamePlugin.h"
#include "RwStuff/PipelinePlugin.h"
#include "RwStuff/VisibilityPlugins.h"

using namespace PortPipeInternal;

namespace {

typedef char CheckPanelBatchGeomMask[PORT_VEH_BATCH_GEOM_FLAG_MASK ==
                                             (rpGEOMETRYTEXTURED | rpGEOMETRYPRELIT | rpGEOMETRYNORMALS |
                                              rpGEOMETRYLIGHT | rpGEOMETRYMODULATEMATERIALCOLOR | rpGEOMETRYTEXTURED2)
                                         ? 1
                                         : -1];
typedef char CheckPanelBatchGeomReq[PORT_VEH_BATCH_GEOM_REQUIRED_MASK ==
                                            (rpGEOMETRYNORMALS | rpGEOMETRYLIGHT | rpGEOMETRYMODULATEMATERIALCOLOR)
                                        ? 1
                                        : -1];
typedef char CheckPanelBatchGeomTex[PORT_VEH_BATCH_GEOM_TEX_MASK == (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2) ? 1 : -1];
typedef char CheckPanelBatchChassisId[PORT_VEH_NODE_CHASSIS == CAR_CHASSIS ? 1 : -1];
typedef char CheckPanelBatchNodeFirst[PORT_VEH_NODE_PANEL_FIRST == CAR_DOOR_RF ? 1 : -1];
typedef char CheckPanelBatchNodeLast[PORT_VEH_NODE_PANEL_LAST == CAR_EXHAUST ? 1 : -1];
typedef char CheckPanelBatchDoorRF[PORT_VEH_NODE_DOOR_RF == CAR_DOOR_RF ? 1 : -1];
typedef char CheckPanelBatchDoorRR[PORT_VEH_NODE_DOOR_RR == CAR_DOOR_RR ? 1 : -1];
typedef char CheckPanelBatchDoorLF[PORT_VEH_NODE_DOOR_LF == CAR_DOOR_LF ? 1 : -1];
typedef char CheckPanelBatchDoorLR[PORT_VEH_NODE_DOOR_LR == CAR_DOOR_LR ? 1 : -1];
typedef char CheckPanelBatchBumpF[PORT_VEH_NODE_BUMPFRONT == CAR_BUMPFRONT ? 1 : -1];
typedef char CheckPanelBatchBumpR[PORT_VEH_NODE_BUMPREAR == CAR_BUMPREAR ? 1 : -1];
typedef char CheckPanelBatchWingRF[PORT_VEH_NODE_WING_RF == CAR_WING_RF ? 1 : -1];
typedef char CheckPanelBatchWingLF[PORT_VEH_NODE_WING_LF == CAR_WING_LF ? 1 : -1];
typedef char CheckPanelBatchBonnet[PORT_VEH_NODE_BONNET == CAR_BONNET ? 1 : -1];
typedef char CheckPanelBatchBoot[PORT_VEH_NODE_BOOT == CAR_BOOT ? 1 : -1];
typedef char CheckPanelBatchWindscreen[PORT_VEH_NODE_WINDSCREEN == CAR_WINDSCREEN ? 1 : -1];
typedef char CheckPanelBatchExhaust[PORT_VEH_NODE_EXHAUST == CAR_EXHAUST ? 1 : -1];
typedef char CheckPanelBatchHeliLast[PORT_VEH_NODE_HELI_PANEL_LAST == CAR_DOOR_LR ? 1 : -1];
typedef char CheckPanelBatchMiscFirst[PORT_VEH_NODE_MISC_FIRST == CAR_MISC_A ? 1 : -1];
typedef char CheckPanelBatchMiscLast[PORT_VEH_NODE_MISC_LAST == CAR_MISC_E ? 1 : -1];
typedef char CheckPanelBatchWheelFirst[PORT_VEH_NODE_WHEEL_FIRST == CAR_WHEEL_RF ? 1 : -1];
typedef char CheckPanelBatchWheelLast[PORT_VEH_NODE_WHEEL_LAST == CAR_WHEEL_LR ? 1 : -1];

struct BatchMaterialEntry {
    RpMaterial *material;
    RwTexture *baseTexture;
    RwUInt32 baseColor;
    float baseAmbient;
    float baseDiffuse;
    RwUInt8 paintRole;
    RwUInt8 texRole;
    RwUInt8 passMask;
    RwUInt8 state;
};

const size_t MATERIAL_REGISTRY_INITIAL_CAPACITY = 8192u;
const RwUInt32 PANEL_SCRATCH_MIN_ITEMS = 256u;
const RwUInt32 PANEL_SCRATCH_MIN_GROUPS = 128u;
const RwUInt32 PANEL_SCRATCH_MIN_VERTS = 8192u;

struct MaterialRegistry {
    BatchMaterialEntry *entries;
    size_t capacity;
    size_t occupied;
};

MaterialRegistry materialRegistry;

size_t HashMaterialPtr(const RpMaterial *material)
{
    uintptr_t v = (uintptr_t)material;
    return (size_t)((v >> 4) * (uintptr_t)2654435761u);
}

bool RehashMaterialRegistry(size_t newCapacity)
{
    BatchMaterialEntry *next = (BatchMaterialEntry *)calloc(newCapacity, sizeof(BatchMaterialEntry));
    if (!next)
        return false;
    const size_t mask = newCapacity - 1;
    for (size_t i = 0; i < materialRegistry.capacity; i++) {
        const BatchMaterialEntry &src = materialRegistry.entries[i];
        if (src.state != 1)
            continue;
        size_t slot = HashMaterialPtr(src.material) & mask;
        while (next[slot].state == 1)
            slot = (slot + 1) & mask;
        next[slot] = src;
    }
    free(materialRegistry.entries);
    materialRegistry.entries = next;
    materialRegistry.capacity = newCapacity;
    return true;
}

const BatchMaterialEntry *LookupMaterialMeta(const RpMaterial *material)
{
    if (!material || !materialRegistry.entries || materialRegistry.capacity == 0)
        return NULL;
    const size_t mask = materialRegistry.capacity - 1;
    size_t slot = HashMaterialPtr(material) & mask;
    for (size_t probe = 0; probe < materialRegistry.capacity; probe++) {
        const BatchMaterialEntry &e = materialRegistry.entries[slot];
        if (e.state == 0)
            return NULL;
        if (e.material == material)
            return &e;
        slot = (slot + 1) & mask;
    }
    return NULL;
}

struct ActivePanelBatch {
    bool enabled;
    RpClump *preparedClump;
    RwUInt32 preparedMask;
    bool active;
    RpClump *clump;
    RpAtomic *chassisAtomic;
    PanelBatch *batch;
    RwUInt32 activeMask;
    RwUInt32 activeAlphaMask;
    bool deferAlpha;
    bool alphaOnly;
    RpAtomic *panelAtomics[PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP];
    RwUInt16 numPanels;
};

ActivePanelBatch activePanelBatch = {true, NULL, 0u, false, NULL, NULL, NULL, 0u, 0u, false, false, {NULL}, 0};
PortVehicleBatchStats panelBatchStats;

const int CLUMP_BINDING_CACHE_SLOTS = 32;

struct ClumpBindingCacheEntry {
    RpClump *clump;
    RwFrame *clumpFrame;
    RwLLLink *firstLink;
    RwLLLink *lastLink;
    RwUInt32 atomicCount;
    RwUInt32 atomicListHash;
    PanelBatch *batch;
    RpAtomic *chassisAtomic;
    RwUInt16 chassisSerial;
    RwUInt16 numPanels;
    RwUInt32 clumpPanelMask;
    RpAtomic *panelAtomics[PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP];
    RwUInt32 lastUseTick;
};

ClumpBindingCacheEntry clumpBindingCache[CLUMP_BINDING_CACHE_SLOTS];
RwUInt32 clumpBindingCacheTick;

void ClearClumpBindingCache()
{
    memset(clumpBindingCache, 0, sizeof(clumpBindingCache));
    clumpBindingCacheTick = 0;
}

void InvalidateClumpBindingCacheForBatch(const PanelBatch *batch)
{
    if (!batch)
        return;
    for (int i = 0; i < CLUMP_BINDING_CACHE_SLOTS; i++) {
        if (clumpBindingCache[i].batch == batch) {
            clumpBindingCache[i].clump = NULL;
            clumpBindingCache[i].batch = NULL;
        }
    }
}

ClumpBindingCacheEntry *FindClumpBindingCache(RpClump *clump, RwFrame *clumpFrame, RwLLLink *firstLink,
                                              RwLLLink *lastLink, RwUInt32 atomicCount, RwUInt32 atomicListHash)
{
    for (int i = 0; i < CLUMP_BINDING_CACHE_SLOTS; i++) {
        ClumpBindingCacheEntry &e = clumpBindingCache[i];
        if (e.clump == clump && e.batch != NULL && e.clumpFrame == clumpFrame && e.firstLink == firstLink &&
            e.lastLink == lastLink && e.atomicCount == atomicCount && e.atomicListHash == atomicListHash) {
            return &e;
        }
    }
    return NULL;
}

void StoreClumpBindingCache(RpClump *clump, RwFrame *clumpFrame, RwLLLink *firstLink, RwLLLink *lastLink,
                            RwUInt32 atomicCount, RwUInt32 atomicListHash, PanelBatch *batch, RpAtomic *chassisAtomic,
                            RwUInt16 chassisSerial, RwUInt32 clumpPanelMask, RpAtomic *const *panelAtomics,
                            RwUInt16 numPanels)
{
    int slot = -1;
    int emptySlot = -1;
    int lruSlot = 0;
    for (int i = 0; i < CLUMP_BINDING_CACHE_SLOTS; i++) {
        if (clumpBindingCache[i].clump == clump) {
            slot = i;
            break;
        }
        if (clumpBindingCache[i].clump == NULL && emptySlot < 0)
            emptySlot = i;
        if (clumpBindingCache[i].lastUseTick < clumpBindingCache[lruSlot].lastUseTick)
            lruSlot = i;
    }
    if (slot < 0)
        slot = (emptySlot >= 0) ? emptySlot : lruSlot;

    ClumpBindingCacheEntry &dst = clumpBindingCache[slot];
    dst.clump = clump;
    dst.clumpFrame = clumpFrame;
    dst.firstLink = firstLink;
    dst.lastLink = lastLink;
    dst.atomicCount = atomicCount;
    dst.atomicListHash = atomicListHash;
    dst.batch = batch;
    dst.chassisAtomic = chassisAtomic;
    dst.chassisSerial = chassisSerial;
    dst.numPanels = numPanels;
    dst.clumpPanelMask = clumpPanelMask;
    for (RwUInt16 p = 0; p < numPanels; p++)
        dst.panelAtomics[p] = panelAtomics[p];
    for (RwUInt16 p = numPanels; p < PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP; p++)
        dst.panelAtomics[p] = NULL;
    dst.lastUseTick = ++clumpBindingCacheTick;
}

void ClearActivePanelBatch()
{
    activePanelBatch.preparedClump = NULL;
    activePanelBatch.preparedMask = 0u;
    activePanelBatch.active = false;
    activePanelBatch.clump = NULL;
    activePanelBatch.chassisAtomic = NULL;
    activePanelBatch.batch = NULL;
    activePanelBatch.activeMask = 0u;
    activePanelBatch.activeAlphaMask = 0u;
    activePanelBatch.deferAlpha = false;
    activePanelBatch.alphaOnly = false;
    activePanelBatch.numPanels = 0;
}

int FindActivePanelIndex(const RpAtomic *atomic)
{
    if (!activePanelBatch.active || !atomic)
        return -1;
    for (RwUInt16 i = 0; i < activePanelBatch.numPanels; i++) {
        if (activePanelBatch.panelAtomics[i] == atomic)
            return (int)i;
    }
    return -1;
}

bool HasSubstr(const char *haystack, const char *needle)
{
    return haystack && needle && strstr(haystack, needle) != NULL;
}

bool IsHiDetailVehicleCallback(RpAtomicCallBackRender cb)
{
    return cb == CVisibilityPlugins::RenderVehicleHiDetailCB || cb == CVisibilityPlugins::RenderVehicleHiDetailAlphaCB;
}

bool IsValidStaticCarGeometry(const RpGeometry *geom)
{
    GPU_Primitive_t unused = GPU_TRIANGLES;
    if (!geom || geom->numVertices <= 0 || geom->numVertices > 0xFFFF || !geom->mesh || !geom->mesh->numMeshes)
        return false;
    if (!geom->morphTarget || !geom->morphTarget[0].verts)
        return false;
    if (RpGeometryGetNumMorphTargets((RpGeometry *)geom) != 1 || RpSkinGeometryGetSkin((RpGeometry *)geom) != NULL)
        return false;
    if ((geom->flags & rpGEOMETRYNATIVE) || (geom->mesh->flags & rpMESHHEADERUNINDEXED))
        return false;
    return MeshPrimitive(geom->mesh->flags, &unused);
}

int FrameFirstHierId(const RwFrame *frame, const RwFrame *clumpFrame)
{
    const RwFrame *cur = frame;
    int depth = 0;
    while (cur && cur != clumpFrame && depth < 32) {
        const int hid = (int)CVisibilityPlugins::GetFrameHierarchyId((RwFrame *)cur);
        if (hid != 0)
            return hid;
        cur = RwFrameGetParent((RwFrame *)cur);
        depth++;
    }
    return 0;
}

bool FrameToClumpTransform(const RwFrame *frame, const RwFrame *clumpFrame, RwUInt32 allowedMask, RwMatrix *outMat,
                           int *outFirstHierId, int *outOwnHierId, bool *outHasMovingAncestor)
{
    if (!frame || !clumpFrame)
        return false;
    RwMatrixSetIdentityMacro(outMat);
    *outFirstHierId = 0;
    *outOwnHierId = (int)CVisibilityPlugins::GetFrameHierarchyId((RwFrame *)frame);
    *outHasMovingAncestor = false;
    const RwFrame *cur = frame;
    int depth = 0;
    while (cur && cur != clumpFrame && depth < 32) {
        const int hid = (int)CVisibilityPlugins::GetFrameHierarchyId((RwFrame *)cur);
        if (hid != 0) {
            if (*outFirstHierId == 0) {
                *outFirstHierId = hid;
            } else if (hid != CAR_CHASSIS && (allowedMask & PortVehicleBatchNodeBit(hid)) == 0u) {
                *outHasMovingAncestor = true;
            }
        }
        if (PortVehicleBatchIsMovingNode(hid))
            *outHasMovingAncestor = true;
        RwMatrix combined;
        RwMatrixMultiply(&combined, outMat, RwFrameGetMatrix((RwFrame *)cur));
        *outMat = combined;
        cur = RwFrameGetParent((RwFrame *)cur);
        depth++;
    }
    return cur == clumpFrame;
}

void RwMatrixTo4x3(const RwMatrix *m, float out[4][3])
{
    out[0][0] = m->right.x;
    out[0][1] = m->right.y;
    out[0][2] = m->right.z;
    out[1][0] = m->up.x;
    out[1][1] = m->up.y;
    out[1][2] = m->up.z;
    out[2][0] = m->at.x;
    out[2][1] = m->at.y;
    out[2][2] = m->at.z;
    out[3][0] = m->pos.x;
    out[3][1] = m->pos.y;
    out[3][2] = m->pos.z;
}

struct BatchCandidate {
    RpAtomic *atomic;
    RwInt32 hierId;
    RwMatrix clumpMat;
};

struct ClumpBatchScan {
    const RwFrame *clumpFrame;
    RwUInt32 allowedMask;
    RwUInt32 clumpPanelMask;
    RpAtomic *chassisAtomic;
    RwMatrix chassisClumpMat;
    RwUInt32 chassisFound;
    bool aborted;
    BatchCandidate candidates[PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP];
    RwUInt16 candidateCount;
};

RpAtomic *ScanClumpAtomicsCB(RpAtomic *atomic, void *data)
{
    ClumpBatchScan *scan = (ClumpBatchScan *)data;
    const RwInt32 atomicId = CVisibilityPlugins::GetAtomicId(atomic);
    if ((atomicId & VEHICLE_ATOMIC_UPGRADE) || CVisibilityPlugins::GetModelInfoIndex(atomic) != -1) {
        scan->aborted = true;
        return NULL;
    }
    if (!IsHiDetailVehicleCallback(RpAtomicGetRenderCallBack(atomic)))
        return atomic;
    if (GetPipelineID(atomic) != CUSTOM_CAR_ENVMAP_PIPE_ID)
        return atomic;
    const RwFrame *frame = RpAtomicGetFrame(atomic);
    if (!frame || HasSubstr(GetFrameNodeName((RwFrame *)frame), "_vlo"))
        return atomic;

    const int quickHierId = FrameFirstHierId(frame, scan->clumpFrame);
    if (quickHierId == 0)
        return atomic;

    if ((atomicId & VEHICLE_ATOMIC_OK) && PortVehicleBatchIsStaticPanelNode(quickHierId))
        scan->clumpPanelMask |= PortVehicleBatchNodeBit(quickHierId);

    if (!(RpAtomicGetFlags(atomic) & rpATOMICRENDER))
        return atomic;
    if (atomicId & VEHICLE_ATOMIC_DAMAGED)
        return atomic;

    if (quickHierId == CAR_CHASSIS) {
        // Leave cloned extras parented under chassis unbatched so they render independently.
        if ((int)CVisibilityPlugins::GetFrameHierarchyId((RwFrame *)frame) != CAR_CHASSIS)
            return atomic;
    } else if (!(atomicId & VEHICLE_ATOMIC_OK) || !PortVehicleBatchIsStaticPanelNode(quickHierId) ||
               (scan->allowedMask & PortVehicleBatchNodeBit(quickHierId)) == 0u) {
        return atomic;
    }

    RwMatrix clumpMat;
    int hierId = 0;
    int ownHierId = 0;
    bool moving = false;
    if (!FrameToClumpTransform(frame, scan->clumpFrame, scan->allowedMask, &clumpMat, &hierId, &ownHierId, &moving))
        return atomic;
    if (moving)
        return atomic;
    if (hierId == CAR_CHASSIS) {
        if (ownHierId != CAR_CHASSIS)
            return atomic;
        scan->chassisFound++;
        if (scan->chassisFound > 1 || !IsValidStaticCarGeometry(RpAtomicGetGeometry(atomic))) {
            scan->aborted = true;
            return NULL;
        }
        scan->chassisAtomic = atomic;
        scan->chassisClumpMat = clumpMat;
        return atomic;
    }
    if ((atomicId & VEHICLE_ATOMIC_OK) && PortVehicleBatchIsStaticPanelNode(hierId) &&
        (scan->allowedMask & PortVehicleBatchNodeBit(hierId)) != 0u &&
        IsValidStaticCarGeometry(RpAtomicGetGeometry(atomic))) {
        if (scan->candidateCount >= PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP) {
            scan->aborted = true;
            return NULL;
        }
        BatchCandidate &cand = scan->candidates[scan->candidateCount++];
        cand.atomic = atomic;
        cand.hierId = hierId;
        cand.clumpMat = clumpMat;
    }
    return atomic;
}

bool ProcessMeshTriangles(GPU_Primitive_t prim, const RwUInt16 *in, RwUInt32 numIndices, RwUInt32 numSrcVerts,
                          RwInt32 *vertRemap, RwUInt32 *inOutVertCount, RwUInt16 *dstIndices, RwUInt32 *outUsedIndices)
{
    RwUInt32 used = 0;
    if (prim == GPU_TRIANGLES) {
        for (RwUInt32 i = 0; i + 2 < numIndices; i += 3) {
            RwUInt16 a = in[i];
            RwUInt16 b = in[i + 1];
            RwUInt16 c = in[i + 2];
            if (a >= numSrcVerts || b >= numSrcVerts || c >= numSrcVerts)
                return false;
            if (dstIndices) {
                dstIndices[used] = (RwUInt16)vertRemap[a];
                dstIndices[used + 1] = (RwUInt16)vertRemap[b];
                dstIndices[used + 2] = (RwUInt16)vertRemap[c];
            } else if (vertRemap) {
                if (vertRemap[a] < 0)
                    vertRemap[a] = (RwInt32)(*inOutVertCount)++;
                if (vertRemap[b] < 0)
                    vertRemap[b] = (RwInt32)(*inOutVertCount)++;
                if (vertRemap[c] < 0)
                    vertRemap[c] = (RwInt32)(*inOutVertCount)++;
            }
            used += 3;
        }
        *outUsedIndices = used;
        return true;
    }
    if (prim == GPU_TRIANGLE_STRIP || prim == GPU_TRIANGLE_FAN) {
        for (RwUInt32 i = 0; i + 2 < numIndices; i++) {
            RwUInt16 a = (prim == GPU_TRIANGLE_FAN) ? in[0] : in[i];
            RwUInt16 b = in[i + 1];
            RwUInt16 c = in[i + 2];
            if (a >= numSrcVerts || b >= numSrcVerts || c >= numSrcVerts)
                return false;
            if (a == b || b == c || a == c)
                continue;
            if (prim == GPU_TRIANGLE_STRIP && (i & 1)) {
                RwUInt16 swap = a;
                a = b;
                b = swap;
            }
            if (dstIndices) {
                dstIndices[used] = (RwUInt16)vertRemap[a];
                dstIndices[used + 1] = (RwUInt16)vertRemap[b];
                dstIndices[used + 2] = (RwUInt16)vertRemap[c];
            } else if (vertRemap) {
                if (vertRemap[a] < 0)
                    vertRemap[a] = (RwInt32)(*inOutVertCount)++;
                if (vertRemap[b] < 0)
                    vertRemap[b] = (RwInt32)(*inOutVertCount)++;
                if (vertRemap[c] < 0)
                    vertRemap[c] = (RwInt32)(*inOutVertCount)++;
            }
            used += 3;
        }
        *outUsedIndices = used;
        return true;
    }
    return false;
}

BatchMeshKind ComputeBatchMeshKey(const RpGeometry *geom, const RpMesh *rpMesh, RwUInt32 chassisGeomFlags,
                                  bool dontRenderAlpha, PortVehicleBatchMaterialKey *outKey, GPU_Primitive_t *outPrim,
                                  RwUInt32 *outExpIndices, bool *outVertexAlpha)
{
    *outVertexAlpha = false;
    RpMaterial *mat = rpMesh->material;
    if (!mat || !rpMesh->indices || rpMesh->numIndices == 0 || geom->numVertices <= 0 || geom->numVertices > 0xFFFF)
        return BATCH_MESH_UNMERGED;
    if (!MeshPrimitive(geom->mesh->flags, outPrim))
        return BATCH_MESH_UNMERGED;
    if (!ProcessMeshTriangles(*outPrim, rpMesh->indices, rpMesh->numIndices, (RwUInt32)geom->numVertices, NULL, NULL,
                              NULL, outExpIndices) ||
        *outExpIndices < 3) {
        return BATCH_MESH_UNMERGED;
    }

    const BatchMaterialEntry *meta = LookupMaterialMeta(mat);
    RwUInt8 paintRole = meta ? meta->paintRole : (RwUInt8)PORT_VEH_PAINT_NONE;
    RwUInt8 texRole = meta ? meta->texRole : (RwUInt8)PORT_VEH_TEX_REGULAR;
    RwUInt8 basePassMask = meta ? meta->passMask : (RwUInt8)(CARFX_GET_PASS_CFG(mat) & CARFX_PASS_BITS);
    RwUInt32 baseColorRGBA = 0;
    if (meta) {
        baseColorRGBA = meta->baseColor;
    } else {
        memcpy(&baseColorRGBA, &mat->color, sizeof(baseColorRGBA));
    }
    RwRGBA baseCol;
    memcpy(&baseCol, &baseColorRGBA, sizeof(baseCol));

    bool hasVertexAlpha = false;
    if ((geom->flags & rpGEOMETRYPRELIT) && geom->preLitLum) {
        for (RwUInt32 j = 0; j < rpMesh->numIndices; j++) {
            RwUInt16 idx = rpMesh->indices[j];
            if (idx < (RwUInt16)geom->numVertices && geom->preLitLum[idx].alpha != 255) {
                hasVertexAlpha = true;
                break;
            }
        }
    }

    BatchMeshKind kind = BATCH_MESH_UNMERGED;
    if (baseCol.alpha == 255 && mat->color.alpha == 255 && !hasVertexAlpha) {
        bool hasTexAlpha = false;
        if (geom->flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) {
            if (mat->texture && PortRenderTextureAlpha(mat->texture)) {
                hasTexAlpha = true;
            } else if (PortVehicleBatchIsLightRole(paintRole)) {
                RwTexture *lightsTex =
                    vehicleTxd ? RwTexDictionaryFindNamedTexture(vehicleTxd, "vehiclelights128") : NULL;
                RwTexture *lightsOnTex =
                    vehicleTxd ? RwTexDictionaryFindNamedTexture(vehicleTxd, "vehiclelightson128") : NULL;
                if ((lightsTex && PortRenderTextureAlpha(lightsTex)) ||
                    (lightsOnTex && PortRenderTextureAlpha(lightsOnTex))) {
                    hasTexAlpha = true;
                }
            }
        }
        if (!hasTexAlpha)
            kind = BATCH_MESH_OPAQUE;
    } else if (baseCol.alpha > 0 && baseCol.alpha < 255) {
        if (mat->color.alpha > 0 && mat->color.alpha < 255)
            kind = BATCH_MESH_ALPHA;
        else if (dontRenderAlpha && meta != NULL && mat->color.alpha == 0)
            kind = BATCH_MESH_ALPHA;
    }

    if (kind == BATCH_MESH_UNMERGED)
        return BATCH_MESH_UNMERGED;

    // Keep envmap2 meshes unmerged when panel and chassis disagree on second UV sets.
    if (basePassMask & PORT_VEH_PASS_ENVMAP2) {
        if ((geom->flags & rpGEOMETRYTEXTURED2) != (chassisGeomFlags & rpGEOMETRYTEXTURED2))
            return BATCH_MESH_UNMERGED;
        if ((geom->flags & rpGEOMETRYTEXTURED2) && (geom->numTexCoordSets <= 1 || !geom->texCoords[1]))
            return BATCH_MESH_UNMERGED;
    }

    const float baseAmbient = meta ? meta->baseAmbient : mat->surfaceProps.ambient;
    const float baseDiffuse = meta ? meta->baseDiffuse : mat->surfaceProps.diffuse;
    const uintptr_t baseTexPtr = meta ? (uintptr_t)meta->baseTexture : (uintptr_t)mat->texture;
    CustomEnvMapPipeMaterialData *envData =
        (CCustomCarEnvMapPipeline::ms_envMapPluginOffset >= 0) ? ENVMAPPIPEDATAPTR(mat) : NULL;
    RwTexture *specTex = (basePassMask & PORT_VEH_PASS_SPECMAP) ? CCustomCarEnvMapPipeline::GetFxSpecTexture(mat) : NULL;
    const float specVal =
        (basePassMask & PORT_VEH_PASS_SPECMAP) ? CCustomCarEnvMapPipeline::GetFxSpecSpecularity(mat) : 0.0f;

    *outKey = PortVehicleBatchMakeMaterialKey(
        (uintptr_t)mat->texture, baseTexPtr, envData ? (uintptr_t)envData->pEnvTexture : 0u, (uintptr_t)specTex,
        baseColorRGBA, geom->flags, baseAmbient, baseDiffuse, specVal, paintRole, texRole, basePassMask,
        envData ? (RwUInt8)envData->cfEnvScaleX : 0u, envData ? (RwUInt8)envData->cfEnvScaleY : 0u,
        envData ? (RwUInt8)envData->cfEnvTransSclX : 0u, envData ? (RwUInt8)envData->cfEnvTransSclY : 0u,
        envData ? envData->cfShininess : 0u);
    *outVertexAlpha = hasVertexAlpha;
    return kind;
}

void EmitTransformedVertices(const RpGeometry *geom, bool isIdentity, const float relMat4x3[4][3],
                             const RwInt32 *vertRemap, PortWorldVertex *dstVerts)
{
    const bool hasNormals = (geom->flags & rpGEOMETRYNORMALS) && geom->morphTarget[0].normals != NULL;
    const bool hasPrelit = (geom->flags & rpGEOMETRYPRELIT) && geom->preLitLum != NULL;
    const bool hasUV0 = geom->numTexCoordSets > 0 && geom->texCoords[0] != NULL;
    const bool hasUV1 = (geom->flags & rpGEOMETRYTEXTURED2) && geom->numTexCoordSets > 1 && geom->texCoords[1] != NULL;
    for (RwInt32 v = 0; v < geom->numVertices; v++) {
        const RwInt32 remap = vertRemap[v];
        if (remap < 0)
            continue;
        PortWorldVertex &dst = dstVerts[remap];
        const RwV3d &srcPos = geom->morphTarget[0].verts[v];
        if (isIdentity) {
            dst.position[0] = srcPos.x;
            dst.position[1] = srcPos.y;
            dst.position[2] = srcPos.z;
        } else {
            const float inPos[3] = {srcPos.x, srcPos.y, srcPos.z};
            PortVehicleBatchTransformPoint(relMat4x3, inPos, dst.position);
        }
        dst.texCoord[0] = hasUV0 ? geom->texCoords[0][v].u : 0.0f;
        dst.texCoord[1] = hasUV0 ? geom->texCoords[0][v].v : 0.0f;
        dst.color = hasPrelit ? geom->preLitLum[v] : OPAQUE_BLACK;
        dst.night = dst.color;
        if (hasUV1) {
            const RwUInt16 u = PackCoordinate(geom->texCoords[1][v].u);
            const RwUInt16 wv = PackCoordinate(geom->texCoords[1][v].v);
            dst.night.red = (RwUInt8)u;
            dst.night.green = (RwUInt8)(u >> 8);
            dst.night.blue = (RwUInt8)wv;
            dst.night.alpha = (RwUInt8)(wv >> 8);
        }
        if (hasNormals) {
            const RwV3d &srcN = geom->morphTarget[0].normals[v];
            if (isIdentity) {
                dst.normal[0] = PackNormal(srcN.x);
                dst.normal[1] = PackNormal(srcN.y);
                dst.normal[2] = PackNormal(srcN.z);
            } else {
                const float inNorm[3] = {srcN.x, srcN.y, srcN.z};
                float outNorm[3];
                PortVehicleBatchTransformNormal(relMat4x3, inNorm, outNorm);
                dst.normal[0] = PackNormal(outNorm[0]);
                dst.normal[1] = PackNormal(outNorm[1]);
                dst.normal[2] = PackNormal(outNorm[2]);
            }
        } else {
            dst.normal[0] = dst.normal[1] = dst.normal[2] = 0;
        }
        dst.normal[3] = 0;
    }
}

void EmitTransformedPackedVertices(const RpGeometry *geom, bool isIdentity, const float relMat4x3[4][3],
                                   const RwInt32 *vertRemap, const PortWorldPackTransform &pack,
                                   PortWorldPackedNormalVertex *dstVerts)
{
    const bool hasNormals = (geom->flags & rpGEOMETRYNORMALS) && geom->morphTarget[0].normals != NULL;
    const bool hasPrelit = (geom->flags & rpGEOMETRYPRELIT) && geom->preLitLum != NULL;
    const bool hasUV0 = geom->numTexCoordSets > 0 && geom->texCoords[0] != NULL;
    const bool hasUV1 = (geom->flags & rpGEOMETRYTEXTURED2) && geom->numTexCoordSets > 1 && geom->texCoords[1] != NULL;
    for (RwInt32 v = 0; v < geom->numVertices; v++) {
        const RwInt32 remap = vertRemap[v];
        if (remap < 0)
            continue;
        PortWorldPackedNormalVertex &dst = dstVerts[remap];
        const RwV3d &srcPos = geom->morphTarget[0].verts[v];
        float pos[3];
        if (isIdentity) {
            pos[0] = srcPos.x;
            pos[1] = srcPos.y;
            pos[2] = srcPos.z;
        } else {
            const float inPos[3] = {srcPos.x, srcPos.y, srcPos.z};
            PortVehicleBatchTransformPoint(relMat4x3, inPos, pos);
        }
        dst.position[0] = PortWorldPackShort(pos[0], pack.posOffset[0], pack.posScale[0]);
        dst.position[1] = PortWorldPackShort(pos[1], pack.posOffset[1], pack.posScale[1]);
        dst.position[2] = PortWorldPackShort(pos[2], pack.posOffset[2], pack.posScale[2]);
        dst.position[3] = 0;
        const float u0 = hasUV0 ? geom->texCoords[0][v].u : 0.0f;
        const float v0 = hasUV0 ? geom->texCoords[0][v].v : 0.0f;
        dst.texCoord[0] = PortWorldPackShort(u0, pack.uvOffset[0], pack.uvScale[0]);
        dst.texCoord[1] = PortWorldPackShort(v0, pack.uvOffset[1], pack.uvScale[1]);
        dst.color = hasPrelit ? geom->preLitLum[v] : OPAQUE_BLACK;
        dst.night = dst.color;
        if (hasUV1) {
            const RwUInt16 u = PackCoordinate(geom->texCoords[1][v].u);
            const RwUInt16 wv = PackCoordinate(geom->texCoords[1][v].v);
            dst.night.red = (RwUInt8)u;
            dst.night.green = (RwUInt8)(u >> 8);
            dst.night.blue = (RwUInt8)wv;
            dst.night.alpha = (RwUInt8)(wv >> 8);
        }
        if (hasNormals) {
            const RwV3d &srcN = geom->morphTarget[0].normals[v];
            if (isIdentity) {
                dst.normal[0] = PackNormal(srcN.x);
                dst.normal[1] = PackNormal(srcN.y);
                dst.normal[2] = PackNormal(srcN.z);
            } else {
                const float inNorm[3] = {srcN.x, srcN.y, srcN.z};
                float outNorm[3];
                PortVehicleBatchTransformNormal(relMat4x3, inNorm, outNorm);
                dst.normal[0] = PackNormal(outNorm[0]);
                dst.normal[1] = PackNormal(outNorm[1]);
                dst.normal[2] = PackNormal(outNorm[2]);
            }
        } else {
            dst.normal[0] = dst.normal[1] = dst.normal[2] = 0;
        }
        dst.normal[3] = 0;
    }
}

struct TempBuildSource {
    RpAtomic *atomic;
    RpGeometry *geometry;
    RwInt32 hierId;
    RwUInt32 panelBit;
    bool isIdentity;
    bool dontRenderAlpha;
    float relMat4x3[4][3];
    GPU_Primitive_t primitive;
    RwUInt16 numMeshes;
    RwUInt16 sourceDraws;
    RwUInt16 unmergedDraws;
    RwUInt16 mergedAlphaDraws;
    RwUInt8 *mergedMeshFlags;
    RwUInt32 unmergedTriangles;
    RwUInt32 mergedTriangles;
    RwUInt32 mergedOpaqueTriangles;
    RwUInt32 mergedAlphaTriangles;
    bool hasUnmergedMeshes;
    RwInt32 *vertRemap;
};

struct TempMeshItem {
    RwUInt16 sourceIndex;
    RwUInt16 meshIndex;
    RwUInt32 expIndices;
    RwUInt32 triangles;
    RwInt32 groupIndex;
    RwUInt8 kind;
    bool vertexAlpha;
};

struct TempMergeGroup {
    PortVehicleBatchMaterialKey key;
    RpMaterial *repMaterial;
    RwUInt32 totalIndices;
    RwUInt32 originalIndex;
    RwUInt8 kind;
    bool vertexAlpha;
};

struct PanelBatchBuildScratch {
    TempBuildSource sources[1 + PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP];
    TempMeshItem *items;
    RwUInt32 itemsCap;
    TempMergeGroup *groups;
    RwUInt32 groupsCap;
    RwUInt32 *oldToNew;
    RwUInt32 oldToNewCap;
    RwInt32 *vertRemap;
    RwUInt32 vertRemapCap;
    RwUInt8 *meshFlags;
    RwUInt32 meshFlagsCap;
};

PanelBatchBuildScratch panelBatchScratch;

bool EnsureScratchBuffer(void **ptr, RwUInt32 *cap, RwUInt32 needed, RwUInt32 minCap, size_t elemSize)
{
    if (needed <= *cap && *ptr != NULL)
        return true;
    RwUInt32 nextCap = *cap ? *cap : minCap;
    while (nextCap < needed) {
        if (nextCap > 0x3FFFFFFFu)
            return false;
        nextCap *= 2u;
    }
    void *next = realloc(*ptr, (size_t)nextCap * elemSize);
    if (!next)
        return false;
    *ptr = next;
    *cap = nextCap;
    return true;
}

void PreallocatePanelBatchScratch()
{
    EnsureScratchBuffer((void **)&panelBatchScratch.items, &panelBatchScratch.itemsCap, PANEL_SCRATCH_MIN_ITEMS,
                        PANEL_SCRATCH_MIN_ITEMS, sizeof(TempMeshItem));
    EnsureScratchBuffer((void **)&panelBatchScratch.groups, &panelBatchScratch.groupsCap, PANEL_SCRATCH_MIN_GROUPS,
                        PANEL_SCRATCH_MIN_GROUPS, sizeof(TempMergeGroup));
    EnsureScratchBuffer((void **)&panelBatchScratch.oldToNew, &panelBatchScratch.oldToNewCap, PANEL_SCRATCH_MIN_GROUPS,
                        PANEL_SCRATCH_MIN_GROUPS, sizeof(RwUInt32));
    EnsureScratchBuffer((void **)&panelBatchScratch.vertRemap, &panelBatchScratch.vertRemapCap, PANEL_SCRATCH_MIN_VERTS,
                        PANEL_SCRATCH_MIN_VERTS, sizeof(RwInt32));
    EnsureScratchBuffer((void **)&panelBatchScratch.meshFlags, &panelBatchScratch.meshFlagsCap, PANEL_SCRATCH_MIN_ITEMS,
                        PANEL_SCRATCH_MIN_ITEMS, sizeof(RwUInt8));
}

void FreePanelBatchScratch()
{
    free(panelBatchScratch.items);
    free(panelBatchScratch.groups);
    free(panelBatchScratch.oldToNew);
    free(panelBatchScratch.vertRemap);
    free(panelBatchScratch.meshFlags);
    memset(&panelBatchScratch, 0, sizeof(panelBatchScratch));
}

inline size_t AlignUp8(size_t n)
{
    return (n + 7u) & ~(size_t)7u;
}

bool ComputePanelBatchPackBounds(const TempBuildSource *sources, RwUInt16 numSources, PortWorldPackTransform *outPack)
{
    PortWorldPackIdentity(outPack);
    bool anyHasUV0 = false;
    for (RwUInt16 s = 0; s < numSources; s++) {
        if (sources[s].mergedTriangles == 0)
            continue;
        const RpGeometry *geom = sources[s].geometry;
        if (geom->numTexCoordSets > 0 && geom->texCoords[0] != NULL) {
            anyHasUV0 = true;
            break;
        }
    }

    bool hasPos = false;
    bool hasUV = false;
    float minP[3] = {0.0f, 0.0f, 0.0f};
    float maxP[3] = {0.0f, 0.0f, 0.0f};
    float minU[2] = {0.0f, 0.0f};
    float maxU[2] = {0.0f, 0.0f};

    for (RwUInt16 s = 0; s < numSources; s++) {
        if (sources[s].mergedTriangles == 0)
            continue;
        const RpGeometry *geom = sources[s].geometry;
        const RwInt32 *vertRemap = sources[s].vertRemap;
        const bool isIdentity = sources[s].isIdentity;
        const bool srcHasUV0 = geom->numTexCoordSets > 0 && geom->texCoords[0] != NULL;
        for (RwInt32 v = 0; v < geom->numVertices; v++) {
            if (vertRemap[v] < 0)
                continue;
            const RwV3d &srcPos = geom->morphTarget[0].verts[v];
            float pos[3];
            if (isIdentity) {
                pos[0] = srcPos.x;
                pos[1] = srcPos.y;
                pos[2] = srcPos.z;
            } else {
                const float inPos[3] = {srcPos.x, srcPos.y, srcPos.z};
                PortVehicleBatchTransformPoint(sources[s].relMat4x3, inPos, pos);
            }
            for (int a = 0; a < 3; a++) {
                if (!PortWorldPackFinite(pos[a]))
                    return false;
                if (!hasPos) {
                    minP[a] = maxP[a] = pos[a];
                } else {
                    if (pos[a] < minP[a])
                        minP[a] = pos[a];
                    if (pos[a] > maxP[a])
                        maxP[a] = pos[a];
                }
            }
            hasPos = true;
            if (anyHasUV0) {
                const float uv[2] = {srcHasUV0 ? geom->texCoords[0][v].u : 0.0f,
                                     srcHasUV0 ? geom->texCoords[0][v].v : 0.0f};
                for (int a = 0; a < 2; a++) {
                    if (!PortWorldPackFinite(uv[a]))
                        return false;
                    if (!hasUV) {
                        minU[a] = maxU[a] = uv[a];
                    } else {
                        if (uv[a] < minU[a])
                            minU[a] = uv[a];
                        if (uv[a] > maxU[a])
                            maxU[a] = uv[a];
                    }
                }
                hasUV = true;
            }
        }
    }
    if (!hasPos)
        return false;
    return PortVehicleBatchFinalizePackBounds(minP, maxP, anyHasUV0 && hasUV, minU, maxU, outPack);
}

bool PanelBatchGroupLess(const TempMergeGroup &a, const TempMergeGroup &b)
{
    if (a.kind != b.kind)
        return a.kind < b.kind;
    return PortVehicleBatchGroupKeyLess(a.key, a.originalIndex, b.key, b.originalIndex);
}

PanelBatch *BuildPanelBatch(RpAtomic *chassisAtomic, const ClumpBatchScan &scan)
{
    RpGeometry *chassisGeom = RpAtomicGetGeometry(chassisAtomic);
    if (!chassisGeom || chassisGeom->lockedSinceLastInst != 0)
        return NULL;
    const RwInt32 chassisAtomicId = CVisibilityPlugins::GetAtomicId(chassisAtomic);
    if (chassisAtomicId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)
        return NULL;

    RwMatrix invChassisClump;
    if (!RwMatrixInvert(&invChassisClump, &scan.chassisClumpMat))
        return NULL;

    const RwUInt16 maxSources = (RwUInt16)(1 + scan.candidateCount);
    TempBuildSource *sources = panelBatchScratch.sources;
    memset(sources, 0, (size_t)maxSources * sizeof(TempBuildSource));

    RwUInt16 numSources = 0;
    sources[numSources].atomic = chassisAtomic;
    sources[numSources].geometry = chassisGeom;
    sources[numSources].hierId = CAR_CHASSIS;
    sources[numSources].panelBit = PortVehicleBatchNodeBit(CAR_CHASSIS);
    sources[numSources].isIdentity = true;
    sources[numSources].dontRenderAlpha = (chassisAtomicId & VEHICLE_ATOMIC_DONTRENDERALPHA) != 0;
    numSources++;

    for (RwUInt16 c = 0; c < scan.candidateCount; c++) {
        const BatchCandidate &cand = scan.candidates[c];
        RpGeometry *pg = RpAtomicGetGeometry(cand.atomic);
        if (!pg || pg->lockedSinceLastInst != 0)
            continue;
        if (!PortVehicleBatchGeomFlagsCompatible(pg->flags, chassisGeom->flags))
            continue;
        const RwInt32 candId = CVisibilityPlugins::GetAtomicId(cand.atomic);
        if (candId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)
            continue;
        RwMatrix relMat;
        RwMatrixMultiply(&relMat, &cand.clumpMat, &invChassisClump);
        float rel4x3[4][3];
        RwMatrixTo4x3(&relMat, rel4x3);
        if (PortVehicleBatchMatrixDeterminant3x3(rel4x3) <= 1e-6f)
            continue;
        sources[numSources].atomic = cand.atomic;
        sources[numSources].geometry = pg;
        sources[numSources].hierId = cand.hierId;
        sources[numSources].panelBit = PortVehicleBatchNodeBit(cand.hierId);
        sources[numSources].isIdentity = false;
        sources[numSources].dontRenderAlpha = (candId & VEHICLE_ATOMIC_DONTRENDERALPHA) != 0;
        memcpy(sources[numSources].relMat4x3, rel4x3, sizeof(rel4x3));
        numSources++;
    }

    if (numSources < 2)
        return NULL;

    // Sort panels by hierarchy ID so each panel's triangles stay contiguous per material bucket.
    for (RwUInt16 i = 2; i < numSources; i++) {
        TempBuildSource key = sources[i];
        RwUInt16 j = i;
        while (j > 1 && sources[j - 1].hierId > key.hierId) {
            sources[j] = sources[j - 1];
            j--;
        }
        sources[j] = key;
    }

    RwUInt32 builtCandidateMask = 0u;
    RwUInt32 maxItems = 0;
    RwUInt32 totalSrcVerts = 0;
    for (RwUInt16 s = 0; s < numSources; s++) {
        builtCandidateMask |= sources[s].panelBit;
        maxItems += sources[s].geometry->mesh->numMeshes;
        totalSrcVerts += (RwUInt32)sources[s].geometry->numVertices;
    }
    if (maxItems == 0 || totalSrcVerts == 0)
        return NULL;

    if (!EnsureScratchBuffer((void **)&panelBatchScratch.items, &panelBatchScratch.itemsCap, maxItems,
                             PANEL_SCRATCH_MIN_ITEMS, sizeof(TempMeshItem)) ||
        !EnsureScratchBuffer((void **)&panelBatchScratch.groups, &panelBatchScratch.groupsCap, maxItems,
                             PANEL_SCRATCH_MIN_GROUPS, sizeof(TempMergeGroup)) ||
        !EnsureScratchBuffer((void **)&panelBatchScratch.oldToNew, &panelBatchScratch.oldToNewCap, maxItems,
                             PANEL_SCRATCH_MIN_GROUPS, sizeof(RwUInt32)) ||
        !EnsureScratchBuffer((void **)&panelBatchScratch.vertRemap, &panelBatchScratch.vertRemapCap, totalSrcVerts,
                             PANEL_SCRATCH_MIN_VERTS, sizeof(RwInt32)) ||
        !EnsureScratchBuffer((void **)&panelBatchScratch.meshFlags, &panelBatchScratch.meshFlagsCap, maxItems,
                             PANEL_SCRATCH_MIN_ITEMS, sizeof(RwUInt8))) {
        return NULL;
    }

    TempMeshItem *items = panelBatchScratch.items;
    TempMergeGroup *groups = panelBatchScratch.groups;
    memset(panelBatchScratch.meshFlags, 0, maxItems * sizeof(RwUInt8));
    for (RwUInt32 v = 0; v < totalSrcVerts; v++)
        panelBatchScratch.vertRemap[v] = -1;

    RwUInt32 numItems = 0;
    RwUInt32 numGroups = 0;
    RwUInt16 totalOpaqueSourceDraws = 0;
    RwUInt16 totalAlphaSourceDraws = 0;
    RwUInt32 totalMergedIndices = 0;
    RwUInt32 totalMergedVerts = 0;
    RwUInt32 flagOffset = 0;
    RwUInt32 vertOffset = 0;
    bool ok = true;

    for (RwUInt16 s = 0; s < numSources && ok; s++) {
        RpGeometry *g = sources[s].geometry;
        const RpMeshHeader *header = g->mesh;
        const RpMesh *rpMeshes = FirstMesh(header);
        sources[s].numMeshes = header->numMeshes;
        sources[s].mergedMeshFlags = panelBatchScratch.meshFlags + flagOffset;
        sources[s].vertRemap = panelBatchScratch.vertRemap + vertOffset;
        flagOffset += header->numMeshes;
        vertOffset += (RwUInt32)g->numVertices;
        if (!MeshPrimitive(header->flags, &sources[s].primitive)) {
            ok = false;
            break;
        }

        for (RwUInt16 m = 0; m < header->numMeshes; m++) {
            const RpMesh &rm = rpMeshes[m];
            if (rm.material && rm.numIndices > 0)
                sources[s].sourceDraws++;
            PortVehicleBatchMaterialKey key;
            GPU_Primitive_t prim = GPU_TRIANGLES;
            RwUInt32 expIndices = 0;
            bool meshVertexAlpha = false;
            const BatchMeshKind kind =
                ComputeBatchMeshKey(g, &rm, chassisGeom->flags, sources[s].dontRenderAlpha, &key, &prim, &expIndices,
                                    &meshVertexAlpha);
            if (kind != BATCH_MESH_UNMERGED) {
                RwInt32 found = -1;
                for (RwUInt32 k = 0; k < numGroups; k++) {
                    if (groups[k].kind == (RwUInt8)kind && PortVehicleBatchMaterialKeyEqual(groups[k].key, key)) {
                        found = (RwInt32)k;
                        break;
                    }
                }
                if (found < 0) {
                    found = (RwInt32)numGroups++;
                    groups[found].key = key;
                    groups[found].repMaterial = rm.material;
                    groups[found].totalIndices = 0;
                    groups[found].originalIndex = (RwUInt32)found;
                    groups[found].kind = (RwUInt8)kind;
                    groups[found].vertexAlpha = meshVertexAlpha;
                } else if (meshVertexAlpha) {
                    groups[found].vertexAlpha = true;
                }
                TempMeshItem &item = items[numItems++];
                item.sourceIndex = s;
                item.meshIndex = m;
                item.expIndices = expIndices;
                item.triangles = expIndices / 3;
                item.groupIndex = found;
                item.kind = (RwUInt8)kind;
                item.vertexAlpha = meshVertexAlpha;
                groups[found].totalIndices += expIndices;
                totalMergedIndices += expIndices;
                sources[s].mergedMeshFlags[m] = (RwUInt8)kind;
                sources[s].mergedTriangles += item.triangles;
                if (kind == BATCH_MESH_OPAQUE) {
                    sources[s].mergedOpaqueTriangles += item.triangles;
                    totalOpaqueSourceDraws++;
                } else {
                    sources[s].mergedAlphaTriangles += item.triangles;
                    sources[s].mergedAlphaDraws++;
                    totalAlphaSourceDraws++;
                }

                RwUInt32 mappedUnused = 0;
                if (!ProcessMeshTriangles(prim, rm.indices, rm.numIndices, (RwUInt32)g->numVertices,
                                          sources[s].vertRemap, &totalMergedVerts, NULL, &mappedUnused) ||
                    totalMergedVerts > 0xFFFFu) {
                    ok = false;
                    break;
                }
            } else if (rm.material && rm.numIndices > 0) {
                sources[s].hasUnmergedMeshes = true;
                sources[s].unmergedDraws++;
                RwUInt32 expUnmerged = 0;
                GPU_Primitive_t unmergedPrim = GPU_TRIANGLES;
                if (MeshPrimitive(header->flags, &unmergedPrim) &&
                    ProcessMeshTriangles(unmergedPrim, rm.indices, rm.numIndices, (RwUInt32)g->numVertices, NULL, NULL,
                                         NULL, &expUnmerged)) {
                    sources[s].unmergedTriangles += expUnmerged / 3;
                }
            }
        }
    }

    RwUInt16 mergedPanelCount = 0;
    RwUInt16 mergedAlphaPanelCount = 0;
    for (RwUInt16 s = 1; s < numSources; s++) {
        if (sources[s].mergedTriangles > 0)
            mergedPanelCount++;
        if (sources[s].mergedAlphaTriangles > 0)
            mergedAlphaPanelCount++;
    }

    const RwUInt32 totalMergedSourceDraws = (RwUInt32)totalOpaqueSourceDraws + (RwUInt32)totalAlphaSourceDraws;
    if (!ok || numGroups == 0 || mergedPanelCount == 0 ||
        (totalMergedSourceDraws <= numGroups && mergedAlphaPanelCount == 0) || totalMergedVerts == 0 ||
        totalMergedIndices == 0) {
        return NULL;
    }

    // Sort opaque groups before alpha groups, ordered by pass mask, env texture, and diffuse texture.
    if (numGroups > 1) {
        RwUInt32 *oldToNew = panelBatchScratch.oldToNew;
        for (RwUInt32 g = 0; g < numGroups; g++)
            groups[g].originalIndex = g;
        for (RwUInt32 i = 1; i < numGroups; i++) {
            TempMergeGroup key = groups[i];
            RwUInt32 j = i;
            while (j > 0 && PanelBatchGroupLess(key, groups[j - 1])) {
                groups[j] = groups[j - 1];
                j--;
            }
            groups[j] = key;
        }
        for (RwUInt32 newG = 0; newG < numGroups; newG++)
            oldToNew[groups[newG].originalIndex] = newG;
        for (RwUInt32 i = 0; i < numItems; i++)
            items[i].groupIndex = (RwInt32)oldToNew[items[i].groupIndex];
    }

    RwUInt16 numOpaqueGroups = 0;
    RwUInt16 numAlphaGroups = 0;
    for (RwUInt32 g = 0; g < numGroups; g++) {
        if (groups[g].kind == BATCH_MESH_OPAQUE)
            numOpaqueGroups++;
        else
            numAlphaGroups++;
    }

    RwUInt32 totalRuns = 0;
    for (RwUInt32 g = 0; g < numGroups; g++) {
        RwUInt32 prevBit = 0u;
        for (RwUInt32 i = 0; i < numItems; i++) {
            if ((RwUInt32)items[i].groupIndex != g)
                continue;
            const RwUInt32 bit = sources[items[i].sourceIndex].panelBit;
            if (prevBit != bit) {
                totalRuns++;
                prevBit = bit;
            }
        }
    }
    if (totalRuns == 0 || totalRuns > 0xFFFFu)
        return NULL;

    PortWorldPackTransform pack;
    const bool usePacked = ComputePanelBatchPackBounds(sources, numSources, &pack);
    const int vertexLayout = usePacked ? PORT_WORLD_LAYOUT_PACKED_24 : PORT_WORLD_LAYOUT_FLOAT_5;
    const size_t vertexStride = usePacked ? sizeof(PortWorldPackedNormalVertex) : sizeof(PortWorldVertex);
    const size_t vertexBytes = (size_t)totalMergedVerts * vertexStride;
    const size_t indexBytes = (size_t)totalMergedIndices * sizeof(RwUInt16);
    const size_t totalBytes = vertexBytes + indexBytes;

    // Pack PanelBatch, mergedEntry, panels, buckets, runs, and mesh flags into one heap block.
    const size_t entryBytes = sizeof(RwResEntry) + sizeof(GeometryInstance) + numGroups * sizeof(MeshInstance);
    size_t totalFlagBytes = sources[0].numMeshes;
    for (RwUInt16 s = 1; s < numSources; s++) {
        if (sources[s].mergedTriangles > 0)
            totalFlagBytes += sources[s].numMeshes;
    }
    const size_t offEntry = AlignUp8(sizeof(PanelBatch));
    const size_t offPanels = AlignUp8(offEntry + entryBytes);
    const size_t offBuckets = AlignUp8(offPanels + (size_t)mergedPanelCount * sizeof(PanelBatchSource));
    const size_t offRuns = AlignUp8(offBuckets + (size_t)numGroups * sizeof(PanelBatchBucket));
    const size_t offFlags = AlignUp8(offRuns + (size_t)totalRuns * sizeof(PanelBatchRun));
    const size_t totalMetaBytes = offFlags + totalFlagBytes;

    RwUInt8 *storage = (RwUInt8 *)linearAlloc(totalBytes);
    if (!storage) {
        PortMemoryLinearShortfall(totalBytes);
        return NULL;
    }
    RwUInt8 *metaBlock = (RwUInt8 *)calloc(1, totalMetaBytes);
    if (!metaBlock) {
        linearFree(storage);
        return NULL;
    }

    PanelBatch *batch = (PanelBatch *)metaBlock;
    RwResEntry *mergedEntry = (RwResEntry *)(metaBlock + offEntry);
    PanelBatchSource *panelArr = (PanelBatchSource *)(metaBlock + offPanels);
    PanelBatchBucket *bucketArr = (PanelBatchBucket *)(metaBlock + offBuckets);
    PanelBatchRun *runArr = (PanelBatchRun *)(metaBlock + offRuns);
    RwUInt8 *flagsCursor = metaBlock + offFlags;

    GeometryInstance *mergedInst = (GeometryInstance *)(mergedEntry + 1);
    mergedInst->storage = storage;
    mergedInst->bytes = totalBytes;
    mergedInst->vertices = (void *)storage;
    mergedInst->indices = (RwUInt16 *)(storage + vertexBytes);
    mergedInst->vertexPhysAddr = osConvertVirtToPhys(mergedInst->vertices);
    mergedInst->indicesPhysAddr = totalMergedIndices ? osConvertVirtToPhys(mergedInst->indices) : 0;
    mergedInst->numVertices = totalMergedVerts;
    mergedInst->serialNumber = chassisGeom->mesh->serialNum;
    mergedInst->numMeshes = (RwUInt16)numGroups;
    mergedInst->normals = (chassisGeom->flags & rpGEOMETRYNORMALS) && chassisGeom->morphTarget[0].normals != NULL;
    mergedInst->hasMatFxEnv = false;
    mergedInst->hasNightColours = false;
    mergedInst->isSkinned = false;
    mergedInst->vertexLayout = vertexLayout;
    mergedInst->pack = pack;

    for (RwUInt16 s = 0; s < numSources; s++) {
        if (sources[s].mergedTriangles == 0)
            continue;
        if (usePacked) {
            EmitTransformedPackedVertices(sources[s].geometry, sources[s].isIdentity, sources[s].relMat4x3,
                                          sources[s].vertRemap, pack,
                                          (PortWorldPackedNormalVertex *)mergedInst->vertices);
        } else {
            EmitTransformedVertices(sources[s].geometry, sources[s].isIdentity, sources[s].relMat4x3,
                                    sources[s].vertRemap, (PortWorldVertex *)mergedInst->vertices);
        }
    }

    MeshInstance *outMeshes = (MeshInstance *)(mergedInst + 1);
    RwUInt32 nextIndex = 0;
    RwUInt16 nextRun = 0;
    for (RwUInt32 g = 0; g < numGroups; g++) {
        MeshInstance &outMesh = outMeshes[g];
        PanelBatchBucket &bucket = bucketArr[g];
        outMesh.material = groups[g].repMaterial;
        outMesh.firstIndex = nextIndex;
        outMesh.primitive = GPU_TRIANGLES;
        outMesh.vertexAlpha = groups[g].vertexAlpha;
        bucket.firstRun = nextRun;
        bucket.panelMask = 0u;
        bucket.repPanelBit = 0u;
        bool repDontRenderAlpha = false;
        RwUInt32 curPanelBit = 0u;
        RwInt32 curRun = -1;

        for (RwUInt32 i = 0; i < numItems; i++) {
            const TempMeshItem &item = items[i];
            if ((RwUInt32)item.groupIndex != g)
                continue;
            const TempBuildSource &src = sources[item.sourceIndex];
            const RpMesh &rm = FirstMesh(src.geometry->mesh)[item.meshIndex];
            RwUInt32 written = 0;
            ProcessMeshTriangles(src.primitive, rm.indices, rm.numIndices, (RwUInt32)src.geometry->numVertices,
                                 src.vertRemap, NULL, mergedInst->indices + nextIndex, &written);
            if (written > 0) {
                if (curRun < 0 || curPanelBit != src.panelBit) {
                    PanelBatchRun &run = runArr[nextRun];
                    run.panelBit = src.panelBit;
                    run.firstIndex = nextIndex;
                    run.indexCount = written;
                    run.material = rm.material;
                    curRun = (RwInt32)nextRun++;
                    curPanelBit = src.panelBit;
                    bucket.panelMask |= src.panelBit;
                    if (bucket.repPanelBit == 0u ||
                        (groups[g].kind == BATCH_MESH_ALPHA && repDontRenderAlpha && !src.dontRenderAlpha)) {
                        bucket.repPanelBit = src.panelBit;
                        outMesh.material = rm.material;
                        repDontRenderAlpha = src.dontRenderAlpha;
                    }
                } else {
                    runArr[curRun].indexCount += written;
                }
                nextIndex += written;
            }
        }
        bucket.numRuns = (RwUInt16)(nextRun - bucket.firstRun);
        outMesh.numIndices = nextIndex - outMesh.firstIndex;
    }

    PortGpuFlush(storage, totalBytes);
    PortRenderGeometryAlloc(totalBytes);

    batch->mergedEntry = mergedEntry;
    batch->chassis.geometry = sources[0].geometry;
    batch->chassis.serialNumber = sources[0].geometry->mesh->serialNum;
    batch->chassis.numMeshes = sources[0].numMeshes;
    batch->chassis.hierId = sources[0].hierId;
    batch->chassis.panelBit = sources[0].panelBit;
    batch->chassis.sourceDraws = sources[0].sourceDraws;
    batch->chassis.unmergedDraws = sources[0].unmergedDraws;
    batch->chassis.mergedAlphaDraws = sources[0].mergedAlphaDraws;
    batch->chassis.unmergedTriangles = sources[0].unmergedTriangles;
    batch->chassis.mergedTriangles = sources[0].mergedTriangles;
    batch->chassis.mergedOpaqueTriangles = sources[0].mergedOpaqueTriangles;
    batch->chassis.mergedAlphaTriangles = sources[0].mergedAlphaTriangles;
    batch->chassis.hasUnmergedMeshes = sources[0].hasUnmergedMeshes;
    batch->chassis.mergedMeshFlags = flagsCursor;
    memcpy(flagsCursor, sources[0].mergedMeshFlags, sources[0].numMeshes);
    flagsCursor += sources[0].numMeshes;

    batch->totalMergedTriangles = sources[0].mergedTriangles;
    batch->panelMask = sources[0].panelBit;
    batch->alphaPanelMask = (sources[0].mergedAlphaTriangles > 0) ? sources[0].panelBit : 0u;
    batch->builtCandidateMask = builtCandidateMask;

    RwUInt16 totalSourceDrawsBefore = sources[0].sourceDraws;
    RwUInt16 totalUnmergedDraws = sources[0].unmergedDraws;
    RwUInt16 dstPanelIdx = 0;
    for (RwUInt16 s = 1; s < numSources; s++) {
        const TempBuildSource &src = sources[s];
        if (src.mergedTriangles == 0)
            continue;
        PanelBatchSource &dstP = panelArr[dstPanelIdx++];
        dstP.geometry = src.geometry;
        dstP.serialNumber = src.geometry->mesh->serialNum;
        dstP.numMeshes = src.numMeshes;
        dstP.hierId = src.hierId;
        dstP.panelBit = src.panelBit;
        dstP.sourceDraws = src.sourceDraws;
        dstP.unmergedDraws = src.unmergedDraws;
        dstP.mergedAlphaDraws = src.mergedAlphaDraws;
        dstP.unmergedTriangles = src.unmergedTriangles;
        dstP.mergedTriangles = src.mergedTriangles;
        dstP.mergedOpaqueTriangles = src.mergedOpaqueTriangles;
        dstP.mergedAlphaTriangles = src.mergedAlphaTriangles;
        dstP.hasUnmergedMeshes = src.hasUnmergedMeshes;
        dstP.mergedMeshFlags = flagsCursor;
        memcpy(flagsCursor, src.mergedMeshFlags, src.numMeshes);
        flagsCursor += src.numMeshes;
        batch->panelMask |= src.panelBit;
        if (src.mergedAlphaTriangles > 0)
            batch->alphaPanelMask |= src.panelBit;
        batch->totalMergedPanelTriangles += src.mergedTriangles;
        batch->totalMergedTriangles += src.mergedTriangles;
        totalSourceDrawsBefore = (RwUInt16)(totalSourceDrawsBefore + src.sourceDraws);
        totalUnmergedDraws = (RwUInt16)(totalUnmergedDraws + src.unmergedDraws);
    }
    batch->panels = panelArr;
    batch->numPanels = dstPanelIdx;
    batch->buckets = bucketArr;
    batch->numOpaqueBuckets = numOpaqueGroups;
    batch->numAlphaBuckets = numAlphaGroups;
    batch->numBuckets = (RwUInt16)numGroups;
    batch->runs = runArr;
    batch->numRuns = nextRun;
    batch->sourceDrawsBefore = totalSourceDrawsBefore;
    batch->emittedDrawsAfter = (RwUInt16)(numGroups + totalUnmergedDraws);
    batch->pack = pack;
    batch->vertexLayout = vertexLayout;
    batch->linearBytes = totalBytes;

    panelBatchStats.builtBatches++;
    panelBatchStats.liveBatches++;
    panelBatchStats.totalLinearBytes += totalBytes;

    char detail[160];
    snprintf(detail, sizeof(detail),
             "panels=%u opq=%u alp=%u runs=%u verts=%lu idx=%lu p24=%u draws=%u->%u bytes=%lu total=%lu",
             (unsigned)dstPanelIdx, (unsigned)numOpaqueGroups, (unsigned)numAlphaGroups, (unsigned)nextRun,
             (unsigned long)totalMergedVerts, (unsigned long)nextIndex, (unsigned)(usePacked ? 1 : 0),
             (unsigned)batch->sourceDrawsBefore, (unsigned)batch->emittedDrawsAfter, (unsigned long)totalBytes,
             (unsigned long)panelBatchStats.totalLinearBytes);
    PortDiagEvent("vehicle panel batch", detail);
    return batch;
}

RwResEntry *EnsureChassisEntry(RpAtomic *chassisAtomic)
{
    RpGeometry *geometry = RpAtomicGetGeometry(chassisAtomic);
    if (!IsValidStaticCarGeometry(geometry) || !PortRenderWorldReady())
        return NULL;
    const bool layout = geometry->repEntry && ((const GeometryInstance *)(geometry->repEntry + 1))->vertices == NULL;
    RwResEntry *entry = ValidEntry(geometry->repEntry, geometry->mesh, geometry->lockedSinceLastInst != 0 || layout);
    if (entry)
        return entry;
    InstanceSource source;
    FillStaticInstanceSource(geometry, chassisAtomic->interpolator, false, false, true, true, false, &source);
    entry = Instance(geometry, &geometry->repEntry, source);
    if (entry)
        geometry->lockedSinceLastInst = 0;
    return entry;
}

void SyncPanelBatchBucketMaterials(PanelBatch *batch, RwUInt32 activeMask, RwUInt32 activeAlphaMask)
{
    GeometryInstance *inst = (GeometryInstance *)(batch->mergedEntry + 1);
    MeshInstance *meshes = (MeshInstance *)(inst + 1);
    for (RwUInt16 g = 0; g < batch->numBuckets; g++) {
        PanelBatchBucket &bucket = batch->buckets[g];
        const RwUInt32 mask = (g < batch->numOpaqueBuckets) ? activeMask : activeAlphaMask;
        const RwUInt32 activeBucketMask = mask & bucket.panelMask;
        if (activeBucketMask == 0u || (activeBucketMask & bucket.repPanelBit) != 0u)
            continue;
        for (RwUInt16 r = 0; r < bucket.numRuns; r++) {
            const PanelBatchRun &run = batch->runs[bucket.firstRun + r];
            if (activeBucketMask & run.panelBit) {
                meshes[g].material = run.material;
                bucket.repPanelBit = run.panelBit;
                break;
            }
        }
    }
}

void ActivatePanelBatch(RpClump *clump, RpAtomic *chassisAtomic, PanelBatch *batch, RwUInt32 activeMask,
                        RwUInt32 activeAlphaMask)
{
    const bool fullOpaque = (activeMask & batch->panelMask) == batch->panelMask;
    const bool fullAlpha = (activeAlphaMask & batch->alphaPanelMask) == batch->alphaPanelMask;
    if (!fullOpaque || !fullAlpha)
        SyncPanelBatchBucketMaterials(batch, activeMask, activeAlphaMask);

    activePanelBatch.active = true;
    activePanelBatch.clump = clump;
    activePanelBatch.chassisAtomic = chassisAtomic;
    activePanelBatch.batch = batch;
    activePanelBatch.activeMask = activeMask;
    activePanelBatch.activeAlphaMask = activeAlphaMask;
    activePanelBatch.deferAlpha = false;
    activePanelBatch.alphaOnly = false;
    activePanelBatch.numPanels = batch->numPanels;

    panelBatchStats.frameBatchedVehicles++;
    if (fullOpaque && fullAlpha) {
        panelBatchStats.frameSourceDraws += batch->sourceDrawsBefore;
        panelBatchStats.frameEmittedDraws += batch->emittedDrawsAfter;
        return;
    }

    RwUInt32 srcDraws = batch->chassis.sourceDraws;
    RwUInt32 emitDraws = batch->chassis.unmergedDraws +
                         ((activeAlphaMask & batch->chassis.panelBit) == 0u ? batch->chassis.mergedAlphaDraws : 0u);
    for (RwUInt16 p = 0; p < batch->numPanels; p++) {
        if (activePanelBatch.panelAtomics[p] != NULL) {
            const PanelBatchSource &ps = batch->panels[p];
            srcDraws += ps.sourceDraws;
            emitDraws += ps.unmergedDraws + ((activeAlphaMask & ps.panelBit) == 0u ? ps.mergedAlphaDraws : 0u);
        }
    }
    for (RwUInt16 g = 0; g < batch->numBuckets; g++) {
        const RwUInt32 mask = (g < batch->numOpaqueBuckets) ? activeMask : activeAlphaMask;
        if (mask & batch->buckets[g].panelMask)
            emitDraws++;
    }
    panelBatchStats.frameSourceDraws += srcDraws;
    panelBatchStats.frameEmittedDraws += emitDraws;
}

bool BindPanelBatchForClump(PanelBatch *batch, RpAtomic *chassisAtomic, const ClumpBatchScan &scan,
                            RpAtomic **outPanelAtomics, RwUInt32 *outActiveMask, RwUInt32 *outActiveAlphaMask,
                            bool *outStale)
{
    *outActiveMask = 0u;
    *outActiveAlphaMask = 0u;
    *outStale = false;
    if (!batch || !batch->mergedEntry || !chassisAtomic)
        return false;
    RpGeometry *chassisGeom = RpAtomicGetGeometry(chassisAtomic);
    if (!chassisGeom || !chassisGeom->mesh || batch->chassis.geometry != chassisGeom ||
        batch->chassis.serialNumber != chassisGeom->mesh->serialNum || chassisGeom->lockedSinceLastInst != 0) {
        *outStale = true;
        return false;
    }
    const RwInt32 chassisId = CVisibilityPlugins::GetAtomicId(chassisAtomic);
    if (chassisId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)
        return false;

    bool used[PORT_VEH_BATCH_MAX_PANELS_PER_CLUMP];
    memset(used, 0, sizeof(used));
    RwUInt32 activeMask = batch->chassis.panelBit;
    RwUInt32 missingBits = 0u;
    RwUInt32 noAlphaBits = (chassisId & VEHICLE_ATOMIC_DONTRENDERALPHA) ? batch->chassis.panelBit : 0u;

    for (RwUInt16 p = 0; p < batch->numPanels; p++) {
        const PanelBatchSource &expected = batch->panels[p];
        outPanelAtomics[p] = NULL;
        bool matched = false;
        for (RwUInt16 c = 0; c < scan.candidateCount; c++) {
            if (used[c])
                continue;
            const BatchCandidate &cand = scan.candidates[c];
            if (cand.hierId != expected.hierId)
                continue;
            RpGeometry *pg = RpAtomicGetGeometry(cand.atomic);
            if (!pg || pg != expected.geometry)
                continue;
            if (pg->lockedSinceLastInst != 0 || !pg->mesh || pg->mesh->serialNum != expected.serialNumber) {
                *outStale = true;
                return false;
            }
            if (!PortVehicleBatchGeomFlagsCompatible(pg->flags, chassisGeom->flags))
                continue;
            const RwInt32 candId = CVisibilityPlugins::GetAtomicId(cand.atomic);
            if (candId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)
                continue;
            used[c] = true;
            outPanelAtomics[p] = cand.atomic;
            activeMask |= expected.panelBit;
            if (candId & VEHICLE_ATOMIC_DONTRENDERALPHA)
                noAlphaBits |= expected.panelBit;
            matched = true;
            break;
        }
        if (!matched)
            missingBits |= expected.panelBit;
    }

    // Drop any hierarchy bit whose duplicate panel atomics only matched partially.
    if (missingBits & activeMask) {
        activeMask &= ~missingBits;
        for (RwUInt16 p = 0; p < batch->numPanels; p++) {
            if (missingBits & batch->panels[p].panelBit)
                outPanelAtomics[p] = NULL;
        }
    }

    *outActiveMask = activeMask;
    *outActiveAlphaMask = PortVehicleBatchComputeAlphaMask(activeMask, noAlphaBits);
    return true;
}

void BeginPanelBatch(RpClump *clump, RwUInt32 intactPanelMask)
{
    ClearActivePanelBatch();
    if (!activePanelBatch.enabled || !clump || !PortRenderWorldReady())
        return;
    if ((intactPanelMask & PortVehicleBatchNodeBit(CAR_CHASSIS)) == 0u ||
        PortVehicleBatchPopcount32(intactPanelMask) < 2u) {
        return;
    }
    RwFrame *clumpFrame = RpClumpGetFrame(clump);
    if (!clumpFrame)
        return;

    RwLLLink *firstLink = rwLinkListGetFirstLLLink(&clump->atomicList);
    RwLLLink *endLink = rwLinkListGetTerminator(&clump->atomicList);
    RwLLLink *lastLink = rwLinkListGetLastLLLink(&clump->atomicList);
    RwUInt32 atomicCount = 0;
    RwUInt32 listHash = 2166136261u;
    RwUInt32 damagedNodeMask = 0u;
    for (RwLLLink *cur = firstLink; cur != endLink; cur = rwLLLinkGetNext(cur)) {
        RpAtomic *atomic = rwLLLinkGetData(cur, RpAtomic, inClumpLink);
        const RwInt32 atomicId = CVisibilityPlugins::GetAtomicId(atomic);
        if ((atomicId & VEHICLE_ATOMIC_UPGRADE) || CVisibilityPlugins::GetModelInfoIndex(atomic) != -1)
            return;
        const uintptr_t ap = (uintptr_t)atomic;
        const uintptr_t gp = (uintptr_t)RpAtomicGetGeometry(atomic);
        const uintptr_t fp = (uintptr_t)RpAtomicGetFrame(atomic);
        listHash = (listHash ^ (RwUInt32)(ap >> 2)) * 16777619u;
        listHash = (listHash ^ (RwUInt32)(gp >> 2)) * 16777619u;
        listHash = (listHash ^ (RwUInt32)(fp >> 2)) * 16777619u;
        atomicCount++;
        if ((atomicId & VEHICLE_ATOMIC_DAMAGED) && (RpAtomicGetFlags(atomic) & rpATOMICRENDER)) {
            const int damHierId = FrameFirstHierId(RpAtomicGetFrame(atomic), clumpFrame);
            if (damHierId == CAR_CHASSIS)
                return;
            if (damHierId > 0 && damHierId < 32)
                damagedNodeMask |= PortVehicleBatchNodeBit(damHierId);
        }
    }

    const RwUInt32 effectiveIntactMask = intactPanelMask & ~damagedNodeMask;
    if ((effectiveIntactMask & PortVehicleBatchNodeBit(CAR_CHASSIS)) == 0u ||
        PortVehicleBatchPopcount32(effectiveIntactMask) < 2u) {
        return;
    }

    // Fast path: reuse verified clump panel bindings without rebuilding matrix chains.
    ClumpBindingCacheEntry *cached =
        FindClumpBindingCache(clump, clumpFrame, firstLink, lastLink, atomicCount, listHash);
    if (cached && cached->chassisAtomic && (RpAtomicGetFlags(cached->chassisAtomic) & rpATOMICRENDER)) {
        const RwInt32 cachedChassisId = CVisibilityPlugins::GetAtomicId(cached->chassisAtomic);
        if (!(cachedChassisId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)) {
            RpGeometry *chassisGeom = RpAtomicGetGeometry(cached->chassisAtomic);
            RwResEntry *chassisEntry =
                (chassisGeom && chassisGeom == cached->batch->chassis.geometry &&
                 chassisGeom->lockedSinceLastInst == 0 && chassisGeom->mesh &&
                 chassisGeom->mesh->serialNum == cached->chassisSerial)
                    ? ValidEntry(chassisGeom->repEntry, chassisGeom->mesh, false)
                    : NULL;
            GeometryInstance *chassisInst = chassisEntry ? (GeometryInstance *)(chassisEntry + 1) : NULL;
            PanelBatch *batch = (chassisInst && chassisInst->panelBatch == cached->batch) ? cached->batch : NULL;
            if (batch) {
                const RwUInt32 candidateMask =
                    (effectiveIntactMask & cached->clumpPanelMask) | PortVehicleBatchNodeBit(CAR_CHASSIS);
                const bool wantSupersetUpgrade =
                    ((candidateMask & batch->builtCandidateMask) == batch->builtCandidateMask) &&
                    ((candidateMask & ~batch->builtCandidateMask) != 0u) &&
                    chassisInst->panelBatchAttemptedMask != candidateMask;
                if (!wantSupersetUpgrade) {
                    bool cacheOk = true;
                    RwUInt32 activeMask = batch->chassis.panelBit;
                    RwUInt32 missingBits = 0u;
                    RwUInt32 noAlphaBits =
                        (cachedChassisId & VEHICLE_ATOMIC_DONTRENDERALPHA) ? batch->chassis.panelBit : 0u;
                    for (RwUInt16 p = 0; p < batch->numPanels; p++) {
                        const PanelBatchSource &src = batch->panels[p];
                        activePanelBatch.panelAtomics[p] = NULL;
                        if ((effectiveIntactMask & src.panelBit) == 0u)
                            continue;
                        RpAtomic *pa = cached->panelAtomics[p];
                        if (!pa) {
                            cacheOk = false;
                            break;
                        }
                        RpGeometry *pg = RpAtomicGetGeometry(pa);
                        if (!pg || pg != src.geometry || pg->lockedSinceLastInst != 0 || !pg->mesh ||
                            pg->mesh->serialNum != src.serialNumber) {
                            cached->clump = NULL;
                            cached->batch = NULL;
                            cacheOk = false;
                            break;
                        }
                        const RwInt32 paId = CVisibilityPlugins::GetAtomicId(pa);
                        if ((RpAtomicGetFlags(pa) & rpATOMICRENDER) && !(paId & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)) {
                            activePanelBatch.panelAtomics[p] = pa;
                            activeMask |= src.panelBit;
                            if (paId & VEHICLE_ATOMIC_DONTRENDERALPHA)
                                noAlphaBits |= src.panelBit;
                        } else {
                            missingBits |= src.panelBit;
                        }
                    }
                    if (cacheOk) {
                        if (missingBits & activeMask) {
                            activeMask &= ~missingBits;
                            for (RwUInt16 p = 0; p < batch->numPanels; p++) {
                                if (missingBits & batch->panels[p].panelBit)
                                    activePanelBatch.panelAtomics[p] = NULL;
                            }
                        }
                        const RwUInt32 activeAlphaMask = PortVehicleBatchComputeAlphaMask(activeMask, noAlphaBits);
                        cached->lastUseTick = ++clumpBindingCacheTick;
                        if (PortVehicleBatchPopcount32(activeMask) >= 2u)
                            ActivatePanelBatch(clump, cached->chassisAtomic, batch, activeMask, activeAlphaMask);
                        return;
                    }
                }
            }
        }
    }

    ClumpBatchScan scan;
    memset(&scan, 0, sizeof(scan));
    scan.clumpFrame = clumpFrame;
    scan.allowedMask = effectiveIntactMask;
    RpClumpForAllAtomics(clump, ScanClumpAtomicsCB, &scan);
    if (scan.aborted || !scan.chassisAtomic)
        return;
    if (CVisibilityPlugins::GetAtomicId(scan.chassisAtomic) & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)
        return;
    RwResEntry *chassisEntry = EnsureChassisEntry(scan.chassisAtomic);
    if (!chassisEntry)
        return;
    GeometryInstance *chassisInst = (GeometryInstance *)(chassisEntry + 1);
    RpGeometry *chassisGeom = RpAtomicGetGeometry(scan.chassisAtomic);

    RwUInt32 scanCandidateMask = PortVehicleBatchNodeBit(CAR_CHASSIS);
    for (RwUInt16 c = 0; c < scan.candidateCount; c++) {
        RpGeometry *pg = RpAtomicGetGeometry(scan.candidates[c].atomic);
        if (!pg || pg->lockedSinceLastInst != 0)
            continue;
        if (!PortVehicleBatchGeomFlagsCompatible(pg->flags, chassisGeom->flags))
            continue;
        if (CVisibilityPlugins::GetAtomicId(scan.candidates[c].atomic) & VEHICLE_ATOMIC_PIPE_NO_EXTRA_PASSES)
            continue;
        scanCandidateMask |= PortVehicleBatchNodeBit(scan.candidates[c].hierId);
    }

    RwUInt32 activeMask = 0u;
    RwUInt32 activeAlphaMask = 0u;
    bool stale = false;
    if (chassisInst->panelBatch) {
        BindPanelBatchForClump(chassisInst->panelBatch, scan.chassisAtomic, scan, activePanelBatch.panelAtomics,
                               &activeMask, &activeAlphaMask, &stale);
        if (stale) {
            DestroyPanelBatch(chassisInst->panelBatch);
            chassisInst->panelBatch = NULL;
            chassisInst->panelBatchTried = false;
            chassisInst->panelBatchAttemptedMask = 0u;
        } else {
            const RwUInt32 builtMask = chassisInst->panelBatch->builtCandidateMask;
            if (((scanCandidateMask & builtMask) == builtMask) && ((scanCandidateMask & ~builtMask) != 0u) &&
                chassisInst->panelBatchAttemptedMask != scanCandidateMask) {
                chassisInst->panelBatchAttemptedMask = scanCandidateMask;
                PanelBatch *upgraded = BuildPanelBatch(scan.chassisAtomic, scan);
                if (upgraded) {
                    DestroyPanelBatch(chassisInst->panelBatch);
                    chassisInst->panelBatch = upgraded;
                    BindPanelBatchForClump(chassisInst->panelBatch, scan.chassisAtomic, scan,
                                           activePanelBatch.panelAtomics, &activeMask, &activeAlphaMask, &stale);
                }
            }
        }
    }

    if (!chassisInst->panelBatch && scan.candidateCount > 0 &&
        (scanCandidateMask & ~chassisInst->panelBatchAttemptedMask) != 0u) {
        chassisInst->panelBatchTried = true;
        chassisInst->panelBatchAttemptedMask |= scanCandidateMask;
        chassisInst->panelBatch = BuildPanelBatch(scan.chassisAtomic, scan);
        if (chassisInst->panelBatch) {
            BindPanelBatchForClump(chassisInst->panelBatch, scan.chassisAtomic, scan, activePanelBatch.panelAtomics,
                                   &activeMask, &activeAlphaMask, &stale);
        }
    }
    if (!chassisInst->panelBatch || stale)
        return;

    // Strip intact panels that BuildPanelBatch rejected so cache hits do not retry upgrading them.
    const RwUInt32 usableClumpPanelMask =
        (scan.clumpPanelMask & ~effectiveIntactMask) | (chassisInst->panelBatch->builtCandidateMask & effectiveIntactMask);
    StoreClumpBindingCache(clump, clumpFrame, firstLink, lastLink, atomicCount, listHash, chassisInst->panelBatch,
                           scan.chassisAtomic, chassisGeom->mesh->serialNum, usableClumpPanelMask,
                           activePanelBatch.panelAtomics, chassisInst->panelBatch->numPanels);

    if (PortVehicleBatchPopcount32(activeMask) < 2u)
        return;
    ActivatePanelBatch(clump, scan.chassisAtomic, chassisInst->panelBatch, activeMask, activeAlphaMask);
}

}  // namespace

namespace PortPipeInternal {

// Submit one panel-batch bucket using lasting IBO slices or transient index gathering.
bool RenderPanelBatchMesh(const GeometryInstance *instance, const PanelBatch *batch, RwUInt16 i, RwUInt32 activeMask,
                          RwUInt32 flags, PortAtomicRender render, bool lit, const PortWorldVertex *vertices,
                          bool counted, PortDrawClass drawClass)
{
    if (!batch || i >= batch->numBuckets)
        return false;
    const PanelBatchBucket &bucket = batch->buckets[i];
    const RwUInt32 activeBucketMask = activeMask & bucket.panelMask;
    if (activeBucketMask == 0u)
        return false;
    const MeshInstance &source = ((const MeshInstance *)(instance + 1))[i];
    if (!source.material || !source.numIndices)
        return false;

    const bool prelit = (flags & rpGEOMETRYPRELIT) != 0;
    const bool textured = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    const bool modulate = (flags & rpGEOMETRYMODULATEMATERIALCOLOR) != 0;
    const bool unlitBuilding = render != PORT_ATOMIC_RENDER_DEFAULT && !lit;
    const bool unlitNotPrelit = !lit && !prelit;
    PortWorldMesh mesh;
    InitMeshCommon(mesh, instance, lit, vertices, drawClass);

    if (activeBucketMask == bucket.panelMask) {
        return SubmitMeshItem(mesh, instance, source, prelit, textured, modulate, unlitBuilding, unlitNotPrelit, render,
                              counted, false, false);
    }

    RwUInt32 activeRuns = 0;
    RwUInt32 totalIndices = 0;
    RwUInt32 firstIndex = 0;
    RwUInt32 lastEnd = 0;
    for (RwUInt16 r = 0; r < bucket.numRuns; r++) {
        const PanelBatchRun &run = batch->runs[bucket.firstRun + r];
        if ((activeBucketMask & run.panelBit) == 0u || run.indexCount == 0)
            continue;
        if (activeRuns == 0)
            firstIndex = run.firstIndex;
        lastEnd = run.firstIndex + run.indexCount;
        totalIndices += run.indexCount;
        activeRuns++;
    }
    if (totalIndices == 0)
        return false;

    // Draw directly from the lasting IBO when active panel runs form one contiguous range.
    if (activeRuns == 1 || (lastEnd - firstIndex) == totalIndices) {
        const u32 slicePhys =
            instance->indicesPhysAddr ? instance->indicesPhysAddr + firstIndex * sizeof(RwUInt16) : 0;
        return SubmitMeshRange(mesh, instance, source, instance->indices + firstIndex, slicePhys, totalIndices, true,
                               prelit, textured, modulate, unlitBuilding, unlitNotPrelit, render, counted, false,
                               false);
    }

    RwUInt16 *tmpIndices = (RwUInt16 *)PortRenderTransientAlloc((size_t)totalIndices * sizeof(RwUInt16));
    if (tmpIndices) {
        RwUInt32 dstOff = 0;
        for (RwUInt16 r = 0; r < bucket.numRuns; r++) {
            const PanelBatchRun &run = batch->runs[bucket.firstRun + r];
            if ((activeBucketMask & run.panelBit) == 0u || run.indexCount == 0)
                continue;
            memcpy(tmpIndices + dstOff, instance->indices + run.firstIndex, (size_t)run.indexCount * sizeof(RwUInt16));
            dstOff += run.indexCount;
        }
        return SubmitMeshRange(mesh, instance, source, tmpIndices, 0, totalIndices, false, prelit, textured, modulate,
                               unlitBuilding, unlitNotPrelit, render, counted, false, false);
    }

    bool anyDrawn = false;
    for (RwUInt16 r = 0; r < bucket.numRuns; r++) {
        const PanelBatchRun &run = batch->runs[bucket.firstRun + r];
        if ((activeBucketMask & run.panelBit) == 0u || run.indexCount == 0)
            continue;
        const u32 runPhys =
            instance->indicesPhysAddr ? instance->indicesPhysAddr + run.firstIndex * sizeof(RwUInt16) : 0;
        anyDrawn = SubmitMeshRange(mesh, instance, source, instance->indices + run.firstIndex, runPhys, run.indexCount,
                                   true, prelit, textured, modulate, unlitBuilding, unlitNotPrelit, render,
                                   counted || anyDrawn, false, false) ||
                   anyDrawn;
    }
    return anyDrawn;
}

void DestroyPanelBatch(PanelBatch *batch)
{
    if (!batch)
        return;
    if (activePanelBatch.batch == batch)
        ClearActivePanelBatch();
    InvalidateClumpBindingCacheForBatch(batch);
    if (panelBatchStats.liveBatches > 0)
        panelBatchStats.liveBatches--;
    if (panelBatchStats.totalLinearBytes >= batch->linearBytes)
        panelBatchStats.totalLinearBytes -= batch->linearBytes;
    else
        panelBatchStats.totalLinearBytes = 0;
    if (batch->mergedEntry) {
        DestroyInstance(batch->mergedEntry);
        batch->mergedEntry = NULL;
    }
    free(batch);
}

bool ActivePanelBatchMeshMask(RwUInt16 meshIndex, const PanelBatch **outBatch, RwUInt32 *outMask)
{
    const PanelBatch *batch = activePanelBatch.batch;
    if (!batch || meshIndex >= batch->numBuckets)
        return false;
    const RwUInt32 mask =
        (meshIndex < batch->numOpaqueBuckets) ? activePanelBatch.activeMask : activePanelBatch.activeAlphaMask;
    if ((mask & batch->buckets[meshIndex].panelMask) == 0u)
        return false;
    *outBatch = batch;
    *outMask = mask;
    return true;
}

int PanelBatchAtomicModelTriangles(const RpAtomic *atomic, int defaultTriangles)
{
    if (!activePanelBatch.active || !atomic || RpAtomicGetClump((RpAtomic *)atomic) != activePanelBatch.clump)
        return defaultTriangles;
    if (activePanelBatch.alphaOnly && atomic == activePanelBatch.chassisAtomic)
        return 0;
    const PanelBatch *batch = activePanelBatch.batch;
    if (atomic == activePanelBatch.chassisAtomic) {
        const bool fullOpaque = (activePanelBatch.activeMask & batch->panelMask) == batch->panelMask;
        const bool fullAlpha = (activePanelBatch.activeAlphaMask & batch->alphaPanelMask) == batch->alphaPanelMask;
        if (fullOpaque && fullAlpha)
            return (int)(batch->totalMergedTriangles + batch->chassis.unmergedTriangles);
        RwUInt32 tris = batch->chassis.mergedTriangles + batch->chassis.unmergedTriangles;
        for (RwUInt16 p = 0; p < batch->numPanels; p++) {
            if (activePanelBatch.panelAtomics[p] != NULL) {
                const PanelBatchSource &ps = batch->panels[p];
                tris += ps.mergedOpaqueTriangles;
                if (activePanelBatch.activeAlphaMask & ps.panelBit)
                    tris += ps.mergedAlphaTriangles;
            }
        }
        return (int)tris;
    }
    const int panelIdx = FindActivePanelIndex(atomic);
    if (panelIdx >= 0) {
        const PanelBatchSource &ps = batch->panels[panelIdx];
        RwUInt32 tris = ps.unmergedTriangles;
        if ((activePanelBatch.activeAlphaMask & ps.panelBit) == 0u)
            tris += ps.mergedAlphaTriangles;
        return (int)tris;
    }
    return defaultTriangles;
}

}  // namespace PortPipeInternal

void PortVehiclePanelBatchSetEnabled(bool enabled)
{
    activePanelBatch.enabled = enabled;
    if (!enabled) {
        ClearActivePanelBatch();
        ClearClumpBindingCache();
    }
}

bool PortVehiclePanelBatchEnabled()
{
    return activePanelBatch.enabled;
}

void PortVehiclePanelBatchPrepare(RpClump *clump, uint32_t intactPanelMask)
{
    ClearActivePanelBatch();
    if (intactPanelMask != 0u && activePanelBatch.enabled && clump) {
        activePanelBatch.preparedClump = clump;
        activePanelBatch.preparedMask = intactPanelMask;
    }
}

void PortVehiclePanelBatchActivatePrepared(RpClump *clump)
{
    if (!activePanelBatch.enabled || !clump || activePanelBatch.preparedClump != clump ||
        activePanelBatch.preparedMask == 0u) {
        ClearActivePanelBatch();
        return;
    }
    const RwUInt32 mask = activePanelBatch.preparedMask;
    BeginPanelBatch(clump, mask);
}

void PortVehiclePanelBatchEnd()
{
    ClearActivePanelBatch();
}

bool PortVehiclePanelBatchIsActive()
{
    return activePanelBatch.active;
}

bool PortVehiclePanelBatchSkipAtomic(RpAtomic *atomic)
{
    if (!activePanelBatch.active || !atomic || RpAtomicGetClump(atomic) != activePanelBatch.clump)
        return false;
    if (atomic == activePanelBatch.chassisAtomic)
        return false;
    const int panelIdx = FindActivePanelIndex(atomic);
    if (panelIdx < 0)
        return false;
    const PanelBatchSource &src = activePanelBatch.batch->panels[panelIdx];
    return PortVehicleBatchShouldSkipPanelAtomic(src.panelBit, activePanelBatch.activeMask,
                                                 activePanelBatch.activeAlphaMask, src.hasUnmergedMeshes,
                                                 src.mergedAlphaTriangles > 0);
}

RwResEntry *PortVehiclePanelBatchGetRenderEntry(RpAtomic *atomic)
{
    if (!activePanelBatch.active || !atomic || atomic != activePanelBatch.chassisAtomic)
        return NULL;
    return activePanelBatch.batch->mergedEntry;
}

void PortVehiclePanelBatchGetMeshRanges(RpAtomic *atomic, int *outOpaqueBegin, int *outOpaqueEnd, int *outAlphaBegin,
                                        int *outAlphaEnd)
{
    int ob = 0;
    int oe = 0;
    int ab = 0;
    int ae = 0;
    if (activePanelBatch.active && atomic && atomic == activePanelBatch.chassisAtomic && activePanelBatch.batch) {
        const PanelBatch *batch = activePanelBatch.batch;
        if (!activePanelBatch.alphaOnly) {
            ob = 0;
            oe = (int)batch->numOpaqueBuckets;
        }
        if (!activePanelBatch.deferAlpha && batch->numAlphaBuckets > 0 &&
            (activePanelBatch.activeAlphaMask & batch->alphaPanelMask) != 0u) {
            ab = (int)batch->numOpaqueBuckets;
            ae = (int)batch->numBuckets;
        }
    }
    if (outOpaqueBegin)
        *outOpaqueBegin = ob;
    if (outOpaqueEnd)
        *outOpaqueEnd = oe;
    if (outAlphaBegin)
        *outAlphaBegin = ab;
    if (outAlphaEnd)
        *outAlphaEnd = ae;
}

bool PortVehiclePanelBatchBucketActive(RwResEntry *batchEntry, int mesh)
{
    if (!activePanelBatch.active || !activePanelBatch.batch || !batchEntry ||
        batchEntry != activePanelBatch.batch->mergedEntry || mesh < 0) {
        return false;
    }
    const PanelBatch *batch = activePanelBatch.batch;
    const RwUInt16 idx = (RwUInt16)mesh;
    if (idx >= batch->numBuckets)
        return false;
    const RwUInt32 mask =
        (idx < batch->numOpaqueBuckets) ? activePanelBatch.activeMask : activePanelBatch.activeAlphaMask;
    return (mask & batch->buckets[idx].panelMask) != 0u;
}

bool PortVehiclePanelBatchHasUnmergedMeshes(RpAtomic *atomic)
{
    if (!activePanelBatch.active || !atomic || atomic != activePanelBatch.chassisAtomic || !activePanelBatch.batch)
        return true;
    const PanelBatchSource &chassis = activePanelBatch.batch->chassis;
    if (chassis.hasUnmergedMeshes)
        return true;
    if (chassis.mergedAlphaTriangles > 0 && (activePanelBatch.activeAlphaMask & chassis.panelBit) == 0u)
        return true;
    return false;
}

bool PortVehiclePanelBatchHasDeferredAlpha(RpAtomic *atomic)
{
    if (!activePanelBatch.active || !atomic || atomic != activePanelBatch.chassisAtomic || !activePanelBatch.batch)
        return false;
    const PanelBatch *batch = activePanelBatch.batch;
    return batch->numAlphaBuckets > 0 && (activePanelBatch.activeAlphaMask & batch->alphaPanelMask) != 0u;
}

void PortVehiclePanelBatchSetDeferAlpha(bool defer)
{
    activePanelBatch.deferAlpha = defer;
}

void PortVehiclePanelBatchBeginAlphaOnly()
{
    activePanelBatch.alphaOnly = true;
}

void PortVehiclePanelBatchEndAlphaOnly()
{
    activePanelBatch.alphaOnly = false;
}

bool PortVehiclePanelBatchIsAlphaOnly()
{
    return activePanelBatch.active && activePanelBatch.alphaOnly;
}

bool PortVehiclePanelBatchShouldSkipMesh(RpAtomic *atomic, int mesh)
{
    if (!activePanelBatch.active || !atomic || mesh < 0 || RpAtomicGetClump(atomic) != activePanelBatch.clump)
        return false;
    const PanelBatchSource *src = NULL;
    if (atomic == activePanelBatch.chassisAtomic) {
        src = &activePanelBatch.batch->chassis;
    } else {
        const int panelIdx = FindActivePanelIndex(atomic);
        if (panelIdx < 0)
            return false;
        src = &activePanelBatch.batch->panels[panelIdx];
    }
    if (mesh >= src->numMeshes || !src->mergedMeshFlags)
        return false;
    const RwUInt8 flag = src->mergedMeshFlags[mesh];
    if (flag == BATCH_MESH_OPAQUE)
        return (activePanelBatch.activeMask & src->panelBit) != 0u;
    if (flag == BATCH_MESH_ALPHA)
        return (activePanelBatch.activeAlphaMask & src->panelBit) != 0u;
    return false;
}

void PortVehiclePanelBatchInitMaterialRegistry()
{
    if (materialRegistry.capacity == 0)
        RehashMaterialRegistry(MATERIAL_REGISTRY_INITIAL_CAPACITY);
    PreallocatePanelBatchScratch();
}

void PortVehiclePanelBatchRegisterMaterial(RpMaterial *material, uint8_t paintRole, uint8_t texRole,
                                           uint8_t basePassMask, uint32_t baseColorRGBA, float baseAmbient,
                                           float baseDiffuse, RwTexture *baseTexture)
{
    if (!material)
        return;
    if (materialRegistry.capacity == 0) {
        if (!RehashMaterialRegistry(MATERIAL_REGISTRY_INITIAL_CAPACITY))
            return;
    } else if ((materialRegistry.occupied + 1) * 10 >= materialRegistry.capacity * 7) {
        if (!RehashMaterialRegistry(materialRegistry.capacity * 2))
            return;
    }

    const size_t mask = materialRegistry.capacity - 1;
    size_t slot = HashMaterialPtr(material) & mask;
    for (size_t probe = 0; probe < materialRegistry.capacity; probe++) {
        BatchMaterialEntry &e = materialRegistry.entries[slot];
        if (e.state == 0) {
            e.material = material;
            e.baseTexture = baseTexture;
            e.baseColor = baseColorRGBA;
            e.baseAmbient = baseAmbient;
            e.baseDiffuse = baseDiffuse;
            e.paintRole = paintRole;
            e.texRole = texRole;
            e.passMask = basePassMask;
            e.state = 1;
            materialRegistry.occupied++;
            return;
        }
        if (e.material == material) {
            e.baseTexture = baseTexture;
            e.baseColor = baseColorRGBA;
            e.baseAmbient = baseAmbient;
            e.baseDiffuse = baseDiffuse;
            e.paintRole = paintRole;
            e.texRole = texRole;
            e.passMask = basePassMask;
            return;
        }
        slot = (slot + 1) & mask;
    }
}

void PortVehiclePanelBatchUnregisterMaterial(RpMaterial *material)
{
    if (!material || !materialRegistry.entries || materialRegistry.capacity == 0)
        return;
    const size_t mask = materialRegistry.capacity - 1;
    size_t slot = HashMaterialPtr(material) & mask;
    for (size_t probe = 0; probe < materialRegistry.capacity; probe++) {
        BatchMaterialEntry &e = materialRegistry.entries[slot];
        if (e.state == 0)
            return;
        if (e.material == material) {
            // Shift subsequent probe-chain entries back so removals never leave tombstones.
            size_t hole = slot;
            size_t cur = (hole + 1) & mask;
            while (materialRegistry.entries[cur].state == 1) {
                const size_t home = HashMaterialPtr(materialRegistry.entries[cur].material) & mask;
                if (((cur - home) & mask) >= ((cur - hole) & mask)) {
                    materialRegistry.entries[hole] = materialRegistry.entries[cur];
                    hole = cur;
                }
                cur = (cur + 1) & mask;
            }
            materialRegistry.entries[hole].material = NULL;
            materialRegistry.entries[hole].state = 0;
            materialRegistry.occupied--;
            return;
        }
        slot = (slot + 1) & mask;
    }
}

void PortVehiclePanelBatchClearMaterialRegistry()
{
    ClearActivePanelBatch();
    ClearClumpBindingCache();
    FreePanelBatchScratch();
    free(materialRegistry.entries);
    materialRegistry.entries = NULL;
    materialRegistry.capacity = 0;
    materialRegistry.occupied = 0;
}

void PortVehiclePanelBatchGetStats(PortVehicleBatchStats *out)
{
    if (out)
        *out = panelBatchStats;
}

void PortVehiclePanelBatchResetFrameStats()
{
    panelBatchStats.frameBatchedVehicles = 0;
    panelBatchStats.frameSourceDraws = 0;
    panelBatchStats.frameEmittedDraws = 0;
}
