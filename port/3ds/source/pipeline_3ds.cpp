// Native pipeline nodes for static geometry
// - atomics and world sectors: instanced once
// - skinned atomics: indices once, vertices per frame
// - Im3D: copied into the per-frame ring
// - every draw goes through PortRenderDrawMesh
#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>
#include <rpskin.h>
#include <rpmatfx.h>
#include <rpuvanim.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "geocache.h"
#include "geocache_3ds.h"
#include "gpu_release_3ds.h"
#include "memory_3ds.h"
#include "pipeline_3ds.h"
#include "renderer/glue/custompipes.h"
#include "render_3ds.h"
#include "render_stage_3ds.h"
#include "rw_resources_3ds.h"
#include "skin_3ds.h"
#include "skin_palette_3ds.h"
#include "vehicle_batch_3ds.h"
#include "vehicle_lod_3ds.h"
#include "vfx_settings_3ds.h"
#include "visibility_3ds.h"
#include "ModelInfo/AtomicModelInfo.h"
#include "ModelInfo/BaseModelInfo.h"
#include "ModelInfo/ModelInfo.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Pipes/MBR/CustomBuildingDNPipeline.h"
#include "Pipes/MBR/CustomCarEnvMapPipeline.h"
#include "Pipes/MBR/CustomPipelinesCommon.h"
#include "Renderer/2DEffect.h"
#include "Renderer/HierarchyIds.h"
#include "RwStuff/MemoryMgr.h"
#include "RwStuff/NodeNamePlugin.h"
#include "RwStuff/PipelinePlugin.h"
#include "RwStuff/TxdStore.h"
#include "RwStuff/VisibilityPlugins.h"
#include "texcache.h"

extern RwInt32 g_BreakablePlugin;
void PortPipeMarkGeoCacheNightColours(RpGeometry *geometry);

namespace {

const RwRGBA OPAQUE_BLACK = {0, 0, 0, 255};
const RwRGBA WHITE = {255, 255, 255, 255};

// One mesh slice of an instanced geometry, shared read-only with Core 2 replay.
typedef PortFarMeshView MeshInstance;

// Cached static GPU-skinning linear vertex/index buffers and bone-palette batches.
struct GpuSkinInstance {
    RwUInt8 *storage;
    size_t bytes;
    PortSkinGpuVertex *vertices;
    RwUInt16 *indices;
    RwUInt32 numVertices;
    PortSkinBatch *batches;
    RwUInt32 numBatches;
    bool singlePalette;
};

// Instanced geometry, the resource entry payload
// - one linear block: vertices, then indices
// - MeshInstance records follow this header
struct GeometryInstance {
    RwUInt8 *storage;
    size_t bytes;
    void *vertices;
    RwUInt16 *indices;
    u32 vertexPhysAddr;
    u32 indicesPhysAddr;
    RwUInt32 numVertices;
    RwUInt16 serialNumber;
    RwUInt16 numMeshes;
    bool normals;
    bool hasMatFxEnv;
    bool hasNightColours;
    bool isSkinned;
    // Vertex layout format and per-model 16-bit quantization transform.
    int vertexLayout;
    PortWorldPackTransform pack;
    // Batched wheel-set copies for drawing multiple wheels together:
    // - entry-shaped heap block, not in the arena
    // - in the set itself: its number of copies
    RwResEntry *wheels;
    int wheelCount;
    // Lazily built static GPU-skinning buffers and batch metadata.
    GpuSkinInstance *gpuSkin;
    bool gpuSkinTried;
    // Lazily built merged opaque panels plus chassis batch.
    struct PanelBatch *panelBatch;
    bool panelBatchTried;
    RwUInt32 panelBatchAttemptedMask;
};

// What an owner instances from
struct InstanceSource {
    RwUInt32 numVertices;
    const RwV3d *positions;
    // End morph target, or NULL
    const RwV3d *positionsEnd;
    const RwV3d *normalsEnd;
    float morph;
    const RwV3d *normals;
    const RpVertexNormal *packedNormals;
    const RwRGBA *colors;
    const RwRGBA *night;
    const RwTexCoords *texCoords;
    // Second texture coordinate set packed into the night colour bytes.
    const RwTexCoords *texCoords1;
    const RpMeshHeader *meshHeader;
    // Skinned: no vertex storage, per-frame vertices
    bool skinned;
    // Keep 32-byte float vertices for vehicles, env maps, and morphs.
    bool keepFloat;
    bool hasMatFxEnv;
};

struct NodeData {
    PortAtomicRender render;
    // Custom pipeline render callback invoked per atomic.
    PortPipeRenderCallBack callback;
    // Pack second texture coordinate set during geometry instancing.
    bool texCoords1;
};

rwIm3DPool *im3dPool;
unsigned im3dGeneration;
unsigned im3dCopiedGeneration;
PortWorldVertex *im3dVertices;

typedef char CheckPackedVertexSize[sizeof(PortWorldPackedVertex) == 20 ? 1 : -1];
typedef char CheckPackedNormalVertexSize[sizeof(PortWorldPackedNormalVertex) == 24 ? 1 : -1];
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

enum BatchMeshKind {
    BATCH_MESH_UNMERGED = 0,
    BATCH_MESH_OPAQUE = 1,
    BATCH_MESH_ALPHA = 2
};

struct PanelBatchSource {
    RpGeometry *geometry;
    RwUInt16 serialNumber;
    RwUInt16 numMeshes;
    RwInt32 hierId;
    RwUInt32 panelBit;
    RwUInt16 sourceDraws;
    RwUInt16 unmergedDraws;
    RwUInt16 mergedAlphaDraws;
    RwUInt32 unmergedTriangles;
    RwUInt32 mergedTriangles;
    RwUInt32 mergedOpaqueTriangles;
    RwUInt32 mergedAlphaTriangles;
    bool hasUnmergedMeshes;
    RwUInt8 *mergedMeshFlags;
};

struct PanelBatchRun {
    RwUInt32 panelBit;
    RwUInt32 firstIndex;
    RwUInt32 indexCount;
    RpMaterial *material;
};

struct PanelBatchBucket {
    RwUInt32 panelMask;
    RwUInt32 repPanelBit;
    RwUInt16 firstRun;
    RwUInt16 numRuns;
};

struct PanelBatch {
    RwResEntry *mergedEntry;
    PanelBatchSource chassis;
    PanelBatchSource *panels;
    RwUInt16 numPanels;
    PanelBatchBucket *buckets;
    RwUInt16 numOpaqueBuckets;
    RwUInt16 numAlphaBuckets;
    RwUInt16 numBuckets;
    PanelBatchRun *runs;
    RwUInt16 numRuns;
    RwUInt32 panelMask;
    RwUInt32 alphaPanelMask;
    RwUInt32 builtCandidateMask;
    RwUInt16 sourceDrawsBefore;
    RwUInt16 emittedDrawsAfter;
    RwUInt32 totalMergedTriangles;
    RwUInt32 totalMergedPanelTriangles;
    PortWorldPackTransform pack;
    int vertexLayout;
    size_t linearBytes;
};

void DestroyPanelBatch(PanelBatch *batch);

void FreeGeometryStorage(void *storage, size_t bytes)
{
    // Drop cached vertex-path copies before linear memory address is reused.
    PortRenderGeometryGone(storage, bytes);
    linearFree(storage);
    PortRenderGeometryFree(bytes);
}

// Defer linear buffer free or drain pending GPU work before freeing immediately.
void DeferOrFreeGeometryStorage(void *storage, size_t bytes)
{
    if (PortGpuReleaseDefer(FreeGeometryStorage, storage, bytes))
        return;
    PortDiagFailure("gpu release queue", NULL, 0);
    PortRenderReleaseDeferred();
    FreeGeometryStorage(storage, bytes);
}

// RenderWare dropped the entry
// - the GPU may still read this frame
void DestroyInstance(RwResEntry *entry)
{
    PortRenderCollectFarList();
    GeometryInstance *instance = (GeometryInstance *)(entry + 1);
    // Release any batched wheel-set copies attached to this instance.
    if (instance->wheels) {
        DestroyInstance(instance->wheels);
        free(instance->wheels);
        instance->wheels = NULL;
    }
    // Defer release of cached GPU-skinning buffers until GPU finishes reading.
    if (instance->gpuSkin) {
        GpuSkinInstance *gs = instance->gpuSkin;
        if (gs->storage)
            DeferOrFreeGeometryStorage(gs->storage, gs->bytes);
        free(gs->batches);
        free(gs);
        instance->gpuSkin = NULL;
    }
    if (instance->panelBatch) {
        DestroyPanelBatch(instance->panelBatch);
        instance->panelBatch = NULL;
    }
    if (!instance->storage)
        return;
    DeferOrFreeGeometryStorage(instance->storage, instance->bytes);
    instance->storage = NULL;
    instance->vertexPhysAddr = 0;
    instance->indicesPhysAddr = 0;
}

RwInt8 PackNormal(float value)
{
    float scaled = value * 127.0f;
    if (scaled > 127.0f)
        scaled = 127.0f;
    if (scaled < -127.0f)
        scaled = -127.0f;
    return (RwInt8)(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
}

// False for lines and points
bool MeshPrimitive(RwUInt32 flags, GPU_Primitive_t *primitive)
{
    switch (flags & rpMESHHEADERPRIMMASK) {
    case 0:
        *primitive = GPU_TRIANGLES;
        return true;
    case rpMESHHEADERTRISTRIP:
        *primitive = GPU_TRIANGLE_STRIP;
        return true;
    case rpMESHHEADERTRIFAN:
        *primitive = GPU_TRIANGLE_FAN;
        return true;
    default:
        return false;
    }
}

// Pack second UV coordinate into night colour bytes:
// - per coordinate u16 = (uv + 32) * 1024
// - world.v.pica unpacks it for env map 2
RwUInt16 PackCoordinate(float value)
{
    float scaled = (value + 32.0f) * 1024.0f + 0.5f;
    if (scaled < 0.0f)
        scaled = 0.0f;
    if (scaled > 65535.0f)
        scaled = 65535.0f;
    return (RwUInt16)scaled;
}

const RpMesh *FirstMesh(const RpMeshHeader *header)
{
    return (const RpMesh *)((const RwUInt8 *)(header + 1) + header->firstMeshOffset);
}

void FillVertices(PortWorldVertex *vertices, const InstanceSource &source, bool *normals)
{
    *normals = source.normals || source.packedNormals;
    for (RwUInt32 i = 0; i < source.numVertices; i++) {
        PortWorldVertex &vertex = vertices[i];
        RwV3d position = source.positions[i];
        if (source.positionsEnd) {
            position.x += source.morph * (source.positionsEnd[i].x - position.x);
            position.y += source.morph * (source.positionsEnd[i].y - position.y);
            position.z += source.morph * (source.positionsEnd[i].z - position.z);
        }
        vertex.position[0] = position.x;
        vertex.position[1] = position.y;
        vertex.position[2] = position.z;
        vertex.texCoord[0] = source.texCoords ? source.texCoords[i].u : 0.0f;
        vertex.texCoord[1] = source.texCoords ? source.texCoords[i].v : 0.0f;
        vertex.color = source.colors ? source.colors[i] : OPAQUE_BLACK;
        vertex.night = source.night ? source.night[i] : vertex.color;
        if (source.texCoords1) {
            RwUInt16 u = PackCoordinate(source.texCoords1[i].u);
            RwUInt16 v = PackCoordinate(source.texCoords1[i].v);
            vertex.night.red = (RwUInt8)u;
            vertex.night.green = (RwUInt8)(u >> 8);
            vertex.night.blue = (RwUInt8)v;
            vertex.night.alpha = (RwUInt8)(v >> 8);
        }
        if (source.normals) {
            RwV3d normal = source.normals[i];
            if (source.normalsEnd) {
                normal.x += source.morph * (source.normalsEnd[i].x - normal.x);
                normal.y += source.morph * (source.normalsEnd[i].y - normal.y);
                normal.z += source.morph * (source.normalsEnd[i].z - normal.z);
            }
            vertex.normal[0] = PackNormal(normal.x);
            vertex.normal[1] = PackNormal(normal.y);
            vertex.normal[2] = PackNormal(normal.z);
        } else if (source.packedNormals) {
            // The shader renormalizes; scale is irrelevant
            vertex.normal[0] = source.packedNormals[i].x;
            vertex.normal[1] = source.packedNormals[i].y;
            vertex.normal[2] = source.packedNormals[i].z;
        } else {
            vertex.normal[0] = vertex.normal[1] = vertex.normal[2] = 0;
        }
        vertex.normal[3] = 0;
    }
}

// Quantize static map vertices into 20-byte or 24-byte packed layouts.
void FillPackedVertices(void *storage, const InstanceSource &source, const PortWorldPackTransform &pack,
                        bool hasNormals)
{
    for (RwUInt32 i = 0; i < source.numVertices; i++) {
        const RwV3d &pos = source.positions[i];
        RwInt16 qx = PortWorldPackShort(pos.x, pack.posOffset[0], pack.posScale[0]);
        RwInt16 qy = PortWorldPackShort(pos.y, pack.posOffset[1], pack.posScale[1]);
        RwInt16 qz = PortWorldPackShort(pos.z, pack.posOffset[2], pack.posScale[2]);
        RwInt16 qu = source.texCoords ? PortWorldPackShort(source.texCoords[i].u, pack.uvOffset[0], pack.uvScale[0])
                                      : 0;
        RwInt16 qv = source.texCoords ? PortWorldPackShort(source.texCoords[i].v, pack.uvOffset[1], pack.uvScale[1])
                                      : 0;
        RwRGBA color = source.colors ? source.colors[i] : OPAQUE_BLACK;
        RwRGBA night = source.night ? source.night[i] : color;
        if (source.texCoords1) {
            RwUInt16 u = PackCoordinate(source.texCoords1[i].u);
            RwUInt16 v = PackCoordinate(source.texCoords1[i].v);
            night.red = (RwUInt8)u;
            night.green = (RwUInt8)(u >> 8);
            night.blue = (RwUInt8)v;
            night.alpha = (RwUInt8)(v >> 8);
        }
        if (hasNormals) {
            PortWorldPackedNormalVertex &v = ((PortWorldPackedNormalVertex *)storage)[i];
            v.position[0] = qx;
            v.position[1] = qy;
            v.position[2] = qz;
            v.position[3] = 0;
            if (source.normals) {
                v.normal[0] = PackNormal(source.normals[i].x);
                v.normal[1] = PackNormal(source.normals[i].y);
                v.normal[2] = PackNormal(source.normals[i].z);
            } else {
                v.normal[0] = source.packedNormals[i].x;
                v.normal[1] = source.packedNormals[i].y;
                v.normal[2] = source.packedNormals[i].z;
            }
            v.normal[3] = 0;
            v.texCoord[0] = qu;
            v.texCoord[1] = qv;
            v.color = color;
            v.night = night;
        } else {
            PortWorldPackedVertex &v = ((PortWorldPackedVertex *)storage)[i];
            v.position[0] = qx;
            v.position[1] = qy;
            v.position[2] = qz;
            v.position[3] = 0;
            v.texCoord[0] = qu;
            v.texCoord[1] = qv;
            v.color = color;
            v.night = night;
        }
    }
}

// Instance an owner into one linear block
// - failures skip the owner and count it
RwResEntry *Instance(void *owner, RwResEntry **ownerRef, const InstanceSource &source)
{
    // Measure geometry instancing duration for performance counters.
    unsigned long long start = PortCountersNow();
    const RpMeshHeader *header = source.meshHeader;
    GPU_Primitive_t primitive;
    if ((header->flags & rpMESHHEADERUNINDEXED) || !MeshPrimitive(header->flags, &primitive)) {
        PortRenderRejectMesh("mesh primitive");
        return NULL;
    }
    if (source.numVertices > 65536) {
        PortRenderRejectMesh("mesh vertex count");
        return NULL;
    }
    RwUInt32 totalIndices = 0;
    const RpMesh *mesh = FirstMesh(header);
    for (RwUInt16 i = 0; i < header->numMeshes; i++)
        totalIndices += mesh[i].numIndices;

    RwInt32 entryBytes = (RwInt32)(sizeof(GeometryInstance) + header->numMeshes * sizeof(MeshInstance));
    RwResEntry *entry = RwResourcesAllocateResEntry(owner, ownerRef, entryBytes, DestroyInstance);
    if (!entry) {
        PortRenderRejectMesh("resource arena");
        return NULL;
    }
    GeometryInstance *instance = (GeometryInstance *)(entry + 1);
    memset(instance, 0, entryBytes);
    bool hasNormals = source.normals || source.packedNormals;
    PortWorldPackTransform pack;
    PortWorldPackIdentity(&pack);
    int vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    size_t vertexStride = sizeof(PortWorldVertex);
    if (!source.skinned && !source.keepFloat && !source.positionsEnd &&
        PortWorldPackBounds((const float *)source.positions, 3, (const float *)source.texCoords, 2, source.numVertices,
                            &pack)) {
        vertexLayout = hasNormals ? PORT_WORLD_LAYOUT_PACKED_24 : PORT_WORLD_LAYOUT_PACKED_20;
        vertexStride = hasNormals ? sizeof(PortWorldPackedNormalVertex) : sizeof(PortWorldPackedVertex);
    }
    size_t vertexBytes = source.skinned ? 0 : source.numVertices * vertexStride;
    size_t bytes = vertexBytes + totalIndices * sizeof(RwUInt16);
    RwUInt8 *storage = (RwUInt8 *)linearAlloc(bytes);
    if (!storage) {
        RwResourcesFreeResEntry(entry);
        // Trigger linear pool reclamation when allocation fails.
        PortMemoryLinearShortfall(bytes);
        PortRenderRejectMesh("geometry linear memory");
        return NULL;
    }
    instance->storage = storage;
    instance->bytes = bytes;
    instance->vertices = source.skinned ? NULL : (void *)storage;
    instance->indices = (RwUInt16 *)(storage + vertexBytes);
    instance->vertexPhysAddr = instance->vertices ? osConvertVirtToPhys(instance->vertices) : 0;
    instance->indicesPhysAddr = totalIndices ? osConvertVirtToPhys(instance->indices) : 0;
    instance->numVertices = source.numVertices;
    instance->serialNumber = header->serialNum;
    instance->numMeshes = header->numMeshes;
    instance->hasMatFxEnv = source.hasMatFxEnv;
    instance->hasNightColours = source.night != NULL;
    instance->isSkinned = source.skinned;
    instance->vertexLayout = vertexLayout;
    instance->pack = pack;
    if (instance->vertices) {
        if (pack.packed) {
            instance->normals = hasNormals;
            FillPackedVertices(instance->vertices, source, pack, hasNormals);
        } else {
            FillVertices((PortWorldVertex *)instance->vertices, source, &instance->normals);
        }
    } else {
        instance->normals = hasNormals;
    }

    MeshInstance *meshes = (MeshInstance *)(instance + 1);
    RwUInt32 next = 0;
    for (RwUInt16 i = 0; i < header->numMeshes; i++) {
        MeshInstance &out = meshes[i];
        out.material = mesh[i].material;
        out.firstIndex = next;
        out.numIndices = mesh[i].numIndices;
        out.primitive = primitive;
        out.vertexAlpha = false;
        for (RwUInt32 j = 0; j < mesh[i].numIndices; j++) {
            RwUInt16 index = mesh[i].indices[j];
            instance->indices[next + j] = index;
            // Source colours: skinned instances keep no vertices
            if (index < source.numVertices && ((source.colors && source.colors[index].alpha != 255) ||
                                               (source.night && source.night[index].alpha != 255)))
                out.vertexAlpha = true;
        }
        next += mesh[i].numIndices;
    }
    // Before any draw reads the block
    PortGpuFlush(storage, bytes);
    PortRenderGeometryAlloc(bytes);
    PortCountersInstance(start, source.numVertices);
    return entry;
}

// Global lights, RenderWare D3D9 rules
// - ambient lights sum, directionals by frame
// - local lights use sector ties
bool CollectLights(RwUInt32 flag, PortWorldLights *lights)
{
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (!world)
        return false;
    lights->ambient.red = 0.0f;
    lights->ambient.green = 0.0f;
    lights->ambient.blue = 0.0f;
    lights->ambient.alpha = 0.0f;
    lights->directionals = 0;
    lights->locals = 0;
    lights->directionalsDropped = 0;
    lights->localsDropped = 0;
    bool lighting = false;
    RwLLLink *current = rwLinkListGetFirstLLLink(&world->directionalLightList);
    RwLLLink *end = rwLinkListGetTerminator(&world->directionalLightList);
    while (current != end) {
        RpLight *light = rwLLLinkGetData(current, RpLight, inWorld);
        if (light && rwObjectTestFlags(light, flag)) {
            if (RpLightGetType(light) == rpLIGHTDIRECTIONAL) {
                if (lights->directionals < PORT_MAX_DIRECTIONALS) {
                    const RwV3d *at = RwMatrixGetAt(RwFrameGetLTM(RpLightGetFrame(light)));
                    RwV3d toward = {-at->x, -at->y, -at->z};
                    RwReal length = RwV3dLength(&toward);
                    if (length > 0.0f)
                        RwV3dScale(&toward, &toward, 1.0f / length);
                    lights->direction[lights->directionals] = toward;
                    lights->color[lights->directionals] = light->color;
                    lights->directionals++;
                } else
                    lights->directionalsDropped++;
            } else {
                lights->ambient.red += light->color.red;
                lights->ambient.green += light->color.green;
                lights->ambient.blue += light->color.blue;
            }
            lighting = true;
        }
        current = rwLLLinkGetNext(current);
    }
    return lighting;
}

// Append one eligible point or spot light in world space.
bool AppendLocalLight(RpLight *light, PortWorldLights *lights)
{
    float radius = RpLightGetRadius(light);
    if (radius <= 0.0f)
        return false;
    int type = RpLightGetType(light);
    if (type != rpLIGHTPOINT && type != rpLIGHTSPOT && type != rpLIGHTSPOTSOFT)
        return false;
    const RwMatrix *ltm = RwFrameGetLTM(RpLightGetFrame(light));
    PortLocalLight local = {};
    local.position[0] = ltm->pos.x;
    local.position[1] = ltm->pos.y;
    local.position[2] = ltm->pos.z;
    local.position[3] = 1.0f / radius;
    float angle = 0.0f;
    if (type != rpLIGHTPOINT) {
        local.direction[0] = ltm->at.x;
        local.direction[1] = ltm->at.y;
        local.direction[2] = ltm->at.z;
        angle = RpLightGetConeAngle(light);
    }
    PortLocalCone(type == rpLIGHTSPOT, angle, &local.direction[3], &local.color[3]);
    local.color[0] = light->color.red;
    local.color[1] = light->color.green;
    local.color[2] = light->color.blue;
    int before = lights->locals;
    PortAppendLocal(lights->local, lights->locals, lights->localsDropped, local);
    return lights->locals != before;
}

bool CollectAtomicLocalLights(RpAtomic *atomic, PortWorldLights *lights)
{
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (!world || rwLinkListEmpty(&world->lightList))
        return false;
    if (!(RpAtomicGetGeometry(atomic)->flags & rpGEOMETRYNORMALS))
        return false;
    bool lighting = false;
    RWSRCGLOBAL(lightFrame)++;
    RwLLLink *sector = rwLinkListGetFirstLLLink(&atomic->llWorldSectorsInAtomic);
    RwLLLink *endSector = rwLinkListGetTerminator(&atomic->llWorldSectorsInAtomic);
    while (sector != endSector) {
        RpTie *tie = rwLLLinkGetData(sector, RpTie, lWorldSectorInAtomic);
        RwLLLink *current = rwLinkListGetFirstLLLink(&tie->worldSector->lightsInWorldSector);
        RwLLLink *end = rwLinkListGetTerminator(&tie->worldSector->lightsInWorldSector);
        while (current != end) {
            RpLightTie *lightTie = rwLLLinkGetData(current, RpLightTie, lightInWorldSector);
            RpLight *light = lightTie->light;
            if (light && rwObjectTestFlags(light, rpLIGHTLIGHTATOMICS) &&
                light->lightFrame != RWSRCGLOBAL(lightFrame)) {
                light->lightFrame = RWSRCGLOBAL(lightFrame);
                const RwV3d *position = RwMatrixGetPos(RwFrameGetLTM(RpLightGetFrame(light)));
                const RwSphere *sphere = RpAtomicGetWorldBoundingSphere(atomic);
                RwV3d difference;
                RwV3dSub(&difference, &sphere->center, position);
                float distance = RpLightGetRadius(light) + sphere->radius;
                if (RwV3dDotProduct(&difference, &difference) < distance * distance)
                    lighting |= AppendLocalLight(light, lights);
            }
            current = rwLLLinkGetNext(current);
        }
        sector = rwLLLinkGetNext(sector);
    }
    return lighting;
}

bool CollectSectorLocalLights(RpWorldSector *sector, PortWorldLights *lights)
{
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (!world || rwLinkListEmpty(&world->lightList))
        return false;
    bool lighting = false;
    RWSRCGLOBAL(lightFrame)++;
    RwLLLink *current = rwLinkListGetFirstLLLink(&sector->lightsInWorldSector);
    RwLLLink *end = rwLinkListGetTerminator(&sector->lightsInWorldSector);
    while (current != end) {
        RpLightTie *lightTie = rwLLLinkGetData(current, RpLightTie, lightInWorldSector);
        RpLight *light = lightTie->light;
        if (light && rwObjectTestFlags(light, rpLIGHTLIGHTWORLD) &&
            light->lightFrame != RWSRCGLOBAL(lightFrame)) {
            light->lightFrame = RWSRCGLOBAL(lightFrame);
            lighting |= AppendLocalLight(light, lights);
        }
        current = rwLLLinkGetNext(current);
    }
    return lighting;
}

// Active wheel-set copy count during batched wheel drawing, else 0:
// - the first copies of each mesh: fewer wheels
int drawingWheels;

inline void InitMeshCommon(PortWorldMesh &mesh, const GeometryInstance *instance, bool lit,
                           const PortWorldVertex *vertices, PortDrawClass drawClass)
{
    mesh.drawClass = drawClass;
    mesh.vertices = vertices ? vertices : instance->vertices;
    mesh.vertexPhysAddr = vertices ? 0 : instance->vertexPhysAddr;
    if (!vertices) {
        mesh.vertexLayout = instance->vertexLayout;
        if (instance->pack.packed) {
            mesh.uvScale[0] = instance->pack.uvScale[0];
            mesh.uvScale[1] = instance->pack.uvScale[1];
            mesh.uvOffset[0] = instance->pack.uvOffset[0];
            mesh.uvOffset[1] = instance->pack.uvOffset[1];
        } else {
            mesh.uvScale[0] = 0.0f;
            mesh.uvScale[1] = 0.0f;
            mesh.uvOffset[0] = 0.0f;
            mesh.uvOffset[1] = 0.0f;
        }
    } else {
        mesh.vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
        mesh.uvScale[0] = 0.0f;
        mesh.uvScale[1] = 0.0f;
        mesh.uvOffset[0] = 0.0f;
        mesh.uvOffset[1] = 0.0f;
    }
    mesh.stateTexture = false;
    mesh.lit = lit;
    mesh.directionals = instance->normals;
    // Wheel-set copies carry per-vertex uniform row indices.
    mesh.rows = instance->wheelCount != 0;
    mesh.grassBend = false;
    mesh.bend = 0.0f;
    // Instance indices outlive the frame; CPU-skinned vertices do not.
    mesh.lastingIndices = true;
    mesh.lastingVertices = !vertices;
    // Mark CPU-skinned pedestrian meshes as eligible for per-fragment lighting.
    mesh.skinned = vertices != NULL;
    mesh.infinityDepth = false;
}

inline bool SubmitMeshRange(PortWorldMesh &mesh, const GeometryInstance *instance, const MeshInstance &source,
                            const RwUInt16 *indices, u32 indexPhysAddr, RwUInt32 numIndices, bool lastingIndices,
                            bool prelit, bool textured, bool modulate, bool unlitBuilding, bool unlitNotPrelit,
                            PortAtomicRender render, bool counted, bool matfxAtomic, bool allowMatfx)
{
    RpMaterial *material = source.material;
    if (!material || !numIndices)
        return false;
    mesh.indices = indices;
    mesh.indexPhysAddr = indexPhysAddr;
    mesh.lastingIndices = lastingIndices;
    // Count a shared buffer once
    mesh.numVertices = counted ? 0 : instance->numVertices;
    mesh.numIndices = numIndices;
    mesh.primitive = source.primitive;
    bool white = *(const RwUInt32 *)&material->color == *(const RwUInt32 *)&WHITE;
    mesh.color = (modulate && !white) ? material->color : WHITE;
    mesh.surfaceAmbient = material->surfaceProps.ambient;
    mesh.surfaceDiffuse = material->surfaceProps.diffuse;
    mesh.vertexAlpha = source.vertexAlpha || material->color.alpha != 255;
    // Limit drawn indices and vertices when fewer wheels are visible:
    // - counted vertices: those copies' only
    if (drawingWheels > 0 && drawingWheels < instance->wheelCount) {
        mesh.numIndices = numIndices / instance->wheelCount * drawingWheels;
        mesh.numVertices = mesh.numVertices / instance->wheelCount * drawingWheels;
    }
    // Both paths test the flags (D3D9RenderPreLit)
    mesh.texture = textured ? material->texture : NULL;
    // Unlit buildings skip the material colour
    if (unlitBuilding)
        mesh.color = WHITE;
    if (unlitNotPrelit) {
        mesh.texture = NULL;
        mesh.color = OPAQUE_BLACK;
    }
    // Draw gated MatFX environment-map pass on world and building atomics.
    if (allowMatfx) {
        PortRenderPass matfxPass;
        if (PortMatFXSetupPass(render, matfxAtomic, material, &matfxPass)) {
            PortRenderSetPass(&matfxPass);
            bool drawn = PortRenderDrawMesh(mesh);
            PortRenderSetPass(NULL);
            return drawn;
        }
    }
    return PortRenderDrawMesh(mesh);
}

inline bool SubmitMeshItem(PortWorldMesh &mesh, const GeometryInstance *instance, const MeshInstance &source,
                           bool prelit, bool textured, bool modulate, bool unlitBuilding, bool unlitNotPrelit,
                           PortAtomicRender render, bool counted, bool matfxAtomic, bool allowMatfx)
{
    const u32 indexPhys =
        instance->indicesPhysAddr ? instance->indicesPhysAddr + source.firstIndex * sizeof(RwUInt16) : 0;
    return SubmitMeshRange(mesh, instance, source, instance->indices + source.firstIndex, indexPhys, source.numIndices,
                           true, prelit, textured, modulate, unlitBuilding, unlitNotPrelit, render, counted,
                           matfxAtomic, allowMatfx);
}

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

// RenderWare D3D9 render callback semantics
// - lit: clamp(m * (S*ambient + prelit + diffuse*sum))
// - unlit prelit: vertex colour times m
// - unlit prelit buildings: vertex colour only
// - unlit, not prelit: opaque black
// - vertices: per-frame skinned copy, or NULL
// - counted: the shared buffer's vertices were counted
bool RenderMesh(const GeometryInstance *instance, RwUInt16 i, RwUInt32 flags, PortAtomicRender render, bool lit,
                const PortWorldVertex *vertices, bool counted, PortDrawClass drawClass, bool matfxAtomic = false,
                bool allowMatfx = false)
{
    const MeshInstance &source = ((const MeshInstance *)(instance + 1))[i];
    if (!source.material || !source.numIndices)
        return false;
    bool prelit = (flags & rpGEOMETRYPRELIT) != 0;
    bool textured = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    bool modulate = (flags & rpGEOMETRYMODULATEMATERIALCOLOR) != 0;
    bool unlitBuilding = render != PORT_ATOMIC_RENDER_DEFAULT && !lit;
    bool unlitNotPrelit = !lit && !prelit;
    bool useMatfx = allowMatfx && instance->hasMatFxEnv && !vertices && instance->normals && PortVfxGetMatFxEnv() &&
                    !PortRenderStereoActive();
    PortWorldMesh mesh;
    InitMeshCommon(mesh, instance, lit, vertices, drawClass);
    return SubmitMeshItem(mesh, instance, source, prelit, textured, modulate, unlitBuilding, unlitNotPrelit, render,
                          counted, matfxAtomic, useMatfx);
}

void RenderInstance(const GeometryInstance *instance, RwUInt32 flags, PortAtomicRender render, bool lit,
                    const PortWorldVertex *vertices, PortDrawClass drawClass, bool matfxAtomic = false)
{
    bool counted = false;
    bool prelit = (flags & rpGEOMETRYPRELIT) != 0;
    bool textured = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    bool modulate = (flags & rpGEOMETRYMODULATEMATERIALCOLOR) != 0;
    bool unlitBuilding = render != PORT_ATOMIC_RENDER_DEFAULT && !lit;
    bool unlitNotPrelit = !lit && !prelit;
    bool allowMatfx = instance->hasMatFxEnv &&
                      (matfxAtomic || render == PORT_ATOMIC_RENDER_BUILDING ||
                       render == PORT_ATOMIC_RENDER_BUILDING_DN) &&
                      !vertices && instance->normals && PortVfxGetMatFxEnv() && !PortRenderStereoActive();
    PortWorldMesh mesh;
    InitMeshCommon(mesh, instance, lit, vertices, drawClass);
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    for (RwUInt16 i = 0; i < instance->numMeshes; i++)
        counted = SubmitMeshItem(mesh, instance, meshes[i], prelit, textured, modulate, unlitBuilding, unlitNotPrelit,
                                 render, counted, matfxAtomic, allowMatfx) ||
                  counted;
}

// Expand strip or fan into triangle list indices; NULL counts:
// - strips: odd triangles swapped, as the GPU orders them
// - fans from the first index; degenerates dropped
RwUInt32 ListIndices(GPU_Primitive_t primitive, const RwUInt16 *in, RwUInt32 count, RwUInt16 offset, RwUInt16 *out)
{
    if (primitive == GPU_TRIANGLES) {
        if (out)
            for (RwUInt32 i = 0; i < count; i++)
                out[i] = (RwUInt16)(in[i] + offset);
        return count;
    }
    RwUInt32 used = 0;
    for (RwUInt32 i = 0; i + 2 < count; i++) {
        RwUInt16 a = primitive == GPU_TRIANGLE_FAN ? in[0] : in[i];
        RwUInt16 b = in[i + 1];
        RwUInt16 c = in[i + 2];
        if (a == b || b == c || a == c)
            continue;
        if (primitive == GPU_TRIANGLE_STRIP && (i & 1)) {
            RwUInt16 swap = a;
            a = b;
            b = swap;
        }
        if (out) {
            out[used] = (RwUInt16)(a + offset);
            out[used + 1] = (RwUInt16)(b + offset);
            out[used + 2] = (RwUInt16)(c + offset);
        }
        used += 3;
    }
    return used;
}

// Duplicate an atomic instance into one contiguous wheel-set vertex/index block:
// - copy k: normal w = 6k, using modelview at 0 then wheelRows
// - per mesh: copy 0's triangles, then copy 1's
RwResEntry *BuildWheelSet(const GeometryInstance *instance, int count)
{
    if (!instance->vertices || instance->vertexLayout != PORT_WORLD_LAYOUT_FLOAT_5 ||
        instance->numVertices * count > 65536)
        return NULL;
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    RwUInt32 totalIndices = 0;
    for (RwUInt16 i = 0; i < instance->numMeshes; i++)
        totalIndices += count * ListIndices(meshes[i].primitive, instance->indices + meshes[i].firstIndex,
                                            meshes[i].numIndices, 0, NULL);
    size_t entryBytes = sizeof(RwResEntry) + sizeof(GeometryInstance) + instance->numMeshes * sizeof(MeshInstance);
    RwResEntry *entry = (RwResEntry *)malloc(entryBytes);
    if (!entry)
        return NULL;
    memset(entry, 0, entryBytes);
    size_t vertexBytes = instance->numVertices * count * sizeof(PortWorldVertex);
    size_t bytes = vertexBytes + totalIndices * sizeof(RwUInt16);
    RwUInt8 *storage = (RwUInt8 *)linearAlloc(bytes);
    if (!storage) {
        free(entry);
        PortMemoryLinearShortfall(bytes);
        return NULL;
    }
    GeometryInstance *set = (GeometryInstance *)(entry + 1);
    set->storage = storage;
    set->bytes = bytes;
    set->vertices = (void *)storage;
    set->indices = (RwUInt16 *)(storage + vertexBytes);
    set->vertexPhysAddr = osConvertVirtToPhys(set->vertices);
    set->indicesPhysAddr = totalIndices ? osConvertVirtToPhys(set->indices) : 0;
    set->numVertices = instance->numVertices * count;
    set->serialNumber = instance->serialNumber;
    set->numMeshes = instance->numMeshes;
    set->normals = instance->normals;
    set->hasMatFxEnv = instance->hasMatFxEnv;
    set->hasNightColours = instance->hasNightColours;
    set->isSkinned = false;
    set->vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    PortWorldPackIdentity(&set->pack);
    set->wheelCount = count;
    for (int k = 0; k < count; k++) {
        PortWorldVertex *copy = (PortWorldVertex *)set->vertices + k * instance->numVertices;
        memcpy(copy, instance->vertices, instance->numVertices * sizeof(PortWorldVertex));
        for (RwUInt32 v = 0; v < instance->numVertices; v++)
            copy[v].normal[3] = (RwInt8)(6 * k);
    }
    MeshInstance *out = (MeshInstance *)(set + 1);
    RwUInt32 next = 0;
    for (RwUInt16 i = 0; i < instance->numMeshes; i++) {
        out[i] = meshes[i];
        out[i].firstIndex = next;
        out[i].primitive = GPU_TRIANGLES;
        for (int k = 0; k < count; k++)
            next += ListIndices(meshes[i].primitive, instance->indices + meshes[i].firstIndex, meshes[i].numIndices,
                                (RwUInt16)(k * instance->numVertices), set->indices + next);
        out[i].numIndices = next - out[i].firstIndex;
    }
    PortGpuFlush(storage, bytes);
    PortRenderGeometryAlloc(bytes);
    return entry;
}

// Track one clump's matching wheel atomics within the current frame:
// - atomics with the same geometry and callback, drawn
// - exact: its materials allow one draw each
// - ready: the leader draws the set
struct WheelGroup {
    RpClump *clump;
    RpGeometry *geometry;
    RwUInt32 frame;
    RpAtomicCallBackRender callback;
    int count;
    bool exact;
    bool ready;
    RpAtomic *atomics[PORT_MAX_WHEEL_SET + 1];
};
WheelGroup wheelGroup;
// The leader drawing its group now, else NULL
RpAtomic *wheelLeader;

RpAtomic *GatherWheel(RpAtomic *atomic, void *data)
{
    WheelGroup *group = (WheelGroup *)data;
    if (RpAtomicGetGeometry(atomic) == group->geometry && RpAtomicGetRenderCallBack(atomic) == group->callback &&
        (RpAtomicGetFlags(atomic) & rpATOMICRENDER) && group->count <= PORT_MAX_WHEEL_SET)
        group->atomics[group->count++] = atomic;
    return atomic;
}

// Return true if all materials support batched wheel-set rendering:
// - opaque: blending order would change across wheels
// - no env map 2: its scroll is per atomic
bool WheelSetExact(const GeometryInstance *instance, RwUInt32 flags)
{
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    for (RwUInt16 i = 0; i < instance->numMeshes; i++) {
        RpMaterial *material = meshes[i].material;
        if (!material || meshes[i].vertexAlpha || material->color.alpha != 255)
            return false;
        if ((CARFX_GET_PASS_CFG(material) & CARFX_ENVMAP2_PASS_BIT) && (flags & rpGEOMETRYTEXTURED2))
            return false;
        RwTexture *texture = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) ? material->texture : NULL;
        if (texture && PortRenderTextureAlpha(texture) != 0)
            return false;
    }
    return true;
}

// Debug class of an atomic render kind
PortDrawClass AtomicDrawClass(PortAtomicRender render)
{
    return render == PORT_ATOMIC_RENDER_BUILDING      ? PORT_DRAW_BUILDING
           : render == PORT_ATOMIC_RENDER_BUILDING_DN ? PORT_DRAW_BUILDING_DN
                                                      : PORT_DRAW_ATOMIC;
}

// Active atomic entry state shared with custom render callbacks:
// - custompipes.h queries and draws through it
struct CallbackDraw {
    RwResEntry *entry;
    RwResEntry *batchEntry;
    const RwMatrix *ltm;
    bool matrixPacked;
    PortAtomicRender render;
    bool lit;
    const PortWorldVertex *vertices;
    bool counted;
    bool batchCounted;
};
CallbackDraw callbackDraw;

inline void EnsureCallbackDrawMatrix(const GeometryInstance *instance)
{
    if (!callbackDraw.ltm || !instance)
        return;
    const bool wantPacked = instance->pack.packed;
    if (callbackDraw.matrixPacked == wantPacked)
        return;
    if (wantPacked)
        PortRenderSetObjectPacked(callbackDraw.ltm, instance->pack.posOffset, instance->pack.posScale);
    else
        PortRenderSetObject(callbackDraw.ltm);
    callbackDraw.matrixPacked = wantPacked;
}

// Resource entry still matches its owner
RwResEntry *ValidEntry(RwResEntry *entry, const RpMeshHeader *header, bool stale)
{
    if (!entry)
        return NULL;
    const GeometryInstance *instance = (const GeometryInstance *)(entry + 1);
    if (stale || instance->serialNumber != header->serialNum || !instance->storage) {
        RwResourcesFreeResEntry(entry);
        return NULL;
    }
    RwResourcesUseResEntry(entry);
    return entry;
}

}  // namespace

// Copy geometry indices into an output buffer starting with zero offset.
RwUInt32 PortPipeListIndices(GPU_Primitive_t primitive, const RwUInt16 *in, RwUInt32 count, RwUInt16 *out)
{
    return ListIndices(primitive, in, count, 0, out);
}

// Return true when building the static GPU skin instance previously failed.
bool PortPipeGpuSkinFailed(const RpGeometry *geometry)
{
    if (!geometry || !geometry->repEntry)
        return false;
    const GeometryInstance *instance = (const GeometryInstance *)(geometry->repEntry + 1);
    return instance->gpuSkinTried && !instance->gpuSkin;
}

// Group matching vehicle wheels so the leader atomic draws them together:
// - matches two to six atomics with identical materials
// - first atomic draws the set and returns true
// - later atomics are skipped and return false
bool PortVehicleWheelSetBegin(RpAtomic *atomic)
{
    wheelLeader = NULL;
    if (!PortVehicleLodWheelSets() || !PortRenderWheelSetsReady())
        return true;
    RpClump *clump = RpAtomicGetClump(atomic);
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (!clump || !geometry || !geometry->mesh || RpGeometryGetNumMorphTargets(geometry) != 1 ||
        RpSkinGeometryGetSkin(geometry) || (geometry->flags & rpGEOMETRYNATIVE))
        return true;
    RwUInt32 frame = PortRenderFrameSerial();
    RpAtomicCallBackRender callback = RpAtomicGetRenderCallBack(atomic);
    WheelGroup &group = wheelGroup;
    bool first = group.clump != clump || group.geometry != geometry || group.frame != frame ||
                 group.callback != callback;
    if (first) {
        group.clump = clump;
        group.geometry = geometry;
        group.frame = frame;
        group.callback = callback;
        group.count = 0;
        group.exact = false;
        group.ready = false;
        RpClumpForAllAtomics(clump, GatherWheel, &group);
    }
    if (group.count < 2 || group.count > PORT_MAX_WHEEL_SET)
        return true;
    if (group.atomics[0] != atomic)
        return !group.ready;
    // The leader: materials as this frame set them
    RwResEntry *entry = ValidEntry(geometry->repEntry, geometry->mesh, geometry->lockedSinceLastInst != 0);
    if (!entry)
        return true;
    GeometryInstance *instance = (GeometryInstance *)(entry + 1);
    group.exact = WheelSetExact(instance, geometry->flags);
    if (!group.exact)
        return true;
    // Built for the most wheels seen
    RwResEntry *wheels = instance->wheels;
    if (!wheels || ((const GeometryInstance *)(wheels + 1))->wheelCount < group.count) {
        if (wheels) {
            DestroyInstance(wheels);
            free(wheels);
        }
        instance->wheels = BuildWheelSet(instance, group.count);
        if (!instance->wheels)
            return true;
    }
    group.ready = true;
    wheelLeader = atomic;
    return true;
}

// Clear the active wheel group and invalidate cache if leader never drew.
void PortVehicleWheelSetEnd()
{
    if (wheelLeader)
        wheelGroup.ready = false;
    wheelLeader = NULL;
}

namespace {

// Lazily build static GPU-skin linear buffers and bone-palette batches for a geometry.
GpuSkinInstance *BuildGpuSkinInstance(RpGeometry *geometry, RpSkin *skin)
{
    if (!geometry || !skin || geometry->numVertices <= 0 || !geometry->mesh || !geometry->mesh->numMeshes)
        return NULL;
    if (geometry->preLitLum || (geometry->flags & rpGEOMETRYPRELIT))
        return NULL;
    if (!geometry->morphTarget || !geometry->morphTarget[0].verts || !geometry->morphTarget[0].normals)
        return NULL;
    const RwMatrixWeights *weights = RpSkinGetVertexBoneWeights(skin);
    const RwUInt32 *indices = RpSkinGetVertexBoneIndices(skin);
    if (!weights || !indices)
        return NULL;
    const RpMeshHeader *header = geometry->mesh;
    if (header->flags & rpMESHHEADERUNINDEXED)
        return NULL;
    int prim = PORT_SKIN_PRIM_TRIANGLES;
    switch (header->flags & rpMESHHEADERPRIMMASK) {
    case 0:
        prim = PORT_SKIN_PRIM_TRIANGLES;
        break;
    case rpMESHHEADERTRISTRIP:
        prim = PORT_SKIN_PRIM_TRISTRIP;
        break;
    case rpMESHHEADERTRIFAN:
        prim = PORT_SKIN_PRIM_TRIFAN;
        break;
    default:
        return NULL;
    }
    RwUInt16 numMeshes = header->numMeshes;
    PortSkinMeshInput stackMeshes[32];
    PortSkinMeshInput *meshInputs =
        numMeshes <= 32 ? stackMeshes : (PortSkinMeshInput *)malloc((size_t)numMeshes * sizeof(PortSkinMeshInput));
    if (!meshInputs)
        return NULL;
    const RpMesh *mesh = FirstMesh(header);
    for (RwUInt16 i = 0; i < numMeshes; i++) {
        meshInputs[i].indices = mesh[i].indices;
        meshInputs[i].numIndices = mesh[i].numIndices;
        meshInputs[i].primitive = prim;
    }
    PortSkinSource src;
    memset(&src, 0, sizeof(src));
    src.numVertices = (RwUInt32)geometry->numVertices;
    src.numBones = RpSkinGetNumBones(skin);
    src.positions = (const float *)geometry->morphTarget[0].verts;
    src.normals = (const float *)geometry->morphTarget[0].normals;
    src.texCoords = (geometry->numTexCoordSets > 0 && geometry->texCoords[0]) ? (const float *)geometry->texCoords[0]
                                                                              : NULL;
    src.weights = (const float *)weights;
    src.indices = (const uint32_t *)indices;
    src.meshes = meshInputs;
    src.numMeshes = numMeshes;
    src.prelit = false;

    PortSkinPaletteOutput built;
    bool ok = PortSkinPaletteBuild(src, &built);
    if (meshInputs != stackMeshes)
        free(meshInputs);
    if (!ok)
        return NULL;

    size_t vertBytes = ((size_t)built.numVertices * sizeof(PortSkinGpuVertex) + 15u) & ~(size_t)15u;
    size_t idxBytes = (size_t)built.numIndices * sizeof(RwUInt16);
    size_t totalBytes = vertBytes + idxBytes;
    RwUInt8 *storage = (RwUInt8 *)linearAlloc(totalBytes);
    if (!storage) {
        PortMemoryLinearShortfall(totalBytes);
        PortSkinPaletteFree(&built);
        return NULL;
    }
    GpuSkinInstance *gs = (GpuSkinInstance *)malloc(sizeof(GpuSkinInstance));
    if (!gs) {
        linearFree(storage);
        PortSkinPaletteFree(&built);
        return NULL;
    }
    memcpy(storage, built.vertices, (size_t)built.numVertices * sizeof(PortSkinGpuVertex));
    memcpy(storage + vertBytes, built.indices, idxBytes);
    gs->storage = storage;
    gs->bytes = totalBytes;
    gs->vertices = (PortSkinGpuVertex *)storage;
    gs->indices = (RwUInt16 *)(storage + vertBytes);
    gs->numVertices = built.numVertices;
    gs->batches = built.batches;
    gs->numBatches = built.numBatches;
    gs->singlePalette = built.singlePalette;
    built.batches = NULL;
    PortSkinPaletteFree(&built);
    PortGpuFlush(storage, totalBytes);
    PortRenderGeometryAlloc(totalBytes);
    return gs;
}

// Submit static GPU-skin batches with per-batch camera-space bones.
void RenderGpuSkinInstance(const GeometryInstance *instance, const GpuSkinInstance *gs, RwUInt32 flags,
                           PortAtomicRender render, bool lit, PortDrawClass drawClass)
{
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    bool prelit = (flags & rpGEOMETRYPRELIT) != 0;
    bool textured = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    bool counted = false;
    bool paletteUploaded = false;
    const RwUInt8 *lastBoneMap = NULL;
    int lastBoneCount = 0;
    C3D_FVec boneRows[PORT_SKIN_MAX_PALETTE_BONES * 3];

    for (RwUInt32 b = 0; b < gs->numBatches; b++) {
        const PortSkinBatch &batch = gs->batches[b];
        if (batch.meshIndex >= instance->numMeshes || !batch.numIndices)
            continue;
        const MeshInstance &source = meshes[batch.meshIndex];
        RpMaterial *material = source.material;
        if (!material)
            continue;
        PortSkinMesh mesh;
        memset(&mesh, 0, sizeof(mesh));
        mesh.drawClass = drawClass;
        mesh.vertices = gs->vertices;
        mesh.indices = gs->indices + batch.firstIndex;
        mesh.numVertices = counted ? 0 : gs->numVertices;
        mesh.numIndices = batch.numIndices;
        bool white = *(const RwUInt32 *)&material->color == *(const RwUInt32 *)&WHITE;
        mesh.color = (flags & rpGEOMETRYMODULATEMATERIALCOLOR) && !white ? material->color : WHITE;
        mesh.surfaceAmbient = material->surfaceProps.ambient;
        mesh.surfaceDiffuse = material->surfaceProps.diffuse;
        mesh.lit = lit;
        mesh.vertexAlpha = source.vertexAlpha || material->color.alpha != 255;
        mesh.texture = textured ? material->texture : NULL;
        if (render != PORT_ATOMIC_RENDER_DEFAULT && !lit)
            mesh.color = WHITE;
        if (!lit && !prelit) {
            mesh.texture = NULL;
            mesh.color = OPAQUE_BLACK;
        }
        bool samePalette = paletteUploaded &&
                           (gs->singlePalette ||
                            (lastBoneMap && lastBoneCount == batch.boneCount &&
                             memcmp(lastBoneMap, batch.boneMap, (size_t)batch.boneCount) == 0));
        if (!samePalette) {
            PortSkinGatherBatchBones(batch.boneMap, batch.boneCount, boneRows);
            mesh.boneRows = boneRows;
            mesh.boneCount = batch.boneCount;
        }
        if (PortRenderDrawSkinMesh(mesh)) {
            counted = true;
            paletteUploaded = true;
            lastBoneMap = batch.boneMap;
            lastBoneCount = batch.boneCount;
        }
    }
}

void CopyCacheText(char *dst, size_t dstBytes, const char *src)
{
    memset(dst, 0, dstBytes);
    if (!src)
        return;
    for (size_t i = 0; i + 1 < dstBytes && src[i]; i++)
        dst[i] = src[i];
}

bool FillCacheEffect(const C2dEffect *fx, GeoCache::EffectRecord *rec)
{
    if (!fx)
        return false;
    memset(rec, 0, sizeof(*rec));
    rec->pos[0] = fx->m_posn.x;
    rec->pos[1] = fx->m_posn.y;
    rec->pos[2] = fx->m_posn.z;
    rec->type = fx->m_type;
    switch (fx->m_type) {
    case ET_LIGHT:
        rec->attr.light.color[0] = fx->attr.l.m_colour.red;
        rec->attr.light.color[1] = fx->attr.l.m_colour.green;
        rec->attr.light.color[2] = fx->attr.l.m_colour.blue;
        rec->attr.light.color[3] = fx->attr.l.m_colour.alpha;
        rec->attr.light.lodDistance = fx->attr.l.m_lodDistance;
        rec->attr.light.size = fx->attr.l.m_size;
        rec->attr.light.coronaSize = fx->attr.l.m_coronaSize;
        rec->attr.light.shadowSize = fx->attr.l.m_shadowSize;
        rec->attr.light.flags = fx->attr.l.m_flags;
        rec->attr.light.flashiness = fx->attr.l.m_flashiness;
        rec->attr.light.reflectionType = fx->attr.l.m_reflectionType;
        rec->attr.light.lensFlareType = fx->attr.l.m_lensFlareType;
        rec->attr.light.shadowAlpha = fx->attr.l.m_shadowAlpha;
        rec->attr.light.shadowDepth = fx->attr.l.m_shadowDepth;
        rec->attr.light.lightDirX = fx->attr.l.m_lightDirX;
        rec->attr.light.lightDirY = fx->attr.l.m_lightDirY;
        rec->attr.light.lightDirZ = fx->attr.l.m_lightDirZ;
        if (fx->attr.l.m_pCoronaTex)
            CopyCacheText(rec->attr.light.coronaTex, sizeof(rec->attr.light.coronaTex),
                          RwTextureGetName(fx->attr.l.m_pCoronaTex));
        if (fx->attr.l.m_pShadowTex)
            CopyCacheText(rec->attr.light.shadowTex, sizeof(rec->attr.light.shadowTex),
                          RwTextureGetName(fx->attr.l.m_pShadowTex));
        return true;
    case ET_PARTICLE:
        CopyCacheText(rec->attr.particle.name, sizeof(rec->attr.particle.name), fx->attr.p.m_name);
        return true;
    case ET_PEDQUEUE:
        rec->attr.pedQueue.queueDir[0] = fx->attr.q.m_queueDir.x;
        rec->attr.pedQueue.queueDir[1] = fx->attr.q.m_queueDir.y;
        rec->attr.pedQueue.queueDir[2] = fx->attr.q.m_queueDir.z;
        rec->attr.pedQueue.useDir[0] = fx->attr.q.m_useDir.x;
        rec->attr.pedQueue.useDir[1] = fx->attr.q.m_useDir.y;
        rec->attr.pedQueue.useDir[2] = fx->attr.q.m_useDir.z;
        rec->attr.pedQueue.forwardDir[0] = fx->attr.q.m_forwardDir.x;
        rec->attr.pedQueue.forwardDir[1] = fx->attr.q.m_forwardDir.y;
        rec->attr.pedQueue.forwardDir[2] = fx->attr.q.m_forwardDir.z;
        rec->attr.pedQueue.queueType = fx->attr.q.m_type;
        rec->attr.pedQueue.interest = fx->attr.q.m_interest;
        rec->attr.pedQueue.lookAt = fx->attr.q.m_lookAt;
        rec->attr.pedQueue.flags = fx->attr.q.m_flags;
        memcpy(rec->attr.pedQueue.scriptName, fx->attr.q.m_scriptName, sizeof(rec->attr.pedQueue.scriptName));
        return true;
    case ET_SUNGLARE:
        return true;
    case ET_INTERIOR:
        rec->attr.interior.interiorType = fx->attr.i.m_type;
        rec->attr.interior.group = fx->attr.i.m_group;
        rec->attr.interior.width = fx->attr.i.m_width;
        rec->attr.interior.depth = fx->attr.i.m_depth;
        rec->attr.interior.height = fx->attr.i.m_height;
        rec->attr.interior.door = fx->attr.i.m_door;
        rec->attr.interior.lDoorStart = fx->attr.i.m_lDoorStart;
        rec->attr.interior.lDoorEnd = fx->attr.i.m_lDoorEnd;
        rec->attr.interior.rDoorStart = fx->attr.i.m_rDoorStart;
        rec->attr.interior.rDoorEnd = fx->attr.i.m_rDoorEnd;
        rec->attr.interior.tDoorStart = fx->attr.i.m_tDoorStart;
        rec->attr.interior.tDoorEnd = fx->attr.i.m_tDoorEnd;
        rec->attr.interior.lWindowStart = fx->attr.i.m_lWindowStart;
        rec->attr.interior.lWindowEnd = fx->attr.i.m_lWindowEnd;
        rec->attr.interior.rWindowStart = fx->attr.i.m_rWindowStart;
        rec->attr.interior.rWindowEnd = fx->attr.i.m_rWindowEnd;
        rec->attr.interior.tWindowStart = fx->attr.i.m_tWindowStart;
        rec->attr.interior.tWindowEnd = fx->attr.i.m_tWindowEnd;
        memcpy(rec->attr.interior.noGoLeft, fx->attr.i.m_noGoLeft, 3);
        memcpy(rec->attr.interior.noGoBottom, fx->attr.i.m_noGoBottom, 3);
        memcpy(rec->attr.interior.noGoWidth, fx->attr.i.m_noGoWidth, 3);
        memcpy(rec->attr.interior.noGoDepth, fx->attr.i.m_noGoDepth, 3);
        rec->attr.interior.seed = fx->attr.i.m_seed;
        rec->attr.interior.status = fx->attr.i.m_status;
        rec->attr.interior.rot = fx->attr.i.m_rot;
        return true;
    case ET_ENTRYEXIT:
        rec->attr.entryExit.prot = fx->attr.e.prot;
        rec->attr.entryExit.wx = fx->attr.e.wx;
        rec->attr.entryExit.wy = fx->attr.e.wy;
        rec->attr.entryExit.spawnx = fx->attr.e.spawnx;
        rec->attr.entryExit.spawny = fx->attr.e.spawny;
        rec->attr.entryExit.spawnz = fx->attr.e.spawnz;
        rec->attr.entryExit.spawnrot = fx->attr.e.spawnrot;
        rec->attr.entryExit.areacode = fx->attr.e.areacode;
        rec->attr.entryExit.flags = fx->attr.e.flags;
        rec->attr.entryExit.extracol = fx->attr.e.extracol;
        memcpy(rec->attr.entryExit.title, fx->attr.e.cTitle, sizeof(rec->attr.entryExit.title));
        rec->attr.entryExit.openTime = fx->attr.e.openTime;
        rec->attr.entryExit.shutTime = fx->attr.e.shutTime;
        rec->attr.entryExit.extraFlags = fx->attr.e.extraFlags;
        return true;
    case ET_ROADSIGN:
        rec->attr.roadsign.width = fx->attr.rs.width;
        rec->attr.roadsign.height = fx->attr.rs.height;
        rec->attr.roadsign.rotX = fx->attr.rs.rotX;
        rec->attr.roadsign.rotY = fx->attr.rs.rotY;
        rec->attr.roadsign.rotZ = fx->attr.rs.rotZ;
        rec->attr.roadsign.flags = fx->attr.rs.flags;
        if (fx->attr.rs.textTabPtr) {
            rec->attr.roadsign.hasText = 1;
            memcpy(rec->attr.roadsign.text, fx->attr.rs.textTabPtr, sizeof(rec->attr.roadsign.text));
        }
        return true;
    case ET_TRIGGERPOINT:
        rec->attr.triggerPoint.index = fx->attr.t.Index;
        return true;
    case ET_COVERPOINT:
        rec->attr.coverPoint.dirX = fx->attr.c.DirOfCoverX;
        rec->attr.coverPoint.dirY = fx->attr.c.DirOfCoverY;
        rec->attr.coverPoint.usage = fx->attr.c.Usage;
        return true;
    case ET_ESCALATOR:
        rec->attr.escalator.coors1[0] = fx->attr.es.Coors1X;
        rec->attr.escalator.coors1[1] = fx->attr.es.Coors1Y;
        rec->attr.escalator.coors1[2] = fx->attr.es.Coors1Z;
        rec->attr.escalator.coors2[0] = fx->attr.es.Coors2X;
        rec->attr.escalator.coors2[1] = fx->attr.es.Coors2Y;
        rec->attr.escalator.coors2[2] = fx->attr.es.Coors2Z;
        rec->attr.escalator.coors3[0] = fx->attr.es.Coors3X;
        rec->attr.escalator.coors3[1] = fx->attr.es.Coors3Y;
        rec->attr.escalator.coors3[2] = fx->attr.es.Coors3Z;
        rec->attr.escalator.goingUp = fx->attr.es.bGoingUp ? 1 : 0;
        return true;
    default:
        return false;
    }
}

bool EncodeCachedPrimitive(GPU_Primitive_t primitive, uint8_t *outPrimitive)
{
    switch (primitive) {
    case GPU_TRIANGLES:
        *outPrimitive = GeoCache::PRIMITIVE_TRIANGLES;
        return true;
    case GPU_TRIANGLE_STRIP:
        *outPrimitive = GeoCache::PRIMITIVE_TRIANGLE_STRIP;
        return true;
    case GPU_TRIANGLE_FAN:
        *outPrimitive = GeoCache::PRIMITIVE_TRIANGLE_FAN;
        return true;
    default:
        return false;
    }
}

void CaptureAtomicGeoCache(const RxPipelineNode *self, RpAtomic *atomic, RpGeometry *geometry, const RpSkin *skin,
                           RwInt32 numMorphTargets, const InstanceSource &source, const RwResEntry *entry)
{
    int32 modelIndex = CVisibilityPlugins::GetModelInfoIndex(atomic);
    if (!PortGeoCacheShouldCapture(modelIndex))
        return;

    u64 startTicks = svcGetSystemTick();
    CBaseModelInfo *mi = CModelInfo::GetModelInfo(modelIndex);
    if (!mi || mi->GetRwModelType() != rpATOMIC) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    CAtomicModelInfo *ami = mi->AsAtomicModelInfoPtr();
    if (!ami || ami->GetIsUpgrade() || mi->AsDamageAtomicModelInfoPtr() != NULL) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    if (source.skinned || skin != NULL || numMorphTargets != 1 || source.positionsEnd != NULL) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    const RpMeshHeader *header = source.meshHeader;
    const GeometryInstance *instance = (const GeometryInstance *)(entry + 1);
    if ((geometry->flags & rpGEOMETRYNATIVE) || !header || (header->flags & rpMESHHEADERUNINDEXED) ||
        !instance->vertices || !instance->indices || instance->numVertices == 0 ||
        instance->numVertices > GeoCache::MAX_VERTICES || header->numMeshes == 0 ||
        header->numMeshes > GeoCache::MAX_GROUPS || instance->numMeshes != header->numMeshes) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    if (g_BreakablePlugin > 0 && *RWPLUGINOFFSET(void *, geometry, g_BreakablePlugin) != NULL) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    const NodeData *node = (const NodeData *)self->privateData;
    if ((node && node->callback != NULL) || RpMatFXAtomicQueryEffects(atomic) != 0) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    uint32_t totalIndices = 0;
    for (RwUInt16 g = 0; g < instance->numMeshes; g++) {
        RpMaterial *mat = meshes[g].material;
        uint8_t encodedPrim = 0;
        if (!mat || RpMatFXMaterialGetEffects(mat) != rpMATFXEFFECTNULL ||
            (CBMATFX_GET_PASS_CFG(mat) & CBMATFX_PASS_BITS) != 0 || RpMaterialUVAnimExists(mat) ||
            !EncodeCachedPrimitive(meshes[g].primitive, &encodedPrim)) {
            PortGeoCacheExcludeModel(modelIndex);
            return;
        }
        totalIndices += meshes[g].numIndices;
    }
    uint32_t effectCount = RpGeometryGetNum2dEffects(geometry);
    if (effectCount > (1u << 16)) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }
    for (uint32_t e = 0; e < effectCount; e++) {
        GeoCache::EffectRecord check;
        if (!FillCacheEffect(RpGeometryGet2dEffect(geometry, e), &check)) {
            PortGeoCacheExcludeModel(modelIndex);
            return;
        }
    }

    uint32_t vertexStride = 0;
    PortWorldLayoutBuffer(instance->vertexLayout, NULL, NULL, &vertexStride, NULL);
    if (vertexStride < 12 || vertexStride > 64) {
        PortGeoCacheExcludeModel(modelIndex);
        return;
    }

    GeoCache::EntryInfo info;
    memset(&info, 0, sizeof(info));
    if (instance->normals)
        info.flags |= GeoCache::ENTRY_NORMALS;
    if (source.night)
        info.flags |= GeoCache::ENTRY_NIGHT_COLOURS;
    if (source.texCoords1)
        info.flags |= GeoCache::ENTRY_SECOND_UV;
    if (instance->pack.packed)
        info.flags |= GeoCache::ENTRY_PACKED;
    info.geometryFlags = PortGeoCacheEffectiveGeometryFlags(geometry, geometry->flags);
    info.pipeline = GetPipelineID(atomic);
    info.vertexCount = instance->numVertices;
    info.vertexStride = vertexStride;
    info.indexCount = totalIndices;
    const RwSphere &sphere = geometry->morphTarget[0].boundingSphere;
    info.sphere[0] = sphere.center.x;
    info.sphere[1] = sphere.center.y;
    info.sphere[2] = sphere.center.z;
    info.sphere[3] = sphere.radius;
    if (source.positions && source.numVertices > 0) {
        info.boxMin[0] = info.boxMax[0] = source.positions[0].x;
        info.boxMin[1] = info.boxMax[1] = source.positions[0].y;
        info.boxMin[2] = info.boxMax[2] = source.positions[0].z;
        for (RwUInt32 v = 1; v < source.numVertices; v++) {
            const RwV3d &p = source.positions[v];
            if (p.x < info.boxMin[0])
                info.boxMin[0] = p.x;
            if (p.x > info.boxMax[0])
                info.boxMax[0] = p.x;
            if (p.y < info.boxMin[1])
                info.boxMin[1] = p.y;
            if (p.y > info.boxMax[1])
                info.boxMax[1] = p.y;
            if (p.z < info.boxMin[2])
                info.boxMin[2] = p.z;
            if (p.z > info.boxMax[2])
                info.boxMax[2] = p.z;
        }
    }
    for (int i = 0; i < 3; i++) {
        info.posOffset[i] = instance->pack.posOffset[i];
        info.posScale[i] = instance->pack.posScale[i];
    }
    for (int i = 0; i < 2; i++) {
        info.uvOffset[i] = instance->pack.uvOffset[i];
        info.uvScale[i] = instance->pack.uvScale[i];
    }

    uint32_t groupCount = instance->numMeshes;
    GeoCache::Group stackGroups[32];
    GeoCache::Group *heapGroups = NULL;
    GeoCache::Group *groups = stackGroups;
    if (groupCount > 32) {
        heapGroups = (GeoCache::Group *)malloc((size_t)groupCount * sizeof(GeoCache::Group));
        if (!heapGroups)
            return;
        groups = heapGroups;
    }
    const bool hasAlphaOverride = PortGeoCacheHasAlphaOverride(geometry);
    for (uint32_t g = 0; g < groupCount; g++) {
        GeoCache::Group &dst = groups[g];
        RpMaterial *mat = meshes[g].material;
        memset(&dst, 0, sizeof(dst));
        dst.firstIndex = meshes[g].firstIndex;
        dst.indexCount = meshes[g].numIndices;
        if (!EncodeCachedPrimitive(meshes[g].primitive, &dst.primitive)) {
            PortGeoCacheExcludeModel(modelIndex);
            free(heapGroups);
            return;
        }
        dst.vertexAlpha = meshes[g].vertexAlpha ? 1 : 0;
        dst.color[0] = mat->color.red;
        dst.color[1] = mat->color.green;
        dst.color[2] = mat->color.blue;
        uint8_t alpha = mat->color.alpha;
        if (hasAlphaOverride) {
            for (RwInt32 m = 0; m < geometry->matList.numMaterials; m++) {
                if (geometry->matList.materials[m] == mat) {
                    alpha = PortGeoCacheEffectiveMaterialAlpha(geometry, m, alpha);
                    break;
                }
            }
        }
        dst.color[3] = alpha;
        dst.ambient = mat->surfaceProps.ambient;
        dst.specular = mat->surfaceProps.specular;
        dst.diffuse = mat->surfaceProps.diffuse;
        if (mat->texture) {
            dst.materialFlags = mat->texture->filterAddressing;
            CopyCacheText(dst.texture, sizeof(dst.texture), mat->texture->name);
            CopyCacheText(dst.mask, sizeof(dst.mask), mat->texture->mask);
        }
    }

    uint32_t effectBytes = effectCount * GeoCache::EFFECT_RECORD_BYTES;
    uint8_t stackEffects[8 * GeoCache::EFFECT_RECORD_BYTES];
    uint8_t *heapEffects = NULL;
    uint8_t *effectData = NULL;
    if (effectBytes > 0) {
        if (effectCount <= 8) {
            effectData = stackEffects;
        } else {
            heapEffects = (uint8_t *)malloc(effectBytes);
            if (!heapEffects) {
                free(heapGroups);
                return;
            }
            effectData = heapEffects;
        }
        for (uint32_t e = 0; e < effectCount; e++) {
            GeoCache::EffectRecord rec;
            FillCacheEffect(RpGeometryGet2dEffect(geometry, e), &rec);
            GeoCache::WriteEffect(rec, effectData + (size_t)e * GeoCache::EFFECT_RECORD_BYTES);
        }
    }

    TexCache::Buffer *buf = PortGeoCacheAllocBuffer();
    if (buf && GeoCache::BuildEntry(info, groups, groupCount, effectData, effectBytes, effectCount, instance->vertices,
                                    instance->indices, buf) == GeoCache::REASON_OK) {
        PortGeoCacheEnqueue(modelIndex, buf);
        buf = NULL;
    }
    PortGeoCacheFreeBuffer(buf);
    free(heapEffects);
    free(heapGroups);

    u64 elapsedTicks = svcGetSystemTick() - startTicks;
    uint32_t us = (uint32_t)((elapsedTicks * 1000000ull + SYSCLOCK_ARM11 / 2) / SYSCLOCK_ARM11);
    PortGeoCacheRecordMainUs(us);
}

void FillStaticInstanceSource(RpGeometry *geometry, const RpInterpolator &interpolator, bool morphing,
                              bool skinned, bool texCoords1, bool keepFloat, bool hasMatFxEnv, InstanceSource *source)
{
    const RpMorphTarget &start = geometry->morphTarget[interpolator.startMorphTarget];
    const RpMorphTarget &finish = geometry->morphTarget[interpolator.endMorphTarget];
    memset(source, 0, sizeof(*source));
    source->numVertices = (RwUInt32)geometry->numVertices;
    source->positions = start.verts;
    source->normals = (geometry->flags & rpGEOMETRYNORMALS) ? start.normals : NULL;
    if (morphing) {
        source->positionsEnd = finish.verts;
        source->normalsEnd = source->normals ? finish.normals : NULL;
        source->morph = interpolator.recipTime * interpolator.position;
    }
    source->colors = (geometry->flags & rpGEOMETRYPRELIT) ? geometry->preLitLum : NULL;
    source->night = PortPipeNightColours(geometry);
    source->texCoords = geometry->numTexCoordSets > 0 ? geometry->texCoords[0] : NULL;
    if (texCoords1 && geometry->numTexCoordSets > 1)
        source->texCoords1 = geometry->texCoords[1];
    source->meshHeader = geometry->mesh;
    source->skinned = skinned;
    source->keepFloat = keepFloat;
    source->hasMatFxEnv = hasMatFxEnv;
}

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

// Atomic node implementation, wrapped externally for render-stage timing.
RwBool AtomicNode(RxPipelineNode *self, const RxPipelineNodeParam *params)
{
    RpAtomic *atomic = (RpAtomic *)RxPipelineNodeParamGetData(params);
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (!geometry || geometry->numVertices <= 0 || !geometry->mesh || !geometry->mesh->numMeshes)
        return TRUE;
    if (!PortRenderWorldReady())
        return TRUE;
    if (geometry->flags & rpGEOMETRYNATIVE) {
        PortRenderRejectMesh("native geometry");
        return TRUE;
    }
    RpSkin *skin = RpSkinGeometryGetSkin(geometry);
    RwInt32 numMorphTargets = RpGeometryGetNumMorphTargets(geometry);
    const RpInterpolator &interpolator = atomic->interpolator;
    bool morphing = numMorphTargets != 1 && interpolator.startMorphTarget != interpolator.endMorphTarget;
    RwResEntry **ownerRef = numMorphTargets == 1 ? &geometry->repEntry : &atomic->repEntry;
    void *owner = numMorphTargets == 1 ? (void *)geometry : (void *)atomic;
    // A skin set or removed after instancing
    bool layout = *ownerRef && ((const GeometryInstance *)(*ownerRef + 1))->isSkinned != (skin != NULL);
    bool stale = geometry->lockedSinceLastInst != 0 || morphing || layout;
    RwResEntry *entry = ValidEntry(*ownerRef, geometry->mesh, stale);
    if (!entry) {
        if (!geometry->morphTarget || !geometry->morphTarget[interpolator.startMorphTarget].verts)
            return TRUE;
        const NodeData *node = (const NodeData *)self->privateData;
        bool hasMatFxEnv = !(node && node->callback) && PortMatFXHasEnvMap(geometry);
        InstanceSource source;
        FillStaticInstanceSource(geometry, interpolator, morphing, skin != NULL, node && node->texCoords1,
                                 (node && node->callback != NULL) || hasMatFxEnv, hasMatFxEnv, &source);
        entry = Instance(owner, ownerRef, source);
        if (!entry)
            return TRUE;
        geometry->lockedSinceLastInst = 0;
        CaptureAtomicGeoCache(self, atomic, geometry, skin, numMorphTargets, source, entry);
    }

    NodeData *data = (NodeData *)self->privateData;
    PortAtomicRender render = data ? data->render : PORT_ATOMIC_RENDER_DEFAULT;
    GeometryInstance *mutableInstance = (GeometryInstance *)(entry + 1);
    const GpuSkinInstance *gpuSkin = NULL;
    // Skinned vertices are produced in camera-relative world space.
    const PortWorldVertex *skinned = NULL;
    if (skin) {
        // Use native four-weight GPU vertex-shader skinning with Core 2 CPU fallback.
        if (PortVfxGetGpuSkinning() && PortRenderSkinReady() &&
            !(data && data->callback) && numMorphTargets == 1) {
            if (!mutableInstance->gpuSkinTried) {
                mutableInstance->gpuSkinTried = true;
                mutableInstance->gpuSkin = BuildGpuSkinInstance(geometry, skin);
            }
            if (mutableInstance->gpuSkin) {
                float viewRot[3][3];
                PortRenderGetViewRotation(viewRot);
                bool bonesOk = false;
                PORT_RENDER(PORT_RENDER_SKIN,
                            bonesOk = PortSkinPrepareCameraBones(atomic, skin, viewRot, *PortRenderViewOrigin(), NULL));
                if (bonesOk)
                    gpuSkin = mutableInstance->gpuSkin;
            }
        }
        if (!gpuSkin) {
            // Measure CPU skinning under its dedicated render stage.
            PORT_RENDER(PORT_RENDER_SKIN, skinned = PortSkinAtomic(atomic, geometry, skin));
            if (!skinned)
                return TRUE;
        }
    }
    // Collect all wheel-set transforms to instance the whole group together.
    RwResEntry *wheels = NULL;
    const RwMatrix *wheelMatrices[PORT_MAX_WHEEL_SET];
    if (atomic == wheelLeader && !skinned && !gpuSkin && entry == geometry->repEntry) {
        wheels = ((const GeometryInstance *)(entry + 1))->wheels;
        for (int k = 0; wheels && k < wheelGroup.count; k++)
            wheelMatrices[k] = RwFrameGetLTM(RpAtomicGetFrame(wheelGroup.atomics[k]));
        wheelGroup.ready = wheels != NULL;
        wheelLeader = NULL;
    }
    // Count source model triangles alongside strip primitive statistics.
    PortVisibilityModelTriangles(
        PanelBatchAtomicModelTriangles(atomic, geometry->numTriangles * (wheels ? wheelGroup.count : 1)));
    bool timing = PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    PortWorldLights lights;
    bool lit = (geometry->flags & rpGEOMETRYLIGHT) && CollectLights(rpLIGHTLIGHTATOMICS, &lights);
    if (geometry->flags & rpGEOMETRYLIGHT)
        lit = CollectAtomicLocalLights(atomic, &lights) || lit;
    // GPU-skinned atomics upload camera-space lights and bone palettes directly.
    if (gpuSkin) {
        PortRenderSetSkinLights(lit ? &lights : NULL);
        if (timing)
            PortCountersStage(PORT_STAGE_LIGHTS, stage);
        RenderGpuSkinInstance(mutableInstance, gpuSkin, geometry->flags, render, lit, AtomicDrawClass(render));
        return TRUE;
    }
    PortRenderSetLights(lit ? &lights : NULL);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_LIGHTS, stage);
    const GeometryInstance *instance = (const GeometryInstance *)(entry + 1);
    RwResEntry *batchEntry = NULL;
    bool useBatchPackInitial = false;
    if (data && data->callback && !skinned && !wheels && !instance->pack.packed) {
        batchEntry = PortVehiclePanelBatchGetRenderEntry(atomic);
        if (batchEntry && ((const GeometryInstance *)(batchEntry + 1))->pack.packed) {
            int ob = 0, oe = 0, ab = 0, ae = 0;
            PortVehiclePanelBatchGetMeshRanges(atomic, &ob, &oe, &ab, &ae);
            useBatchPackInitial = (oe > ob) || (ae > ab);
        }
    }
    const RwMatrix *atomicLtm = (!skinned && !wheels) ? RwFrameGetLTM(RpAtomicGetFrame(atomic)) : NULL;
    bool matrixPacked = false;
    if (skinned) {
        PortRenderSetCameraRelative();
    } else if (wheels) {
        PortRenderSetWheelSet(wheelMatrices, wheelGroup.count);
    } else if (useBatchPackInitial) {
        const GeometryInstance *batchInst = (const GeometryInstance *)(batchEntry + 1);
        PortRenderSetObjectPacked(atomicLtm, batchInst->pack.posOffset, batchInst->pack.posScale);
        matrixPacked = true;
    } else if (instance->pack.packed) {
        PortRenderSetObjectPacked(atomicLtm, instance->pack.posOffset, instance->pack.posScale);
        matrixPacked = true;
    } else {
        PortRenderSetObject(atomicLtm);
    }
    if (timing)
        PortCountersStage(PORT_STAGE_MATRIX, stage);
    // Substitute the instanced wheel-set geometry entry and draw count.
    if (wheels) {
        entry = wheels;
        drawingWheels = wheelGroup.count;
    }
    RwReal balance = -1.0f;
    if (render == PORT_ATOMIC_RENDER_BUILDING_DN && instance->hasNightColours) {
        balance = PortPipeDayNightBalance();
    }
    PortRenderSetDayNight(balance);
    if (data && data->callback) {
        CallbackDraw draw = {entry, batchEntry, atomicLtm, matrixPacked, render, lit, skinned, false, false};
        callbackDraw = draw;
        data->callback(entry, atomic, rpATOMIC, geometry->flags);
        callbackDraw.entry = NULL;
        callbackDraw.batchEntry = NULL;
        callbackDraw.ltm = NULL;
        callbackDraw.matrixPacked = false;
        // Clear per-pass car pipeline state after callback rendering finishes.
        PortRenderEndPasses();
    } else {
        const GeometryInstance *drawInstance = (const GeometryInstance *)(entry + 1);
        bool matfxAtomic = drawInstance->hasMatFxEnv && RpMatFXAtomicQueryEffects(atomic) != 0;
        if (!PortVfxGetMatFxEnv() || PortRenderStereoActive())
            PortMatFXSkipped(atomic);
        RenderInstance(drawInstance, geometry->flags, render, lit, skinned, AtomicDrawClass(render), matfxAtomic);
    }
    PortRenderSetDayNight(-1.0f);
    drawingWheels = 0;
    return TRUE;
}

RwBool AtomicAllInOneNode(RxPipelineNode *self, const RxPipelineNodeParam *params)
{
    unsigned long long start = PortCountersNodeBegin() ? PortCountersNow() : 0;
    RwBool result = AtomicNode(self, params);
    PortCountersNodeEnd(start);
    return result;
}

// World-sector node implementation, wrapped externally for render-stage timing.
RwBool WorldSectorNode(const RxPipelineNodeParam *params)
{
    RpWorldSector *sector = (RpWorldSector *)RxPipelineNodeParamGetData(params);
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (!world || !sector->numVertices || !sector->mesh || !sector->mesh->numMeshes)
        return TRUE;
    if (!PortRenderWorldReady())
        return TRUE;
    RwUInt32 flags = RpWorldGetFlags(world);
    RwResEntry *entry = ValidEntry(sector->repEntry, sector->mesh, false);
    if (!entry) {
        InstanceSource source;
        memset(&source, 0, sizeof(source));
        source.numVertices = sector->numVertices;
        source.positions = sector->vertices;
        source.packedNormals = (flags & rpWORLDNORMALS) ? sector->normals : NULL;
        source.colors = (flags & rpWORLDPRELIT) ? sector->preLitLum : NULL;
        source.texCoords = sector->texCoords[0];
        source.meshHeader = sector->mesh;
        entry = Instance(sector, &sector->repEntry, source);
        if (!entry)
            return TRUE;
    }
    bool timing = PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    PortWorldLights lights;
    bool lit = (flags & rpWORLDLIGHT) && CollectLights(rpLIGHTLIGHTWORLD, &lights);
    if (flags & rpWORLDLIGHT)
        lit = CollectSectorLocalLights(sector, &lights) || lit;
    PortRenderSetLights(lit ? &lights : NULL);
    if (timing)
        stage = PortCountersStage(PORT_STAGE_LIGHTS, stage);
    const GeometryInstance *instance = (const GeometryInstance *)(entry + 1);
    if (instance->pack.packed)
        PortRenderSetObjectPacked(NULL, instance->pack.posOffset, instance->pack.posScale);
    else
        PortRenderSetObject(NULL);
    if (timing)
        PortCountersStage(PORT_STAGE_MATRIX, stage);
    PortRenderSetDayNight(-1.0f);
    // World flags share the geometry flag bits
    RenderInstance(instance, flags, PORT_ATOMIC_RENDER_DEFAULT, lit, NULL, PORT_DRAW_SECTOR);
    return TRUE;
}

RwBool WorldSectorAllInOneNode(RxPipelineNode *, const RxPipelineNodeParam *params)
{
    unsigned long long start = PortCountersNodeBegin() ? PortCountersNow() : 0;
    RwBool result = WorldSectorNode(params);
    PortCountersNodeEnd(start);
    return result;
}

RwBool AllInOnePipelineInit(RxPipelineNode *node)
{
    NodeData *data = (NodeData *)node->privateData;
    if (data) {
        data->render = PORT_ATOMIC_RENDER_DEFAULT;
        data->callback = NULL;
        data->texCoords1 = false;
    }
    return TRUE;
}

RwBool ImmInstanceNode(RxPipelineNode *, const RxPipelineNodeParam *params)
{
    im3dPool = (rwIm3DPool *)RxPipelineNodeParamGetData(params);
    im3dGeneration++;
    return TRUE;
}

bool Im3DPrimitive(RwPrimitiveType type, GPU_Primitive_t *primitive)
{
    // Record Im3D primitive types submitted by the game.
    PortRenderCountIm3DType(type);
    switch (type) {
    case rwPRIMTYPETRILIST:
        *primitive = GPU_TRIANGLES;
        return true;
    case rwPRIMTYPETRISTRIP:
        *primitive = GPU_TRIANGLE_STRIP;
        return true;
    case rwPRIMTYPETRIFAN:
        *primitive = GPU_TRIANGLE_FAN;
        return true;
    default:
        return false;
    }
}

// Copy the pool once per transform
// - world-space pools become camera-relative here
bool CopyIm3DVertices(const rwIm3DPool *pool, RwUInt32 numVertices)
{
    if (im3dVertices && im3dCopiedGeneration == im3dGeneration)
        return true;
    im3dVertices = (PortWorldVertex *)PortRenderTransientAlloc(numVertices * sizeof(PortWorldVertex));
    if (!im3dVertices)
        return false;
    const _rwIm3DPoolStash &stash = pool->stash;
    RwV3d origin = {0.0f, 0.0f, 0.0f};
    if (!stash.ltm)
        origin = *PortRenderViewOrigin();
    bool uv = (stash.flags & rwIM3D_VERTEXUV) != 0;
    const RwUInt8 *source = (const RwUInt8 *)pool->elements;
    for (RwUInt32 i = 0; i < numVertices; i++) {
        const RxObjSpace3DVertex &in = *(const RxObjSpace3DVertex *)(source + i * pool->stride);
        PortWorldVertex &out = im3dVertices[i];
        out.position[0] = in.objVertex.x - origin.x;
        out.position[1] = in.objVertex.y - origin.y;
        out.position[2] = in.objVertex.z - origin.z;
        out.texCoord[0] = uv ? in.u : 0.0f;
        out.texCoord[1] = uv ? in.v : 0.0f;
        // D3D colour: 0xAARRGGBB
        out.color.red = (RwUInt8)(in.color >> 16);
        out.color.green = (RwUInt8)(in.color >> 8);
        out.color.blue = (RwUInt8)in.color;
        out.color.alpha = (RwUInt8)(in.color >> 24);
        out.night = out.color;
        out.normal[0] = out.normal[1] = out.normal[2] = out.normal[3] = 0;
    }
    im3dCopiedGeneration = im3dGeneration;
    return true;
}

void ReadIm3DEndpoint(const rwIm3DPool *pool, RwUInt32 index, const RwMatrix *ltm, const RwV3d &origin, bool uv,
                      PortIm3DEndpoint *out)
{
    const RxObjSpace3DVertex &in = *(const RxObjSpace3DVertex *)((const RwUInt8 *)pool->elements + index * pool->stride);
    float x = in.objVertex.x;
    float y = in.objVertex.y;
    float z = in.objVertex.z;
    if (ltm) {
        out->pos[0] = ltm->right.x * x + ltm->up.x * y + ltm->at.x * z + ltm->pos.x - origin.x;
        out->pos[1] = ltm->right.y * x + ltm->up.y * y + ltm->at.y * z + ltm->pos.y - origin.y;
        out->pos[2] = ltm->right.z * x + ltm->up.z * y + ltm->at.z * z + ltm->pos.z - origin.z;
    } else {
        out->pos[0] = x - origin.x;
        out->pos[1] = y - origin.y;
        out->pos[2] = z - origin.z;
    }
    out->u = uv ? in.u : 0.0f;
    out->v = uv ? in.v : 0.0f;
    // D3D colour: 0xAARRGGBB
    out->color.red = (RwUInt8)(in.color >> 16);
    out->color.green = (RwUInt8)(in.color >> 8);
    out->color.blue = (RwUInt8)in.color;
    out->color.alpha = (RwUInt8)(in.color >> 24);
}

// Expand Im3D lines, polylines, and points into thin screen-facing quads.
RwBool SubmitExpandedIm3D(const rwIm3DPool *pool, RwUInt32 numVertices)
{
    const _rwIm3DPoolStash &stash = pool->stash;
    RwUInt32 numIndices = stash.numIndices;
    RwUInt32 prims = PortIm3DCappedPrimitiveCount(stash.primType, numIndices);
    if (!prims)
        return TRUE;
    if (!PortRenderIm3DMeter(stash.primType, pool->elements, pool->stride, stash.indices, numIndices, stash.ltm,
                             !(stash.flags & rwIM3D_ALLOPAQUE)))
        return TRUE;
    PortWorldVertex *verts = (PortWorldVertex *)PortRenderTransientAlloc((size_t)prims * 4 * sizeof(PortWorldVertex));
    RwUInt16 *indices = (RwUInt16 *)PortRenderTransientAlloc((size_t)prims * 6 * sizeof(RwUInt16));
    if (!verts || !indices) {
        PortRenderRejectMesh("im3d transient buffer");
        return TRUE;
    }
    PortIm3DViewBasis view;
    PortRenderGetViewBasis(&view);
    RwV3d origin = *PortRenderViewOrigin();
    bool uv = (stash.flags & rwIM3D_VERTEXUV) != 0;
    RwUInt32 emitted = 0;
    for (RwUInt32 p = 0; p < prims; p++) {
        RwUInt32 s0 = 0, s1 = 0;
        if (!PortIm3DPrimitiveIndices(stash.primType, stash.indices, p, &s0, &s1))
            continue;
        if (s0 >= numVertices || s1 >= numVertices) {
            PortRenderRejectMesh("im3d index range");
            return TRUE;
        }
        PortIm3DEndpoint quad[4];
        bool ok = false;
        if (stash.primType == rwPRIMTYPEPOINTLIST) {
            PortIm3DEndpoint pt;
            ReadIm3DEndpoint(pool, s0, stash.ltm, origin, uv, &pt);
            ok = PortIm3DExpandPoint(pt, view, quad);
        } else {
            PortIm3DEndpoint a, b;
            ReadIm3DEndpoint(pool, s0, stash.ltm, origin, uv, &a);
            ReadIm3DEndpoint(pool, s1, stash.ltm, origin, uv, &b);
            ok = PortIm3DExpandSegment(a, b, view, quad);
        }
        if (!ok)
            continue;
        RwUInt16 base = (RwUInt16)(emitted * 4);
        for (int c = 0; c < 4; c++) {
            PortWorldVertex &dst = verts[base + c];
            dst.position[0] = quad[c].pos[0];
            dst.position[1] = quad[c].pos[1];
            dst.position[2] = quad[c].pos[2];
            dst.texCoord[0] = quad[c].u;
            dst.texCoord[1] = quad[c].v;
            dst.color = quad[c].color;
            dst.night = quad[c].color;
            dst.normal[0] = dst.normal[1] = dst.normal[2] = dst.normal[3] = 0;
        }
        RwUInt32 idxBase = emitted * 6;
        indices[idxBase + 0] = base;
        indices[idxBase + 1] = (RwUInt16)(base + 1);
        indices[idxBase + 2] = (RwUInt16)(base + 2);
        indices[idxBase + 3] = base;
        indices[idxBase + 4] = (RwUInt16)(base + 2);
        indices[idxBase + 5] = (RwUInt16)(base + 3);
        emitted++;
    }
    if (!emitted)
        return TRUE;
    PortRenderSetCameraRelative();
    PortRenderSetLights(NULL);
    PortRenderSetDayNight(-1.0f);
    RwCullMode savedCull = rwCULLMODECULLBACK;
    RwRenderStateGet(rwRENDERSTATECULLMODE, &savedCull);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
    PortWorldMesh mesh;
    memset(&mesh, 0, sizeof(mesh));
    mesh.drawClass = PORT_DRAW_IM3D;
    mesh.vertices = verts;
    mesh.indices = indices;
    mesh.numVertices = emitted * 4;
    mesh.numIndices = emitted * 6;
    mesh.primitive = GPU_TRIANGLES;
    mesh.stateTexture = true;
    mesh.color = WHITE;
    mesh.surfaceAmbient = 1.0f;
    mesh.surfaceDiffuse = 1.0f;
    mesh.vertexAlpha = !(stash.flags & rwIM3D_ALLOPAQUE);
    mesh.infinityDepth = PortRenderInfinityDepth();
    PortRenderDrawMesh(mesh);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)savedCull);
    return TRUE;
}

// Immediate-mode submission node implementation, wrapped externally for render-stage timing.
RwBool SubmitNoLight()
{
    const rwIm3DPool *pool = im3dPool;
    if (!pool || !pool->elements || !PortRenderWorldReady())
        return TRUE;
    const _rwIm3DPoolStash &stash = pool->stash;
    RwUInt32 numVertices = pool->numElements;
    if (!numVertices)
        return TRUE;
    GPU_Primitive_t primitive;
    if (!Im3DPrimitive(stash.primType, &primitive)) {
        if (PortIm3DIsExpandedPrimitive(stash.primType))
            return SubmitExpandedIm3D(pool, numVertices);
        return TRUE;
    }
    if (!CopyIm3DVertices(pool, numVertices)) {
        PortRenderRejectMesh("im3d transient buffer");
        return TRUE;
    }
    // Unindexed renders count the pool's vertices
    RwUInt32 numIndices = stash.numIndices;
    if (!numIndices || numIndices > 65536)
        return TRUE;
    RwUInt16 *indices = (RwUInt16 *)PortRenderTransientAlloc(numIndices * sizeof(RwUInt16));
    if (!indices) {
        PortRenderRejectMesh("im3d transient buffer");
        return TRUE;
    }
    for (RwUInt32 i = 0; i < numIndices; i++) {
        RwUInt32 index = stash.indices ? stash.indices[i] : i;
        if (index >= numVertices) {
            PortRenderRejectMesh("im3d index range");
            return TRUE;
        }
        indices[i] = (RwUInt16)index;
    }
    // Skip the entire draw when render-class toggles disable Im3D passes.
    if (!PortRenderIm3DMeter(stash.primType, pool->elements, pool->stride, stash.indices, numIndices, stash.ltm,
                             !(stash.flags & rwIM3D_ALLOPAQUE)))
        return TRUE;
    if (stash.ltm)
        PortRenderSetObject(stash.ltm);
    else
        PortRenderSetCameraRelative();
    PortRenderSetLights(NULL);
    PortRenderSetDayNight(-1.0f);
    PortWorldMesh mesh;
    memset(&mesh, 0, sizeof(mesh));
    mesh.drawClass = PORT_DRAW_IM3D;
    mesh.vertices = im3dVertices;
    mesh.indices = indices;
    mesh.numVertices = numVertices;
    mesh.numIndices = numIndices;
    mesh.primitive = primitive;
    mesh.stateTexture = true;
    mesh.color = WHITE;
    mesh.surfaceAmbient = 1.0f;
    mesh.surfaceDiffuse = 1.0f;
    mesh.vertexAlpha = !(stash.flags & rwIM3D_ALLOPAQUE);
    mesh.infinityDepth = PortRenderInfinityDepth();
    PortRenderDrawMesh(mesh);
    return TRUE;
}

RwBool SubmitNoLightNode(RxPipelineNode *, const RxPipelineNodeParam *)
{
    unsigned long long start = PortCountersNodeBegin() ? PortCountersNow() : 0;
    RwBool result = SubmitNoLight();
    PortCountersNodeEnd(start);
    return result;
}

}  // namespace

RxPipeline *PortPipeCreateAtomicPipe(RwUInt32 pluginId, PortAtomicRender render)
{
    RxPipeline *pipe = RxPipelineCreate();
    if (!pipe)
        return NULL;
    RxNodeDefinition *definition = RxNodeDefinitionGetD3D9AtomicAllInOne();
    RxLockedPipe *locked = RxPipelineLock(pipe);
    if (locked && RxLockedPipeAddFragment(locked, NULL, definition, NULL) && RxLockedPipeUnlock(locked)) {
        RxPipelineNode *node = RxPipelineFindNodeByName(pipe, definition->name, NULL, NULL);
        if (node && node->privateData)
            ((NodeData *)node->privateData)->render = render;
        pipe->pluginId = pluginId;
        pipe->pluginData = pluginId;
        return pipe;
    }
    RxPipelineDestroy(pipe);
    return NULL;
}

// Create a custom atomic pipeline on the native node:
// - installs the custom render callback for car pipelines
// - optionally forwards secondary UVs into the night-color attribute
RxPipeline *PortPipeCreateAtomicPipe(RwUInt32 pluginId, PortPipeRenderCallBack renderCB, RwBool texCoords1)
{
    RxPipeline *pipe = PortPipeCreateAtomicPipe(pluginId, PORT_ATOMIC_RENDER_DEFAULT);
    if (!pipe)
        return NULL;
    RxPipelineNode *node = RxPipelineFindNodeByName(pipe, RxNodeDefinitionGetD3D9AtomicAllInOne()->name, NULL, NULL);
    if (node && node->privateData) {
        ((NodeData *)node->privateData)->callback = renderCB;
        ((NodeData *)node->privateData)->texCoords1 = texCoords1 != FALSE;
    }
    return pipe;
}

RwInt32 PortPipeGetNumMeshes(RwResEntry *repEntry)
{
    return ((const GeometryInstance *)(repEntry + 1))->numMeshes;
}

RpMaterial *PortPipeGetMeshMaterial(RwResEntry *repEntry, RwInt32 mesh)
{
    const GeometryInstance *instance = (const GeometryInstance *)(repEntry + 1);
    return ((const MeshInstance *)(instance + 1))[mesh].material;
}

RwBool PortPipeGetMeshVertexAlpha(RwResEntry *repEntry, RwInt32 mesh)
{
    const GeometryInstance *instance = (const GeometryInstance *)(repEntry + 1);
    return ((const MeshInstance *)(instance + 1))[mesh].vertexAlpha;
}

RwBool PortPipeLightingEnabled()
{
    return callbackDraw.lit;
}

void PortPipeDrawMesh(RwResEntry *repEntry, RwInt32 mesh, RwUInt32 flags)
{
    if (mesh < 0 || !repEntry || mesh >= PortPipeGetNumMeshes(repEntry))
        return;
    if (repEntry == callbackDraw.entry) {
        const GeometryInstance *instance = (const GeometryInstance *)(repEntry + 1);
        EnsureCallbackDrawMatrix(instance);
        callbackDraw.counted = RenderMesh(instance, (RwUInt16)mesh, flags, callbackDraw.render, callbackDraw.lit,
                                          callbackDraw.vertices, callbackDraw.counted,
                                          AtomicDrawClass(callbackDraw.render)) ||
                               callbackDraw.counted;
        return;
    }
    if (callbackDraw.batchEntry && repEntry == callbackDraw.batchEntry && activePanelBatch.batch) {
        const GeometryInstance *instance = (const GeometryInstance *)(repEntry + 1);
        const PanelBatch *batch = activePanelBatch.batch;
        const RwUInt16 idx = (RwUInt16)mesh;
        if (idx >= batch->numBuckets)
            return;
        const RwUInt32 mask =
            (idx < batch->numOpaqueBuckets) ? activePanelBatch.activeMask : activePanelBatch.activeAlphaMask;
        if ((mask & batch->buckets[idx].panelMask) == 0u)
            return;
        EnsureCallbackDrawMatrix(instance);
        callbackDraw.batchCounted =
            RenderPanelBatchMesh(instance, batch, idx, mask, flags, callbackDraw.render, callbackDraw.lit,
                                 callbackDraw.vertices, callbackDraw.batchCounted,
                                 AtomicDrawClass(callbackDraw.render)) ||
            callbackDraw.batchCounted;
    }
}

void PortPipeGetFarInstanceView(const void *opaque, PortFarInstanceView *out)
{
    const GeometryInstance *instance = (const GeometryInstance *)opaque;
    out->vertices = instance->vertices;
    out->indices = instance->indices;
    out->vertexPhysAddr = instance->vertexPhysAddr;
    out->indicesPhysAddr = instance->indicesPhysAddr;
    out->numVertices = instance->numVertices;
    out->meshes = (const PortFarMeshView *)(instance + 1);
    out->numMeshes = instance->numMeshes;
    out->vertexLayout = instance->vertexLayout;
    out->pack = instance->pack;
    out->normals = instance->normals;
}

// Validate that an atomic is an instanced static mesh eligible for compact far records.
static bool ResolveStaticFarAtomic(RpAtomic *atomic, const NodeData **dataOut, RpGeometry **geomOut,
                                   RwFrame **frameOut, RwResEntry **entryOut, const GeometryInstance **instOut)
{
    if (!atomic || atomic == wheelLeader)
        return false;
    RxPipeline *pipeline = atomic->pipeline;
    if (!pipeline)
        pipeline = RXPIPELINEGLOBAL(currentAtomicPipeline);
    if (!pipeline || pipeline->numNodes != 1 || pipeline->entryPoint != 0 || !pipeline->nodes)
        return false;
    const RxPipelineNode *node = &pipeline->nodes[0];
    if (node->nodeDef != RxNodeDefinitionGetD3D9AtomicAllInOne() || node->numOutputs != 0)
        return false;
    const NodeData *data = (const NodeData *)node->privateData;
    if (data) {
        if (data->callback != NULL || data->texCoords1)
            return false;
        if (data->render != PORT_ATOMIC_RENDER_DEFAULT && data->render != PORT_ATOMIC_RENDER_BUILDING &&
            data->render != PORT_ATOMIC_RENDER_BUILDING_DN)
            return false;
    }
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    if (!geometry || geometry->numVertices <= 0 || !geometry->mesh || !geometry->mesh->numMeshes)
        return false;
    if ((geometry->flags & rpGEOMETRYNATIVE) || RpGeometryGetNumMorphTargets(geometry) != 1 ||
        RpSkinGeometryGetSkin(geometry) != NULL || geometry->lockedSinceLastInst != 0)
        return false;
    RwFrame *frame = RpAtomicGetFrame(atomic);
    if (!frame)
        return false;
    RwResEntry *entry = geometry->repEntry;
    if (!entry)
        return false;
    const GeometryInstance *instance = (const GeometryInstance *)(entry + 1);
    if (instance->serialNumber != geometry->mesh->serialNum || !instance->storage || !instance->vertices ||
        !instance->indices || !instance->vertexPhysAddr || !instance->indicesPhysAddr || !instance->numMeshes ||
        instance->isSkinned || instance->wheelCount != 0 || instance->hasMatFxEnv)
        return false;
    if (RpMatFXAtomicQueryEffects(atomic) != 0)
        return false;
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    for (RwUInt16 i = 0; i < instance->numMeshes; i++) {
        RpMaterial *mat = meshes[i].material;
        if (!mat)
            continue;
        if ((CBMATFX_GET_PASS_CFG(mat) & CBMATFX_PASS_BITS) != 0 ||
            RpMatFXMaterialGetEffects(mat) != rpMATFXEFFECTNULL || RpMaterialUVAnimExists(mat))
            return false;
    }
    if (dataOut)
        *dataOut = data;
    if (geomOut)
        *geomOut = geometry;
    if (frameOut)
        *frameOut = frame;
    if (entryOut)
        *entryOut = entry;
    if (instOut)
        *instOut = instance;
    return true;
}

bool PortPipeCanQueueFarAtomic(RpAtomic *atomic)
{
    return ResolveStaticFarAtomic(atomic, NULL, NULL, NULL, NULL, NULL);
}

// Queue an eligible static far-LOD atomic directly into the compact far stream.
int PortPipeTryQueueFarLodAtomic(RpAtomic *atomic, bool cullBackface)
{
    if (!PortRenderFarCanSubmitAtomic())
        return PORT_FAR_ATOMIC_REJECTED;
    const NodeData *data = NULL;
    RpGeometry *geometry = NULL;
    RwFrame *frame = NULL;
    RwResEntry *entry = NULL;
    const GeometryInstance *instance = NULL;
    if (!ResolveStaticFarAtomic(atomic, &data, &geometry, &frame, &entry, &instance))
        return PORT_FAR_ATOMIC_REJECTED;

    if (entry->link.next != NULL)
        RwResourcesUseResEntry(entry);

    PortWorldLights lights;
    bool lit = (geometry->flags & rpGEOMETRYLIGHT) && CollectLights(rpLIGHTLIGHTATOMICS, &lights);
    if (geometry->flags & rpGEOMETRYLIGHT)
        lit = CollectAtomicLocalLights(atomic, &lights) || lit;
    PortRenderSetLights(lit ? &lights : NULL);
    if (!PortRenderFarCanSubmitAtomic())
        return PORT_FAR_ATOMIC_REJECTED;

    const RwMatrix *ltm = RwFrameGetLTM(frame);
    PortAtomicRender render = data ? data->render : PORT_ATOMIC_RENDER_DEFAULT;
    PortFarAtomicRecord record;
    record.instance = instance;
    record.model[0][0] = ltm->right.x;
    record.model[0][1] = ltm->right.y;
    record.model[0][2] = ltm->right.z;
    record.model[1][0] = ltm->up.x;
    record.model[1][1] = ltm->up.y;
    record.model[1][2] = ltm->up.z;
    record.model[2][0] = ltm->at.x;
    record.model[2][1] = ltm->at.y;
    record.model[2][2] = ltm->at.z;
    record.position[0] = ltm->pos.x;
    record.position[1] = ltm->pos.y;
    record.position[2] = ltm->pos.z;
    record.dayNightBalance = -1.0f;
    if (render == PORT_ATOMIC_RENDER_BUILDING_DN && instance->hasNightColours)
        record.dayNightBalance = PortPipeDayNightBalance();
    record.cullMode = 0;
    record.drawClass = (RwUInt8)AtomicDrawClass(render);
    const RwUInt32 geomFlags = geometry->flags;
    const bool prelit = (geomFlags & rpGEOMETRYPRELIT) != 0;
    const bool textured = (geomFlags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    const bool modulate = (geomFlags & rpGEOMETRYMODULATEMATERIALCOLOR) != 0;
    const bool unlitBuilding = render != PORT_ATOMIC_RENDER_DEFAULT && !lit;
    const bool unlitNotPrelit = !lit && !prelit;
    record.flags = (RwUInt8)((lit ? PORT_FAR_ATOMIC_LIT : 0) |
                             (prelit ? PORT_FAR_ATOMIC_PRELIT : 0) |
                             (textured ? PORT_FAR_ATOMIC_TEXTURED : 0) |
                             (modulate ? PORT_FAR_ATOMIC_MODULATE : 0) |
                             (unlitBuilding ? PORT_FAR_ATOMIC_UNLIT_BUILDING : 0) |
                             (unlitNotPrelit ? PORT_FAR_ATOMIC_UNLIT_NOT_PRELIT : 0));
    record.pad = 0;
    return (int)PortRenderSubmitFarAtomic(record, cullBackface, instance->numMeshes, instance->numVertices,
                                          geometry->mesh->totalIndicesInMesh);
}

#ifdef GTASA_3DS_COUNTERS
// Record visibility and draw counters for a far-LOD atomic offloaded to Core 2.
void PortPipeAccountFarLodAtomic(RpAtomic *atomic, bool cullBackface)
{
    RpGeometry *geometry = atomic ? RpAtomicGetGeometry(atomic) : NULL;
    if (!geometry || !geometry->repEntry)
        return;
    const GeometryInstance *instance = (const GeometryInstance *)(geometry->repEntry + 1);
    unsigned long long nodeStart = PortCountersNodeBegin() ? PortCountersNow() : 0;
    PortVisibilityModelTriangles(geometry->numTriangles);
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    bool counted = false;
    for (RwUInt16 i = 0; i < instance->numMeshes; i++) {
        if (!meshes[i].material || !meshes[i].numIndices)
            continue;
        PortVisibilityCull(cullBackface);
        PortCountersDirectDraw();
        PortCountersDraw(meshes[i].primitive, meshes[i].numIndices, counted ? 0 : instance->numVertices, false);
        counted = true;
    }
    PortCountersNodeEnd(nodeStart);
}
#endif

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

extern "C" {

// Lights are read from the world directly
RwBool _rpD3D9LightPluginAttach(void)
{
    return TRUE;
}

RwBool _rwD3D9LightsOpen(void)
{
    return TRUE;
}

void _rwD3D9LightsClose(void)
{
}

// Im3D uses the per-frame transient ring
RwBool _rwD3D9Im3DRenderOpen(void)
{
    return TRUE;
}

void _rwD3D9Im3DRenderClose(void)
{
    im3dPool = NULL;
}

RxNodeDefinition *RxNodeDefinitionGetD3D9AtomicAllInOne(void)
{
    static RwChar name[] = "nodeD3D9AtomicAllInOne.csl";
    static RxNodeDefinition node = {
        name,
        {AtomicAllInOneNode, NULL, NULL, AllInOnePipelineInit, NULL, NULL, NULL},
        {0, NULL, NULL, 0, NULL},
        sizeof(NodeData),
        rxNODEDEFCONST,
        0,
    };
    return &node;
}

RxNodeDefinition *RxNodeDefinitionGetD3D9WorldSectorAllInOne(void)
{
    static RwChar name[] = "nodeD3D9WorldSectorAllInOne.csl";
    static RxNodeDefinition node = {
        name,
        {WorldSectorAllInOneNode, NULL, NULL, NULL, NULL, NULL, NULL},
        {0, NULL, NULL, 0, NULL},
        0,
        rxNODEDEFCONST,
        0,
    };
    return &node;
}

RxNodeDefinition *RxNodeDefinitionGetD3D9ImmInstance(void)
{
    static RwChar name[] = "nodeD3D9ImmInstance.csl";
    static RxNodeDefinition node = {
        name,
        {ImmInstanceNode, NULL, NULL, NULL, NULL, NULL, NULL},
        {0, NULL, NULL, 0, NULL},
        0,
        rxNODEDEFCONST,
        0,
    };
    return &node;
}

RxNodeDefinition *RxNodeDefinitionGetD3D9SubmitNoLight(void)
{
    static RwChar name[] = "nodeD3D9SubmitNoLight.csl";
    static RxNodeDefinition node = {
        name,
        {SubmitNoLightNode, NULL, NULL, NULL, NULL, NULL, NULL},
        {0, NULL, NULL, 0, NULL},
        0,
        rxNODEDEFCONST,
        0,
    };
    return &node;
}

}  // extern "C"

namespace {

bool MapCachedPrimitive(uint8_t primitive, GPU_Primitive_t *outPrimitive, RwUInt32 *outMeshFlag)
{
    switch (primitive) {
    case GeoCache::PRIMITIVE_TRIANGLES:
        *outPrimitive = GPU_TRIANGLES;
        *outMeshFlag = 0;
        return true;
    case GeoCache::PRIMITIVE_TRIANGLE_STRIP:
        *outPrimitive = GPU_TRIANGLE_STRIP;
        *outMeshFlag = rpMESHHEADERTRISTRIP;
        return true;
    case GeoCache::PRIMITIVE_TRIANGLE_FAN:
        *outPrimitive = GPU_TRIANGLE_FAN;
        *outMeshFlag = rpMESHHEADERTRIFAN;
        return true;
    default:
        return false;
    }
}

bool ValidCachedEffectType(uint8_t type)
{
    switch (type) {
    case ET_LIGHT:
    case ET_PARTICLE:
    case ET_PEDQUEUE:
    case ET_SUNGLARE:
    case ET_INTERIOR:
    case ET_ENTRYEXIT:
    case ET_ROADSIGN:
    case ET_TRIGGERPOINT:
    case ET_COVERPOINT:
    case ET_ESCALATOR:
        return true;
    default:
        return false;
    }
}

bool BuildCachedEffects(RpGeometry *pGeom, const GeoCache::EntryView &view, uint32_t *outBytes)
{
    uint32_t count = view.effectCount;
    if (count == 0) {
        *outBytes = 0;
        return true;
    }
    if (g2dEffectPluginOffset <= 0)
        return false;

    uint32_t allocBytes = (uint32_t)(sizeof(uint32) + count * sizeof(C2dEffect));
    void *pBuffer = CMemoryMgr::Malloc(allocBytes, 0);
    if (!pBuffer)
        return false;
    memset(pBuffer, 0, allocBytes);
    C2dEffect *effects = (C2dEffect *)((uint8 *)pBuffer + sizeof(uint32));

    bool pushedTxd = false;
    int32 particleSlot = CTxdStore::FindTxdSlot("particle");
    uint32_t extraTextBytes = 0;
    uint32_t builtCount = 0;

    for (uint32_t e = 0; e < count; e++) {
        GeoCache::EffectRecord rec;
        if (GeoCache::ReadEffect(view, e, &rec) != GeoCache::REASON_OK || !ValidCachedEffectType(rec.type))
            goto fail;
        C2dEffect &fx = effects[e];
        fx.m_posn.x = rec.pos[0];
        fx.m_posn.y = rec.pos[1];
        fx.m_posn.z = rec.pos[2];
        fx.m_type = rec.type;
        switch (rec.type) {
        case ET_LIGHT:
            fx.attr.l.m_colour.red = rec.attr.light.color[0];
            fx.attr.l.m_colour.green = rec.attr.light.color[1];
            fx.attr.l.m_colour.blue = rec.attr.light.color[2];
            fx.attr.l.m_colour.alpha = rec.attr.light.color[3];
            fx.attr.l.m_lodDistance = rec.attr.light.lodDistance;
            fx.attr.l.m_size = rec.attr.light.size;
            fx.attr.l.m_coronaSize = rec.attr.light.coronaSize;
            fx.attr.l.m_shadowSize = rec.attr.light.shadowSize;
            fx.attr.l.m_flags = rec.attr.light.flags;
            fx.attr.l.m_flashiness = rec.attr.light.flashiness;
            fx.attr.l.m_reflectionType = rec.attr.light.reflectionType;
            fx.attr.l.m_lensFlareType = rec.attr.light.lensFlareType;
            fx.attr.l.m_shadowAlpha = rec.attr.light.shadowAlpha;
            fx.attr.l.m_shadowDepth = rec.attr.light.shadowDepth;
            fx.attr.l.m_lightDirX = rec.attr.light.lightDirX;
            fx.attr.l.m_lightDirY = rec.attr.light.lightDirY;
            fx.attr.l.m_lightDirZ = rec.attr.light.lightDirZ;
            if ((rec.attr.light.coronaTex[0] || rec.attr.light.shadowTex[0]) && particleSlot >= 0) {
                if (!pushedTxd) {
                    CTxdStore::PushCurrentTxd();
                    CTxdStore::SetCurrentTxd(particleSlot);
                    pushedTxd = true;
                }
                if (rec.attr.light.coronaTex[0])
                    fx.attr.l.m_pCoronaTex = RwTextureRead(rec.attr.light.coronaTex, NULL);
                if (rec.attr.light.shadowTex[0])
                    fx.attr.l.m_pShadowTex = RwTextureRead(rec.attr.light.shadowTex, NULL);
            }
            break;
        case ET_PARTICLE:
            CopyCacheText(fx.attr.p.m_name, sizeof(fx.attr.p.m_name), rec.attr.particle.name);
            break;
        case ET_PEDQUEUE:
            fx.attr.q.m_queueDir.x = rec.attr.pedQueue.queueDir[0];
            fx.attr.q.m_queueDir.y = rec.attr.pedQueue.queueDir[1];
            fx.attr.q.m_queueDir.z = rec.attr.pedQueue.queueDir[2];
            fx.attr.q.m_useDir.x = rec.attr.pedQueue.useDir[0];
            fx.attr.q.m_useDir.y = rec.attr.pedQueue.useDir[1];
            fx.attr.q.m_useDir.z = rec.attr.pedQueue.useDir[2];
            fx.attr.q.m_forwardDir.x = rec.attr.pedQueue.forwardDir[0];
            fx.attr.q.m_forwardDir.y = rec.attr.pedQueue.forwardDir[1];
            fx.attr.q.m_forwardDir.z = rec.attr.pedQueue.forwardDir[2];
            fx.attr.q.m_type = rec.attr.pedQueue.queueType;
            fx.attr.q.m_interest = rec.attr.pedQueue.interest;
            fx.attr.q.m_lookAt = rec.attr.pedQueue.lookAt;
            fx.attr.q.m_flags = rec.attr.pedQueue.flags;
            memcpy(fx.attr.q.m_scriptName, rec.attr.pedQueue.scriptName, sizeof(fx.attr.q.m_scriptName));
            break;
        case ET_SUNGLARE:
            break;
        case ET_INTERIOR:
            fx.attr.i.m_type = rec.attr.interior.interiorType;
            fx.attr.i.m_group = rec.attr.interior.group;
            fx.attr.i.m_width = rec.attr.interior.width;
            fx.attr.i.m_depth = rec.attr.interior.depth;
            fx.attr.i.m_height = rec.attr.interior.height;
            fx.attr.i.m_door = rec.attr.interior.door;
            fx.attr.i.m_lDoorStart = rec.attr.interior.lDoorStart;
            fx.attr.i.m_lDoorEnd = rec.attr.interior.lDoorEnd;
            fx.attr.i.m_rDoorStart = rec.attr.interior.rDoorStart;
            fx.attr.i.m_rDoorEnd = rec.attr.interior.rDoorEnd;
            fx.attr.i.m_tDoorStart = rec.attr.interior.tDoorStart;
            fx.attr.i.m_tDoorEnd = rec.attr.interior.tDoorEnd;
            fx.attr.i.m_lWindowStart = rec.attr.interior.lWindowStart;
            fx.attr.i.m_lWindowEnd = rec.attr.interior.lWindowEnd;
            fx.attr.i.m_rWindowStart = rec.attr.interior.rWindowStart;
            fx.attr.i.m_rWindowEnd = rec.attr.interior.rWindowEnd;
            fx.attr.i.m_tWindowStart = rec.attr.interior.tWindowStart;
            fx.attr.i.m_tWindowEnd = rec.attr.interior.tWindowEnd;
            memcpy(fx.attr.i.m_noGoLeft, rec.attr.interior.noGoLeft, 3);
            memcpy(fx.attr.i.m_noGoBottom, rec.attr.interior.noGoBottom, 3);
            memcpy(fx.attr.i.m_noGoWidth, rec.attr.interior.noGoWidth, 3);
            memcpy(fx.attr.i.m_noGoDepth, rec.attr.interior.noGoDepth, 3);
            fx.attr.i.m_seed = rec.attr.interior.seed;
            fx.attr.i.m_status = rec.attr.interior.status;
            fx.attr.i.m_rot = rec.attr.interior.rot;
            break;
        case ET_ENTRYEXIT:
            fx.attr.e.prot = rec.attr.entryExit.prot;
            fx.attr.e.wx = rec.attr.entryExit.wx;
            fx.attr.e.wy = rec.attr.entryExit.wy;
            fx.attr.e.spawnx = rec.attr.entryExit.spawnx;
            fx.attr.e.spawny = rec.attr.entryExit.spawny;
            fx.attr.e.spawnz = rec.attr.entryExit.spawnz;
            fx.attr.e.spawnrot = rec.attr.entryExit.spawnrot;
            fx.attr.e.areacode = rec.attr.entryExit.areacode;
            fx.attr.e.flags = rec.attr.entryExit.flags;
            fx.attr.e.extracol = rec.attr.entryExit.extracol;
            memcpy(fx.attr.e.cTitle, rec.attr.entryExit.title, sizeof(fx.attr.e.cTitle));
            fx.attr.e.openTime = rec.attr.entryExit.openTime;
            fx.attr.e.shutTime = rec.attr.entryExit.shutTime;
            fx.attr.e.extraFlags = rec.attr.entryExit.extraFlags;
            break;
        case ET_ROADSIGN:
            fx.attr.rs.width = rec.attr.roadsign.width;
            fx.attr.rs.height = rec.attr.roadsign.height;
            fx.attr.rs.rotX = rec.attr.roadsign.rotX;
            fx.attr.rs.rotY = rec.attr.roadsign.rotY;
            fx.attr.rs.rotZ = rec.attr.roadsign.rotZ;
            fx.attr.rs.flags = rec.attr.roadsign.flags;
            if (rec.attr.roadsign.hasText) {
                char *text = (char *)CMemoryMgr::Malloc(sizeof(rec.attr.roadsign.text), 0);
                if (!text)
                    goto fail;
                memcpy(text, rec.attr.roadsign.text, sizeof(rec.attr.roadsign.text));
                fx.attr.rs.textTabPtr = text;
                extraTextBytes += (uint32_t)sizeof(rec.attr.roadsign.text);
            }
            break;
        case ET_TRIGGERPOINT:
            fx.attr.t.Index = rec.attr.triggerPoint.index;
            break;
        case ET_COVERPOINT:
            fx.attr.c.DirOfCoverX = rec.attr.coverPoint.dirX;
            fx.attr.c.DirOfCoverY = rec.attr.coverPoint.dirY;
            fx.attr.c.Usage = rec.attr.coverPoint.usage;
            break;
        case ET_ESCALATOR:
            fx.attr.es.Coors1X = rec.attr.escalator.coors1[0];
            fx.attr.es.Coors1Y = rec.attr.escalator.coors1[1];
            fx.attr.es.Coors1Z = rec.attr.escalator.coors1[2];
            fx.attr.es.Coors2X = rec.attr.escalator.coors2[0];
            fx.attr.es.Coors2Y = rec.attr.escalator.coors2[1];
            fx.attr.es.Coors2Z = rec.attr.escalator.coors2[2];
            fx.attr.es.Coors3X = rec.attr.escalator.coors3[0];
            fx.attr.es.Coors3Y = rec.attr.escalator.coors3[1];
            fx.attr.es.Coors3Z = rec.attr.escalator.coors3[2];
            fx.attr.es.bGoingUp = rec.attr.escalator.goingUp != 0;
            break;
        }
        builtCount = e + 1;
    }

    if (pushedTxd)
        CTxdStore::PopCurrentTxd();
    *(uint32 *)pBuffer = count;
    *RWPLUGINOFFSET(void *, pGeom, g2dEffectPluginOffset) = pBuffer;
    *outBytes = allocBytes + extraTextBytes;
    return true;

fail:
    if (pushedTxd)
        CTxdStore::PopCurrentTxd();
    for (uint32_t j = 0; j < builtCount; j++)
        effects[j].Shutdown();
    CMemoryMgr::Free(pBuffer);
    return false;
}

}  // namespace

bool PortGeoCacheBuildAtomic(int modelIndex, const uint8_t *buffer, uint32_t bufferBytes, uint32_t *outHeapBytes,
                             uint32_t *outBlockBytes)
{
    uint32_t nativeBytes = 0;
    uint32_t nativeCrc = 0;
    if (!buffer || bufferBytes < GeoCache::ENTRY_HEADER_BYTES ||
        !PortGeoCacheGetEntryMeta(modelIndex, &nativeBytes, &nativeCrc))
        return false;
    if (nativeBytes < GeoCache::ENTRY_HEADER_BYTES || nativeBytes > bufferBytes)
        return false;

    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(modelIndex);
    if (!pModelInfo || pModelInfo->GetRwModelType() != rpATOMIC)
        return false;
    CAtomicModelInfo *pAtomicModelInfo = pModelInfo->AsAtomicModelInfoPtr();
    if (!pAtomicModelInfo || pAtomicModelInfo->GetIsUpgrade() || pModelInfo->AsDamageAtomicModelInfoPtr() != NULL)
        return false;

    if (TexCache::Crc32(0, buffer, nativeBytes) != nativeCrc)
        return false;

    GeoCache::EntryView view;
    if (GeoCache::ParseEntry(buffer, nativeBytes, &view) != GeoCache::REASON_OK)
        return false;
    const GeoCache::EntryInfo &info = view.info;
    if (info.vertexCount == 0 || info.vertexCount > GeoCache::MAX_VERTICES || info.indexCount == 0 ||
        view.groupCount == 0 || view.groupCount > GeoCache::MAX_GROUPS)
        return false;

    int vertexLayout = 0;
    if (info.flags & GeoCache::ENTRY_PACKED) {
        if (info.vertexStride == 24)
            vertexLayout = PORT_WORLD_LAYOUT_PACKED_24;
        else if (info.vertexStride == 20)
            vertexLayout = PORT_WORLD_LAYOUT_PACKED_20;
        else
            return false;
    } else {
        if (info.vertexStride == 32)
            vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
        else
            return false;
    }
    uint32_t expectedStride = 0;
    PortWorldLayoutBuffer(vertexLayout, NULL, NULL, &expectedStride, NULL);
    if (expectedStride != info.vertexStride)
        return false;

    uint64_t expectedVertBytes = (uint64_t)info.vertexCount * info.vertexStride;
    uint64_t expectedBlockBytes = expectedVertBytes + (uint64_t)info.indexCount * sizeof(RwUInt16);
    if (expectedBlockBytes != view.blockBytes)
        return false;

    GeoCache::Group stackGroups[32];
    GeoCache::Group *heapGroups = NULL;
    GeoCache::Group *groups = stackGroups;
    if (view.groupCount > 32) {
        heapGroups = (GeoCache::Group *)malloc((size_t)view.groupCount * sizeof(GeoCache::Group));
        if (!heapGroups)
            return false;
        groups = heapGroups;
    }

    RwInt32 totalTriangles = 0;
    RwUInt32 headerMeshFlags = 0;
    for (uint32_t g = 0; g < view.groupCount; g++) {
        GeoCache::ReadGroup(view, g, &groups[g]);
        const GeoCache::Group &grp = groups[g];
        if (grp.indexCount == 0 || (uint64_t)grp.firstIndex + grp.indexCount > info.indexCount) {
            free(heapGroups);
            return false;
        }
        GPU_Primitive_t gpuPrim = GPU_TRIANGLES;
        RwUInt32 meshFlag = 0;
        if (!MapCachedPrimitive(grp.primitive, &gpuPrim, &meshFlag)) {
            free(heapGroups);
            return false;
        }
        if (g == 0)
            headerMeshFlags = meshFlag;
        else if (meshFlag != headerMeshFlags) {
            free(heapGroups);
            return false;
        }
        if (gpuPrim == GPU_TRIANGLES)
            totalTriangles += (RwInt32)(grp.indexCount / 3);
        else if (grp.indexCount >= 3)
            totalTriangles += (RwInt32)(grp.indexCount - 2);
    }

    if (view.effectCount > 0 && g2dEffectPluginOffset <= 0) {
        free(heapGroups);
        return false;
    }
    for (uint32_t e = 0; e < view.effectCount; e++) {
        GeoCache::EffectRecord rec;
        if (GeoCache::ReadEffect(view, e, &rec) != GeoCache::REASON_OK || !ValidCachedEffectType(rec.type)) {
            free(heapGroups);
            return false;
        }
    }

    RwUInt8 *storage = (RwUInt8 *)linearAlloc(view.blockBytes);
    if (!storage && PortRenderReleaseDeferred())
        storage = (RwUInt8 *)linearAlloc(view.blockBytes);
    if (!storage) {
        PortMemoryLinearShortfall(view.blockBytes);
        free(heapGroups);
        return false;
    }
    memcpy(storage, view.block, view.blockBytes);
    PortGpuFlush(storage, view.blockBytes);

    RwUInt32 geomFlags = (RwUInt32)info.geometryFlags & ~(RwUInt32)rpGEOMETRYNATIVE;
    RpGeometry *pGeom = RpGeometryCreate(0, 0, geomFlags);
    if (!pGeom) {
        linearFree(storage);
        free(heapGroups);
        return false;
    }
    pGeom->numVertices = (RwInt32)info.vertexCount;
    pGeom->numTriangles = totalTriangles;
    pGeom->morphTarget[0].boundingSphere.center.x = info.sphere[0];
    pGeom->morphTarget[0].boundingSphere.center.y = info.sphere[1];
    pGeom->morphTarget[0].boundingSphere.center.z = info.sphere[2];
    pGeom->morphTarget[0].boundingSphere.radius = info.sphere[3];

    if ((info.flags & GeoCache::ENTRY_NIGHT_COLOURS) != 0)
        PortPipeMarkGeoCacheNightColours(pGeom);

    for (uint32_t g = 0; g < view.groupCount; g++) {
        const GeoCache::Group &grp = groups[g];
        RpMaterial *mat = RpMaterialCreate();
        if (!mat) {
            RpGeometryDestroy(pGeom);
            linearFree(storage);
            free(heapGroups);
            return false;
        }
        mat->color.red = grp.color[0];
        mat->color.green = grp.color[1];
        mat->color.blue = grp.color[2];
        mat->color.alpha = grp.color[3];
        mat->surfaceProps.ambient = grp.ambient;
        mat->surfaceProps.specular = grp.specular;
        mat->surfaceProps.diffuse = grp.diffuse;
        if (grp.texture[0])
            mat->texture = RwTextureRead(grp.texture, grp.mask[0] ? grp.mask : NULL);
        RwInt32 matIdx = _rpMaterialListAppendMaterial(&pGeom->matList, mat);
        RpMaterialDestroy(mat);
        if (matIdx < 0) {
            RpGeometryDestroy(pGeom);
            linearFree(storage);
            free(heapGroups);
            return false;
        }
    }

    RwUInt32 meshHeaderBytes = (RwUInt32)(sizeof(RpMeshHeader) + view.groupCount * sizeof(RpMesh));
    RpMeshHeader *meshHeader = _rpMeshHeaderCreate(meshHeaderBytes);
    if (!meshHeader) {
        RpGeometryDestroy(pGeom);
        linearFree(storage);
        free(heapGroups);
        return false;
    }
    RwUInt16 serial = (RwUInt16)_rpMeshGetNextSerialNumber();
    if (serial == 0)
        serial = (RwUInt16)_rpMeshGetNextSerialNumber();
    if (serial == 0)
        serial = 1;
    meshHeader->flags = headerMeshFlags;
    meshHeader->numMeshes = (RwUInt16)view.groupCount;
    meshHeader->serialNum = serial;
    meshHeader->totalIndicesInMesh = info.indexCount;
    meshHeader->firstMeshOffset = 0;
    RpMesh *rpMeshes = (RpMesh *)(meshHeader + 1);
    for (uint32_t g = 0; g < view.groupCount; g++) {
        rpMeshes[g].material = pGeom->matList.materials[g];
        rpMeshes[g].numIndices = (RwInt32)groups[g].indexCount;
        rpMeshes[g].indices = NULL;
    }
    pGeom->mesh = meshHeader;

    uint32_t effectHeapBytes = 0;
    if (!BuildCachedEffects(pGeom, view, &effectHeapBytes)) {
        RpGeometryDestroy(pGeom);
        linearFree(storage);
        free(heapGroups);
        return false;
    }

    RpAtomic *pAtomic = RpAtomicCreate();
    RwFrame *pFrame = pAtomic ? RwFrameCreate() : NULL;
    RwInt32 instanceBytes = (RwInt32)(sizeof(GeometryInstance) + view.groupCount * sizeof(MeshInstance));
    // Pin GeoCache entries so RwResources never evicts a shell geometry without CPU vertices.
    RwResEntry *entry =
        (pAtomic && pFrame)
            ? PortRwResourcesAllocatePinnedResEntry(pGeom, &pGeom->repEntry, instanceBytes, DestroyInstance)
            : NULL;
    if (!entry) {
        if (pFrame)
            RwFrameDestroy(pFrame);
        if (pAtomic)
            RpAtomicDestroy(pAtomic);
        RpGeometryDestroy(pGeom);
        linearFree(storage);
        free(heapGroups);
        return false;
    }

    GeometryInstance *inst = (GeometryInstance *)(entry + 1);
    memset(inst, 0, (size_t)instanceBytes);
    inst->storage = storage;
    inst->bytes = view.blockBytes;
    inst->vertices = storage;
    inst->indices = (RwUInt16 *)(storage + expectedVertBytes);
    inst->vertexPhysAddr = osConvertVirtToPhys(inst->vertices);
    inst->indicesPhysAddr = info.indexCount ? osConvertVirtToPhys(inst->indices) : 0;
    inst->numVertices = info.vertexCount;
    inst->serialNumber = serial;
    inst->numMeshes = (RwUInt16)view.groupCount;
    inst->normals = (info.flags & GeoCache::ENTRY_NORMALS) != 0;
    inst->hasMatFxEnv = false;
    inst->hasNightColours = (info.flags & GeoCache::ENTRY_NIGHT_COLOURS) != 0;
    inst->isSkinned = false;
    inst->vertexLayout = vertexLayout;
    if (info.flags & GeoCache::ENTRY_PACKED) {
        inst->pack.packed = true;
        for (int i = 0; i < 3; i++) {
            inst->pack.posOffset[i] = info.posOffset[i];
            inst->pack.posScale[i] = info.posScale[i];
        }
        for (int i = 0; i < 2; i++) {
            inst->pack.uvOffset[i] = info.uvOffset[i];
            inst->pack.uvScale[i] = info.uvScale[i];
        }
    } else {
        PortWorldPackIdentity(&inst->pack);
    }

    MeshInstance *meshes = (MeshInstance *)(inst + 1);
    for (uint32_t g = 0; g < view.groupCount; g++) {
        GPU_Primitive_t groupPrim = GPU_TRIANGLES;
        RwUInt32 unusedFlag = 0;
        MapCachedPrimitive(groups[g].primitive, &groupPrim, &unusedFlag);
        meshes[g].material = pGeom->matList.materials[g];
        meshes[g].firstIndex = groups[g].firstIndex;
        meshes[g].numIndices = groups[g].indexCount;
        meshes[g].primitive = groupPrim;
        meshes[g].vertexAlpha = groups[g].vertexAlpha != 0;
    }
    free(heapGroups);

    // PortRwResourcesAllocatePinnedResEntry already attached repEntry; record linear storage ownership now.
    pGeom->lockedSinceLastInst = 0;
    PortRenderGeometryAlloc(view.blockBytes);

    SetPipelineID(pAtomic, info.pipeline);
    RpAtomicSetGeometry(pAtomic, pGeom, 0);
    RpGeometryDestroy(pGeom);
    RpAtomicSetFrame(pAtomic, pFrame);
    CVisibilityPlugins::SetAtomicRenderCallback(pAtomic, NULL);
    pAtomicModelInfo->SetAtomic(pAtomic);
    CVisibilityPlugins::SetModelInfoIndex(pAtomic, modelIndex);

    uint32_t heapBytes = (uint32_t)(sizeof(RpAtomic) + sizeof(RpGeometry) + sizeof(RpMorphTarget) + sizeof(RwFrame) +
                                    meshHeaderBytes + view.groupCount * (sizeof(RpMaterial *) + sizeof(RpMaterial)) +
                                    effectHeapBytes);
    if (outHeapBytes)
        *outHeapBytes = heapBytes;
    if (outBlockBytes)
        *outBlockBytes = view.blockBytes;
    return true;
}
