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

#include <stdlib.h>
#include <string.h>

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "gpu_release_3ds.h"
#include "memory_3ds.h"
#include "pipeline_3ds.h"
#include "pipeline_internal_3ds.h"
#include "renderer/glue/custompipes.h"
#include "render_3ds.h"
#include "render_stage_3ds.h"
#include "skin_3ds.h"
#include "skin_palette_3ds.h"
#include "vehicle_batch_3ds.h"
#include "vehicle_lod_3ds.h"
#include "vehicle_pipe_3ds.h"
#include "vfx_settings_3ds.h"
#include "visibility_3ds.h"
#include "Pipes/MBR/CustomPipelinesCommon.h"
#include "RwStuff/lights.h"
#include "RwStuff/setup.h"

using namespace PortPipeInternal;

namespace {

rwIm3DPool *im3dPool;
unsigned im3dGeneration;
unsigned im3dCopiedGeneration;
PortWorldVertex *im3dVertices;

typedef char CheckPackedVertexSize[sizeof(PortWorldPackedVertex) == 20 ? 1 : -1];
typedef char CheckPackedNormalVertexSize[sizeof(PortWorldPackedNormalVertex) == 24 ? 1 : -1];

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

// Global lights, RenderWare D3D9 rules
// - ambient lights sum, directionals by frame
// - local lights use sector ties
struct CachedGlobalLights {
    bool valid;
    bool lit;
    RpWorld *world;
    RwUInt32 flag;
    uint32 generation;
    PortWorldLights lights;
};
CachedGlobalLights cachedGlobalLights;

bool CollectLights(RwUInt32 flag, PortWorldLights *lights)
{
    RpWorld *world = (RpWorld *)RWSRCGLOBAL(curWorld);
    if (!world)
        return false;
    // Cache global Scene.world lights across draws until light state or local light membership changes.
    const bool canCache = (world == Scene.world) && rwLinkListEmpty(&world->lightList);
    const uint32 generation = canCache ? PortLightsGeneration() : 0u;
    if (canCache && cachedGlobalLights.valid && cachedGlobalLights.world == world &&
        cachedGlobalLights.flag == flag && cachedGlobalLights.generation == generation) {
        const PortWorldLights &src = cachedGlobalLights.lights;
        lights->ambient = src.ambient;
        lights->directionals = src.directionals;
        for (int i = 0; i < src.directionals; i++) {
            lights->direction[i] = src.direction[i];
            lights->color[i] = src.color[i];
        }
        lights->locals = 0;
        lights->directionalsDropped = src.directionalsDropped;
        lights->localsDropped = 0;
        return cachedGlobalLights.lit;
    }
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
                // Skip black directional lights so dark interiors and nights do not consume hardware slots.
                if (light->color.red > 0.0001f || light->color.green > 0.0001f || light->color.blue > 0.0001f) {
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
                }
            } else {
                lights->ambient.red += light->color.red;
                lights->ambient.green += light->color.green;
                lights->ambient.blue += light->color.blue;
            }
            lighting = true;
        }
        current = rwLLLinkGetNext(current);
    }
    if (canCache) {
        cachedGlobalLights.valid = true;
        cachedGlobalLights.lit = lighting;
        cachedGlobalLights.world = world;
        cachedGlobalLights.flag = flag;
        cachedGlobalLights.generation = generation;
        cachedGlobalLights.lights.ambient = lights->ambient;
        cachedGlobalLights.lights.directionals = lights->directionals;
        for (int i = 0; i < lights->directionals; i++) {
            cachedGlobalLights.lights.direction[i] = lights->direction[i];
            cachedGlobalLights.lights.color[i] = lights->color[i];
        }
        cachedGlobalLights.lights.locals = 0;
        cachedGlobalLights.lights.directionalsDropped = lights->directionalsDropped;
        cachedGlobalLights.lights.localsDropped = 0;
    } else {
        cachedGlobalLights.valid = false;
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

// RenderWare D3D9 render callback semantics
// - lit: clamp(m * (S*ambient + prelit + diffuse*sum))
// - unlit prelit: vertex colour times m
// - unlit prelit buildings: vertex colour only
// - unlit, not prelit: opaque black
// - vertices: per-frame skinned copy, or NULL
// - counted: the shared buffer's vertices were counted
bool RenderMesh(const GeometryInstance *instance, const MeshInstance &source, RwUInt32 flags, PortAtomicRender render,
                bool lit, const PortWorldVertex *vertices, bool counted, PortDrawClass drawClass,
                bool matfxAtomic = false, bool allowMatfx = false)
{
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

namespace PortPipeInternal {

int drawingWheels;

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

}  // namespace PortPipeInternal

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
    PortPipeDrawMeshRun(repEntry, mesh, 1, flags);
}

void PortPipeDrawMeshRun(RwResEntry *repEntry, RwInt32 mesh, RwInt32 count, RwUInt32 flags)
{
    if (mesh < 0 || count < 1 || !repEntry || mesh + count > PortPipeGetNumMeshes(repEntry))
        return;
    const GeometryInstance *instance = (const GeometryInstance *)(repEntry + 1);
    if (repEntry == callbackDraw.entry) {
        EnsureCallbackDrawMatrix(instance);
        const MeshInstance *meshes = (const MeshInstance *)(instance + 1);
        const RwInt32 end = mesh + count;
        // A set drawn with fewer wheels uses only the start of each mesh.
        const bool someWheels = drawingWheels > 0 && drawingWheels < instance->wheelCount;
        MeshInstance joined = meshes[mesh];
        bool drawn = false;
        while (mesh < end) {
            joined.firstIndex = meshes[mesh].firstIndex;
            joined.numIndices = meshes[mesh].numIndices;
            joined.primitive = meshes[mesh].primitive;
            for (mesh++; mesh < end && !someWheels &&
                         PortVehicleMeshJoins(joined.primitive == GPU_TRIANGLES, joined.firstIndex, joined.numIndices,
                                              meshes[mesh].primitive == GPU_TRIANGLES, meshes[mesh].firstIndex);
                 mesh++) {
                joined.numIndices += meshes[mesh].numIndices;
                PortCountersVehicleSaved(PORT_VEHICLE_SAVED_JOINED);
            }
            const u32 indexPhys =
                instance->indicesPhysAddr ? instance->indicesPhysAddr + joined.firstIndex * sizeof(RwUInt16) : 0;
            if (drawn && !someWheels &&
                PortRenderRepeatDraw(joined.primitive, instance->indices + joined.firstIndex, indexPhys,
                                     joined.numIndices)) {
                PortCountersVehicleSaved(PORT_VEHICLE_SAVED_REPEATED);
                continue;
            }
            drawn = RenderMesh(instance, joined, flags, callbackDraw.render, callbackDraw.lit, callbackDraw.vertices,
                               callbackDraw.counted, AtomicDrawClass(callbackDraw.render));
            callbackDraw.counted = drawn || callbackDraw.counted;
        }
        return;
    }
    if (callbackDraw.batchEntry && repEntry == callbackDraw.batchEntry) {
        const PanelBatch *batch = NULL;
        RwUInt32 mask = 0u;
        const RwUInt16 idx = (RwUInt16)mesh;
        if (!ActivePanelBatchMeshMask(idx, &batch, &mask))
            return;
        EnsureCallbackDrawMatrix(instance);
        for (RwInt32 i = 1; i < count; i++)
            PortCountersVehicleSaved(PORT_VEHICLE_SAVED_JOINED);
        callbackDraw.batchCounted =
            RenderPanelBatchMesh(instance, batch, idx, (RwUInt16)count, mask, flags, callbackDraw.render,
                                 callbackDraw.lit, callbackDraw.vertices, callbackDraw.batchCounted,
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
