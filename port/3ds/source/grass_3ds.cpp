// Grass plants in batches (task-6.53)
// - a plant is one unlit prelit atomic, a few dozen vertices
// - vertices transformed on the CPU, camera-relative
// - plant colour times prelit colour as the vertex colour
// - vertices and strip indices in the per-frame transient ring
// - every draw goes through PortRenderDrawMesh
// task-6.78: kept mode
// - a location triangle's plants built once, in a pool
// - the grass program adds the wind bend
// - fade and day/night colour rewritten when they change
#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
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
// task-8.51: batched runs: later Im3D and 2D only
// - the queued batches' indices are counted apart
const size_t LATER_RESERVE_BYTES = 256 * 1024;
// One plant in this many is timed
const unsigned TIMING_SAMPLE = 8;
// task-6.78: kept plant pool
// - pages of 8 plants: set sizes are multiples of 8
// - 1 MiB: 128 pages, 1024 plants, 32768 vertices
const RwUInt32 KEPT_PLANT_VERTICES = 32;
const int KEPT_PAGE_PLANTS = 8;
const RwUInt32 KEPT_PAGE_VERTICES = KEPT_PLANT_VERTICES * KEPT_PAGE_PLANTS;
const size_t KEPT_POOL_BYTES = 1024 * 1024;
const int KEPT_PAGES = (int)(KEPT_POOL_BYTES / (KEPT_PAGE_VERTICES * sizeof(PortWorldVertex)));
// Pages one set may hold: 64 plants
const int KEPT_BLOCK_PAGES = 8;
// Strip indices per kept plant, at most
const RwUInt32 KEPT_PLANT_INDICES = 32;
// A page's plant strips joined: 2 or 3 per join
const RwUInt32 KEPT_PAGE_INDICES = KEPT_PAGE_PLANTS * KEPT_PLANT_INDICES + (KEPT_PAGE_PLANTS - 1) * 3;
// Location triangles times plant sets
const int KEPT_SLOTS = 256 * 3;
// Bend weight at normal w 127
const float KEPT_WEIGHT_RANGE = 16.0f;
// Camera travel that restarts the pool
const float KEPT_ORIGIN_RANGE = 100.0f;
// Ring kept free for kept indices
const size_t KEPT_INDEX_RESERVE_BYTES = 128 * 1024;
// Ring size with kept grass: Im3D's
const size_t KEPT_TRANSIENT_BYTES = 1024 * 1024;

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

// task-6.78: one plant set's kept vertices
struct KeptBlock {
    bool used;
    // -1: released while the GPU may read it
    int slot;
    float seed;
    RwV3d center;
    RpGeometry *geometry;
    const RpMesh *mesh;
    RwTexture *texture;
    // Colour the vertices hold
    RwRGBA tint;
    bool vertexAlpha;
    // Frame serial of the last draw
    RwUInt32 drawn;
    // Plants' reach from the centre
    float radius;
    int plants;
    int pageCount;
    RwUInt8 pages[KEPT_BLOCK_PAGES];
};

// A kept set in this draw's queue
struct KeptDraw {
    int block;
    // Near the camera: plants tested one by one
    bool nearCut;
};

PortGrassMode mode = PORT_GRASS_RUNS;
// task-6.115: script reach, zero end when unset
float reachStart;
float reachEnd;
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
// task-6.78: kept mode state
PortWorldVertex *pool;
RwV3d poolOrigin;
bool originSet;
KeptBlock blocks[KEPT_PAGES];
// Block index plus one; 0 none
RwUInt8 blockOfSlot[KEPT_SLOTS];
RwUInt8 freePages[KEPT_PAGES];
int freeCount;
// Each kept plant's base point
RwV3d plantBase[KEPT_PAGES][KEPT_PAGE_PLANTS];
// Each page's joined strip, pool vertex numbers
RwUInt16 pageIndices[KEPT_PAGES][KEPT_PAGE_INDICES];
RwUInt16 pageIndexCount[KEPT_PAGES];
KeptDraw keptQueue[KEPT_PAGES];
int keptCount;
RwTexture *keptTexture;
bool keptAlpha;
// Upper bound of the queue's indices
RwUInt32 keptIndices;
// Block taking plants, Begin to End
int building = -1;
int buildPlant;
float buildReach;
unsigned long long buildStart;
RwUInt32 buildColours[KEPT_PLANT_VERTICES];
RwUInt32 frame;
RwV3d camera;
float nearLimit;
float wind;
// This frame's kept counts
unsigned keptPlants;
unsigned keptBuilt;
unsigned keptNear;
unsigned long long buildTicks;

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

// task-8.51: ring bytes of the queued indices
// - with this plant's strip in its group
// - each group's allocation in 16-byte steps
size_t QueuedIndexBytes(RwTexture *texture, RwUInt32 numIndices)
{
    size_t bytes = 0;
    bool found = false;
    for (int i = 0; i < groupCount; i++) {
        RwUInt32 count = groups[i].numIndices;
        if (groups[i].texture == texture) {
            count += JoinIndices(count) + numIndices;
            found = true;
        }
        bytes += (count * sizeof(RwUInt16) + 15) & ~(size_t)15;
    }
    if (!found)
        bytes += (numIndices * sizeof(RwUInt16) + 15) & ~(size_t)15;
    return bytes;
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
    // task-6.78: superseded, runs mode only
    // if (groupCount && (mode == PORT_GRASS_RUNS ? groups[0].texture != texture : FindGroup(texture) < 0))
    if (groupCount && (mode != PORT_GRASS_GROUPS ? groups[0].texture != texture : FindGroup(texture) < 0))
        DrawQueued();
    RwUInt32 numVertices = (RwUInt32)geometry->numVertices;
    if (plantCount == MAX_PLANTS || spanVertices + numVertices > MAX_SPAN_VERTICES)
        DrawQueued();
    size_t bytes = numVertices * sizeof(PortWorldVertex);
    // task-6.78: superseded, Im3D reserve only
    // PortWorldVertex *vertices = (PortWorldVertex *)PortRenderTransientAlloc(bytes, IM3D_RESERVE_BYTES);
    // task-8.51: superseded, indices inside the reserve
    // size_t keep = mode == PORT_GRASS_KEPT ? IM3D_RESERVE_BYTES + KEPT_INDEX_RESERVE_BYTES : IM3D_RESERVE_BYTES;
    size_t keep = mode == PORT_GRASS_KEPT ? IM3D_RESERVE_BYTES + KEPT_INDEX_RESERVE_BYTES
                                          : LATER_RESERVE_BYTES + QueuedIndexBytes(texture, mesh->numIndices);
    PortWorldVertex *vertices = (PortWorldVertex *)PortRenderTransientAlloc(bytes, keep);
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


// task-6.78: kept plant sets

// One plant's vertices in the pool
PortWorldVertex *KeptVertices(int page, int plant)
{
    return pool + (RwUInt32)page * KEPT_PAGE_VERTICES + (RwUInt32)plant * KEPT_PLANT_VERTICES;
}

// The pool, taken once at startup
// - a fixed linear consumer, like the ring
bool KeptPoolAlloc()
{
    pool = (PortWorldVertex *)linearAlloc(KEPT_POOL_BYTES);
    char detail[96];
    snprintf(detail, sizeof(detail), "pool=%u pages=%d plants=%d%s", (unsigned)KEPT_POOL_BYTES, KEPT_PAGES,
             KEPT_PAGES * KEPT_PAGE_PLANTS, pool ? "" : " failed");
    PortDiagEvent("grass kept", detail);
    if (!pool)
        return false;
    for (int i = 0; i < KEPT_PAGES; i++)
        freePages[i] = (RwUInt8)(KEPT_PAGES - 1 - i);
    freeCount = KEPT_PAGES;
    return true;
}

bool KeptReady()
{
    return pool && PortRenderGrassProgramReady();
}

void FreeBlock(int index)
{
    KeptBlock &block = blocks[index];
    for (int i = 0; i < block.pageCount; i++)
        freePages[freeCount++] = block.pages[i];
    if (block.slot >= 0 && blockOfSlot[block.slot] == index + 1)
        blockOfSlot[block.slot] = 0;
    block.used = false;
}

// Pages for a new set; least recently drawn freed
// - never a set this frame draws
bool TakePages(int count, RwUInt8 *pages)
{
    while (freeCount < count) {
        int oldest = -1;
        for (int i = 0; i < KEPT_PAGES; i++)
            if (blocks[i].used && blocks[i].drawn != frame &&
                (oldest < 0 || (RwInt32)(blocks[i].drawn - blocks[oldest].drawn) < 0))
                oldest = i;
        if (oldest < 0)
            return false;
        FreeBlock(oldest);
    }
    for (int i = 0; i < count; i++)
        pages[i] = freePages[--freeCount];
    return true;
}

// As TransformPlant: white unless modulating
RwRGBA KeptTint(RpGeometry *geometry, RpMaterial *material)
{
    bool white = *(const RwUInt32 *)&material->color == *(const RwUInt32 *)&WHITE;
    return (geometry->flags & rpGEOMETRYMODULATEMATERIALCOLOR) && !white ? material->color : WHITE;
}

// One plant's vertex colours at a tint
// - as TransformPlant; returns whether any has alpha
bool KeptColours(RwUInt32 *words, RpGeometry *geometry, RwRGBA tint)
{
    RwUInt32 tintWord;
    memcpy(&tintWord, &tint, sizeof(tintWord));
    const RwUInt32 *colors = (const RwUInt32 *)geometry->preLitLum;
    RwUInt32 opaque = 0xffffffff;
    for (RwInt32 i = 0; i < geometry->numVertices; i++) {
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
        words[i] = word;
    }
    RwRGBA all;
    memcpy(&all, &opaque, sizeof(all));
    return all.alpha != 255;
}

// Written pages out of the data cache
void FlushBlock(const KeptBlock &block)
{
    for (int i = 0; i < block.pageCount; i++)
        PortGpuFlush(KeptVertices(block.pages[i], 0), KEPT_PAGE_VERTICES * sizeof(PortWorldVertex));
}

// Fade or day/night changed: new vertex colours
void Recolour(KeptBlock &block, RwRGBA tint)
{
    RwUInt32 words[KEPT_PLANT_VERTICES];
    block.vertexAlpha = KeptColours(words, block.geometry, tint);
    block.tint = tint;
    for (int p = 0; p < block.plants; p++) {
        PortWorldVertex *v = KeptVertices(block.pages[p / KEPT_PAGE_PLANTS], p % KEPT_PAGE_PLANTS);
        for (RwInt32 i = 0; i < block.geometry->numVertices; i++) {
            memcpy(&v[i].color, &words[i], sizeof(words[i]));
            memcpy(&v[i].night, &words[i], sizeof(words[i]));
        }
    }
    FlushBlock(block);
}

// One draw for the queued kept sets, in queue order
// - plants nearer than the near cut left out
void DrawKept()
{
    if (!keptCount)
        return;
    unsigned long long start = PortCountersNow();
    RwUInt16 *indices = (RwUInt16 *)PortRenderTransientAlloc(keptIndices * sizeof(RwUInt16), IM3D_RESERVE_BYTES);
    RwUInt32 count = 0;
    unsigned drawn = 0;
    const float limit = nearLimit * nearLimit;
    for (int k = 0; indices && k < keptCount; k++) {
        const KeptBlock &block = blocks[keptQueue[k].block];
        const RpMesh *mesh = block.mesh;
        // Away from the camera: whole page strips
        for (int i = 0; !keptQueue[k].nearCut && i < block.pageCount; i++) {
            const RwUInt16 *strip = pageIndices[block.pages[i]];
            if (count) {
                RwUInt32 join = JoinIndices(count);
                indices[count] = indices[count - 1];
                indices[count + 1] = strip[0];
                if (join == 3)
                    indices[count + 2] = strip[0];
                count += join;
            }
            memcpy(indices + count, strip, pageIndexCount[block.pages[i]] * sizeof(RwUInt16));
            count += pageIndexCount[block.pages[i]];
        }
        if (!keptQueue[k].nearCut) {
            drawn += (unsigned)block.plants;
            continue;
        }
        for (int p = 0; p < block.plants; p++) {
            int page = block.pages[p / KEPT_PAGE_PLANTS];
            int slot = p % KEPT_PAGE_PLANTS;
            if (keptQueue[k].nearCut) {
                const RwV3d &base = plantBase[page][slot];
                float dx = base.x - camera.x, dy = base.y - camera.y, dz = base.z - camera.z;
                if (dx * dx + dy * dy + dz * dz < limit) {
                    keptNear++;
                    continue;
                }
            }
            RwUInt16 first = (RwUInt16)(page * KEPT_PAGE_VERTICES + slot * KEPT_PLANT_VERTICES);
            if (count) {
                RwUInt32 join = JoinIndices(count);
                indices[count] = indices[count - 1];
                indices[count + 1] = (RwUInt16)(first + mesh->indices[0]);
                if (join == 3)
                    indices[count + 2] = (RwUInt16)(first + mesh->indices[0]);
                count += join;
            }
            for (RwUInt16 j = 0; j < mesh->numIndices; j++)
                indices[count + j] = (RwUInt16)(first + mesh->indices[j]);
            count += mesh->numIndices;
            drawn++;
        }
    }
    if (!indices)
        PortRenderRejectMesh("grass transient buffer");
    if (count) {
        // Pool vertices: world axes at the origin
        RwMatrix at;
        memset(&at, 0, sizeof(at));
        at.right.x = at.up.y = at.at.z = 1.0f;
        at.pos = poolOrigin;
        PortRenderSetObject(&at);
        PortRenderSetLights(NULL);
        PortRenderSetDayNight(-1.0f);
        PortWorldMesh mesh;
        memset(&mesh, 0, sizeof(mesh));
        mesh.drawClass = PORT_DRAW_ATOMIC;
        mesh.vertices = pool;
        mesh.indices = indices;
        mesh.numVertices = drawn * KEPT_PLANT_VERTICES;
        mesh.numIndices = count;
        mesh.primitive = GPU_TRIANGLE_STRIP;
        mesh.texture = keptTexture;
        mesh.color = WHITE;
        mesh.surfaceAmbient = 1.0f;
        mesh.surfaceDiffuse = 1.0f;
        mesh.vertexAlpha = keptAlpha;
        mesh.grassBend = true;
        mesh.bend = wind * (KEPT_WEIGHT_RANGE / 127.0f);
        if (PortRenderDrawMesh(mesh))
            draws++;
    }
    keptPlants += drawn;
    keptCount = 0;
    keptIndices = 0;
    keptTexture = NULL;
    keptAlpha = false;
    PortCountersAdd(PORT_COST_GRASS, start);
}

// A kept set into the draw queue
// - batched plants first, then one texture per run
void QueueKept(int index)
{
    KeptBlock &block = blocks[index];
    block.drawn = frame;
    if (groupCount)
        DrawQueued();
    if (keptCount && (keptTexture != block.texture || keptCount == KEPT_PAGES))
        DrawKept();
    KeptDraw &draw = keptQueue[keptCount++];
    draw.block = index;
    float dx = block.center.x - camera.x, dy = block.center.y - camera.y, dz = block.center.z - camera.z;
    float reach = block.radius + nearLimit;
    draw.nearCut = dx * dx + dy * dy + dz * dz < reach * reach;
    keptTexture = block.texture;
    keptAlpha = keptAlpha || block.vertexAlpha;
    keptIndices += (RwUInt32)block.plants * (block.mesh->numIndices + 3);
}

// Highest model point: bounds the bend weight
float ModelHeight(RpGeometry *geometry)
{
    float height = 0.0f;
    const RwV3d *positions = geometry->morphTarget[0].verts;
    for (RwInt32 i = 0; i < geometry->numVertices; i++)
        height = fabsf(positions[i].z) > height ? fabsf(positions[i].z) : height;
    return height;
}

PortGrassKept KeptBegin(const PortGrassTri &tri)
{
    if (mode != PORT_GRASS_KEPT || !active || building >= 0 || tri.slot < 0 || tri.slot >= KEPT_SLOTS ||
        tri.plants <= 0 || !KeptReady())
        return PORT_GRASS_KEPT_NONE;
    RpGeometry *geometry = RpAtomicGetGeometry(tri.atomic);
    const RpMesh *mesh = BatchMesh(tri.atomic, geometry);
    // Model vertices as the plant frame places them
    if (!mesh || (RwUInt32)geometry->numVertices > KEPT_PLANT_VERTICES || mesh->numIndices > KEPT_PLANT_INDICES ||
        RwFrameGetParent(RpAtomicGetFrame(tri.atomic)))
        return PORT_GRASS_KEPT_NONE;
    RpMaterial *material = mesh->material;
    bool textured = (geometry->flags & (rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2)) != 0;
    RwTexture *texture = textured ? material->texture : NULL;
    RwRGBA tint = KeptTint(geometry, material);
    int index = blockOfSlot[tri.slot] - 1;
    if (index >= 0) {
        KeptBlock &block = blocks[index];
        if (block.seed == tri.seed && block.center.x == tri.center.x && block.center.y == tri.center.y &&
            block.center.z == tri.center.z && block.geometry == geometry && block.texture == texture &&
            block.plants == tri.plants) {
            if (memcmp(&block.tint, &tint, sizeof(tint)) != 0)
                Recolour(block, tint);
            QueueKept(index);
            return PORT_GRASS_KEPT_DRAWN;
        }
        if (block.drawn != frame)
            FreeBlock(index);
        else
            block.slot = -1;
        blockOfSlot[tri.slot] = 0;
    }
    int pageCount = (tri.plants + KEPT_PAGE_PLANTS - 1) / KEPT_PAGE_PLANTS;
    if (pageCount > KEPT_BLOCK_PAGES || tri.bendLimit * ModelHeight(geometry) > KEPT_WEIGHT_RANGE)
        return PORT_GRASS_KEPT_NONE;
    RwUInt8 pages[KEPT_BLOCK_PAGES];
    if (!TakePages(pageCount, pages))
        return PORT_GRASS_KEPT_NONE;
    // A free record: sets never outnumber pages
    index = 0;
    while (blocks[index].used)
        index++;
    if (!originSet) {
        const RwV3d &view = *PortRenderViewOrigin();
        poolOrigin.x = floorf(view.x);
        poolOrigin.y = floorf(view.y);
        poolOrigin.z = floorf(view.z);
        originSet = true;
    }
    KeptBlock &block = blocks[index];
    block.used = true;
    block.slot = tri.slot;
    block.seed = tri.seed;
    block.center = tri.center;
    block.geometry = geometry;
    block.mesh = mesh;
    block.texture = texture;
    block.tint = tint;
    block.vertexAlpha = KeptColours(buildColours, geometry, tint);
    block.drawn = frame;
    block.radius = 0.0f;
    block.plants = tri.plants;
    block.pageCount = pageCount;
    memcpy(block.pages, pages, (size_t)pageCount);
    blockOfSlot[tri.slot] = (RwUInt8)(index + 1);
    building = index;
    buildPlant = 0;
    buildReach = 0.0f;
    buildStart = PortCountersNow();
    return PORT_GRASS_KEPT_BUILD;
}

// One plant at its base point, world axes
// - bend weight: factor times model height
void KeptPlant(const RwV3d *position, float scaleXY, float scaleZ, float bend)
{
    KeptBlock &block = blocks[building];
    if (buildPlant >= block.plants)
        return;
    int page = block.pages[buildPlant / KEPT_PAGE_PLANTS];
    int slot = buildPlant % KEPT_PAGE_PLANTS;
    plantBase[page][slot] = *position;
    float cx = position->x - block.center.x, cy = position->y - block.center.y, cz = position->z - block.center.z;
    float reach = cx * cx + cy * cy + cz * cz;
    buildReach = reach > buildReach ? reach : buildReach;
    const float tx = position->x - poolOrigin.x, ty = position->y - poolOrigin.y, tz = position->z - poolOrigin.z;
    const float weightScale = bend * (127.0f / KEPT_WEIGHT_RANGE);
    const RwV3d *__restrict positions = block.geometry->morphTarget[0].verts;
    const RwTexCoords *__restrict texCoords = block.geometry->texCoords[0];
    PortWorldVertex *__restrict out = KeptVertices(page, slot);
    for (RwInt32 i = 0; i < block.geometry->numVertices; i++) {
        const float px = positions[i].x, py = positions[i].y, pz = positions[i].z;
        PortWorldVertex &v = out[i];
        v.position[0] = scaleXY * px + tx;
        v.position[1] = scaleXY * py + ty;
        v.position[2] = scaleZ * pz + tz;
        v.texCoord[0] = texCoords[i].u;
        v.texCoord[1] = texCoords[i].v;
        memcpy(&v.color, &buildColours[i], sizeof(buildColours[i]));
        memcpy(&v.night, &buildColours[i], sizeof(buildColours[i]));
        float weight = floorf(weightScale * pz + 0.5f);
        weight = weight > 127.0f ? 127.0f : weight < -127.0f ? -127.0f : weight;
        v.normal[0] = v.normal[1] = v.normal[2] = 0;
        v.normal[3] = (RwInt8)weight;
    }
    buildPlant++;
}

void KeptEnd()
{
    int index = building;
    building = -1;
    KeptBlock &block = blocks[index];
    // Every plant or none: an incomplete set is dropped
    if (buildPlant != block.plants) {
        FreeBlock(index);
        return;
    }
    block.radius = sqrtf(buildReach);
    // Page strips, joined as DrawGroup joins plants
    const RpMesh *mesh = block.mesh;
    for (int i = 0; i < block.pageCount; i++) {
        int page = block.pages[i];
        RwUInt16 *strip = pageIndices[page];
        RwUInt32 count = 0;
        int plants = block.plants - i * KEPT_PAGE_PLANTS;
        plants = plants < KEPT_PAGE_PLANTS ? plants : KEPT_PAGE_PLANTS;
        for (int slot = 0; slot < plants; slot++) {
            RwUInt16 first = (RwUInt16)(page * KEPT_PAGE_VERTICES + slot * KEPT_PLANT_VERTICES);
            if (count) {
                RwUInt32 join = JoinIndices(count);
                strip[count] = strip[count - 1];
                strip[count + 1] = (RwUInt16)(first + mesh->indices[0]);
                if (join == 3)
                    strip[count + 2] = (RwUInt16)(first + mesh->indices[0]);
                count += join;
            }
            for (RwUInt16 j = 0; j < mesh->numIndices; j++)
                strip[count + j] = (RwUInt16)(first + mesh->indices[j]);
            count += mesh->numIndices;
        }
        pageIndexCount[page] = (RwUInt16)count;
    }
    FlushBlock(block);
    buildTicks += PortCountersNow() - buildStart;
    keptBuilt += (unsigned)block.plants;
    QueueKept(index);
}

}  // namespace

void PortGrassSetMode(PortGrassMode grassMode)
{
    mode = grassMode;
    // task-6.78: grass vertices leave the ring
    // - pool refused: batched runs, 3.5 MiB ring
    if (mode == PORT_GRASS_KEPT && !KeptPoolAlloc())
        mode = PORT_GRASS_RUNS;
    if (mode == PORT_GRASS_KEPT)
        PortRenderSetTransientBytes(KEPT_TRANSIENT_BYTES);
}

void PortGrassSetReach(float fadeStart, float fadeEnd)
{
    reachStart = fadeStart;
    reachEnd = fadeEnd;
}

bool PortGrassReach(float *fadeStart, float *fadeLength)
{
    if (reachEnd <= 0.0f)
        return false;
    *fadeStart = reachStart;
    *fadeLength = reachEnd - reachStart;
    return true;
}

void PortGrassBegin()
{
    active = mode != PORT_GRASS_PER_PLANT && PortRenderWorldReady();
    plantCount = 0;
    groupCount = 0;
    span = NULL;
    spanVertices = 0;
    if (mode != PORT_GRASS_KEPT || !active)
        return;
    frame = PortRenderFrameSerial();
    // task-6.78: far from the origin: start again
    if (!originSet)
        return;
    const RwV3d &view = *PortRenderViewOrigin();
    float dx = view.x - poolOrigin.x, dy = view.y - poolOrigin.y, dz = view.z - poolOrigin.z;
    if (dx * dx + dy * dy + dz * dz <= KEPT_ORIGIN_RANGE * KEPT_ORIGIN_RANGE)
        return;
    for (int i = 0; i < KEPT_PAGES; i++)
        if (blocks[i].used && blocks[i].drawn == frame)
            return;
    for (int i = 0; i < KEPT_PAGES; i++)
        if (blocks[i].used)
            FreeBlock(i);
    originSet = false;
}

bool PortGrassAdd(RpAtomic *atomic)
{
    // task-6.78: queued kept sets first
    DrawKept();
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
    // task-6.78: queued kept sets
    DrawKept();
    active = false;
    PortCountersGrass(batched, alone, draws, transformTicks, timedTransforms, transforms);
    batched = alone = draws = transforms = timedTransforms = 0;
    transformTicks = 0;
    if (mode == PORT_GRASS_KEPT)
        PortCountersGrassKept(keptPlants, keptBuilt, keptNear, pool ? (unsigned)(KEPT_PAGES - freeCount) : 0,
                              buildTicks);
    keptPlants = keptBuilt = keptNear = 0;
    buildTicks = 0;
}

void PortGrassKeptView(const RwV3d *cameraPosition, float nearDistance, float windBending)
{
    camera = *cameraPosition;
    nearLimit = nearDistance;
    wind = windBending;
}

PortGrassKept PortGrassKeptBegin(const PortGrassTri &tri)
{
    return KeptBegin(tri);
}

void PortGrassKeptPlant(const RwV3d *position, float scaleXY, float scaleZ, float bend)
{
    if (building >= 0)
        KeptPlant(position, scaleXY, scaleZ, bend);
}

void PortGrassKeptEnd()
{
    if (building >= 0)
        KeptEnd();
}

void PortGrassForget(int firstSlot, int count)
{
    for (int slot = firstSlot; slot >= 0 && slot < firstSlot + count && slot < KEPT_SLOTS; slot++) {
        int index = blockOfSlot[slot] - 1;
        if (index < 0)
            continue;
        blockOfSlot[slot] = 0;
        // The last frame may still read it
        if (blocks[index].drawn == PortRenderFrameSerial())
            blocks[index].slot = -1;
        else
            FreeBlock(index);
    }
}
