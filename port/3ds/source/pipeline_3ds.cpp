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

#include <stdlib.h>
#include <string.h>

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "gpu_release_3ds.h"
#include "memory_3ds.h"
#include "pipeline_3ds.h"
#include "renderer/glue/custompipes.h"
#include "render_3ds.h"
#include "render_stage_3ds.h"
#include "skin_3ds.h"
#include "skin_palette_3ds.h"
#include "vehicle_lod_3ds.h"
#include "vfx_settings_3ds.h"
#include "visibility_3ds.h"
#include "Pipes/MBR/CustomPipelinesCommon.h"

namespace {

const RwRGBA OPAQUE_BLACK = {0, 0, 0, 255};
const RwRGBA WHITE = {255, 255, 255, 255};

// One mesh of an instance
struct MeshInstance {
    RpMaterial *material;
    RwUInt32 firstIndex;
    RwUInt32 numIndices;
    GPU_Primitive_t primitive;
    bool vertexAlpha;
};

// task-64: cached static GPU-skin linear buffers and palette batches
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
    // task-6.60: superseded
    // PortWorldVertex *vertices;
    void *vertices;
    RwUInt16 *indices;
    RwUInt32 numVertices;
    RwUInt16 serialNumber;
    RwUInt16 numMeshes;
    bool normals;
    // task-6.60: vertex layout and per-model packing transform
    int vertexLayout;
    PortWorldPackTransform pack;
    // task-6.83: copies for one wheel-set draw
    // - entry-shaped heap block, not in the arena
    // - in the set itself: its number of copies
    RwResEntry *wheels;
    int wheelCount;
    // task-64: static GPU-skin vertex/index block, built lazily once
    GpuSkinInstance *gpuSkin;
    bool gpuSkinTried;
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
    // task-6.24: second set, into the night bytes
    const RwTexCoords *texCoords1;
    const RpMeshHeader *meshHeader;
    // Skinned: no vertex storage, per-frame vertices
    bool skinned;
    // task-6.60: keep 32-byte floats (vehicles, env maps, morphs)
    bool keepFloat;
};

struct NodeData {
    PortAtomicRender render;
    // task-6.3: a custom pipeline's render callback
    PortPipeRenderCallBack callback;
    // task-6.24: instance the second UV set
    bool texCoords1;
};

rwIm3DPool *im3dPool;
unsigned im3dGeneration;
unsigned im3dCopiedGeneration;
PortWorldVertex *im3dVertices;
// task-60: superseded
// unsigned im3dLines;
// task-6.3: superseded
// unsigned skinnedSkipped;

typedef char CheckPackedVertexSize[sizeof(PortWorldPackedVertex) == 20 ? 1 : -1];
typedef char CheckPackedNormalVertexSize[sizeof(PortWorldPackedNormalVertex) == 24 ? 1 : -1];

void FreeGeometryStorage(void *storage, size_t bytes)
{
    // task-6.112: before the address is reused
    PortRenderGeometryGone(storage, bytes);
    linearFree(storage);
    PortRenderGeometryFree(bytes);
}

// RenderWare dropped the entry
// - the GPU may still read this frame
void DestroyInstance(RwResEntry *entry)
{
    GeometryInstance *instance = (GeometryInstance *)(entry + 1);
    // task-6.83: its wheel set goes with it
    if (instance->wheels) {
        DestroyInstance(instance->wheels);
        free(instance->wheels);
        instance->wheels = NULL;
    }
    // task-64: defer-free cached GPU-skin buffers
    if (instance->gpuSkin) {
        GpuSkinInstance *gs = instance->gpuSkin;
        if (gs->storage) {
            if (!PortGpuReleaseDefer(FreeGeometryStorage, gs->storage, gs->bytes)) {
                PortDiagFailure("gpu release queue", NULL, 0);
                FreeGeometryStorage(gs->storage, gs->bytes);
            }
        }
        free(gs->batches);
        free(gs);
        instance->gpuSkin = NULL;
    }
    if (!instance->storage)
        return;
    if (!PortGpuReleaseDefer(FreeGeometryStorage, instance->storage, instance->bytes)) {
        PortDiagFailure("gpu release queue", NULL, 0);
        FreeGeometryStorage(instance->storage, instance->bytes);
    }
    instance->storage = NULL;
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

// task-6.24: second UV in the night bytes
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

// task-6.60: pack static map vertices into 20 or 24 bytes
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
    // task-6.34: instancing time for the counters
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
    // task-6.60: superseded
    // size_t vertexBytes = source.skinned ? 0 : source.numVertices * sizeof(PortWorldVertex);
    size_t vertexBytes = source.skinned ? 0 : source.numVertices * vertexStride;
    size_t bytes = vertexBytes + totalIndices * sizeof(RwUInt16);
    RwUInt8 *storage = (RwUInt8 *)linearAlloc(bytes);
    if (!storage) {
        RwResourcesFreeResEntry(entry);
        // task-6.62: the pool yields before the next frame
        PortMemoryLinearShortfall(bytes);
        PortRenderRejectMesh("geometry linear memory");
        return NULL;
    }
    instance->storage = storage;
    instance->bytes = bytes;
    // task-6.3: superseded
    // instance->vertices = (PortWorldVertex *)storage;
    // task-6.60: superseded
    // instance->vertices = source.skinned ? NULL : (PortWorldVertex *)storage;
    instance->vertices = source.skinned ? NULL : (void *)storage;
    instance->indices = (RwUInt16 *)(storage + vertexBytes);
    instance->numVertices = source.numVertices;
    instance->serialNumber = header->serialNum;
    instance->numMeshes = header->numMeshes;
    instance->vertexLayout = vertexLayout;
    instance->pack = pack;
    // task-6.3: superseded
    // FillVertices(instance->vertices, source, &instance->normals);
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
            // task-6.3: superseded
            // if (index < source.numVertices &&
            //     (instance->vertices[index].color.alpha != 255 || instance->vertices[index].night.alpha != 255))
            //     out.vertexAlpha = true;
            // Source colours: skinned instances keep no vertices
            if (index < source.numVertices && ((source.colors && source.colors[index].alpha != 255) ||
                                               (source.night && source.night[index].alpha != 255)))
                out.vertexAlpha = true;
        }
        next += mesh[i].numIndices;
    }
    // Before any draw reads the block
    // task-8.5: superseded untimed flush
    // GSPGPU_FlushDataCache(storage, bytes);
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
    memset(lights, 0, sizeof(*lights));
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

// task-6.19: one eligible local in world space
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

// task-6.83: wheels drawn from a set, else 0
// - the first copies of each mesh: fewer wheels
int drawingWheels;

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
    RpMaterial *material = source.material;
    if (!material || !source.numIndices)
        return false;
    bool prelit = (flags & rpGEOMETRYPRELIT) != 0;
    bool textured = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    PortWorldMesh mesh;
    memset(&mesh, 0, sizeof(mesh));
    mesh.drawClass = drawClass;
    // task-6.3: superseded
    // mesh.vertices = instance->vertices;
    mesh.vertices = vertices ? vertices : instance->vertices;
    mesh.indices = instance->indices + source.firstIndex;
    // Count a shared buffer once
    mesh.numVertices = counted ? 0 : instance->numVertices;
    mesh.numIndices = source.numIndices;
    mesh.primitive = source.primitive;
    if (!vertices) {
        mesh.vertexLayout = instance->vertexLayout;
        if (instance->pack.packed) {
            mesh.uvScale[0] = instance->pack.uvScale[0];
            mesh.uvScale[1] = instance->pack.uvScale[1];
            mesh.uvOffset[0] = instance->pack.uvOffset[0];
            mesh.uvOffset[1] = instance->pack.uvOffset[1];
        }
    }
    // task-6.112: instance storage; skinned copies per frame
    mesh.lastingIndices = true;
    mesh.lastingVertices = !vertices;
    // task-61: mark skinned ped meshes for fragment lighting
    mesh.skinned = vertices != NULL;
    bool white = *(const RwUInt32 *)&material->color == *(const RwUInt32 *)&WHITE;
    mesh.color = (flags & rpGEOMETRYMODULATEMATERIALCOLOR) && !white ? material->color : WHITE;
    mesh.surfaceAmbient = material->surfaceProps.ambient;
    mesh.surfaceDiffuse = material->surfaceProps.diffuse;
    mesh.lit = lit;
    mesh.directionals = instance->normals;
    // task-6.126: wheel copies carry matrix rows
    mesh.rows = instance->wheelCount != 0;
    mesh.vertexAlpha = source.vertexAlpha || material->color.alpha != 255;
    // task-6.83: fewer wheels: the first copies
    // - counted vertices: those copies' only
    if (drawingWheels > 0 && drawingWheels < instance->wheelCount) {
        mesh.numIndices = source.numIndices / instance->wheelCount * drawingWheels;
        mesh.numVertices = mesh.numVertices / instance->wheelCount * drawingWheels;
    }
    // task-6.20: superseded
    // if (render == PORT_ATOMIC_RENDER_DEFAULT)
    //     mesh.texture = textured ? material->texture : NULL;
    // else
    //     mesh.texture = material->texture;
    // Both paths test the flags (D3D9RenderPreLit)
    mesh.texture = textured ? material->texture : NULL;
    // Unlit buildings skip the material colour
    if (render != PORT_ATOMIC_RENDER_DEFAULT && !lit)
        mesh.color = WHITE;
    if (!lit && !prelit) {
        mesh.texture = NULL;
        // task-62: superseded, keep cached prelit weapons black in shadow pass
        // mesh.color = WHITE;
        mesh.color = OPAQUE_BLACK;
    }
    // task-61: gated MatFX env map pass on world and buildings
    if (allowMatfx && PortVfxGetMatFxEnv() && !vertices && instance->normals) {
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

void RenderInstance(const GeometryInstance *instance, RwUInt32 flags, PortAtomicRender render, bool lit,
                    const PortWorldVertex *vertices, PortDrawClass drawClass, bool matfxAtomic = false)
{
    bool counted = false;
    bool allowMatfx =
        matfxAtomic || render == PORT_ATOMIC_RENDER_BUILDING || render == PORT_ATOMIC_RENDER_BUILDING_DN;
    for (RwUInt16 i = 0; i < instance->numMeshes; i++)
        counted = RenderMesh(instance, i, flags, render, lit, vertices, counted, drawClass, matfxAtomic, allowMatfx) ||
                  counted;
}

// task-6.83: list indices of one mesh, NULL counts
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

// task-6.83: count copies of an instance, one block
// - copy k: normal w = 7(k+1), its first shader row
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
    set->numVertices = instance->numVertices * count;
    set->serialNumber = instance->serialNumber;
    set->numMeshes = instance->numMeshes;
    set->normals = instance->normals;
    set->vertexLayout = PORT_WORLD_LAYOUT_FLOAT_5;
    PortWorldPackIdentity(&set->pack);
    set->wheelCount = count;
    for (int k = 0; k < count; k++) {
        PortWorldVertex *copy = (PortWorldVertex *)set->vertices + k * instance->numVertices;
        memcpy(copy, instance->vertices, instance->numVertices * sizeof(PortWorldVertex));
        for (RwUInt32 v = 0; v < instance->numVertices; v++)
            copy[v].normal[3] = (RwInt8)(7 * (k + 1));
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

// task-6.83: this frame's wheel group of a clump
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

// task-6.83: materials one set draws exactly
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

// task-6.3: the atomic a render callback draws
// - custompipes.h queries and draws through it
struct CallbackDraw {
    RwResEntry *entry;
    PortAtomicRender render;
    bool lit;
    const PortWorldVertex *vertices;
    bool counted;
};
CallbackDraw callbackDraw;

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

// task-6.112: ListIndices without an offset
RwUInt32 PortPipeListIndices(GPU_Primitive_t primitive, const RwUInt16 *in, RwUInt32 count, RwUInt16 *out)
{
    return ListIndices(primitive, in, count, 0, out);
}

// task-64: true once GPU skin build failed
bool PortPipeGpuSkinFailed(const RpGeometry *geometry)
{
    if (!geometry || !geometry->repEntry)
        return false;
    const GeometryInstance *instance = (const GeometryInstance *)(geometry->repEntry + 1);
    return instance->gpuSkinTried && !instance->gpuSkin;
}

// task-6.83: decide for one wheel atomic
// - group of 2 to 6 with exact materials
// - the group's first atomic draws them all
// - false: drawn with its group, skip it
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

// task-6.83: the leader not drawn: others alone
void PortVehicleWheelSetEnd()
{
    if (wheelLeader)
        wheelGroup.ready = false;
    wheelLeader = NULL;
}

namespace {

// task-64: lazily build static GPU-skin linear buffers and bone-palette batches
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

// task-64: submit static GPU-skin batches with per-batch camera-space bones
void RenderGpuSkinInstance(const GeometryInstance *instance, const GpuSkinInstance *gs, RwUInt32 flags,
                           PortAtomicRender render, bool lit, PortDrawClass drawClass)
{
    const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
    bool prelit = (flags & rpGEOMETRYPRELIT) != 0;
    bool textured = (flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    bool counted = false;
    bool paletteUploaded = false;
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
        if (!gs->singlePalette || !paletteUploaded) {
            PortSkinGatherBatchBones(batch.boneMap, batch.boneCount, boneRows);
            mesh.boneRows = boneRows;
            mesh.boneCount = batch.boneCount;
        }
        if (PortRenderDrawSkinMesh(mesh)) {
            counted = true;
            paletteUploaded = true;
        }
    }
}

// task-6.33: the node body, timed by its wrapper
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
    // task-6.3: superseded
    // // Skinned meshes wait for TASK-6.3
    // if (RpSkinGeometryGetSkin(geometry)) {
    //     if (!skinnedSkipped++)
    //         PortDiagEvent("renderer", "skinned atomics skipped");
    //     return TRUE;
    // }
    RpSkin *skin = RpSkinGeometryGetSkin(geometry);
    RwInt32 numMorphTargets = RpGeometryGetNumMorphTargets(geometry);
    const RpInterpolator &interpolator = atomic->interpolator;
    bool morphing = numMorphTargets != 1 && interpolator.startMorphTarget != interpolator.endMorphTarget;
    RwResEntry **ownerRef = numMorphTargets == 1 ? &geometry->repEntry : &atomic->repEntry;
    void *owner = numMorphTargets == 1 ? (void *)geometry : (void *)atomic;
    // task-6.3: superseded
    // RwResEntry *entry = ValidEntry(*ownerRef, geometry->mesh, geometry->lockedSinceLastInst != 0 || morphing);
    // A skin set or removed after instancing
    bool layout = *ownerRef && (((const GeometryInstance *)(*ownerRef + 1))->vertices == NULL) != (skin != NULL);
    bool stale = geometry->lockedSinceLastInst != 0 || morphing || layout;
    RwResEntry *entry = ValidEntry(*ownerRef, geometry->mesh, stale);
    if (!entry) {
        const RpMorphTarget &start = geometry->morphTarget[interpolator.startMorphTarget];
        const RpMorphTarget &finish = geometry->morphTarget[interpolator.endMorphTarget];
        InstanceSource source;
        memset(&source, 0, sizeof(source));
        source.numVertices = (RwUInt32)geometry->numVertices;
        source.positions = start.verts;
        source.normals = (geometry->flags & rpGEOMETRYNORMALS) ? start.normals : NULL;
        if (morphing) {
            source.positionsEnd = finish.verts;
            source.normalsEnd = source.normals ? finish.normals : NULL;
            source.morph = interpolator.recipTime * interpolator.position;
        }
        source.colors = (geometry->flags & rpGEOMETRYPRELIT) ? geometry->preLitLum : NULL;
        source.night = PortPipeNightColours(geometry);
        source.texCoords = geometry->numTexCoordSets > 0 ? geometry->texCoords[0] : NULL;
        const NodeData *node = (const NodeData *)self->privateData;
        if (node && node->texCoords1 && geometry->numTexCoordSets > 1)
            source.texCoords1 = geometry->texCoords[1];
        source.meshHeader = geometry->mesh;
        source.skinned = skin != NULL;
        // task-61: superseded
        // source.keepFloat = node && node->callback != NULL;
        // Keep env-mapped meshes unpacked for exact normals
        source.keepFloat = (node && node->callback != NULL) || PortMatFXHasEnvMap(geometry);
        entry = Instance(owner, ownerRef, source);
        if (!entry)
            return TRUE;
        geometry->lockedSinceLastInst = 0;
    }

    NodeData *data = (NodeData *)self->privateData;
    PortAtomicRender render = data ? data->render : PORT_ATOMIC_RENDER_DEFAULT;
    GeometryInstance *mutableInstance = (GeometryInstance *)(entry + 1);
    const GpuSkinInstance *gpuSkin = NULL;
    // task-6.3: skinned vertices, camera-relative world space
    const PortWorldVertex *skinned = NULL;
    if (skin) {
        // task-64: native 4-weight GPU vertex-shader skinning with CPU fallback
        if (PortVfxGetGpuSkinning() && PortRenderSkinReady() && !(data && data->callback) && numMorphTargets == 1) {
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
            // task-6.56: skinning as its own render stage
            PORT_RENDER(PORT_RENDER_SKIN, skinned = PortSkinAtomic(atomic, geometry, skin));
            if (!skinned)
                return TRUE;
        }
    }
    // task-6.83: a wheel set: its copies, every frame matrix
    RwResEntry *wheels = NULL;
    const RwMatrix *wheelMatrices[PORT_MAX_WHEEL_SET];
    if (atomic == wheelLeader && !skinned && !gpuSkin && entry == geometry->repEntry) {
        wheels = ((const GeometryInstance *)(entry + 1))->wheels;
        for (int k = 0; wheels && k < wheelGroup.count; k++)
            wheelMatrices[k] = RwFrameGetLTM(RpAtomicGetFrame(wheelGroup.atomics[k]));
        wheelGroup.ready = wheels != NULL;
        wheelLeader = NULL;
    }
    // task-6.35: model triangles, beside strip primitives
    // task-6.83: superseded, one atomic's
    // PortVisibilityModelTriangles(geometry->numTriangles);
    PortVisibilityModelTriangles(geometry->numTriangles * (wheels ? wheelGroup.count : 1));
    bool timing = PortCountersTiming();
    unsigned long long stage = timing ? PortCountersNow() : 0;
    PortWorldLights lights;
    bool lit = (geometry->flags & rpGEOMETRYLIGHT) && CollectLights(rpLIGHTLIGHTATOMICS, &lights);
    if (geometry->flags & rpGEOMETRYLIGHT)
        lit = CollectAtomicLocalLights(atomic, &lights) || lit;
    // task-64: GPU-skinned atomics upload camera-space lights and bones directly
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
    // task-6.3: superseded
    // PortRenderSetObject(RwFrameGetLTM(RpAtomicGetFrame(atomic)));
    const GeometryInstance *instance = (const GeometryInstance *)(entry + 1);
    if (skinned)
        PortRenderSetCameraRelative();
    else if (wheels)
        PortRenderSetWheelSet(wheelMatrices, wheelGroup.count);
    else if (instance->pack.packed)
        PortRenderSetObjectPacked(RwFrameGetLTM(RpAtomicGetFrame(atomic)), instance->pack.posOffset,
                                  instance->pack.posScale);
    else
        PortRenderSetObject(RwFrameGetLTM(RpAtomicGetFrame(atomic)));
    if (timing)
        PortCountersStage(PORT_STAGE_MATRIX, stage);
    // task-6.83: the set's copies stand in
    if (wheels) {
        entry = wheels;
        drawingWheels = wheelGroup.count;
    }
    RwReal balance = -1.0f;
    if (render == PORT_ATOMIC_RENDER_BUILDING_DN && PortPipeNightColours(geometry)) {
        balance = PortPipeDayNightBalance();
    }
    PortRenderSetDayNight(balance);
    // task-6.3: superseded
    // RenderInstance((const GeometryInstance *)(entry + 1), geometry->flags, render, lit);
    if (data && data->callback) {
        CallbackDraw draw = {entry, render, lit, skinned, false};
        callbackDraw = draw;
        data->callback(entry, atomic, rpATOMIC, geometry->flags);
        callbackDraw.entry = NULL;
        // task-6.24: drop the car pipeline terms
        PortRenderEndPasses();
    } else {
        // task-61: superseded
        // // task-6.24: MatFX passes are not drawn
        // PortMatFXSkipped(atomic);
        // RenderInstance((const GeometryInstance *)(entry + 1), geometry->flags, render, lit, skinned,
        //                AtomicDrawClass(render));
        bool matfxAtomic = RpMatFXAtomicQueryEffects(atomic) != 0;
        if (!PortVfxGetMatFxEnv())
            PortMatFXSkipped(atomic);
        RenderInstance((const GeometryInstance *)(entry + 1), geometry->flags, render, lit, skinned,
                       AtomicDrawClass(render), matfxAtomic);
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

// task-6.33: the node body, timed by its wrapper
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
    // task-6.3: superseded
    // RenderInstance((const GeometryInstance *)(entry + 1), flags, PORT_ATOMIC_RENDER_DEFAULT, lit);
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
    // task-6.69: types the game sends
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

// task-60: expand Im3D lines, polylines, and points into thin quads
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
    PortRenderDrawMesh(mesh);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)savedCull);
    return TRUE;
}

// task-6.33: the node body, timed by its wrapper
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
        // task-60: superseded
        // // task-6.130: lines count, without screen fill
        // if (!PortRenderIm3DMeter(stash.primType, pool->elements, pool->stride, stash.indices, stash.numIndices, stash.ltm,
        //                          !(stash.flags & rwIM3D_ALLOPAQUE)))
        //     return TRUE;
        // if (!im3dLines++)
        //     PortDiagEvent("renderer", "im3d lines and points skipped");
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
    // task-6.130: class switches skip the whole draw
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

// task-6.3: custompipes.h on the native node
// - the PC car pipeline's render callback
// - second UVs in the night bytes (task-6.24)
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
    if (repEntry != callbackDraw.entry || mesh < 0 || mesh >= PortPipeGetNumMeshes(repEntry))
        return;
    const GeometryInstance *instance = (const GeometryInstance *)(repEntry + 1);
    callbackDraw.counted = RenderMesh(instance, (RwUInt16)mesh, flags, callbackDraw.render, callbackDraw.lit,
                                      callbackDraw.vertices, callbackDraw.counted,
                                      AtomicDrawClass(callbackDraw.render)) ||
                           callbackDraw.counted;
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
