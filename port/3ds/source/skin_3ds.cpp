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

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "plugin/skin2/skin.h"
}

#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "gpu_release_3ds.h"
#include "memory_3ds.h"
#include "pipeline_3ds.h"
#include "render_3ds.h"
#include "skin_3ds.h"
#include "skin_jobs_3ds.h"
#include "skin_queue_3ds.h"
#include "threads_3ds.h"
#include "vfx_settings_3ds.h"

bool PortTestSkinInlineRequested();
bool PortTestSkinVerifyRequested();
bool PortTestSkinJoinDrawRequested();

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

// task-6.43: one job's source arrays
// - pointers taken on the main thread
// - the worker reads only these and its bones
struct SkinSource {
    RwInt32 count;
    const RwV3d *positions;
    const RwV3d *normals;
    const RwTexCoords *texCoords;
    const RwRGBA *colors;
    const RwMatrixWeights *weights;
    const RwUInt32 *indices;
};

// Bones to compose, and whether to blend
struct SkinPlan {
    RpHAnimHierarchy *hierarchy;
    int needed;
    int count;
    bool blend;
};

struct SkinJob {
    // Main thread only: lookup and statistics
    const RpAtomic *atomic;
    RwV3d origin;
    bool joined;
    int needed;
    // Worker inputs: a bone copy, source arrays
    SkinSource source;
    const Affine *bones;
    bool blend;
    PortWorldVertex *out;
    size_t bytes;
    // task-6.55: skin-verify's inline result, until compared
    const PortWorldVertex *reference;
};

// Per-frame job counts and main-thread times
struct JobStats {
    unsigned frames;
    unsigned jobs;
    unsigned inlined;
    unsigned unused;
    unsigned missed;
    u64 waitTicks;
    u64 kickTicks;
    u64 workerTicks;
    u64 flushTicks;
    // task-6.54: vertices the worker skinned
    unsigned workerVertices;
};

enum WorkerState { WORKER_UNTRIED, WORKER_RUNNING, WORKER_OFF };

// Bone copies for one frame's jobs
const int JOB_BONES = 1024;
// Below mixer, stream and reader
const int WORKER_PRIORITY = 0x30;
// task-6.43: superseded, no screen row on the pages
// const u64 JOB_SCREEN_TICKS = SYSCLOCK_ARM11;

PortSkinQueue queue;
// task-8.65: far replay shares this worker
enum FarJobState { FAR_JOB_FREE, FAR_JOB_QUEUED, FAR_JOB_RUNNING, FAR_JOB_DONE };
volatile int farJobState;
PortSkinFarJobEntry farJobEntry;
void *farJobArgument;
LightEvent farJobDone;
SkinJob jobs[PORT_SKIN_QUEUE_JOBS];
Affine jobBones[JOB_BONES];
int jobBonesUsed;
int workerState;
PortWorkerStackWatermark workerWatermark;
bool batchOpen;
// task-6.55: skin-join-draw, wait at each draw
bool joinAtDraw;
u64 kickStart;
// Worker to main, drained each frame
volatile unsigned workerTicksPending;
volatile unsigned workerFlushPending;
volatile unsigned workerVerticesPending;
// task-6.43: superseded, no screen row on the pages
// JobStats jobScreen;
JobStats jobLog;
// u64 jobScreenStart;
// skin-verify: each job against inline skinning
bool verify;
// task-6.55: superseded single buffer
// PortWorldVertex *verifyBuffer;
// size_t verifyBytes;
// A buffer per slot: compared at submission
PortWorldVertex *verifyBuffer[PORT_SKIN_QUEUE_JOBS];
size_t verifyBytes[PORT_SKIN_QUEUE_JOBS];
unsigned long verified;
unsigned long mismatches;
// task-6.54: against the reference loop
unsigned normalMax;
unsigned long normalsOff;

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
// task-6.62: job outputs refused ring memory
unsigned long jobRefused;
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
// - task-6.43: into any table, uncached
void ComposeBones(Affine *table, RpAtomic *atomic, RpSkin *skin, RpHAnimHierarchy *hierarchy, int count,
                  const RwV3d &origin)
{
    Affine atomicLtm;
    FromRw(atomicLtm, *RwFrameGetLTM(RpAtomicGetFrame(atomic)));
    const RwMatrix *skinToBone = RpSkinGetSkinToBoneMatrices(skin);
    for (int i = 0; i < count; i++) {
        Affine &out = table[i];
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
}

// The shared table, reused for the same pose and view
void PrepareBones(RpAtomic *atomic, RpSkin *skin, RpHAnimHierarchy *hierarchy, int count, const RwV3d &origin)
{
    const RwFrame *atomicFrame = RpAtomicGetFrame(atomic);
    if (hierarchy == bonesHierarchy && atomicFrame == bonesFrame && bonesRenderFrame == RWSRCGLOBAL(renderFrame) &&
        bonesCount == count && origin.x == bonesOrigin.x && origin.y == bonesOrigin.y && origin.z == bonesOrigin.z)
        return;
    ComposeBones(bones, atomic, skin, hierarchy, count, origin);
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

void ReportJobs();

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
             "skinVertices=%u overflow=%lu fallback=%lu dropped=%lu jobRefused=%lu",
             n, intervalSum.atomics / n, intervalPeak.atomics, intervalSum.vertices / n, intervalPeak.vertices,
             TicksToUs(intervalSum.ticks / n), TicksToUs(intervalPeak.ticks), TicksToUs(intervalSum.flushTicks / n),
             TicksToUs(intervalPeak.flushTicks),
             (unsigned long)(intervalSum.ringBytes / n), (unsigned long)intervalPeak.ringBytes,
             (unsigned long)ringAllocated, maxBones, maxSkinVertices, overflows, fallbacks, dropped, jobRefused);
    // task-6.29: periodic, batched
    PortDiagReport("skin", detail);
    // task-6.43: the jobs block, same period
    ReportJobs();
    memset(&intervalSum, 0, sizeof(intervalSum));
    memset(&intervalPeak, 0, sizeof(intervalPeak));
    intervalFrames = 0;
}

// task-6.43: the arrays one job reads
void SourceOf(SkinSource &source, RpGeometry *geometry, RpSkin *skin)
{
    source.count = geometry->numVertices;
    source.positions = geometry->morphTarget[0].verts;
    source.normals = (geometry->flags & rpGEOMETRYNORMALS) ? geometry->morphTarget[0].normals : NULL;
    source.texCoords = geometry->numTexCoordSets > 0 ? geometry->texCoords[0] : NULL;
    source.colors = (geometry->flags & rpGEOMETRYPRELIT) ? geometry->preLitLum : NULL;
    source.weights = skin->vertexMaps.matrixWeights;
    source.indices = skin->vertexMaps.matrixIndices;
}

// task-6.43: superseded geometry and shared bones
// void SkinVertices(PortWorldVertex *out, RpGeometry *geometry, RpSkin *skin, bool blend)
// - any thread: reads only source and table
// - task-6.54: the loop before, skin-verify's reference
void ReferenceVertices(PortWorldVertex *out, const SkinSource &source, const Affine *table, bool blend)
{
    RwInt32 count = source.count;
    const RwV3d *positions = source.positions;
    const RwV3d *normals = source.normals;
    const RwTexCoords *texCoords = source.texCoords;
    const RwRGBA *colors = source.colors;
    const RwMatrixWeights *weights = source.weights;
    const RwUInt32 *indices = source.indices;
    for (RwInt32 i = 0; i < count; i++) {
        const Affine *m = &table[0];
        Affine mixed;
        if (blend) {
            const RwMatrixWeights &w = weights[i];
            RwUInt32 index = indices[i];
            m = &table[index & 0xff];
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
                    const float *b = &table[(index >> (8 * (j + 1))) & 0xff].m[0][0];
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

// task-6.54: twelve matrix terms, held in registers
struct Terms {
    float t0, t1, t2, t3, t4, t5, t6, t7, t8, t9, t10, t11;
};

inline void LoadTerms(Terms &o, const Affine &a)
{
    const float *m = &a.m[0][0];
    o.t0 = m[0];
    o.t1 = m[1];
    o.t2 = m[2];
    o.t3 = m[3];
    o.t4 = m[4];
    o.t5 = m[5];
    o.t6 = m[6];
    o.t7 = m[7];
    o.t8 = m[8];
    o.t9 = m[9];
    o.t10 = m[10];
    o.t11 = m[11];
}

inline void ScaleTerms(Terms &o, const Affine &a, float w)
{
    const float *m = &a.m[0][0];
    o.t0 = m[0] * w;
    o.t1 = m[1] * w;
    o.t2 = m[2] * w;
    o.t3 = m[3] * w;
    o.t4 = m[4] * w;
    o.t5 = m[5] * w;
    o.t6 = m[6] * w;
    o.t7 = m[7] * w;
    o.t8 = m[8] * w;
    o.t9 = m[9] * w;
    o.t10 = m[10] * w;
    o.t11 = m[11] * w;
}

inline void AddTerms(Terms &o, const Affine &b, float w)
{
    const float *m = &b.m[0][0];
    o.t0 += m[0] * w;
    o.t1 += m[1] * w;
    o.t2 += m[2] * w;
    o.t3 += m[3] * w;
    o.t4 += m[4] * w;
    o.t5 += m[5] * w;
    o.t6 += m[6] * w;
    o.t7 += m[7] * w;
    o.t8 += m[8] * w;
    o.t9 += m[9] * w;
    o.t10 += m[10] * w;
    o.t11 += m[11] * w;
}

// Normal times 127: nearest even, one clamp
// - adding 1.5 * 2^23 rounds to an integer
// - no compare, so no status register read
inline RwUInt32 PackNormalBits(float value)
{
    float biased = value * 127.0f + 12582912.0f;
    RwInt32 bits;
    memcpy(&bits, &biased, sizeof(bits));
    RwInt32 packed = bits - 0x4B400000;
    if (packed > 127)
        packed = 127;
    if (packed < -127)
        packed = -127;
    return (RwUInt32)packed & 0xff;
}

const RwTexCoords NO_TEXCOORD = {0.0f, 0.0f};
// Bits of 1.0f
const RwInt32 ONE_BITS = 0x3F800000;
const RwV3d NO_NORMAL = {0.0f, 0.0f, 0.0f};

// task-6.54: the skinning loop, any thread
// - absent arrays: one default element, step 0
// - same sums in the same order as before
// - output written once, after the loads
template <bool Blend>
void SkinLoop(PortWorldVertex *__restrict__ out, const SkinSource &source, const Affine *table)
{
    RwInt32 count = source.count;
    const RwV3d *positions = source.positions;
    const RwV3d *normals = source.normals ? source.normals : &NO_NORMAL;
    int normalStep = source.normals ? 1 : 0;
    const RwTexCoords *texCoords = source.texCoords ? source.texCoords : &NO_TEXCOORD;
    int texStep = source.texCoords ? 1 : 0;
    const RwRGBA *colors = source.colors ? source.colors : &OPAQUE_BLACK;
    int colorStep = source.colors ? 1 : 0;
    const RwMatrixWeights *weights = source.weights;
    const RwUInt32 *indices = source.indices;
    for (RwInt32 i = 0; i < count; i++) {
        Terms m;
        if (Blend) {
            const RwMatrixWeights &w = weights[i];
            RwUInt32 index = indices[i];
            const Affine &a = table[index & 0xff];
            // Signed bits order floats: no status read
            RwInt32 bits[4];
            memcpy(bits, &w, sizeof(bits));
            // Weights below one mix up to four bones
            if (bits[0] < ONE_BITS) {
                ScaleTerms(m, a, w.w0);
                // Positive weights only, as before
                if (bits[1] > 0)
                    AddTerms(m, table[(index >> 8) & 0xff], w.w1);
                if (bits[2] > 0)
                    AddTerms(m, table[(index >> 16) & 0xff], w.w2);
                if (bits[3] > 0)
                    AddTerms(m, table[index >> 24], w.w3);
            } else {
                LoadTerms(m, a);
            }
        } else {
            LoadTerms(m, table[0]);
        }
        float px = positions[i].x;
        float py = positions[i].y;
        float pz = positions[i].z;
        float nx = normals->x;
        float ny = normals->y;
        float nz = normals->z;
        RwTexCoords uv = *texCoords;
        RwRGBA color = *colors;
        normals += normalStep;
        texCoords += texStep;
        colors += colorStep;
        PortWorldVertex &v = out[i];
        v.position[0] = m.t0 * px + m.t1 * py + m.t2 * pz + m.t3;
        v.position[1] = m.t4 * px + m.t5 * py + m.t6 * pz + m.t7;
        v.position[2] = m.t8 * px + m.t9 * py + m.t10 * pz + m.t11;
        v.texCoord[0] = uv.u;
        v.texCoord[1] = uv.v;
        v.color = color;
        v.night = color;
        // The shader renormalizes; bytes x, y, z, 0
        RwUInt32 packed = PackNormalBits(m.t0 * nx + m.t1 * ny + m.t2 * nz) |
                          PackNormalBits(m.t4 * nx + m.t5 * ny + m.t6 * nz) << 8 |
                          PackNormalBits(m.t8 * nx + m.t9 * ny + m.t10 * nz) << 16;
        memcpy(v.normal, &packed, sizeof(packed));
    }
}

void SkinVertices(PortWorldVertex *out, const SkinSource &source, const Affine *table, bool blend)
{
    if (blend)
        SkinLoop<true>(out, source, table);
    else
        SkinLoop<false>(out, source, table);
}

// task-6.43: from PortSkinAtomic, shared with jobs
void PlanBones(SkinPlan &plan, RpAtomic *atomic, RpSkin *skin)
{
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
    plan.hierarchy = hierarchy;
    plan.needed = needed;
    plan.count = count;
    plan.blend = blend;
}

// task-6.43: the core 2 worker
// - takes jobs in slot order, the frame's draw order
// - reads only the job's bone copy and arrays
// - flushes its output before marking it done
void Worker(void *)
{
    for (;;) {
        // task-8.65: one far job before skinning
        if (__sync_bool_compare_and_swap(&farJobState, FAR_JOB_QUEUED, FAR_JOB_RUNNING)) {
            farJobEntry(farJobArgument);
            __sync_synchronize();
            farJobState = FAR_JOB_DONE;
            LightEvent_Signal(&farJobDone);
            continue;
        }
        int index = PortSkinQueueTake(&queue);
        if (index < 0) {
            PortSkinQueueSleep(&queue);
            continue;
        }
        const SkinJob &job = jobs[index];
        u64 start = svcGetSystemTick();
        SkinVertices(job.out, job.source, job.bones, job.blend);
        u64 skinned = svcGetSystemTick();
        GSPGPU_FlushDataCache(job.out, job.bytes);
        u64 flushed = svcGetSystemTick();
        __sync_fetch_and_add(&workerTicksPending, (unsigned)(flushed - start));
        __sync_fetch_and_add(&workerFlushPending, (unsigned)(flushed - skinned));
        __sync_fetch_and_add(&workerVerticesPending, (unsigned)job.source.count);
        PortSkinQueueDone(&queue, index);
        PortThreadsBusy(PORT_THREAD_SKIN, start);
    }
}

// Starts the worker once; false: inline skinning
bool StartWorker()
{
    if (workerState != WORKER_UNTRIED)
        return workerState == WORKER_RUNNING;
    workerState = WORKER_OFF;
    const char *off = NULL;
    if (PortTestSkinInlineRequested())
        off = "skin-inline switch";
    else if (!PortMemoryWorkerStackAlloc(GTASA_3DS_SKIN_STACK_SIZE))
        off = "stack budget";
    if (!off) {
        PortSkinQueueInit(&queue);
        LightEvent_Init(&farJobDone, RESET_ONESHOT);
        farJobState = FAR_JOB_FREE;
        PortMemoryWorkerStackPrepare(&workerWatermark, GTASA_3DS_SKIN_STACK_SIZE);
        if (!PortThreadCreateCore2Only(PORT_THREAD_SKIN, Worker, NULL, GTASA_3DS_SKIN_STACK_SIZE, WORKER_PRIORITY,
                                       false, &workerWatermark)) {
            PortMemoryWorkerStackCancel(&workerWatermark);
            PortMemoryWorkerStackFree(GTASA_3DS_SKIN_STACK_SIZE);
            off = "core 2 unavailable";
        }
    }
    char text[48];
    if (off) {
        snprintf(text, sizeof(text), "skin jobs: inline, %s", off);
        PortDiagEvent("skin jobs", text + 11);
        // task-6.43: superseded, the setup page shows threads
        // PortDiagScreenSkinJobs(text);
        return false;
    }
    verify = PortTestSkinVerifyRequested();
    joinAtDraw = PortTestSkinJoinDrawRequested();
    workerState = WORKER_RUNNING;
    // task-6.55: superseded, join point not logged
    // PortDiagEvent("skin jobs", verify ? "core 2, checked against inline" : "core 2");
    snprintf(text, sizeof(text), "core 2, joined %s%s", joinAtDraw ? "per draw" : "at submission",
             verify ? ", checked" : "");
    PortDiagEvent("skin jobs", text);
    // task-6.43: superseded, the setup page shows threads
    // PortDiagScreenSkinJobs("skin jobs: core 2");
    return true;
}

// This frame's job for the atomic and view
SkinJob *FindJob(const RpAtomic *atomic, const RwV3d &origin)
{
    if (!batchOpen)
        return NULL;
    for (int i = 0; i < queue.used; i++) {
        SkinJob &job = jobs[i];
        if (job.atomic == atomic && job.origin.x == origin.x && job.origin.y == origin.y &&
            job.origin.z == origin.z)
            return &job;
    }
    return NULL;
}

// One skinned atomic of a drawn clump
// - bones copied now; later writes cannot race
// - no slot, bone room or ring: skinned inline
RpAtomic *QueueAtomic(RpAtomic *atomic, void *)
{
    if (!(RpAtomicGetFlags(atomic) & rpATOMICRENDER))
        return atomic;
    RpGeometry *geometry = RpAtomicGetGeometry(atomic);
    RpSkin *skin = geometry ? RpSkinGeometryGetSkin(geometry) : NULL;
    // The atomic node's own early exits
    if (!skin || geometry->numVertices <= 0 || !geometry->mesh || !geometry->mesh->numMeshes ||
        (geometry->flags & rpGEOMETRYNATIVE))
        return atomic;
    // task-64: GPU-skinned atomics bypass Core 2 CPU skinning
    if (PortSkinGpuEligible(atomic, geometry, skin))
        return atomic;
    const RwV3d &origin = *PortRenderViewOrigin();
    if (PortSkinQueueFull(&queue) || FindJob(atomic, origin))
        return atomic;
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    if (jobBonesUsed + plan.count > JOB_BONES)
        return atomic;
    size_t bytes = (size_t)geometry->numVertices * sizeof(PortWorldVertex);
    PortWorldVertex *out = (PortWorldVertex *)RingAlloc(bytes);
    // task-6.62: counted; the inline path tries again
    if (!out) {
        jobRefused++;
        return atomic;
    }
    int index = PortSkinQueueReserve(&queue);
    if (index < 0)
        return atomic;
    SkinJob &job = jobs[index];
    job.atomic = atomic;
    job.origin = origin;
    job.joined = false;
    job.needed = plan.needed;
    SourceOf(job.source, geometry, skin);
    Affine *copy = &jobBones[jobBonesUsed];
    jobBonesUsed += plan.count;
    ComposeBones(copy, atomic, skin, plan.hierarchy, plan.count, origin);
    job.bones = copy;
    job.blend = plan.blend;
    job.out = out;
    job.bytes = bytes;
    job.reference = NULL;
    PortSkinQueuePublish(&queue, index);
    // task-6.43: superseded, no screen row
    // jobScreen.jobs++;
    jobLog.jobs++;
    return atomic;
}

// task-6.55: superseded, compared at once
// // skin-verify: inline skinning from live data
// // - equal bytes: same picture, bones unchanged
// void Verify(const SkinJob &job, RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
// {
//     if (job.bytes > verifyBytes) {
//         free(verifyBuffer);
//         verifyBuffer = (PortWorldVertex *)malloc(job.bytes);
//         verifyBytes = verifyBuffer ? job.bytes : 0;
//         if (!verifyBuffer)
//             return;
//     }
//     SkinPlan plan;
//     PlanBones(plan, atomic, skin);
//     PrepareBones(atomic, skin, plan.hierarchy, plan.count, *PortRenderViewOrigin());
//     SkinSource source;
//     SourceOf(source, geometry, skin);
//     SkinVertices(verifyBuffer, source, bones, plan.blend);
//     verified++;
//     if (memcmp(verifyBuffer, job.out, job.bytes) != 0 && !mismatches++)
//         PortDiagFailure("skin job mismatch", NULL, 0);
// }

// skin-verify: inline skinning from live data
// - at the job's first draw, into its slot's buffer
void Reference(SkinJob &job, RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
{
    int index = (int)(&job - jobs);
    if (job.bytes > verifyBytes[index]) {
        free(verifyBuffer[index]);
        verifyBuffer[index] = (PortWorldVertex *)malloc(job.bytes);
        verifyBytes[index] = verifyBuffer[index] ? job.bytes : 0;
        if (!verifyBuffer[index])
            return;
    }
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    PrepareBones(atomic, skin, plan.hierarchy, plan.count, *PortRenderViewOrigin());
    SkinSource source;
    SourceOf(source, geometry, skin);
    // task-6.54: superseded, the same loop
    // SkinVertices(verifyBuffer[index], source, bones, plan.blend);
    ReferenceVertices(verifyBuffer[index], source, bones, plan.blend);
    job.reference = verifyBuffer[index];
}

// task-6.54: normals within one unit, the rest equal
// - records the largest normal difference
bool Matches(const PortWorldVertex *reference, const PortWorldVertex *out, RwInt32 count)
{
    bool same = true;
    for (RwInt32 i = 0; i < count; i++) {
        // task-6.126: superseded, normal follows position
        // if (memcmp(&reference[i], &out[i], offsetof(PortWorldVertex, normal)) != 0)
        //     same = false;
        if (memcmp(reference[i].position, out[i].position, sizeof(reference[i].position)) != 0 ||
            memcmp(reference[i].texCoord, out[i].texCoord, sizeof(reference[i].texCoord)) != 0 ||
            memcmp(&reference[i].color, &out[i].color, sizeof(reference[i].color)) != 0 ||
            memcmp(&reference[i].night, &out[i].night, sizeof(reference[i].night)) != 0)
            same = false;
        bool off = false;
        for (int k = 0; k < 4; k++) {
            int difference = abs(reference[i].normal[k] - out[i].normal[k]);
            if (difference > 1)
                same = false;
            if (difference)
                off = true;
            if ((unsigned)difference > normalMax)
                normalMax = (unsigned)difference;
        }
        if (off)
            normalsOff++;
    }
    return same;
}

// A completed job against its reference
// - matching: same picture, bones unchanged
void Compare(SkinJob &job)
{
    if (!job.reference)
        return;
    verified++;
    // task-6.54: superseded byte comparison
    // if (memcmp(job.reference, job.out, job.bytes) != 0 && !mismatches++)
    if (!Matches(job.reference, job.out, job.source.count) && !mismatches++)
        PortDiagFailure("skin job mismatch", NULL, 0);
    job.reference = NULL;
}

// Claims and runs, or waits for, a job
void Complete(SkinJob &job, u64 &waited)
{
    int index = (int)(&job - jobs);
    if (PortSkinQueueJoin(&queue, index, &waited)) {
        SkinVertices(job.out, job.source, job.bones, job.blend);
        PortGpuFlush(job.out, job.bytes);
        PortSkinQueueFinish(&queue, index);
        // task-6.43: superseded, no screen row
        // jobScreen.inlined++;
        jobLog.inlined++;
    }
}

// task-6.55: superseded, now skin-join-draw only
// // Waits for, or claims and runs, the atomic's job
// void JoinJob(SkinJob &job, RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
// {
//     int index = (int)(&job - jobs);
//     u64 waited = 0;
//     if (PortSkinQueueJoin(&queue, index, &waited)) {
//         SkinVertices(job.out, job.source, job.bones, job.blend);
//         PortGpuFlush(job.out, job.bytes);
//         PortSkinQueueFinish(&queue, index);
//         jobScreen.inlined++;
//         jobLog.inlined++;
//     }
//     jobScreen.waitTicks += waited;
//     jobLog.waitTicks += waited;
//     if (job.joined)
//         return;
//     job.joined = true;
//     if (verify)
//         Verify(job, atomic, geometry, skin);
// }

// The draw takes the job's buffer
// - default: no wait; RasterShow completes the job
// - skin-join-draw: waits, or runs it inline
void UseJob(SkinJob &job, RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
{
    if (joinAtDraw) {
        u64 waited = 0;
        Complete(job, waited);
        // task-6.43: superseded, no screen row
        // jobScreen.waitTicks += waited;
        jobLog.waitTicks += waited;
    }
    if (job.joined)
        return;
    job.joined = true;
    if (verify)
        Reference(job, atomic, geometry, skin);
    if (joinAtDraw)
        Compare(job);
}

unsigned long PerFrameUs(u64 ticks, unsigned frames)
{
    return frames ? TicksToUs(ticks / frames) : 0;
}

// Hundredths per frame
unsigned long PerFrame100(unsigned count, unsigned frames)
{
    return frames ? (unsigned long)(count * 100ULL / frames) : 0;
}

// task-6.43: superseded, no screen row on the pages
// // Bottom-screen row, about once a second
// void ShowJobs(u64 now)
// {
//     if (!jobScreenStart)
//         jobScreenStart = now;
//     if (now - jobScreenStart < JOB_SCREEN_TICKS)
//         return;
//     jobScreenStart = now;
//     const JobStats &s = jobScreen;
//     unsigned long jobs100 = PerFrame100(s.jobs, s.frames);
//     unsigned long inline100 = PerFrame100(s.inlined, s.frames);
//     unsigned long waitUs = PerFrameUs(s.waitTicks, s.frames);
//     unsigned long workerUs = PerFrameUs(s.workerTicks, s.frames);
//     char text[48];
//     // Jobs and inline per frame, then ms
//     snprintf(text, sizeof(text), "sk jobs %lu.%lu inl %lu.%lu wait %lu.%lu wk %lu.%lu", jobs100 / 100,
//              jobs100 % 100 / 10, inline100 / 100, inline100 % 100 / 10, waitUs / 1000, waitUs % 1000 / 100,
//              workerUs / 1000, workerUs % 1000 / 100);
//     PortDiagScreenSkinJobs(text);
//     memset(&jobScreen, 0, sizeof(jobScreen));
// }

// 10 s line beside the skin report
void ReportJobs()
{
    if (workerState != WORKER_RUNNING || !jobLog.frames)
        return;
    const JobStats &s = jobLog;
    // Counts as totals, times per frame
    char detail[288];
    snprintf(detail, sizeof(detail),
             "frames=%u jobs=%u inline=%u unused=%u missed=%u waitUs=%lu kickUs=%lu workerUs=%lu "
             "workerFlushUs=%lu workerVertices=%u verified=%lu mismatches=%lu normalMax=%u normalsOff=%lu",
             s.frames, s.jobs, s.inlined, s.unused, s.missed, PerFrameUs(s.waitTicks, s.frames),
             PerFrameUs(s.kickTicks, s.frames), PerFrameUs(s.workerTicks, s.frames),
             PerFrameUs(s.flushTicks, s.frames), s.workerVertices, verified, mismatches, normalMax, normalsOff);
    PortDiagReport("skin jobs", detail);
    memset(&jobLog, 0, sizeof(jobLog));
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
    // task-6.43: this frame's job, when queued
    SkinJob *job = FindJob(atomic, origin);
    if (job) {
        // task-6.55: superseded per-draw join
        // JoinJob(*job, atomic, geometry, skin);
        UseJob(*job, atomic, geometry, skin);
        PortCountersAdd(PORT_COST_SKIN, start);
        lastAtomic = atomic;
        lastRenderFrame = RWSRCGLOBAL(renderFrame);
        lastOrigin = origin;
        lastVertices = job->out;
        frame.atomics++;
        frame.vertices += (unsigned)geometry->numVertices;
        PortCountersSkin((unsigned)geometry->numVertices);
        frame.ticks += svcGetSystemTick() - start;
        if ((unsigned)job->needed > maxBones)
            maxBones = (unsigned)job->needed;
        if ((unsigned)geometry->numVertices > maxSkinVertices)
            maxSkinVertices = (unsigned)geometry->numVertices;
        return job->out;
    }
    if (batchOpen) {
        // task-6.43: superseded, no screen row
        // jobScreen.missed++;
        jobLog.missed++;
    }
    // task-6.43: plan moved to PlanBones
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    RpHAnimHierarchy *hierarchy = plan.hierarchy;
    int needed = plan.needed;
    int count = plan.count;
    bool blend = plan.blend;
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
    // task-6.43: superseded geometry argument
    // SkinVertices(vertices, geometry, skin, blend);
    SkinSource source;
    SourceOf(source, geometry, skin);
    SkinVertices(vertices, source, bones, blend);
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

// task-64: cached camera-space 3x4 bone rows for GPU skinning
namespace {

C3D_FVec cameraBones[MAX_BONES * 3];
const RpHAnimHierarchy *cameraBonesHierarchy;
const RwFrame *cameraBonesFrame;
RwUInt32 cameraBonesRenderFrame;
RwV3d cameraBonesOrigin;
float cameraBonesRot[3][3];
int cameraBonesCount;

}  // namespace

bool PortSkinGpuEligible(RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
{
    if (!PortVfxGetGpuSkinning() || !PortRenderSkinReady() || !atomic || !geometry || !skin)
        return false;
    if (RpGeometryGetNumMorphTargets(geometry) != 1 || (geometry->flags & rpGEOMETRYNATIVE))
        return false;
    if (geometry->preLitLum || (geometry->flags & rpGEOMETRYPRELIT))
        return false;
    if (!geometry->morphTarget || !geometry->morphTarget[0].verts || !geometry->morphTarget[0].normals)
        return false;
    if (!skin->vertexMaps.matrixWeights || !skin->vertexMaps.matrixIndices)
        return false;
    if (!geometry->mesh || !geometry->mesh->numMeshes || (geometry->mesh->flags & rpMESHHEADERUNINDEXED))
        return false;
    RwUInt32 prim = geometry->mesh->flags & rpMESHHEADERPRIMMASK;
    if (prim != 0 && prim != rpMESHHEADERTRISTRIP && prim != rpMESHHEADERTRIFAN)
        return false;
    if (PortPipeGpuSkinFailed(geometry))
        return false;
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    return plan.blend && plan.count > 0;
}

bool PortSkinPrepareCameraBones(RpAtomic *atomic, RpSkin *skin, const float viewRotation[3][3], const RwV3d &origin,
                                int *outCount)
{
    u64 start = svcGetSystemTick();
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    if (!plan.blend || plan.count <= 0)
        return false;
    const RwFrame *atomicFrame = RpAtomicGetFrame(atomic);
    if (plan.hierarchy == cameraBonesHierarchy && atomicFrame == cameraBonesFrame &&
        cameraBonesRenderFrame == RWSRCGLOBAL(renderFrame) && cameraBonesCount == plan.count &&
        origin.x == cameraBonesOrigin.x && origin.y == cameraBonesOrigin.y && origin.z == cameraBonesOrigin.z &&
        memcmp(viewRotation, cameraBonesRot, sizeof(cameraBonesRot)) == 0) {
        if (outCount)
            *outCount = cameraBonesCount;
        return true;
    }
    PrepareBones(atomic, skin, plan.hierarchy, plan.count, origin);
    for (int b = 0; b < plan.count; b++) {
        const Affine &w = bones[b];
        C3D_FVec *dst = &cameraBones[b * 3];
        for (int r = 0; r < 3; r++) {
            float rx = viewRotation[r][0];
            float ry = viewRotation[r][1];
            float rz = viewRotation[r][2];
            dst[r].x = rx * w.m[0][0] + ry * w.m[1][0] + rz * w.m[2][0];
            dst[r].y = rx * w.m[0][1] + ry * w.m[1][1] + rz * w.m[2][1];
            dst[r].z = rx * w.m[0][2] + ry * w.m[1][2] + rz * w.m[2][2];
            dst[r].w = rx * w.m[0][3] + ry * w.m[1][3] + rz * w.m[2][3];
        }
    }
    cameraBonesHierarchy = plan.hierarchy;
    cameraBonesFrame = atomicFrame;
    cameraBonesRenderFrame = RWSRCGLOBAL(renderFrame);
    cameraBonesOrigin = origin;
    memcpy(cameraBonesRot, viewRotation, sizeof(cameraBonesRot));
    cameraBonesCount = plan.count;
    if (outCount)
        *outCount = plan.count;
    PortCountersAdd(PORT_COST_SKIN, start);
    return true;
}

void PortSkinGatherBatchBones(const RwUInt8 *boneMap, int boneCount, C3D_FVec *outRows)
{
    for (int slot = 0; slot < boneCount; slot++) {
        int bone = boneMap[slot];
        const C3D_FVec *src = &cameraBones[(bone < cameraBonesCount ? bone : 0) * 3];
        outRows[slot * 3 + 0] = src[0];
        outRows[slot * 3 + 1] = src[1];
        outRows[slot * 3 + 2] = src[2];
    }
}

bool PortSkinJobsBegin()
{
    if (batchOpen)
        PortSkinJobsEnd();
    if (!StartWorker() || !PortRenderWorldReady())
        return false;
    // Closes the last frame's statistics
    Report();
    kickStart = svcGetSystemTick();
    jobBonesUsed = 0;
    batchOpen = true;
    return true;
}

void PortSkinJobsAddClump(RpClump *clump)
{
    if (batchOpen && clump)
        RpClumpForAllAtomics(clump, QueueAtomic, NULL);
}

void PortSkinJobsQueued()
{
    if (!batchOpen)
        return;
    u64 kick = svcGetSystemTick() - kickStart;
    // task-6.43: superseded, no screen row
    // jobScreen.kickTicks += kick;
    jobLog.kickTicks += kick;
    PortCountersAdd(PORT_COST_SKIN, kickStart);
}

// task-6.99: every drawn job done, no wait
bool PortSkinJobsDrawnDone()
{
    if (!batchOpen || joinAtDraw)
        return true;
    for (int i = 0; i < queue.used; i++) {
        if (jobs[i].joined && queue.state[i] != PORT_SKIN_JOB_DONE)
            return false;
    }
    return true;
}

// task-6.99: drawn jobs complete, the batch stays
// - as PortSkinJobsEnd: main from the top down
// - undrawn jobs stay queued for the worker
void PortSkinJobsJoinDrawn()
{
    if (!batchOpen || joinAtDraw)
        return;
    u64 start = svcGetSystemTick();
    u64 waited = 0;
    unsigned inlined = jobLog.inlined;
    for (int i = queue.used - 1; i >= 0; i--) {
        if (jobs[i].joined)
            Complete(jobs[i], waited);
    }
    jobLog.waitTicks += waited;
    if (waited || jobLog.inlined != inlined)
        PortCountersAdd(PORT_COST_SKIN, start);
}

void PortSkinJobsEnd()
{
    if (!batchOpen)
        return;
    u64 start = svcGetSystemTick();
    unsigned unused = 0;
    for (int i = 0; i < queue.used; i++) {
        if (!jobs[i].joined)
            unused++;
    }
    u64 waited = 0;
    unsigned inlined = jobLog.inlined;
    // task-6.55: drawn jobs complete before submission
    // - undrawn queued jobs never start
    // - main takes drawn jobs from the top down
    // - the worker's current job is waited for
    if (!joinAtDraw) {
        for (int i = 0; i < queue.used; i++) {
            if (!jobs[i].joined)
                PortSkinQueueCancel(&queue, i);
        }
        for (int i = queue.used - 1; i >= 0; i--) {
            if (jobs[i].joined)
                Complete(jobs[i], waited);
        }
        for (int i = 0; i < queue.used; i++)
            Compare(jobs[i]);
    }
    PortSkinQueueEnd(&queue, &waited);
    batchOpen = false;
    // task-6.55: superseded, waits only
    // if (waited)
    if (waited || jobLog.inlined != inlined)
        PortCountersAdd(PORT_COST_SKIN, start);
    u64 worker = __sync_lock_test_and_set(&workerTicksPending, 0u);
    u64 flush = __sync_lock_test_and_set(&workerFlushPending, 0u);
    unsigned workerVertices = __sync_lock_test_and_set(&workerVerticesPending, 0u);
    // task-6.43: superseded, no screen row
    // JobStats *sums[2] = {&jobScreen, &jobLog};
    // for (int i = 0; i < 2; i++) {
    JobStats *sums[1] = {&jobLog};
    for (int i = 0; i < 1; i++) {
        sums[i]->frames++;
        sums[i]->unused += unused;
        sums[i]->waitTicks += waited;
        sums[i]->workerTicks += worker;
        sums[i]->flushTicks += flush;
        sums[i]->workerVertices += workerVertices;
    }
    // task-6.43: superseded, no screen row
    // ShowJobs(svcGetSystemTick());
}

// task-8.65: publish the frame's far job
bool PortSkinJobsFarStart(PortSkinFarJobEntry entry, void *argument)
{
    if (!StartWorker() || farJobState != FAR_JOB_FREE)
        return false;
    farJobEntry = entry;
    farJobArgument = argument;
    __sync_synchronize();
    farJobState = FAR_JOB_QUEUED;
    LightEvent_Signal(&queue.work);
    return true;
}

// task-8.65: collect the far job before reuse
void PortSkinJobsFarJoin(unsigned long long *waited)
{
    if (farJobState == FAR_JOB_FREE)
        return;
    unsigned long long start = svcGetSystemTick();
    while (farJobState != FAR_JOB_DONE)
        LightEvent_Wait(&farJobDone);
    __sync_synchronize();
    farJobState = FAR_JOB_FREE;
    *waited += svcGetSystemTick() - start;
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
