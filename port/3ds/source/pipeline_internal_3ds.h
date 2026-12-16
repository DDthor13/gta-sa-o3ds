#ifndef GTASA_3DS_PIPELINE_INTERNAL_H
#define GTASA_3DS_PIPELINE_INTERNAL_H

#include <3ds.h>

#include <rwcore.h>
#include <rpworld.h>
#include <rpskin.h>

#include <stddef.h>

#include "pipeline_3ds.h"
#include "render_3ds.h"
#include "renderer/glue/custompipes.h"
#include "skin_palette_3ds.h"

// Mark geometry as carrying GPU-baked GeoCache night colours.
void PortPipeMarkGeoCacheNightColours(RpGeometry *geometry);

namespace PortPipeInternal {

static const RwRGBA OPAQUE_BLACK = {0, 0, 0, 255};
static const RwRGBA WHITE = {255, 255, 255, 255};

// One mesh slice of an instanced geometry, shared read-only with Core 2 replay.
typedef PortFarMeshView MeshInstance;

struct PanelBatch;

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

// Instanced geometry header stored directly inside the RenderWare resource entry:
// - one linear block holding vertices followed by indices
// - MeshInstance records follow immediately after this header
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
    // - entry-shaped heap block outside the resource arena
    // - in the set itself: number of duplicated wheel copies
    RwResEntry *wheels;
    int wheelCount;
    // Lazily built static GPU-skinning buffers and batch metadata.
    GpuSkinInstance *gpuSkin;
    bool gpuSkinTried;
    // Lazily built merged vehicle panels plus chassis batch.
    PanelBatch *panelBatch;
    bool panelBatchTried;
    RwUInt32 panelBatchAttemptedMask;
};

// Source geometry arrays consumed when instancing an atomic or world sector.
struct InstanceSource {
    RwUInt32 numVertices;
    const RwV3d *positions;
    // End morph target positions and normals, or NULL.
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
    // Skinned atomics store no static vertex buffer, only indices.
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

// Active wheel-set copy count during batched wheel drawing, else zero.
extern int drawingWheels;

static inline RwInt8 PackNormal(float value)
{
    float scaled = value * 127.0f;
    if (scaled > 127.0f)
        scaled = 127.0f;
    if (scaled < -127.0f)
        scaled = -127.0f;
    return (RwInt8)(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
}

// Convert RenderWare mesh primitive flags to PICA primitive, returning false for lines/points.
static inline bool MeshPrimitive(RwUInt32 flags, GPU_Primitive_t *primitive)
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
static inline RwUInt16 PackCoordinate(float value)
{
    float scaled = (value + 32.0f) * 1024.0f + 0.5f;
    if (scaled < 0.0f)
        scaled = 0.0f;
    if (scaled > 65535.0f)
        scaled = 65535.0f;
    return (RwUInt16)scaled;
}

static inline const RpMesh *FirstMesh(const RpMeshHeader *header)
{
    return (const RpMesh *)((const RwUInt8 *)(header + 1) + header->firstMeshOffset);
}

static inline void InitMeshCommon(PortWorldMesh &mesh, const GeometryInstance *instance, bool lit,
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

static inline bool SubmitMeshRange(PortWorldMesh &mesh, const GeometryInstance *instance, const MeshInstance &source,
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
    // Count a shared vertex buffer only on the first submitted mesh.
    mesh.numVertices = counted ? 0 : instance->numVertices;
    mesh.numIndices = numIndices;
    mesh.primitive = source.primitive;
    bool white = *(const RwUInt32 *)&material->color == *(const RwUInt32 *)&WHITE;
    mesh.color = (modulate && !white) ? material->color : WHITE;
    mesh.surfaceAmbient = material->surfaceProps.ambient;
    mesh.surfaceDiffuse = material->surfaceProps.diffuse;
    mesh.vertexAlpha = source.vertexAlpha || material->color.alpha != 255;
    // Limit drawn indices and vertices when fewer wheels are visible.
    if (drawingWheels > 0 && drawingWheels < instance->wheelCount) {
        mesh.numIndices = numIndices / instance->wheelCount * drawingWheels;
        mesh.numVertices = mesh.numVertices / instance->wheelCount * drawingWheels;
    }
    mesh.texture = textured ? material->texture : NULL;
    // Unlit buildings skip material colour modulation.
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

static inline bool SubmitMeshItem(PortWorldMesh &mesh, const GeometryInstance *instance, const MeshInstance &source,
                                  bool prelit, bool textured, bool modulate, bool unlitBuilding, bool unlitNotPrelit,
                                  PortAtomicRender render, bool counted, bool matfxAtomic, bool allowMatfx)
{
    const u32 indexPhys =
        instance->indicesPhysAddr ? instance->indicesPhysAddr + source.firstIndex * sizeof(RwUInt16) : 0;
    return SubmitMeshRange(mesh, instance, source, instance->indices + source.firstIndex, indexPhys, source.numIndices,
                           true, prelit, textured, modulate, unlitBuilding, unlitNotPrelit, render, counted,
                           matfxAtomic, allowMatfx);
}

// Core instancing and resource lifetime functions defined in pipeline_3ds.cpp.
void FreeGeometryStorage(void *storage, size_t bytes);
void DeferOrFreeGeometryStorage(void *storage, size_t bytes);
void DestroyInstance(RwResEntry *entry);
RwResEntry *Instance(void *owner, RwResEntry **ownerRef, const InstanceSource &source);
RwResEntry *ValidEntry(RwResEntry *entry, const RpMeshHeader *header, bool stale);
void FillStaticInstanceSource(RpGeometry *geometry, const RpInterpolator &interpolator, bool morphing, bool skinned,
                              bool texCoords1, bool keepFloat, bool hasMatFxEnv, InstanceSource *source);

// Vehicle panel-batch hooks defined in vehicle_panel_batch_3ds.cpp.
void DestroyPanelBatch(PanelBatch *batch);
bool ActivePanelBatchMeshMask(RwUInt16 meshIndex, const PanelBatch **outBatch, RwUInt32 *outMask);
bool RenderPanelBatchMesh(const GeometryInstance *instance, const PanelBatch *batch, RwUInt16 i, RwUInt32 activeMask,
                          RwUInt32 flags, PortAtomicRender render, bool lit, const PortWorldVertex *vertices,
                          bool counted, PortDrawClass drawClass);
int PanelBatchAtomicModelTriangles(const RpAtomic *atomic, int defaultTriangles);

// Geometry cache capture hook defined in geocache_build_3ds.cpp.
void CaptureAtomicGeoCache(const RxPipelineNode *self, RpAtomic *atomic, RpGeometry *geometry, const RpSkin *skin,
                           RwInt32 numMorphTargets, const InstanceSource &source, const RwResEntry *entry);

}  // namespace PortPipeInternal

#endif
