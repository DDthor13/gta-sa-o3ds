// CPU skinning for the native renderer (task-6.3)
// - decision-11: four weights, checked bone indices
// - bones composed with the view origin on the CPU
// - vertices camera-relative in world space
// - frame blocks return through the GPU release queue
#include <3ds.h>
#include <citro3d.h>

#include <rwcore.h>
#include <rpworld.h>
#include <rphanim.h>
#include <rpskin.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "plugin/skin2/skin.h"
}

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "gpu_release_3ds.h"
#include "memory_3ds.h"
#include "pipeline_3ds.h"
#include "render_3ds.h"
#include "skin_3ds.h"

namespace {

// Bone indices are bytes
const int MAX_BONES = 256;
// Per-frame ring: blocks reused once the GPU is done
const size_t RING_BLOCK_BYTES = 256 * 1024;
const int MAX_RING_BLOCKS = 8;
// task-6.29: superseded 5 s report
// const u64 REPORT_INTERVAL_MS = 5000;
const u64 REPORT_INTERVAL_MS = 10000;
const RwRGBA OPAQUE_BLACK = {0, 0, 0, 255};

// Affine transform, a row per output axis
struct Affine {
    float m[3][4];
};

struct RingBlock {
    RwUInt8 *memory;
    size_t used;
    // Queued for release, owned by a frame
    bool inFlight;
};

// One frame's work, reported as averages and peaks
struct FrameStats {
    unsigned atomics;
    unsigned vertices;
    size_t ringBytes;
    // Bones and vertices; the cache flush apart
    u64 ticks;
    u64 flushTicks;
};

Affine bones[MAX_BONES];
// Bones are reused for the same pose and view
const RpHAnimHierarchy *bonesHierarchy;
const RwFrame *bonesFrame;
RwUInt32 bonesRenderFrame;
RwV3d bonesOrigin;
int bonesCount;

RingBlock ring[MAX_RING_BLOCKS];
RingBlock *ringCurrent;
size_t ringAllocated;
size_t overflowBytes;

// Last skinned atomic, drawn again this camera pass
const RpAtomic *lastAtomic;
RwUInt32 lastRenderFrame;
RwV3d lastOrigin;
const PortWorldVertex *lastVertices;

// Statistics
FrameStats frame;
RwUInt32 frameRenderFrame;
FrameStats intervalSum;
FrameStats intervalPeak;
unsigned intervalFrames;
unsigned maxBones;
unsigned maxSkinVertices;
unsigned long overflows;
unsigned long fallbacks;
unsigned long dropped;
u64 lastReport;

void FromRw(Affine &out, const RwMatrix &in)
{
    out.m[0][0] = in.right.x;
    out.m[0][1] = in.up.x;
    out.m[0][2] = in.at.x;
    out.m[0][3] = in.pos.x;
    out.m[1][0] = in.right.y;
    out.m[1][1] = in.up.y;
    out.m[1][2] = in.at.y;
    out.m[1][3] = in.pos.y;
    out.m[2][0] = in.right.z;
    out.m[2][1] = in.up.z;
    out.m[2][2] = in.at.z;
    out.m[2][3] = in.pos.z;
}

// out = second applied after first
void Then(Affine &out, const Affine &first, const Affine &second)
{
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            out.m[r][c] = second.m[r][0] * first.m[0][c] + second.m[r][1] * first.m[1][c] +
                          second.m[r][2] * first.m[2][c];
        }
        out.m[r][3] += second.m[r][3];
    }
}

// Bone n: skin space to camera-relative world
// - hierarchy flags select the matrix source
// - no hierarchy: every bone is the atomic
void PrepareBones(RpAtomic *atomic, RpSkin *skin, RpHAnimHierarchy *hierarchy, int count, const RwV3d &origin)
{
    const RwFrame *atomicFrame = RpAtomicGetFrame(atomic);
    if (hierarchy == bonesHierarchy && atomicFrame == bonesFrame && bonesRenderFrame == RWSRCGLOBAL(renderFrame) &&
        bonesCount == count && origin.x == bonesOrigin.x && origin.y == bonesOrigin.y && origin.z == bonesOrigin.z)
        return;
    Affine atomicLtm;
    FromRw(atomicLtm, *RwFrameGetLTM((RwFrame *)atomicFrame));
    const RwMatrix *skinToBone = RpSkinGetSkinToBoneMatrices(skin);
    for (int i = 0; i < count; i++) {
        Affine &out = bones[i];
        if (!hierarchy) {
            out = atomicLtm;
        } else {
            Affine toBone, bone;
            FromRw(toBone, skinToBone[i]);
            if (hierarchy->flags & rpHANIMHIERARCHYNOMATRICES) {
                FromRw(bone, *RwFrameGetLTM(hierarchy->pNodeInfo[i].pFrame));
                Then(out, toBone, bone);
            } else if (hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) {
                Affine local;
                FromRw(bone, hierarchy->pMatrixArray[i]);
                Then(local, toBone, bone);
                Then(out, local, atomicLtm);
            } else {
                FromRw(bone, hierarchy->pMatrixArray[i]);
                Then(out, toBone, bone);
            }
        }
        out.m[0][3] -= origin.x;
        out.m[1][3] -= origin.y;
        out.m[2][3] -= origin.z;
    }
    bonesHierarchy = hierarchy;
    bonesFrame = atomicFrame;
    bonesRenderFrame = RWSRCGLOBAL(renderFrame);
    bonesOrigin = origin;
    bonesCount = count;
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

// A frame block came back from the GPU
void ReturnBlock(void *storage, size_t)
{
    for (int i = 0; i < MAX_RING_BLOCKS; i++) {
        if (ring[i].memory == storage) {
            ring[i].inFlight = false;
            ring[i].used = 0;
            if (ringCurrent == &ring[i])
                ringCurrent = NULL;
        }
    }
}

void FreeOverflow(void *storage, size_t bytes)
{
    linearFree(storage);
    overflowBytes -= bytes;
}

// Ring memory for one atomic's vertices
// - a free block joins the frame and is queued
// - else a one-off block, freed after the frame
// - NULL when linear memory or the queue fail
void *RingAlloc(size_t bytes)
{
    size_t aligned = (bytes + 15) & ~(size_t)15;
    if (ringCurrent && aligned <= RING_BLOCK_BYTES - ringCurrent->used) {
        void *memory = ringCurrent->memory + ringCurrent->used;
        ringCurrent->used += aligned;
        frame.ringBytes += aligned;
        return memory;
    }
    if (aligned <= RING_BLOCK_BYTES) {
        for (int i = 0; i < MAX_RING_BLOCKS; i++) {
            RingBlock &block = ring[i];
            if (block.inFlight)
                continue;
            if (!block.memory) {
                block.memory = (RwUInt8 *)linearAlloc(RING_BLOCK_BYTES);
                if (!block.memory)
                    break;
                ringAllocated += RING_BLOCK_BYTES;
            }
            if (!PortGpuReleaseDefer(ReturnBlock, block.memory, 0))
                break;
            block.inFlight = true;
            block.used = aligned;
            ringCurrent = &block;
            frame.ringBytes += aligned;
            return block.memory;
        }
    }
    void *memory = linearAlloc(aligned);
    if (!memory)
        return NULL;
    if (!PortGpuReleaseDefer(FreeOverflow, memory, aligned)) {
        linearFree(memory);
        return NULL;
    }
    overflowBytes += aligned;
    overflows++;
    frame.ringBytes += aligned;
    return memory;
}

void CloseFrame()
{
    if (!frame.atomics)
        return;
    intervalFrames++;
    intervalSum.atomics += frame.atomics;
    intervalSum.vertices += frame.vertices;
    intervalSum.ringBytes += frame.ringBytes;
    intervalSum.ticks += frame.ticks;
    intervalSum.flushTicks += frame.flushTicks;
    if (frame.atomics > intervalPeak.atomics)
        intervalPeak.atomics = frame.atomics;
    if (frame.vertices > intervalPeak.vertices)
        intervalPeak.vertices = frame.vertices;
    if (frame.ringBytes > intervalPeak.ringBytes)
        intervalPeak.ringBytes = frame.ringBytes;
    if (frame.ticks > intervalPeak.ticks)
        intervalPeak.ticks = frame.ticks;
    if (frame.flushTicks > intervalPeak.flushTicks)
        intervalPeak.flushTicks = frame.flushTicks;
    memset(&frame, 0, sizeof(frame));
}

unsigned long TicksToUs(u64 ticks)
{
    return (unsigned long)(ticks / (SYSCLOCK_ARM11 / 1000000));
}

// Per camera pass: averages and peaks every 10 s
void Report()
{
    if (frameRenderFrame != RWSRCGLOBAL(renderFrame)) {
        CloseFrame();
        frameRenderFrame = RWSRCGLOBAL(renderFrame);
    }
    u64 now = osGetTime();
    if (!lastReport)
        lastReport = now;
    if (now - lastReport < REPORT_INTERVAL_MS || !intervalFrames)
        return;
    lastReport = now;
    char detail[240];
    unsigned n = intervalFrames;
    snprintf(detail, sizeof(detail),
             "frames=%u atomics=%u/%u vertices=%u/%u cpuUs=%lu/%lu flushUs=%lu/%lu ring=%lu/%lu of %lu bones=%u "
             "skinVertices=%u overflow=%lu fallback=%lu dropped=%lu",
             n, intervalSum.atomics / n, intervalPeak.atomics, intervalSum.vertices / n, intervalPeak.vertices,
             TicksToUs(intervalSum.ticks / n), TicksToUs(intervalPeak.ticks), TicksToUs(intervalSum.flushTicks / n),
             TicksToUs(intervalPeak.flushTicks),
             (unsigned long)(intervalSum.ringBytes / n), (unsigned long)intervalPeak.ringBytes,
             (unsigned long)ringAllocated, maxBones, maxSkinVertices, overflows, fallbacks, dropped);
    // task-6.29: periodic, batched
    PortDiagReport("skin", detail);
    memset(&intervalSum, 0, sizeof(intervalSum));
    memset(&intervalPeak, 0, sizeof(intervalPeak));
    intervalFrames = 0;
}

void SkinVertices(PortWorldVertex *out, RpGeometry *geometry, RpSkin *skin, bool blend)
{
    RwInt32 count = geometry->numVertices;
    const RwV3d *positions = geometry->morphTarget[0].verts;
    const RwV3d *normals = (geometry->flags & rpGEOMETRYNORMALS) ? geometry->morphTarget[0].normals : NULL;
    const RwTexCoords *texCoords = geometry->numTexCoordSets > 0 ? geometry->texCoords[0] : NULL;
    const RwRGBA *colors = (geometry->flags & rpGEOMETRYPRELIT) ? geometry->preLitLum : NULL;
    const RwMatrixWeights *weights = skin->vertexMaps.matrixWeights;
    const RwUInt32 *indices = skin->vertexMaps.matrixIndices;
    for (RwInt32 i = 0; i < count; i++) {
        const Affine *m = &bones[0];
        Affine mixed;
        if (blend) {
            const RwMatrixWeights &w = weights[i];
            RwUInt32 index = indices[i];
            m = &bones[index & 0xff];
            // Weights below one mix up to four bones
            if (w.w0 < 1.0f) {
                const float *a = &m->m[0][0];
                float *o = &mixed.m[0][0];
                for (int k = 0; k < 12; k++)
                    o[k] = a[k] * w.w0;
                const float rest[3] = {w.w1, w.w2, w.w3};
                for (int j = 0; j < 3; j++) {
                    if (rest[j] <= 0.0f)
                        continue;
                    const float *b = &bones[(index >> (8 * (j + 1))) & 0xff].m[0][0];
                    for (int k = 0; k < 12; k++)
                        o[k] += b[k] * rest[j];
                }
                m = &mixed;
            }
        }
        const RwV3d &p = positions[i];
        PortWorldVertex &v = out[i];
        v.position[0] = m->m[0][0] * p.x + m->m[0][1] * p.y + m->m[0][2] * p.z + m->m[0][3];
        v.position[1] = m->m[1][0] * p.x + m->m[1][1] * p.y + m->m[1][2] * p.z + m->m[1][3];
        v.position[2] = m->m[2][0] * p.x + m->m[2][1] * p.y + m->m[2][2] * p.z + m->m[2][3];
        v.texCoord[0] = texCoords ? texCoords[i].u : 0.0f;
        v.texCoord[1] = texCoords ? texCoords[i].v : 0.0f;
        v.color = colors ? colors[i] : OPAQUE_BLACK;
        v.night = v.color;
        if (normals) {
            const RwV3d &n = normals[i];
            // The shader renormalizes
            v.normal[0] = PackNormal(m->m[0][0] * n.x + m->m[0][1] * n.y + m->m[0][2] * n.z);
            v.normal[1] = PackNormal(m->m[1][0] * n.x + m->m[1][1] * n.y + m->m[1][2] * n.z);
            v.normal[2] = PackNormal(m->m[2][0] * n.x + m->m[2][1] * n.y + m->m[2][2] * n.z);
        } else {
            v.normal[0] = v.normal[1] = v.normal[2] = 0;
        }
        v.normal[3] = 0;
    }
}

}  // namespace

const PortWorldVertex *PortSkinAtomic(RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
{
    const RwV3d &origin = *PortRenderViewOrigin();
    // Drawn twice in one pass: same vertices
    if (atomic == lastAtomic && lastRenderFrame == RWSRCGLOBAL(renderFrame) && origin.x == lastOrigin.x &&
        origin.y == lastOrigin.y && origin.z == lastOrigin.z && lastVertices)
        return lastVertices;
    Report();
    u64 start = svcGetSystemTick();
    RpHAnimHierarchy *hierarchy = RpSkinAtomicGetHAnimHierarchy(atomic);
    // Bones the vertices index, from _rpSkinInitialize
    int needed = (int)skin->platformData.numShaderBones;
    // Matrices that exist on both sides
    int count = hierarchy ? hierarchy->numNodes : 1;
    if (hierarchy && count > (int)RpSkinGetNumBones(skin))
        count = (int)RpSkinGetNumBones(skin);
    if (count > MAX_BONES)
        count = MAX_BONES;
    bool blend = hierarchy != NULL;
    // Out-of-range indices: the bind pose instead
    if (blend && needed > count) {
        if (!fallbacks++)
            PortDiagFailure("skin bone range", NULL, 0);
        blend = false;
        hierarchy = NULL;
        count = 1;
    }
    size_t bytes = (size_t)geometry->numVertices * sizeof(PortWorldVertex);
    PortWorldVertex *vertices = (PortWorldVertex *)RingAlloc(bytes);
    if (!vertices) {
        // task-6.62: the pool yields before the next frame
        PortMemoryLinearShortfall(bytes);
        if (!dropped++)
            PortDiagFailure("skin ring", NULL, 0);
        return NULL;
    }
    PrepareBones(atomic, skin, hierarchy, count, origin);
    SkinVertices(vertices, geometry, skin, blend);
    u64 skinned = svcGetSystemTick();
    PortCountersAdd(PORT_COST_SKIN, start);
    // Before the frame's draws read it
    // task-8.5: superseded untimed flush
    // GSPGPU_FlushDataCache(vertices, bytes);
    PortGpuFlush(vertices, bytes);

    lastAtomic = atomic;
    lastRenderFrame = RWSRCGLOBAL(renderFrame);
    lastOrigin = origin;
    lastVertices = vertices;
    frame.atomics++;
    frame.vertices += (unsigned)geometry->numVertices;
    PortCountersSkin((unsigned)geometry->numVertices);
    frame.ticks += skinned - start;
    frame.flushTicks += svcGetSystemTick() - skinned;
    if ((unsigned)needed > maxBones)
        maxBones = (unsigned)needed;
    if ((unsigned)geometry->numVertices > maxSkinVertices)
        maxSkinVertices = (unsigned)geometry->numVertices;
    return vertices;
}

extern "C" {

// skin2's platform hooks (skind3d9.c on PC)
// - numShaderBones: matrices the vertices index
// - no vertex shader path
RpGeometry *_rpSkinInitialize(RpGeometry *geometry)
{
    RpSkin *skin = *RPSKINGEOMETRYGETDATA(geometry);
    if (!skin)
        return geometry;
    const RwMatrixWeights *weights = skin->vertexMaps.matrixWeights;
    const RwUInt32 *indices = skin->vertexMaps.matrixIndices;
    RwUInt32 needed = 0;
    for (RwInt32 i = 0; weights && indices && i < geometry->numVertices; i++) {
        const float w[4] = {1.0f, weights[i].w1, weights[i].w2, weights[i].w3};
        for (int k = 0; k < 4; k++) {
            RwUInt32 index = (indices[i] >> (8 * k)) & 0xff;
            if (w[k] > 0.0f && index + 1 > needed)
                needed = index + 1;
        }
    }
    skin->platformData.numShaderBones = needed;
    skin->platformData.useVertexShader = FALSE;
    // PC sorts it; the game reads it
    if (skin->boneData.usedBoneList) {
        RwUInt8 *list = skin->boneData.usedBoneList;
        for (RwUInt32 i = 1; i < skin->boneData.numUsedBones; i++)
            for (RwUInt32 j = i; j > 0 && list[j - 1] > list[j]; j--) {
                RwUInt8 swap = list[j];
                list[j] = list[j - 1];
                list[j - 1] = swap;
            }
    }
    return geometry;
}

RpGeometry *_rpSkinDeinitialize(RpGeometry *geometry)
{
    return geometry;
}

// The skin pipeline runs the native atomic node
RxPipeline *_rpSkinD3D9CreatePlainPipe(void)
{
    _rpSkinGlobals.platform.hardwareTL = FALSE;
    _rpSkinGlobals.platform.hardwareVS = FALSE;
    _rpSkinGlobals.platform.maxNumBones = MAX_BONES;
    _rpSkinGlobals.platform.maxNumConstants = 0;
    RxPipeline *pipe = PortPipeCreateAtomicPipe(rwID_SKINPLUGIN, PORT_ATOMIC_RENDER_DEFAULT);
    if (pipe)
        pipe->pluginData = rpSKIND3D9PIPELINEGENERIC;
    return pipe;
}

RwBool _rpSkinPipelinesDestroy(void)
{
    for (int i = 0; i < rpSKIND3D9PIPELINEMAX - 1; i++) {
        if (_rpSkinGlobals.platform.pipelines[i]) {
            RxPipelineDestroy(_rpSkinGlobals.platform.pipelines[i]);
            _rpSkinGlobals.platform.pipelines[i] = NULL;
        }
    }
    return TRUE;
}

}  // extern "C"
