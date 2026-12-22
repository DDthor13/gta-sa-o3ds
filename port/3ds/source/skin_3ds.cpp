// CPU skinning for the native renderer:
// - four weights per vertex with validated bone indices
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
#include "paths_3ds.h"
#include "pipeline_3ds.h"
#include "render_3ds.h"
#include "skin_3ds.h"
#include "skin_jobs_3ds.h"
#include "skin_palette_3ds.h"
#include "skin_queue_3ds.h"
#include "suspend_3ds.h"
#include "threads_3ds.h"
#include "vfx_settings_3ds.h"

namespace {

// Bone indices are bytes
const int MAX_BONES = 256;
// Per-frame ring: blocks reused once the GPU is done
const size_t RING_BLOCK_BYTES = 256 * 1024;
const int MAX_RING_BLOCKS = 8;
const u64 REPORT_INTERVAL_MS = 10000;
const RwRGBA OPAQUE_BLACK = {0, 0, 0, 255};

typedef PortSkinAffine Affine;

union JobBoneSlot {
    Affine affine;
    C3D_FVec rows[3];
};
static_assert(sizeof(JobBoneSlot) == sizeof(Affine) && sizeof(JobBoneSlot) == 3 * sizeof(C3D_FVec),
              "skin bone slot size mismatch");

struct RingBlock {
    RwUInt8 *memory;
    size_t used;
    PortSkinDirtySpan dirty;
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

// Source vertex and bone weight arrays for one skinning job:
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

enum SkinJobKind { SKIN_JOB_CPU, SKIN_JOB_CAMERA_BONES };

struct SkinJob {
    SkinJobKind kind;
    // Main thread only: lookup and statistics
    const RpAtomic *atomic;
    const RpSkin *skin;
    const RpHAnimHierarchy *hierarchy;
    const RwFrame *atomicFrame;
    RwV3d origin;
    float viewRotation[3][3];
    int needed;
    int boneCount;
    // Worker inputs: a bone copy, source arrays
    SkinSource source;
    const Affine *bones;
    bool blend;
    PortWorldVertex *out;
    size_t bytes;
    int ringBlock;
    size_t ringOffset;
    size_t alignedBytes;
#ifdef GTASA_3DS_TEST_HARNESS
    // Inline reference vertices retained until compared by skin-verify.
    const PortWorldVertex *reference;
#endif
    // Core 2 camera-space bone preparation inputs and output slice
    bool localSpace;
    Affine atomicLtm;
    const RwMatrix *skinToBone;
    JobBoneSlot *cameraBoneSlots;
    C3D_FVec *cameraBonesOut;
} __attribute__((aligned(32)));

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
    // Total vertices skinned asynchronously by the worker thread.
    unsigned workerVertices;
};

enum WorkerState { WORKER_UNTRIED, WORKER_RUNNING, WORKER_OFF };

// Bone copies for one frame's jobs
const int JOB_BONES = 1024;
// Below mixer, stream and reader
const int WORKER_PRIORITY = 0x30;

// Shared worker slot for prioritized far-replay execution, isolated by 32-byte cache lines.
enum FarJobState { FAR_JOB_FREE, FAR_JOB_QUEUED, FAR_JOB_RUNNING, FAR_JOB_DONE };
struct FarJobSlot {
    volatile int state __attribute__((aligned(32)));
    PortSkinFarJobEntry entry;
    void *argument;
    LightEvent done __attribute__((aligned(32)));
} __attribute__((aligned(32)));

// Cross-core worker lifecycle and pause handshake, each flag on its own cache line.
struct WorkerControl {
    PortSkinPauseState pause;
    volatile bool quit __attribute__((aligned(32)));
    LightEvent pausedEvent __attribute__((aligned(32)));
    LightEvent resumeEvent __attribute__((aligned(32)));
} __attribute__((aligned(32)));

// Worker-written counters drained once per frame on Core 0.
struct WorkerPendingStats {
    volatile unsigned ticksPending;
    volatile unsigned verticesPending;
} __attribute__((aligned(32)));

// Core-0-only batch state isolated from Core 2 cache lines.
struct Core0JobState {
    uint32_t joinedMask;
    uint32_t flushedMask;
    int jobBonesUsed;
    bool batchOpen;
    // When true, wait for each skinning job at draw time.
    bool joinAtDraw;
    u64 kickStart;
    JobStats jobLog;
} __attribute__((aligned(32)));

typedef char PortSkinCheckMaskWidth[PORT_SKIN_QUEUE_JOBS <= 32 ? 1 : -1];

PortSkinQueue queue;
FarJobSlot farJob;
WorkerControl workerCtrl;
WorkerPendingStats workerPending;
Core0JobState core0Jobs;
SkinJob jobs[PORT_SKIN_QUEUE_JOBS];
JobBoneSlot jobBones[JOB_BONES] __attribute__((aligned(32)));
int workerState;
Thread workerThread;
Handle workerHandle;
LightLock workerStartGate;
PortWorkerStackWatermark workerWatermark;
#ifdef GTASA_3DS_TEST_HARNESS
// skin-verify: each job against inline skinning
bool verify;
// A buffer per slot: compared at submission
PortWorldVertex *verifyBuffer[PORT_SKIN_QUEUE_JOBS];
size_t verifyBytes[PORT_SKIN_QUEUE_JOBS];
unsigned long verified;
unsigned long mismatches;
// Maximum normal mismatch recorded against the reference skinning loop.
unsigned normalMax;
unsigned long normalsOff;
#endif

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
// Count of async skinning jobs that fell back from ring.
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

void Then(Affine &out, const Affine &first, const Affine &second)
{
    PortSkinAffineCompose(out, first, second);
}

// Compute camera-space 3x4 shader bone rows in place from snapshotted hierarchy matrices.
void BuildCameraBones(JobBoneSlot *slots, const RwMatrix *skinToBone, const Affine &atomicLtm, bool localSpace,
                      int count, const RwV3d &origin, const float viewRotation[3][3])
{
    const float originVec[3] = {origin.x, origin.y, origin.z};
    for (int b = 0; b < count; b++) {
        Affine toBone;
        FromRw(toBone, skinToBone[b]);
        Affine bone = slots[b].affine;
        C3D_FVec rows[3];
        PortSkinComposeCameraBone(rows, toBone, bone, atomicLtm, localSpace, originVec, viewRotation);
        slots[b].rows[0] = rows[0];
        slots[b].rows[1] = rows[1];
        slots[b].rows[2] = rows[2];
    }
}

// Bone n: skin space to camera-relative world
// - hierarchy flags select the matrix source
// - no hierarchy: every bone is the atomic
// - writes directly into caller-provided bone table without caching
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

#ifdef GTASA_3DS_TEST_HARNESS
RwInt8 PackNormal(float value)
{
    float scaled = value * 127.0f;
    if (scaled > 127.0f)
        scaled = 127.0f;
    if (scaled < -127.0f)
        scaled = -127.0f;
    return (RwInt8)(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
}
#endif

// A frame block came back from the GPU
void ReturnBlock(void *storage, size_t)
{
    for (int i = 0; i < MAX_RING_BLOCKS; i++) {
        if (ring[i].memory == storage) {
            ring[i].inFlight = false;
            ring[i].used = 0;
            PortSkinDirtySpanReset(ring[i].dirty);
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
// - aligned to 32-byte ARM11 cache lines so concurrent writes stay isolated
// - a free block joins the frame and is queued
// - else a one-off block, freed after the frame
// - NULL when linear memory or the queue fail
void *RingAlloc(size_t bytes, int *outBlock = NULL, size_t *outOffset = NULL, size_t *outAligned = NULL)
{
    size_t aligned = PortSkinAlignCacheLine(bytes);
    if (outAligned)
        *outAligned = aligned;
    if (ringCurrent && aligned <= RING_BLOCK_BYTES - ringCurrent->used) {
        size_t offset = ringCurrent->used;
        void *memory = ringCurrent->memory + offset;
        ringCurrent->used += aligned;
        frame.ringBytes += aligned;
        if (outBlock)
            *outBlock = (int)(ringCurrent - ring);
        if (outOffset)
            *outOffset = offset;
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
            PortSkinDirtySpanReset(block.dirty);
            ringCurrent = &block;
            frame.ringBytes += aligned;
            if (outBlock)
                *outBlock = i;
            if (outOffset)
                *outOffset = 0;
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
    if (outBlock)
        *outBlock = -1;
    if (outOffset)
        *outOffset = 0;
    return memory;
}

#ifdef GTASA_3DS_RUN_REPORTS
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
#endif

unsigned long TicksToUs(u64 ticks)
{
    return (unsigned long)(ticks / (SYSCLOCK_ARM11 / 1000000));
}

#ifdef GTASA_3DS_RUN_REPORTS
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
    // Emit batched periodic skinning diagnostics and job statistics.
    PortDiagReport("skin", detail);
    ReportJobs();
    memset(&intervalSum, 0, sizeof(intervalSum));
    memset(&intervalPeak, 0, sizeof(intervalPeak));
    intervalFrames = 0;
}
#else
void Report() {}
#endif

// Capture immutable geometry and skin source pointers for a job.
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

#ifdef GTASA_3DS_TEST_HARNESS
// - any thread: reads only source and table
// - scalar reference loop used by skin-verify validation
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
#endif

// Twelve affine 3x4 matrix coefficients kept in local registers.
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

// Thread-safe CPU skinning loop transforming positions and normals:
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

// Validate bone hierarchy bounds and determine whether blending is needed.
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

// Core 2 worker loop executing far-replay and skinning jobs:
// - takes jobs in slot order, the frame's draw order
// - reads only the job's snapshotted matrices and source arrays
// - leaves GPU cache flushes to Core 0 after completion
void Worker(void *)
{
    // Wait until StartWorker captures the kernel thread handle before exit is possible.
    LightLock_Lock(&workerStartGate);
    LightLock_Unlock(&workerStartGate);
    for (;;) {
        if (__atomic_load_n(&workerCtrl.quit, __ATOMIC_ACQUIRE))
            break;
        uint32_t epoch = PortSkinPauseLoadEpoch(workerCtrl.pause);
        if (PortSkinPauseActive(epoch)) {
            PortSkinPauseAcknowledge(workerCtrl.pause, epoch);
            LightEvent_Signal(&workerCtrl.pausedEvent);
            for (;;) {
                if (__atomic_load_n(&workerCtrl.quit, __ATOMIC_ACQUIRE))
                    break;
                uint32_t current = PortSkinPauseLoadEpoch(workerCtrl.pause);
                if (!PortSkinPauseActive(current))
                    break;
                if (current != epoch) {
                    epoch = current;
                    PortSkinPauseAcknowledge(workerCtrl.pause, epoch);
                    LightEvent_Signal(&workerCtrl.pausedEvent);
                    continue;
                }
                LightEvent_Wait(&workerCtrl.resumeEvent);
            }
            continue;
        }
        // Prioritize pending far-replay job ahead of skinning queue.
        if (__sync_bool_compare_and_swap(&farJob.state, FAR_JOB_QUEUED, FAR_JOB_RUNNING)) {
            u64 start = svcGetSystemTick();
            farJob.entry(farJob.argument);
            __sync_synchronize();
            farJob.state = FAR_JOB_DONE;
            __sync_synchronize();
            LightEvent_Signal(&farJob.done);
            PortThreadsBusy(PORT_THREAD_SKIN, start);
            continue;
        }
        int index = PortSkinQueueTake(&queue);
        if (index >= 0) {
            const SkinJob &job = jobs[index];
            u64 start = svcGetSystemTick();
            if (job.kind == SKIN_JOB_CAMERA_BONES) {
                BuildCameraBones(job.cameraBoneSlots, job.skinToBone, job.atomicLtm, job.localSpace, job.boneCount,
                                 job.origin, job.viewRotation);
                u64 finished = svcGetSystemTick();
                __sync_fetch_and_add(&workerPending.ticksPending, (unsigned)(finished - start));
            } else {
                SkinVertices(job.out, job.source, job.bones, job.blend);
                u64 skinned = svcGetSystemTick();
                __sync_fetch_and_add(&workerPending.ticksPending, (unsigned)(skinned - start));
                __sync_fetch_and_add(&workerPending.verticesPending, (unsigned)job.source.count);
            }
            PortSkinQueueDone(&queue, index);
            PortThreadsBusy(PORT_THREAD_SKIN, start);
            continue;
        }
        if (__atomic_load_n(&workerCtrl.quit, __ATOMIC_ACQUIRE) ||
            PortSkinPauseActive(PortSkinPauseLoadEpoch(workerCtrl.pause)))
            continue;
        PortSkinQueueSleep(&queue);
    }
    PortMemoryWorkerStackLeave(&workerWatermark);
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
        LightEvent_Init(&farJob.done, RESET_ONESHOT);
        LightEvent_Init(&workerCtrl.pausedEvent, RESET_ONESHOT);
        LightEvent_Init(&workerCtrl.resumeEvent, RESET_ONESHOT);
        LightLock_Init(&workerStartGate);
        __atomic_store_n(&workerCtrl.quit, false, __ATOMIC_RELEASE);
        PortSkinPauseInit(workerCtrl.pause);
        farJob.state = FAR_JOB_FREE;
        PortMemoryWorkerStackPrepare(&workerWatermark, GTASA_3DS_SKIN_STACK_SIZE);
        // Capture the thread handle under the startup gate while the worker is alive.
        LightLock_Lock(&workerStartGate);
        workerThread = PortThreadCreateCore2Only(PORT_THREAD_SKIN, Worker, NULL, GTASA_3DS_SKIN_STACK_SIZE,
                                                 WORKER_PRIORITY, false, &workerWatermark);
        workerHandle = workerThread ? threadGetHandle(workerThread) : 0;
        LightLock_Unlock(&workerStartGate);
        if (!workerThread) {
            PortMemoryWorkerStackCancel(&workerWatermark);
            PortMemoryWorkerStackFree(GTASA_3DS_SKIN_STACK_SIZE);
            off = "core 2 unavailable";
        }
    }
    char text[48];
    if (off) {
        snprintf(text, sizeof(text), "skin jobs: inline, %s", off);
        PortDiagEvent("skin jobs", text + 11);
        return false;
    }
#ifdef GTASA_3DS_TEST_HARNESS
    verify = PortTestSkinVerifyRequested();
#endif
    core0Jobs.joinAtDraw = PortTestSkinJoinDrawRequested();
    workerState = WORKER_RUNNING;
#ifdef GTASA_3DS_TEST_HARNESS
    snprintf(text, sizeof(text), "core 2, joined %s%s", core0Jobs.joinAtDraw ? "per draw" : "at submission",
             verify ? ", checked" : "");
#else
    snprintf(text, sizeof(text), "core 2, joined %s", core0Jobs.joinAtDraw ? "per draw" : "at submission");
#endif
    PortDiagEvent("skin jobs", text);
    return true;
}

// This frame's CPU skinning job for the atomic and view
SkinJob *FindJob(const RpAtomic *atomic, const RwV3d &origin)
{
    if (!core0Jobs.batchOpen)
        return NULL;
    for (int i = 0; i < queue.used; i++) {
        SkinJob &job = jobs[i];
        if (job.kind == SKIN_JOB_CPU && job.atomic == atomic && job.origin.x == origin.x &&
            job.origin.y == origin.y && job.origin.z == origin.z)
            return &job;
    }
    return NULL;
}

// This frame's Core 2 camera-bone job matching the pose and view
SkinJob *FindCameraBoneJob(const RpSkin *skin, const RpHAnimHierarchy *hierarchy, const RwFrame *atomicFrame,
                           int count, const RwV3d &origin, const float viewRotation[3][3])
{
    if (!core0Jobs.batchOpen)
        return NULL;
    for (int i = 0; i < queue.used; i++) {
        SkinJob &job = jobs[i];
        if (job.kind == SKIN_JOB_CAMERA_BONES && job.skin == skin && job.hierarchy == hierarchy &&
            job.atomicFrame == atomicFrame && job.boneCount == count && job.origin.x == origin.x &&
            job.origin.y == origin.y && job.origin.z == origin.z &&
            memcmp(job.viewRotation, viewRotation, sizeof(job.viewRotation)) == 0)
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
    // Offload camera-space bone matrix prep to Core 2 for GPU-skinned atomics.
    if (PortSkinGpuEligible(atomic, geometry, skin)) {
        if (PortSkinQueueFull(&queue))
            return atomic;
        SkinPlan plan;
        PlanBones(plan, atomic, skin);
        if (!plan.blend || plan.count <= 0 || !plan.hierarchy ||
            (plan.hierarchy->flags & rpHANIMHIERARCHYNOMATRICES) || !plan.hierarchy->pMatrixArray)
            return atomic;
        const RwMatrix *skinToBone = RpSkinGetSkinToBoneMatrices(skin);
        RwFrame *atomicFrame = RpAtomicGetFrame(atomic);
        if (!skinToBone || !atomicFrame || core0Jobs.jobBonesUsed + plan.count > JOB_BONES)
            return atomic;
        const RwV3d &origin = *PortRenderViewOrigin();
        float viewRot[3][3];
        PortRenderGetViewRotation(viewRot);
        if (FindCameraBoneJob(skin, plan.hierarchy, atomicFrame, plan.count, origin, viewRot))
            return atomic;
        int index = PortSkinQueueReserve(&queue);
        if (index < 0)
            return atomic;
        SkinJob &job = jobs[index];
        // Snapshot live hierarchy matrices on Core 0 so late pose updates cannot tear bones.
        JobBoneSlot *slots = &jobBones[core0Jobs.jobBonesUsed];
        core0Jobs.jobBonesUsed += plan.count;
        for (int b = 0; b < plan.count; b++)
            FromRw(slots[b].affine, plan.hierarchy->pMatrixArray[b]);
        job.kind = SKIN_JOB_CAMERA_BONES;
        job.atomic = atomic;
        job.skin = skin;
        job.hierarchy = plan.hierarchy;
        job.atomicFrame = atomicFrame;
        job.origin = origin;
        memcpy(job.viewRotation, viewRot, sizeof(job.viewRotation));
        job.needed = plan.needed;
        job.boneCount = plan.count;
        job.ringBlock = -1;
        job.ringOffset = 0;
        job.alignedBytes = 0;
        job.localSpace = (plan.hierarchy->flags & rpHANIMHIERARCHYLOCALSPACEMATRICES) != 0;
        FromRw(job.atomicLtm, *RwFrameGetLTM(atomicFrame));
        job.skinToBone = skinToBone;
        job.cameraBoneSlots = slots;
        job.cameraBonesOut = slots[0].rows;
#ifdef GTASA_3DS_TEST_HARNESS
        job.reference = NULL;
#endif
        core0Jobs.joinedMask &= ~(1u << index);
        core0Jobs.flushedMask |= 1u << index;
        PortSkinQueuePublish(&queue, index);
        core0Jobs.jobLog.jobs++;
        return atomic;
    }
    const RwV3d &origin = *PortRenderViewOrigin();
    if (PortSkinQueueFull(&queue) || FindJob(atomic, origin))
        return atomic;
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    if (core0Jobs.jobBonesUsed + plan.count > JOB_BONES)
        return atomic;
    size_t bytes = (size_t)geometry->numVertices * sizeof(PortWorldVertex);
    int ringBlock = -1;
    size_t ringOffset = 0;
    size_t alignedBytes = 0;
    PortWorldVertex *out = (PortWorldVertex *)RingAlloc(bytes, &ringBlock, &ringOffset, &alignedBytes);
    // Count ring allocation failure; inline skinning will retry.
    if (!out) {
        jobRefused++;
        return atomic;
    }
    int index = PortSkinQueueReserve(&queue);
    if (index < 0)
        return atomic;
    SkinJob &job = jobs[index];
    job.kind = SKIN_JOB_CPU;
    job.atomic = atomic;
    job.skin = skin;
    job.hierarchy = plan.hierarchy;
    job.atomicFrame = RpAtomicGetFrame(atomic);
    job.origin = origin;
    job.needed = plan.needed;
    job.boneCount = plan.count;
    SourceOf(job.source, geometry, skin);
    Affine *copy = &jobBones[core0Jobs.jobBonesUsed].affine;
    core0Jobs.jobBonesUsed += plan.count;
    ComposeBones(copy, atomic, skin, plan.hierarchy, plan.count, origin);
    job.bones = copy;
    job.blend = plan.blend;
    job.out = out;
    job.bytes = bytes;
    job.ringBlock = ringBlock;
    job.ringOffset = ringOffset;
    job.alignedBytes = alignedBytes;
    job.cameraBoneSlots = NULL;
    job.cameraBonesOut = NULL;
#ifdef GTASA_3DS_TEST_HARNESS
    job.reference = NULL;
#endif
    core0Jobs.joinedMask &= ~(1u << index);
    core0Jobs.flushedMask &= ~(1u << index);
    PortSkinQueuePublish(&queue, index);
    core0Jobs.jobLog.jobs++;
    return atomic;
}

#ifdef GTASA_3DS_TEST_HARNESS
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
    ReferenceVertices(verifyBuffer[index], source, bones, plan.blend);
    job.reference = verifyBuffer[index];
}

// Verify vertices match while allowing normal components within one unit and tracking max difference.
bool Matches(const PortWorldVertex *reference, const PortWorldVertex *out, RwInt32 count)
{
    bool same = true;
    for (RwInt32 i = 0; i < count; i++) {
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
    if (!Matches(job.reference, job.out, job.source.count) && !mismatches++)
        PortDiagFailure("skin job mismatch", NULL, 0);
    job.reference = NULL;
}
#endif

// Issue one coalesced Core 0 cache flush per dirty ring block span.
void FlushDirtyRingBlocks()
{
    for (int i = 0; i < MAX_RING_BLOCKS; i++) {
        size_t offset = 0;
        size_t bytes = 0;
        if (!ring[i].memory || !PortSkinDirtySpanTake(ring[i].dirty, &offset, &bytes))
            continue;
        u64 flushStart = svcGetSystemTick();
        PortGpuFlush(ring[i].memory + offset, bytes);
        core0Jobs.jobLog.flushTicks += svcGetSystemTick() - flushStart;
    }
}

// Claims and runs, or waits for, a job and records its Core 0 flush span
void Complete(SkinJob &job, u64 &waited, bool flushNow)
{
    int index = (int)(&job - jobs);
    if (PortSkinQueueJoin(&queue, index, &waited)) {
        if (job.kind == SKIN_JOB_CAMERA_BONES) {
            BuildCameraBones(job.cameraBoneSlots, job.skinToBone, job.atomicLtm, job.localSpace, job.boneCount,
                             job.origin, job.viewRotation);
        } else {
            SkinVertices(job.out, job.source, job.bones, job.blend);
        }
        PortSkinQueueFinish(&queue, index);
        core0Jobs.jobLog.inlined++;
    }
    const uint32_t bit = 1u << index;
    if (job.kind == SKIN_JOB_CPU && (core0Jobs.flushedMask & bit) == 0u) {
        core0Jobs.flushedMask |= bit;
        if (job.ringBlock >= 0) {
            PortSkinDirtySpanMark(ring[job.ringBlock].dirty, job.ringOffset, job.alignedBytes);
            if (flushNow)
                FlushDirtyRingBlocks();
        } else {
            u64 flushStart = svcGetSystemTick();
            PortGpuFlush(job.out, job.alignedBytes);
            core0Jobs.jobLog.flushTicks += svcGetSystemTick() - flushStart;
        }
    }
}

// The draw takes the job's buffer
// - default: no wait; RasterShow completes the job
// - skin-join-draw: waits, or runs it inline
void UseJob(SkinJob &job, RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin)
{
    if (core0Jobs.joinAtDraw) {
        u64 waited = 0;
        Complete(job, waited, true);
        core0Jobs.jobLog.waitTicks += waited;
    }
    int index = (int)(&job - jobs);
    const uint32_t bit = 1u << index;
    if ((core0Jobs.joinedMask & bit) != 0u)
        return;
    core0Jobs.joinedMask |= bit;
#ifdef GTASA_3DS_TEST_HARNESS
    if (verify)
        Reference(job, atomic, geometry, skin);
    if (core0Jobs.joinAtDraw)
        Compare(job);
#else
    (void)atomic;
    (void)geometry;
    (void)skin;
#endif
}

#ifdef GTASA_3DS_RUN_REPORTS
unsigned long PerFrameUs(u64 ticks, unsigned frames)
{
    return frames ? TicksToUs(ticks / frames) : 0;
}

// Hundredths per frame
unsigned long PerFrame100(unsigned count, unsigned frames)
{
    return frames ? (unsigned long)(count * 100ULL / frames) : 0;
}

// 10 s line beside the skin report
void ReportJobs()
{
    if (workerState != WORKER_RUNNING || !core0Jobs.jobLog.frames)
        return;
    const JobStats &s = core0Jobs.jobLog;
    // Counts as totals, times per frame
    char detail[288];
#ifdef GTASA_3DS_TEST_HARNESS
    snprintf(detail, sizeof(detail),
             "frames=%u jobs=%u inline=%u unused=%u missed=%u waitUs=%lu kickUs=%lu workerUs=%lu "
             "workerFlushUs=%lu workerVertices=%u verified=%lu mismatches=%lu normalMax=%u normalsOff=%lu",
             s.frames, s.jobs, s.inlined, s.unused, s.missed, PerFrameUs(s.waitTicks, s.frames),
             PerFrameUs(s.kickTicks, s.frames), PerFrameUs(s.workerTicks, s.frames),
             PerFrameUs(s.flushTicks, s.frames), s.workerVertices, verified, mismatches, normalMax, normalsOff);
#else
    snprintf(detail, sizeof(detail),
             "frames=%u jobs=%u inline=%u unused=%u missed=%u waitUs=%lu kickUs=%lu workerUs=%lu "
             "workerFlushUs=%lu workerVertices=%u",
             s.frames, s.jobs, s.inlined, s.unused, s.missed, PerFrameUs(s.waitTicks, s.frames),
             PerFrameUs(s.kickTicks, s.frames), PerFrameUs(s.workerTicks, s.frames),
             PerFrameUs(s.flushTicks, s.frames), s.workerVertices);
#endif
    PortDiagReport("skin jobs", detail);
    memset(&core0Jobs.jobLog, 0, sizeof(core0Jobs.jobLog));
}
#endif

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
    // Look up the queued worker skinning job for this frame.
    SkinJob *job = FindJob(atomic, origin);
    if (job) {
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
    if (core0Jobs.batchOpen) {
        core0Jobs.jobLog.missed++;
    }
    SkinPlan plan;
    PlanBones(plan, atomic, skin);
    RpHAnimHierarchy *hierarchy = plan.hierarchy;
    int needed = plan.needed;
    int count = plan.count;
    bool blend = plan.blend;
    size_t bytes = (size_t)geometry->numVertices * sizeof(PortWorldVertex);
    size_t aligned = 0;
    PortWorldVertex *vertices = (PortWorldVertex *)RingAlloc(bytes, NULL, NULL, &aligned);
    if (!vertices) {
        // Linear allocator shortfalls yield memory before the next frame.
        PortMemoryLinearShortfall(bytes);
        if (!dropped++)
            PortDiagFailure("skin ring", NULL, 0);
        return NULL;
    }
    PrepareBones(atomic, skin, hierarchy, count, origin);
    SkinSource source;
    SourceOf(source, geometry, skin);
    SkinVertices(vertices, source, bones, blend);
    u64 skinned = svcGetSystemTick();
    PortCountersAdd(PORT_COST_SKIN, start);
    // Before the frame's draws read it
    PortGpuFlush(vertices, aligned);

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

// Cache camera-space 3x4 bone matrix rows for GPU skinning.
namespace {

C3D_FVec cameraBones[MAX_BONES * 3];
const C3D_FVec *activeCameraBones = cameraBones;
const RpHAnimHierarchy *cameraBonesHierarchy;
const RwFrame *cameraBonesFrame;
const RpSkin *cameraBonesSkin;
RwUInt32 cameraBonesRenderFrame;
RwV3d cameraBonesOrigin;
float cameraBonesRot[3][3];
int cameraBonesCount;
uint32_t cameraBonesGen = 1u;
uint32_t batchBonesGen = 1u;
uint32_t lastGatherCameraGen;
RwUInt8 lastGatherBoneMap[PORT_SKIN_MAX_PALETTE_BONES];
int lastGatherBoneCount;

uint32_t NextBoneGen(uint32_t &gen)
{
    gen++;
    if (!gen)
        gen = 1u;
    return gen;
}

// Detach activeCameraBones from per-frame worker storage before resetting a batch.
void ResetCameraBoneJobView()
{
    if (activeCameraBones != cameraBones) {
        activeCameraBones = cameraBones;
        cameraBonesHierarchy = NULL;
        cameraBonesFrame = NULL;
        cameraBonesSkin = NULL;
        cameraBonesCount = 0;
        lastGatherCameraGen = 0u;
        NextBoneGen(cameraBonesGen);
    }
}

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
    if (activeCameraBones && plan.hierarchy == cameraBonesHierarchy && atomicFrame == cameraBonesFrame &&
        skin == cameraBonesSkin && cameraBonesRenderFrame == RWSRCGLOBAL(renderFrame) &&
        cameraBonesCount == plan.count && origin.x == cameraBonesOrigin.x && origin.y == cameraBonesOrigin.y &&
        origin.z == cameraBonesOrigin.z && memcmp(viewRotation, cameraBonesRot, sizeof(cameraBonesRot)) == 0) {
        if (outCount)
            *outCount = cameraBonesCount;
        return true;
    }
    SkinJob *job = FindCameraBoneJob(skin, plan.hierarchy, atomicFrame, plan.count, origin, viewRotation);
    if (job) {
        int index = (int)(job - jobs);
        const uint32_t bit = 1u << index;
#ifdef GTASA_3DS_TEST_HARNESS
        bool firstJoin = (core0Jobs.joinedMask & bit) == 0u;
#endif
        u64 waited = 0;
        Complete(*job, waited, false);
        core0Jobs.jobLog.waitTicks += waited;
        core0Jobs.joinedMask |= bit;
#ifdef GTASA_3DS_TEST_HARNESS
        if (verify && firstJoin) {
            PrepareBones(atomic, skin, plan.hierarchy, plan.count, origin);
            for (int b = 0; b < plan.count; b++)
                PortSkinMultiplyViewRotation(&cameraBones[b * 3], bones[b], viewRotation);
            verified++;
            if (memcmp(cameraBones, job->cameraBonesOut, (size_t)plan.count * 3 * sizeof(C3D_FVec)) != 0 &&
                !mismatches++)
                PortDiagFailure("skin bone job mismatch", NULL, 0);
        }
#endif
        activeCameraBones = job->cameraBonesOut;
    } else {
        if (core0Jobs.batchOpen)
            core0Jobs.jobLog.missed++;
        PrepareBones(atomic, skin, plan.hierarchy, plan.count, origin);
        for (int b = 0; b < plan.count; b++)
            PortSkinMultiplyViewRotation(&cameraBones[b * 3], bones[b], viewRotation);
        activeCameraBones = cameraBones;
    }
    cameraBonesHierarchy = plan.hierarchy;
    cameraBonesFrame = atomicFrame;
    cameraBonesSkin = skin;
    cameraBonesRenderFrame = RWSRCGLOBAL(renderFrame);
    cameraBonesOrigin = origin;
    memcpy(cameraBonesRot, viewRotation, sizeof(cameraBonesRot));
    cameraBonesCount = plan.count;
    NextBoneGen(cameraBonesGen);
    if (outCount)
        *outCount = plan.count;
    PortCountersAdd(PORT_COST_SKIN, start);
    return true;
}

void PortSkinGatherBatchBones(const RwUInt8 *boneMap, int boneCount, C3D_FVec *outRows)
{
    const C3D_FVec *srcBase = activeCameraBones ? activeCameraBones : cameraBones;
    for (int slot = 0; slot < boneCount; slot++) {
        int bone = boneMap[slot];
        const C3D_FVec *src = &srcBase[(bone < cameraBonesCount ? bone : 0) * 3];
        outRows[slot * 3 + 0] = src[0];
        outRows[slot * 3 + 1] = src[1];
        outRows[slot * 3 + 2] = src[2];
    }
    bool sameBatch = lastGatherCameraGen == cameraBonesGen && lastGatherBoneCount == boneCount &&
                     boneCount <= PORT_SKIN_MAX_PALETTE_BONES &&
                     (boneCount <= 0 || memcmp(lastGatherBoneMap, boneMap, (size_t)boneCount) == 0);
    if (!sameBatch) {
        NextBoneGen(batchBonesGen);
        lastGatherCameraGen = cameraBonesGen;
        lastGatherBoneCount = boneCount;
        if (boneCount > 0 && boneCount <= PORT_SKIN_MAX_PALETTE_BONES)
            memcpy(lastGatherBoneMap, boneMap, (size_t)boneCount);
    }
}

uint32_t PortSkinBatchBonesGen(void)
{
    return batchBonesGen;
}

bool PortSkinJobsBegin()
{
    if (core0Jobs.batchOpen)
        PortSkinJobsEnd();
    ResetCameraBoneJobView();
    if (!StartWorker() || !PortRenderWorldReady())
        return false;
    // Closes the last frame's statistics
    Report();
    core0Jobs.kickStart = svcGetSystemTick();
    core0Jobs.jobBonesUsed = 0;
    core0Jobs.joinedMask = 0u;
    core0Jobs.flushedMask = 0u;
    core0Jobs.batchOpen = true;
    return true;
}

void PortSkinJobsAddClump(RpClump *clump)
{
    if (core0Jobs.batchOpen && clump)
        RpClumpForAllAtomics(clump, QueueAtomic, NULL);
}

void PortSkinJobsQueued()
{
    if (!core0Jobs.batchOpen)
        return;
    u64 kick = svcGetSystemTick() - core0Jobs.kickStart;
    core0Jobs.jobLog.kickTicks += kick;
    PortCountersAdd(PORT_COST_SKIN, core0Jobs.kickStart);
}

// Return true without waiting when every drawn job has finished.
bool PortSkinJobsDrawnDone()
{
    if (!core0Jobs.batchOpen || core0Jobs.joinAtDraw)
        return true;
    for (int i = 0; i < queue.used; i++) {
        if ((core0Jobs.joinedMask & (1u << i)) != 0u && queue.state[i] != PORT_SKIN_JOB_DONE)
            return false;
    }
    return true;
}

// Complete drawn jobs while keeping undrawn jobs queued for the worker:
// - drains drawn jobs top-down on the main thread
// - leaves remaining undrawn jobs for the worker thread
void PortSkinJobsJoinDrawn()
{
    if (!core0Jobs.batchOpen || core0Jobs.joinAtDraw)
        return;
    u64 start = svcGetSystemTick();
    u64 waited = 0;
    unsigned inlined = core0Jobs.jobLog.inlined;
    for (int i = queue.used - 1; i >= 0; i--) {
        if ((core0Jobs.joinedMask & (1u << i)) != 0u)
            Complete(jobs[i], waited, false);
    }
    core0Jobs.jobLog.waitTicks += waited;
    if (waited || core0Jobs.jobLog.inlined != inlined)
        PortCountersAdd(PORT_COST_SKIN, start);
    FlushDirtyRingBlocks();
}

void PortSkinJobsEnd()
{
    if (!core0Jobs.batchOpen)
        return;
    u64 start = svcGetSystemTick();
    unsigned unused = 0;
    for (int i = 0; i < queue.used; i++) {
        if ((core0Jobs.joinedMask & (1u << i)) == 0u)
            unused++;
    }
    u64 waited = 0;
    unsigned inlined = core0Jobs.jobLog.inlined;
    // Finish drawn jobs before GPU submission while canceling undrawn ones:
    // - cancels undrawn queued jobs before they start
    // - drains drawn jobs top-down on the main thread
    // - waits for the job currently active on the worker
    if (!core0Jobs.joinAtDraw) {
        for (int i = 0; i < queue.used; i++) {
            if ((core0Jobs.joinedMask & (1u << i)) == 0u)
                PortSkinQueueCancel(&queue, i);
        }
        for (int i = queue.used - 1; i >= 0; i--) {
            if ((core0Jobs.joinedMask & (1u << i)) != 0u)
                Complete(jobs[i], waited, false);
        }
#ifdef GTASA_3DS_TEST_HARNESS
        for (int i = 0; i < queue.used; i++)
            Compare(jobs[i]);
#endif
    }
    PortSkinQueueEnd(&queue, &waited);
    core0Jobs.batchOpen = false;
    core0Jobs.joinedMask = 0u;
    core0Jobs.flushedMask = 0u;
    ResetCameraBoneJobView();
    if (waited || core0Jobs.jobLog.inlined != inlined)
        PortCountersAdd(PORT_COST_SKIN, start);
    FlushDirtyRingBlocks();
    u64 worker = __sync_lock_test_and_set(&workerPending.ticksPending, 0u);
    unsigned workerVertices = __sync_lock_test_and_set(&workerPending.verticesPending, 0u);
    JobStats *sums[1] = {&core0Jobs.jobLog};
    for (int i = 0; i < 1; i++) {
        sums[i]->frames++;
        sums[i]->unused += unused;
        sums[i]->waitTicks += waited;
        sums[i]->workerTicks += worker;
        sums[i]->workerVertices += workerVertices;
    }
}

// Publish the background far-mesh job for the current frame.
bool PortSkinJobsFarStart(PortSkinFarJobEntry entry, void *argument)
{
    if (!StartWorker() || farJob.state != FAR_JOB_FREE)
        return false;
    farJob.entry = entry;
    farJob.argument = argument;
    LightEvent_Clear(&farJob.done);
    __sync_synchronize();
    farJob.state = FAR_JOB_QUEUED;
    __sync_synchronize();
    LightEvent_Signal(&queue.work);
    return true;
}

// Wait for the background far-mesh job before reusing its buffers.
void PortSkinJobsFarJoin(unsigned long long *waited)
{
    if (farJob.state == FAR_JOB_FREE)
        return;
    unsigned long long start = svcGetSystemTick();
    while (farJob.state != FAR_JOB_DONE)
        LightEvent_Wait(&farJob.done);
    __sync_synchronize();
    farJob.state = FAR_JOB_FREE;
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

void PortSkinSuspend()
{
    if (workerState != WORKER_RUNNING || __atomic_load_n(&workerCtrl.quit, __ATOMIC_ACQUIRE))
        return;
    uint32_t target = PortSkinPauseRequest(workerCtrl.pause);
    const u64 startedMs = osGetTime();
    while (!PortSkinPauseAcknowledged(workerCtrl.pause, target) &&
           !__atomic_load_n(&workerCtrl.quit, __ATOMIC_ACQUIRE)) {
        if (osGetTime() - startedMs >= 500u)
            break;
        LightEvent_Signal(&workerCtrl.resumeEvent);
        LightEvent_Signal(&queue.work);
        LightEvent_WaitTimeout(&workerCtrl.pausedEvent, 50000000LL);
    }
}

void PortSkinResume()
{
    if (workerState != WORKER_RUNNING)
        return;
    PortSkinPauseRelease(workerCtrl.pause);
    LightEvent_Signal(&workerCtrl.resumeEvent);
}

void PortSkinShutdown(void)
{
    if (workerThread)
        PortSkinResume();
    if (core0Jobs.batchOpen)
        PortSkinJobsEnd();
    if (farJob.state != FAR_JOB_FREE) {
        unsigned long long waited = 0;
        PortSkinJobsFarJoin(&waited);
    }
    if (workerThread) {
        __atomic_store_n(&workerCtrl.quit, true, __ATOMIC_SEQ_CST);
        PortSkinPauseRelease(workerCtrl.pause);
        LightEvent_Signal(&workerCtrl.resumeEvent);
        LightEvent_Signal(&queue.work);
        PortThreadFreeEnded(workerThread, workerHandle);
        workerThread = NULL;
        workerHandle = 0;
        PortMemoryWorkerStackFree(GTASA_3DS_SKIN_STACK_SIZE);
    }
    workerState = WORKER_UNTRIED;
    __atomic_store_n(&workerCtrl.quit, false, __ATOMIC_RELEASE);
    PortSkinPauseInit(workerCtrl.pause);
#ifdef GTASA_3DS_TEST_HARNESS
    for (int i = 0; i < PORT_SKIN_QUEUE_JOBS; i++) {
        free(verifyBuffer[i]);
        verifyBuffer[i] = NULL;
        verifyBytes[i] = 0;
    }
#endif
    for (int i = 0; i < MAX_RING_BLOCKS; i++) {
        if (ring[i].memory && !ring[i].inFlight) {
            linearFree(ring[i].memory);
            ring[i].memory = NULL;
            ring[i].used = 0;
            PortSkinDirtySpanReset(ring[i].dirty);
            ringAllocated -= RING_BLOCK_BYTES;
            if (ringCurrent == &ring[i])
                ringCurrent = NULL;
        }
    }
    lastAtomic = NULL;
    lastVertices = NULL;
    bonesHierarchy = NULL;
    bonesFrame = NULL;
    ResetCameraBoneJobView();
    cameraBonesHierarchy = NULL;
    cameraBonesFrame = NULL;
    cameraBonesSkin = NULL;
    cameraBonesCount = 0;
    lastGatherCameraGen = 0u;
    NextBoneGen(cameraBonesGen);
    NextBoneGen(batchBonesGen);
}
