// Grass plants in batches (task-6.53)
// - a plant is one unlit prelit atomic, a few dozen vertices
// - vertices transformed on the CPU, camera-relative
// - plant colour times prelit colour as the vertex colour
// - vertices and strip indices in the per-frame transient ring
// - every draw goes through PortRenderDrawMesh
#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>

#include <string.h>

#include "counters_3ds.h"
#include "grass_3ds.h"
#include "render_3ds.h"

namespace {

const RwRGBA WHITE = {255, 255, 255, 255};
// 16-bit indices: vertices one draw reaches
const RwUInt32 MAX_SPAN_VERTICES = 65536;
const int MAX_PLANTS = 2048;
const int MAX_GROUPS = 16;
// Ring room left for later Im3D draws
const size_t IM3D_RESERVE_BYTES = 768 * 1024;
// One plant in this many is timed
const unsigned TIMING_SAMPLE = 8;

// One queued plant
struct Plant {
    // The mesh's strip, model vertex numbers
    const RwUInt16 *indices;
    RwUInt16 numIndices;
    // First vertex, from the span start
    RwUInt16 firstVertex;
    RwUInt8 group;
};

// Plants of one texture
struct Group {
    RwTexture *texture;
    bool vertexAlpha;
    RwUInt32 plants;
    // Strip indices with the joins between plants
    RwUInt32 numIndices;
};

PortGrassMode mode = PORT_GRASS_RUNS;
// Between Begin and Flush in a drawable frame
bool active;
// Vertices of the queued plants, one block
PortWorldVertex *span;
RwUInt32 spanVertices;
Plant plants[MAX_PLANTS];
int plantCount;
Group groups[MAX_GROUPS];
int groupCount;
// This frame's counts, given to the counters at Flush
unsigned batched;
unsigned alone;
unsigned draws;
// Transform time of every TIMING_SAMPLE-th plant
unsigned transforms;
unsigned timedTransforms;
unsigned long long transformTicks;

// Rounded product, as the shader's colour multiply
RwUInt8 Modulate(RwUInt8 a, RwUInt8 b)
{
    return (RwUInt8)(((unsigned)a * b + 127) / 255);
}

// Joins the next strip to one of this length
// - two repeats; a third keeps the winding
RwUInt32 JoinIndices(RwUInt32 length)
{
    return length ? 2 + (length & 1) : 0;
}

// One draw for a group's plants, in queue order
void DrawGroup(int group, bool countVertices)
{
    const Group &source = groups[group];
    if (!source.plants)
        return;
    RwUInt16 *indices = (RwUInt16 *)PortRenderTransientAlloc(source.numIndices * sizeof(RwUInt16));
    if (!indices) {
        PortRenderRejectMesh("grass transient buffer");
        return;
    }
    RwUInt32 count = 0;
    for (int i = 0; i < plantCount; i++) {
        const Plant &plant = plants[i];
        if (plant.group != group)
            continue;
        RwUInt16 first = (RwUInt16)(plant.firstVertex + plant.indices[0]);
        if (count) {
            RwUInt32 join = JoinIndices(count);
            indices[count] = indices[count - 1];
            indices[count + 1] = first;
            if (join == 3)
                indices[count + 2] = first;
            count += join;
        }
        for (RwUInt16 j = 0; j < plant.numIndices; j++)
            indices[count + j] = (RwUInt16)(plant.firstVertex + plant.indices[j]);
        count += plant.numIndices;
    }
    PortRenderSetCameraRelative();
    PortRenderSetLights(NULL);
    PortRenderSetDayNight(-1.0f);
    PortWorldMesh mesh;
    memset(&mesh, 0, sizeof(mesh));
    mesh.drawClass = PORT_DRAW_ATOMIC;
    mesh.vertices = span;
    mesh.indices = indices;
    // Count a shared buffer once
    mesh.numVertices = countVertices ? spanVertices : 0;
    mesh.numIndices = count;
    mesh.primitive = GPU_TRIANGLE_STRIP;
    mesh.texture = source.texture;
    mesh.color = WHITE;
    mesh.surfaceAmbient = 1.0f;
    mesh.surfaceDiffuse = 1.0f;
    mesh.vertexAlpha = source.vertexAlpha;
    if (PortRenderDrawMesh(mesh))
        draws++;
}

// Draws every group, then starts a new span
void DrawQueued()
{
    unsigned long long start = PortCountersNow();
    for (int i = 0; i < groupCount; i++)
        DrawGroup(i, i == 0);
    plantCount = 0;
    groupCount = 0;
    span = NULL;
    spanVertices = 0;
    PortCountersAdd(PORT_COST_GRASS, start);
}

// Group of a texture; -1 when none is free
int FindGroup(RwTexture *texture)
{
    for (int i = 0; i < groupCount; i++)
        if (groups[i].texture == texture)
            return i;
    if (groupCount == MAX_GROUPS)
        return -1;
    Group &added = groups[groupCount];
    added.texture = texture;
    added.vertexAlpha = false;
    added.plants = 0;
    added.numIndices = 0;
    return groupCount++;
}

// The plant's mesh, when the batch can draw it
// - one indexed strip, prelit, unlit, one morph target
// - texture coordinates present
// - default pipeline: no skin, no MatFX
const RpMesh *BatchMesh(RpAtomic *atomic, RpGeometry *geometry)
{
    if (!geometry || !RpAtomicGetFrame(atomic) || atomic->pipeline || (geometry->flags & rpGEOMETRYNATIVE))
        return NULL;
    RwUInt32 flags = geometry->flags;
    if ((flags & rpGEOMETRYLIGHT) || !(flags & rpGEOMETRYPRELIT) || geometry->numMorphTargets != 1)
        return NULL;
    if (!geometry->preLitLum || geometry->numTexCoordSets < 1 || geometry->numVertices <= 0 ||
        (RwUInt32)geometry->numVertices > MAX_SPAN_VERTICES)
        return NULL;
    const RpMeshHeader *header = geometry->mesh;
    if (!header || header->numMeshes != 1 || (header->flags & rpMESHHEADERUNINDEXED) ||
        (header->flags & rpMESHHEADERPRIMMASK) != rpMESHHEADERTRISTRIP)
        return NULL;
    const RpMesh *mesh = (const RpMesh *)((const RwUInt8 *)(header + 1) + header->firstMeshOffset);
    if (!mesh->material || mesh->numIndices < 3 || mesh->numIndices > 0xffff)
        return NULL;
    return mesh;
}

// Model vertices at the plant's frame, camera-relative
// - returns whether any colour has alpha
// - prelit white, the usual case, takes the tint as is
bool TransformPlant(PortWorldVertex *__restrict out, RpAtomic *atomic, RpGeometry *geometry, RpMaterial *material)
{
    const RwMatrix *ltm = RwFrameGetLTM(RpAtomicGetFrame(atomic));
    const RwV3d &origin = *PortRenderViewOrigin();
    const float rx = ltm->right.x, ry = ltm->right.y, rz = ltm->right.z;
    const float ux = ltm->up.x, uy = ltm->up.y, uz = ltm->up.z;
    const float ax = ltm->at.x, ay = ltm->at.y, az = ltm->at.z;
    const float tx = ltm->pos.x - origin.x, ty = ltm->pos.y - origin.y, tz = ltm->pos.z - origin.z;
    // As RenderMesh: white unless modulating
    bool white = *(const RwUInt32 *)&material->color == *(const RwUInt32 *)&WHITE;
    RwRGBA tint = (geometry->flags & rpGEOMETRYMODULATEMATERIALCOLOR) && !white ? material->color : WHITE;
    RwUInt32 tintWord;
    memcpy(&tintWord, &tint, sizeof(tintWord));
    const RwV3d *__restrict positions = geometry->morphTarget[0].verts;
    const RwTexCoords *__restrict texCoords = geometry->texCoords[0];
    const RwUInt32 *__restrict colors = (const RwUInt32 *)geometry->preLitLum;
    // Alpha bytes ANDed: 255 only when all are
    RwUInt32 opaque = 0xffffffff;
    const RwInt32 count = geometry->numVertices;
    for (RwInt32 i = 0; i < count; i++) {
        const float px = positions[i].x, py = positions[i].y, pz = positions[i].z;
        PortWorldVertex &v = out[i];
        v.position[0] = rx * px + ux * py + ax * pz + tx;
        v.position[1] = ry * px + uy * py + ay * pz + ty;
        v.position[2] = rz * px + uz * py + az * pz + tz;
        v.texCoord[0] = texCoords[i].u;
        v.texCoord[1] = texCoords[i].v;
        RwUInt32 word = colors[i];
        if (word != 0xffffffff) {
            RwRGBA c;
            memcpy(&c, &word, sizeof(c));
            c.red = Modulate(c.red, tint.red);
            c.green = Modulate(c.green, tint.green);
            c.blue = Modulate(c.blue, tint.blue);
            c.alpha = Modulate(c.alpha, tint.alpha);
            memcpy(&word, &c, sizeof(word));
        } else {
            word = tintWord;
        }
        opaque &= word;
        memcpy(&v.color, &word, sizeof(word));
        memcpy(&v.night, &word, sizeof(word));
        memset(v.normal, 0, sizeof(v.normal));
    }
    RwRGBA all;
    memcpy(&all, &opaque, sizeof(all));
    return all.alpha != 255;
}

bool Add(RpAtomic *atomic)
{
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    const RpMesh *mesh = BatchMesh(atomic, geometry);
    // Queued plants first: draw order holds
    if (!mesh) {
        DrawQueued();
        return false;
    }
    RpMaterial *material = mesh->material;
    bool textured = (geometry->flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    RwTexture *texture = textured ? material->texture : NULL;
    // Runs: a new texture draws the queue
    if (groupCount && (mode == PORT_GRASS_RUNS ? groups[0].texture != texture : FindGroup(texture) < 0))
        DrawQueued();
    RwUInt32 numVertices = (RwUInt32)geometry->numVertices;
    if (plantCount == MAX_PLANTS || spanVertices + numVertices > MAX_SPAN_VERTICES)
        DrawQueued();
    size_t bytes = numVertices * sizeof(PortWorldVertex);
    PortWorldVertex *vertices = (PortWorldVertex *)PortRenderTransientAlloc(bytes, IM3D_RESERVE_BYTES);
    if (!vertices) {
        DrawQueued();
        return false;
    }
    // Indices reach only one contiguous span
    if (span && vertices != span + spanVertices) {
        PortWorldVertex *next = vertices;
        DrawQueued();
        vertices = next;
    }
    if (!span)
        span = vertices;
    int group = FindGroup(texture);
    Group &target = groups[group];
    bool timing = ++transforms % TIMING_SAMPLE == 0;
    unsigned long long start = timing ? PortCountersNow() : 0;
    bool alpha = TransformPlant(vertices, atomic, geometry, material);
    if (timing) {
        transformTicks += PortCountersNow() - start;
        timedTransforms++;
    }
    target.vertexAlpha = target.vertexAlpha || alpha;
    target.numIndices += JoinIndices(target.numIndices) + mesh->numIndices;
    target.plants++;
    Plant &plant = plants[plantCount++];
    plant.indices = mesh->indices;
    plant.numIndices = (RwUInt16)mesh->numIndices;
    plant.firstVertex = (RwUInt16)spanVertices;
    plant.group = (RwUInt8)group;
    spanVertices += numVertices;
    return true;
}

}  // namespace

void PortGrassSetMode(PortGrassMode grassMode)
{
    mode = grassMode;
}

void PortGrassBegin()
{
    active = mode != PORT_GRASS_PER_PLANT && PortRenderWorldReady();
    plantCount = 0;
    groupCount = 0;
    span = NULL;
    spanVertices = 0;
}

bool PortGrassAdd(RpAtomic *atomic)
{
    bool queued = active && Add(atomic);
    if (queued)
        batched++;
    else
        alone++;
    return queued;
}

void PortGrassFlush()
{
    if (groupCount)
        DrawQueued();
    active = false;
    PortCountersGrass(batched, alone, draws, transformTicks, timedTransforms, transforms);
    batched = alone = draws = transforms = timedTransforms = 0;
    transformTicks = 0;
}
