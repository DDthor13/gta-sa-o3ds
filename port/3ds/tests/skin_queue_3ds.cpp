#include "skin_queue_3ds.h"
#define PORT_SKIN_BONE_MATH_ONLY
#include "skin_3ds.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace {

int failures;
volatile unsigned long long hostTick;
int signals;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// Threaded model: outputs and run counts per slot
const int ROUNDS = 3000;
// Leading rounds in which the main thread leaves every job to the worker
const int WORKER_ROUNDS = 8;
const int WORKER_TIMEOUT_SECONDS = 30;
PortSkinQueue queue;
volatile int output[PORT_SKIN_QUEUE_JOBS];
volatile int expected[PORT_SKIN_QUEUE_JOBS];
volatile int runs[PORT_SKIN_QUEUE_JOBS];
volatile int stopWorker;
volatile unsigned workerRuns;
// A held worker keeps its job running until the main thread waits for it
volatile int holdWorker;
volatile unsigned long long holdTick;
unsigned seed = 12345;

unsigned Next()
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 16) & 0x7fff;
}

// A few microseconds of work, varied
void Spin(unsigned amount)
{
    volatile unsigned sink = 0;
    for (unsigned i = 0; i < amount * 50; i++)
        sink += i;
}

// Lets the worker bring a job to a state; a stuck worker ends the test
void AwaitWorker(const PortSkinQueue *q, int job, int state)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    time_t deadline = now.tv_sec + WORKER_TIMEOUT_SECONDS;
    while (q->state[job] != state) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec > deadline) {
            printf("FAIL: worker left job %d in state %d, expected %d within %d s\n", job, q->state[job], state,
                   WORKER_TIMEOUT_SECONDS);
            exit(1);
        }
        usleep(50);
    }
    __sync_synchronize();
}

void *WorkerMain(void *)
{
    unsigned local = 777;
    while (!stopWorker) {
        int job = PortSkinQueueTake(&queue);
        if (job < 0) {
            PortSkinQueueSleep(&queue);
            continue;
        }
        // The queue reads the tick only when it starts to wait
        while (holdWorker && hostTick == holdTick)
            sched_yield();
        local = local * 1103515245u + 12345u;
        Spin((local >> 16) % 40);
        output[job] = expected[job];
        __sync_fetch_and_add(&runs[job], 1);
        __sync_fetch_and_add(&workerRuns, 1u);
        PortSkinQueueDone(&queue, job);
    }
    return NULL;
}

void Deterministic()
{
    PortSkinQueue q;
    PortSkinQueueInit(&q);
    for (int i = 0; i < PORT_SKIN_QUEUE_JOBS; i++)
        CHECK(q.state[i] == PORT_SKIN_JOB_FREE);
    CHECK(!PortSkinQueueFull(&q));

    // Slots in order; published wakes the worker
    CHECK(PortSkinQueueReserve(&q) == 0);
    CHECK(PortSkinQueueReserve(&q) == 1);
    CHECK(PortSkinQueueReserve(&q) == 2);
    CHECK(PortSkinQueueTake(&q) == -1);
    signals = 0;
    PortSkinQueuePublish(&q, 0);
    PortSkinQueuePublish(&q, 1);
    PortSkinQueuePublish(&q, 2);
    CHECK(signals == 3);
    CHECK(q.work.signaled == 1);
    PortSkinQueueSleep(&q);
    CHECK(q.work.signaled == 0);

    // The worker takes the lowest queued slot
    CHECK(PortSkinQueueTake(&q) == 0);
    CHECK(q.state[0] == PORT_SKIN_JOB_RUNNING);
    // Main reaches job 2 first: claimed inline
    unsigned long long waited = 0;
    CHECK(PortSkinQueueJoin(&q, 2, &waited));
    CHECK(q.state[2] == PORT_SKIN_JOB_RUNNING);
    PortSkinQueueFinish(&q, 2);
    CHECK(q.state[2] == PORT_SKIN_JOB_DONE);
    // Job 2 no longer queued for the worker
    CHECK(PortSkinQueueTake(&q) == 1);
    CHECK(PortSkinQueueTake(&q) == -1);
    PortSkinQueueDone(&q, 0);
    CHECK(q.state[0] == PORT_SKIN_JOB_DONE);
    CHECK(q.done.signaled == 1);
    // Done jobs join without a wait
    CHECK(!PortSkinQueueJoin(&q, 0, &waited));
    CHECK(!PortSkinQueueJoin(&q, 2, &waited));
    CHECK(waited == 0);
    PortSkinQueueDone(&q, 1);
    CHECK(PortSkinQueueEnd(&q, &waited) == 0);
    CHECK(waited == 0);
    CHECK(q.used == 0);
    for (int i = 0; i < 3; i++)
        CHECK(q.state[i] == PORT_SKIN_JOB_FREE);

    // End cancels jobs nobody took
    for (int i = 0; i < 4; i++)
        CHECK(PortSkinQueueReserve(&q) == i);
    for (int i = 0; i < 4; i++)
        PortSkinQueuePublish(&q, i);
    CHECK(PortSkinQueueTake(&q) == 0);
    PortSkinQueueDone(&q, 0);
    CHECK(PortSkinQueueEnd(&q, &waited) == 3);
    CHECK(PortSkinQueueTake(&q) == -1);
    for (int i = 0; i < PORT_SKIN_QUEUE_JOBS; i++)
        CHECK(q.state[i] == PORT_SKIN_JOB_FREE);

    // A full batch refuses more
    for (int i = 0; i < PORT_SKIN_QUEUE_JOBS; i++)
        CHECK(PortSkinQueueReserve(&q) == i);
    CHECK(PortSkinQueueFull(&q));
    CHECK(PortSkinQueueReserve(&q) == -1);
    CHECK(PortSkinQueueEnd(&q, &waited) == 0);
    CHECK(PortSkinQueueReserve(&q) == 0);
    // Unpublished slots are not taken
    CHECK(PortSkinQueueTake(&q) == -1);
    CHECK(PortSkinQueueEnd(&q, &waited) == 0);

    // Verify cancellation succeeds only for reserved or unpublished unclaimed jobs
    for (int i = 0; i < 3; i++) {
        CHECK(PortSkinQueueReserve(&q) == i);
        PortSkinQueuePublish(&q, i);
    }
    CHECK(PortSkinQueueTake(&q) == 0);
    CHECK(!PortSkinQueueCancel(&q, 0));
    CHECK(q.state[0] == PORT_SKIN_JOB_RUNNING);
    CHECK(PortSkinQueueCancel(&q, 1));
    CHECK(q.state[1] == PORT_SKIN_JOB_FREE);
    CHECK(!PortSkinQueueCancel(&q, 1));
    // The worker skips the cancelled slot
    CHECK(PortSkinQueueTake(&q) == 2);
    PortSkinQueueDone(&q, 0);
    PortSkinQueueDone(&q, 2);
    CHECK(!PortSkinQueueCancel(&q, 2));
    CHECK(PortSkinQueueEnd(&q, &waited) == 0);
    for (int i = 0; i < 3; i++)
        CHECK(q.state[i] == PORT_SKIN_JOB_FREE);
}

void RunInline(int job)
{
    output[job] = expected[job];
    __sync_fetch_and_add(&runs[job], 1);
    PortSkinQueueFinish(&queue, job);
}

// Worker held inside job 3 while the main thread handles the others
// - inline and cancel paths run with the worker busy
// - Join or End then waits for the running job
void HeldWorker()
{
    PortSkinQueueInit(&queue);
    workerRuns = 0;
    stopWorker = 0;
    pthread_t worker;
    CHECK(pthread_create(&worker, NULL, WorkerMain, NULL) == 0);
    for (int joinRunning = 0; joinRunning < 2; joinRunning++) {
        unsigned long long waited = 0;
        for (int i = 0; i < 4; i++) {
            CHECK(PortSkinQueueReserve(&queue) == i);
            output[i] = 0;
            runs[i] = 0;
            expected[i] = joinRunning * 64 + i + 1;
        }
        holdTick = hostTick;
        holdWorker = 1;
        PortSkinQueuePublish(&queue, 3);
        AwaitWorker(&queue, 3, PORT_SKIN_JOB_RUNNING);
        for (int i = 0; i < 3; i++)
            PortSkinQueuePublish(&queue, i);

        CHECK(!PortSkinQueueCancel(&queue, 3));
        CHECK(PortSkinQueueJoin(&queue, 0, &waited));
        RunInline(0);
        CHECK(PortSkinQueueCancel(&queue, 1));
        CHECK(waited == 0);
        CHECK(runs[3] == 0);
        if (joinRunning) {
            CHECK(PortSkinQueueJoin(&queue, 2, &waited));
            RunInline(2);
            CHECK(!PortSkinQueueJoin(&queue, 3, &waited));
            CHECK(output[3] == expected[3]);
            CHECK(waited > 0);
        }
        // End cancels job 2 unless it ran inline
        CHECK(PortSkinQueueEnd(&queue, &waited) == (joinRunning ? 0 : 1));
        CHECK(waited > 0);
        holdWorker = 0;
        CHECK(runs[0] == 1);
        CHECK(runs[1] == 0);
        CHECK(runs[2] == joinRunning);
        CHECK(runs[3] == 1);
        CHECK(output[3] == expected[3]);
        for (int i = 0; i < 4; i++)
            CHECK(queue.state[i] == PORT_SKIN_JOB_FREE);
    }
    stopWorker = 1;
    LightEvent_Signal(&queue.work);
    pthread_join(worker, NULL);
    CHECK(workerRuns == 2);
}

// Worker thread against the main thread's joins
// - the worker alone runs the leading rounds
// - every joined job ran exactly once
// - End leaves nothing running or queued
// - or drawn jobs completed at submission
void Threaded(bool atSubmission)
{
    PortSkinQueueInit(&queue);
    workerRuns = 0;
    stopWorker = 0;
    pthread_t worker;
    CHECK(pthread_create(&worker, NULL, WorkerMain, NULL) == 0);
    unsigned long long waited = 0;
    unsigned inlined = 0;
    unsigned joinedDone = 0;
    unsigned cancelledTotal = 0;
    unsigned queuedTotal = 0;
    unsigned mainRuns = 0;
    bool drawn[PORT_SKIN_QUEUE_JOBS];
    for (int round = 0; round < ROUNDS; round++) {
        bool workerOnly = round < WORKER_ROUNDS;
        int count = 1 + (int)(Next() % PORT_SKIN_QUEUE_JOBS);
        for (int i = 0; i < count; i++) {
            int job = PortSkinQueueReserve(&queue);
            CHECK(job == i);
            output[job] = 0;
            runs[job] = 0;
            expected[job] = round * 64 + i + 1;
            PortSkinQueuePublish(&queue, job);
            if (Next() % 4 == 0)
                Spin(Next() % 20);
        }
        queuedTotal += (unsigned)count;
        // World draws before the first skinned one
        Spin(Next() % 300);
        // Join a prefix in draw order, skip some
        int joins = (int)(Next() % (unsigned)(count + 1));
        if (workerOnly) {
            joins = count;
            for (int i = 0; i < count; i++)
                AwaitWorker(&queue, i, PORT_SKIN_JOB_DONE);
        }
        memset(drawn, 0, sizeof(drawn));
        for (int i = 0; i < joins; i++) {
            if (Next() % 8 == 0 && !workerOnly)
                continue;
            drawn[i] = true;
            if (atSubmission) {
                // The draw takes the address only
                Spin(Next() % 30);
                continue;
            }
            if (PortSkinQueueJoin(&queue, i, &waited)) {
                RunInline(i);
                inlined++;
                mainRuns++;
            } else {
                joinedDone++;
            }
            CHECK(output[i] == expected[i]);
            CHECK(runs[i] == 1);
            if (Next() % 3 == 0)
                Spin(Next() % 30);
        }
        int cancelled = 0;
        if (atSubmission) {
            // As PortSkinJobsEnd: cancel, then top down
            for (int i = 0; i < count; i++) {
                if (!drawn[i] && PortSkinQueueCancel(&queue, i))
                    cancelled++;
            }
            for (int i = count - 1; i >= 0; i--) {
                if (!drawn[i])
                    continue;
                if (PortSkinQueueJoin(&queue, i, &waited)) {
                    RunInline(i);
                    inlined++;
                    mainRuns++;
                } else {
                    joinedDone++;
                }
            }
            for (int i = 0; i < count; i++) {
                if (drawn[i]) {
                    CHECK(output[i] == expected[i]);
                    CHECK(runs[i] == 1);
                }
            }
        }
        cancelled += PortSkinQueueEnd(&queue, &waited);
        cancelledTotal += (unsigned)cancelled;
        int ran = 0;
        for (int i = 0; i < count; i++) {
            CHECK(runs[i] <= 1);
            CHECK(queue.state[i] == PORT_SKIN_JOB_FREE);
            if (runs[i]) {
                CHECK(output[i] == expected[i]);
                ran++;
            }
        }
        CHECK(ran + cancelled == count);
        CHECK(!workerOnly || (inlined == 0 && cancelledTotal == 0));
    }
    stopWorker = 1;
    LightEvent_Signal(&queue.work);
    pthread_join(worker, NULL);
    CHECK(workerRuns + mainRuns + cancelledTotal == queuedTotal);
    CHECK(joinedDone > 0);
    printf("threaded %s: %u jobs, worker %u, inline %u, cancelled %u\n", atSubmission ? "submission" : "draw",
           queuedTotal, workerRuns, inlined, cancelledTotal);
}

// Host float4 matching C3D_FVec component order for camera-bone parity checks.
struct HostFVec4 {
    float w;
    float z;
    float y;
    float x;
};

const int BONE_TEST_COUNT = 32;

struct CameraBoneJobSpec {
    PortSkinAffine skinToBone[BONE_TEST_COUNT];
    PortSkinAffine hierarchy[BONE_TEST_COUNT];
    PortSkinAffine atomicLtm;
    bool localSpace;
    int boneCount;
    float origin[3];
    float viewRotation[3][3];
    HostFVec4 outRows[BONE_TEST_COUNT * 3];
    HostFVec4 refRows[BONE_TEST_COUNT * 3];
};

PortSkinQueue boneQueue;
CameraBoneJobSpec boneJobs[PORT_SKIN_QUEUE_JOBS];
volatile int boneJobRuns[PORT_SKIN_QUEUE_JOBS];
volatile int stopBoneWorker;
volatile unsigned boneWorkerRuns;

void FillRandomAffine(PortSkinAffine &a)
{
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            int raw = (int)(Next() % 2001u) - 1000;
            a.m[r][c] = (float)raw * 0.01f;
        }
    }
}

void ReferenceCameraBones(HostFVec4 *outRows, const CameraBoneJobSpec &spec)
{
    for (int b = 0; b < spec.boneCount; b++) {
        PortSkinAffine worldBone;
        if (spec.localSpace) {
            PortSkinAffine local;
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 4; c++) {
                    local.m[r][c] = spec.hierarchy[b].m[r][0] * spec.skinToBone[b].m[0][c] +
                                    spec.hierarchy[b].m[r][1] * spec.skinToBone[b].m[1][c] +
                                    spec.hierarchy[b].m[r][2] * spec.skinToBone[b].m[2][c];
                }
                local.m[r][3] += spec.hierarchy[b].m[r][3];
            }
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 4; c++) {
                    worldBone.m[r][c] = spec.atomicLtm.m[r][0] * local.m[0][c] +
                                        spec.atomicLtm.m[r][1] * local.m[1][c] +
                                        spec.atomicLtm.m[r][2] * local.m[2][c];
                }
                worldBone.m[r][3] += spec.atomicLtm.m[r][3];
            }
        } else {
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 4; c++) {
                    worldBone.m[r][c] = spec.hierarchy[b].m[r][0] * spec.skinToBone[b].m[0][c] +
                                        spec.hierarchy[b].m[r][1] * spec.skinToBone[b].m[1][c] +
                                        spec.hierarchy[b].m[r][2] * spec.skinToBone[b].m[2][c];
                }
                worldBone.m[r][3] += spec.hierarchy[b].m[r][3];
            }
        }
        worldBone.m[0][3] -= spec.origin[0];
        worldBone.m[1][3] -= spec.origin[1];
        worldBone.m[2][3] -= spec.origin[2];
        HostFVec4 *dst = &outRows[b * 3];
        for (int r = 0; r < 3; r++) {
            float rx = spec.viewRotation[r][0];
            float ry = spec.viewRotation[r][1];
            float rz = spec.viewRotation[r][2];
            dst[r].x = rx * worldBone.m[0][0] + ry * worldBone.m[1][0] + rz * worldBone.m[2][0];
            dst[r].y = rx * worldBone.m[0][1] + ry * worldBone.m[1][1] + rz * worldBone.m[2][1];
            dst[r].z = rx * worldBone.m[0][2] + ry * worldBone.m[1][2] + rz * worldBone.m[2][2];
            dst[r].w = rx * worldBone.m[0][3] + ry * worldBone.m[1][3] + rz * worldBone.m[2][3];
        }
    }
}

void RunCameraBoneJob(CameraBoneJobSpec &spec)
{
    for (int b = 0; b < spec.boneCount; b++) {
        PortSkinComposeCameraBone(&spec.outRows[b * 3], spec.skinToBone[b], spec.hierarchy[b], spec.atomicLtm,
                                  spec.localSpace, spec.origin, spec.viewRotation);
    }
}

void *BoneWorkerMain(void *)
{
    while (!stopBoneWorker) {
        int job = PortSkinQueueTake(&boneQueue);
        if (job < 0) {
            PortSkinQueueSleep(&boneQueue);
            continue;
        }
        RunCameraBoneJob(boneJobs[job]);
        __sync_fetch_and_add(&boneJobRuns[job], 1);
        __sync_fetch_and_add(&boneWorkerRuns, 1u);
        PortSkinQueueDone(&boneQueue, job);
    }
    return NULL;
}

void TestCameraBoneParityAndScheduling()
{
    // Verify bit-for-bit parity in world-space and local-space modes.
    for (int mode = 0; mode < 2; mode++) {
        CameraBoneJobSpec spec;
        memset(&spec, 0, sizeof(spec));
        spec.localSpace = (mode == 1);
        spec.boneCount = BONE_TEST_COUNT;
        FillRandomAffine(spec.atomicLtm);
        for (int b = 0; b < spec.boneCount; b++) {
            FillRandomAffine(spec.skinToBone[b]);
            FillRandomAffine(spec.hierarchy[b]);
        }
        for (int i = 0; i < 3; i++) {
            spec.origin[i] = ((float)(int)(Next() % 4001u) - 2000.0f) * 0.25f;
            for (int j = 0; j < 3; j++)
                spec.viewRotation[i][j] = ((float)(int)(Next() % 2001u) - 1000.0f) * 0.001f;
        }
        ReferenceCameraBones(spec.refRows, spec);
        RunCameraBoneJob(spec);
        CHECK(memcmp(spec.outRows, spec.refRows, (size_t)spec.boneCount * 3 * sizeof(HostFVec4)) == 0);
    }

    // Exercise Core 2 camera-bone job dispatch, join, inline fallback, and cancel.
    PortSkinQueueInit(&boneQueue);
    stopBoneWorker = 0;
    boneWorkerRuns = 0;
    pthread_t worker;
    CHECK(pthread_create(&worker, NULL, BoneWorkerMain, NULL) == 0);
    unsigned long long waited = 0;
    unsigned inlined = 0;
    unsigned joinedDone = 0;
    unsigned cancelledTotal = 0;
    unsigned queuedTotal = 0;
    const int BONE_ROUNDS = 400;
    for (int round = 0; round < BONE_ROUNDS; round++) {
        bool workerOnly = round < WORKER_ROUNDS;
        int count = 1 + (int)(Next() % 12u);
        for (int i = 0; i < count; i++) {
            int slot = PortSkinQueueReserve(&boneQueue);
            CHECK(slot == i);
            CameraBoneJobSpec &spec = boneJobs[slot];
            memset(&spec, 0, sizeof(spec));
            spec.localSpace = (Next() % 3u) == 0u;
            spec.boneCount = 8 + (int)(Next() % (unsigned)(BONE_TEST_COUNT - 7));
            FillRandomAffine(spec.atomicLtm);
            for (int b = 0; b < spec.boneCount; b++) {
                FillRandomAffine(spec.skinToBone[b]);
                FillRandomAffine(spec.hierarchy[b]);
            }
            for (int k = 0; k < 3; k++) {
                spec.origin[k] = ((float)(int)(Next() % 2001u) - 1000.0f) * 0.1f;
                for (int j = 0; j < 3; j++)
                    spec.viewRotation[k][j] = ((float)(int)(Next() % 2001u) - 1000.0f) * 0.001f;
            }
            ReferenceCameraBones(spec.refRows, spec);
            boneJobRuns[slot] = 0;
            PortSkinQueuePublish(&boneQueue, slot);
        }
        queuedTotal += (unsigned)count;
        if ((round & 1) == 0)
            Spin(Next() % 200u);
        int drawnCount = (int)(Next() % (unsigned)(count + 1));
        if (workerOnly) {
            drawnCount = count;
            for (int i = 0; i < count; i++)
                AwaitWorker(&boneQueue, i, PORT_SKIN_JOB_DONE);
        }
        for (int i = 0; i < drawnCount; i++) {
            if (PortSkinQueueJoin(&boneQueue, i, &waited)) {
                RunCameraBoneJob(boneJobs[i]);
                __sync_fetch_and_add(&boneJobRuns[i], 1);
                PortSkinQueueFinish(&boneQueue, i);
                inlined++;
            } else {
                joinedDone++;
            }
            CHECK(boneJobRuns[i] == 1);
            CHECK(memcmp(boneJobs[i].outRows, boneJobs[i].refRows,
                         (size_t)boneJobs[i].boneCount * 3 * sizeof(HostFVec4)) == 0);
        }
        int cancelled = PortSkinQueueEnd(&boneQueue, &waited);
        cancelledTotal += (unsigned)cancelled;
        int ran = 0;
        for (int i = 0; i < count; i++) {
            CHECK(boneJobRuns[i] <= 1);
            CHECK(boneQueue.state[i] == PORT_SKIN_JOB_FREE);
            if (boneJobRuns[i]) {
                CHECK(memcmp(boneJobs[i].outRows, boneJobs[i].refRows,
                             (size_t)boneJobs[i].boneCount * 3 * sizeof(HostFVec4)) == 0);
                ran++;
            }
        }
        CHECK(ran + cancelled == count);
        CHECK(!workerOnly || (inlined == 0 && cancelledTotal == 0));
    }
    stopBoneWorker = 1;
    LightEvent_Signal(&boneQueue.work);
    pthread_join(worker, NULL);
    CHECK(boneWorkerRuns + inlined + cancelledTotal == queuedTotal);
    CHECK(boneWorkerRuns > 0u);
    CHECK(joinedDone > 0u);
    printf("camera bones: %u jobs, worker %u, inline %u, cancelled %u\n", queuedTotal, boneWorkerRuns, inlined,
           cancelledTotal);
}

void TestCacheLineAlignAndDirtySpan()
{
    CHECK(PortSkinAlignCacheLine(0u) == 0u);
    CHECK(PortSkinAlignCacheLine(1u) == 32u);
    CHECK(PortSkinAlignCacheLine(16u) == 32u);
    CHECK(PortSkinAlignCacheLine(31u) == 32u);
    CHECK(PortSkinAlignCacheLine(32u) == 32u);
    CHECK(PortSkinAlignCacheLine(33u) == 64u);
    CHECK(PortSkinAlignCacheLine(96u) == 96u);
    CHECK(PortSkinAlignCacheLine(1000u) == 1024u);

    PortSkinDirtySpan span;
    PortSkinDirtySpanReset(span);
    size_t offset = 999u;
    size_t bytes = 999u;
    CHECK(!PortSkinDirtySpanTake(span, &offset, &bytes));

    // Coalesce contiguous in-order job slices into one flush span.
    PortSkinDirtySpanMark(span, 0u, 64u);
    PortSkinDirtySpanMark(span, 64u, 96u);
    PortSkinDirtySpanMark(span, 160u, 96u);
    CHECK(PortSkinDirtySpanTake(span, &offset, &bytes));
    CHECK(offset == 0u && bytes == 256u);
    CHECK(!PortSkinDirtySpanTake(span, &offset, &bytes));

    // Coalesce reverse top-down join order into one flush span.
    PortSkinDirtySpanMark(span, 384u, 64u);
    PortSkinDirtySpanMark(span, 256u, 128u);
    CHECK(PortSkinDirtySpanTake(span, &offset, &bytes));
    CHECK(offset == 256u && bytes == 192u);
    CHECK(!PortSkinDirtySpanTake(span, &offset, &bytes));

    // Out-of-order completion flushes finished jobs without skipping an earlier in-progress job.
    PortSkinDirtySpanReset(span);
    PortSkinDirtySpanMark(span, 128u, 128u);
    PortSkinDirtySpanMark(span, 256u, 128u);
    CHECK(PortSkinDirtySpanTake(span, &offset, &bytes));
    CHECK(offset == 128u && bytes == 256u);
    CHECK(!PortSkinDirtySpanTake(span, &offset, &bytes));
    PortSkinDirtySpanMark(span, 0u, 128u);
    CHECK(PortSkinDirtySpanTake(span, &offset, &bytes));
    CHECK(offset == 0u && bytes == 128u);
    CHECK(!PortSkinDirtySpanTake(span, &offset, &bytes));
}

union HostBoneSlot {
    PortSkinAffine affine;
    HostFVec4 rows[3];
};

struct SnapshotBoneJob {
    PortSkinAffine skinToBone[BONE_TEST_COUNT];
    PortSkinAffine liveHierarchy[BONE_TEST_COUNT];
    HostBoneSlot slots[BONE_TEST_COUNT];
    PortSkinAffine atomicLtm;
    bool localSpace;
    int boneCount;
    float origin[3];
    float viewRotation[3][3];
    HostFVec4 refRows[BONE_TEST_COUNT * 3];
};

PortSkinQueue snapQueue;
SnapshotBoneJob snapJobs[PORT_SKIN_QUEUE_JOBS];
volatile int stopSnapWorker;

void RunSnapshotBoneJob(SnapshotBoneJob &job)
{
    for (int b = 0; b < job.boneCount; b++) {
        PortSkinAffine bone = job.slots[b].affine;
        HostFVec4 rows[3];
        PortSkinComposeCameraBone(rows, job.skinToBone[b], bone, job.atomicLtm, job.localSpace, job.origin,
                                  job.viewRotation);
        job.slots[b].rows[0] = rows[0];
        job.slots[b].rows[1] = rows[1];
        job.slots[b].rows[2] = rows[2];
    }
}

void *SnapshotWorkerMain(void *)
{
    while (!__atomic_load_n(&stopSnapWorker, __ATOMIC_ACQUIRE)) {
        int slot = PortSkinQueueTake(&snapQueue);
        if (slot < 0) {
            PortSkinQueueSleep(&snapQueue);
            continue;
        }
        RunSnapshotBoneJob(snapJobs[slot]);
        PortSkinQueueDone(&snapQueue, slot);
    }
    return NULL;
}

void TestCameraBoneSnapshotIsolation()
{
    CHECK(sizeof(HostBoneSlot) == sizeof(PortSkinAffine) && sizeof(HostBoneSlot) == 3 * sizeof(HostFVec4));
    PortSkinQueueInit(&snapQueue);
    __atomic_store_n(&stopSnapWorker, 0, __ATOMIC_RELEASE);
    pthread_t worker;
    CHECK(pthread_create(&worker, NULL, SnapshotWorkerMain, NULL) == 0);
    unsigned long long waited = 0;
    for (int round = 0; round < 120; round++) {
        int count = 1 + (int)(Next() % 8u);
        for (int i = 0; i < count; i++) {
            int slot = PortSkinQueueReserve(&snapQueue);
            CHECK(slot == i);
            SnapshotBoneJob &job = snapJobs[slot];
            memset(&job, 0, sizeof(job));
            job.localSpace = (round & 1) != 0;
            job.boneCount = 8 + (int)(Next() % (unsigned)(BONE_TEST_COUNT - 7));
            FillRandomAffine(job.atomicLtm);
            for (int b = 0; b < job.boneCount; b++) {
                FillRandomAffine(job.skinToBone[b]);
                FillRandomAffine(job.liveHierarchy[b]);
                job.slots[b].affine = job.liveHierarchy[b];
            }
            for (int k = 0; k < 3; k++) {
                job.origin[k] = ((float)(int)(Next() % 2001u) - 1000.0f) * 0.1f;
                for (int j = 0; j < 3; j++)
                    job.viewRotation[k][j] = ((float)(int)(Next() % 2001u) - 1000.0f) * 0.001f;
            }
            CameraBoneJobSpec refSpec;
            memset(&refSpec, 0, sizeof(refSpec));
            memcpy(refSpec.skinToBone, job.skinToBone, sizeof(refSpec.skinToBone));
            memcpy(refSpec.hierarchy, job.liveHierarchy, sizeof(refSpec.hierarchy));
            refSpec.atomicLtm = job.atomicLtm;
            refSpec.localSpace = job.localSpace;
            refSpec.boneCount = job.boneCount;
            memcpy(refSpec.origin, job.origin, sizeof(refSpec.origin));
            memcpy(refSpec.viewRotation, job.viewRotation, sizeof(refSpec.viewRotation));
            ReferenceCameraBones(job.refRows, refSpec);
            PortSkinQueuePublish(&snapQueue, slot);
            // Mutate live hierarchy matrices immediately after publish to simulate late pose updates.
            for (int b = 0; b < job.boneCount; b++)
                FillRandomAffine(job.liveHierarchy[b]);
        }
        for (int i = count - 1; i >= 0; i--) {
            if (PortSkinQueueJoin(&snapQueue, i, &waited)) {
                RunSnapshotBoneJob(snapJobs[i]);
                PortSkinQueueFinish(&snapQueue, i);
            }
            CHECK(memcmp(snapJobs[i].slots[0].rows, snapJobs[i].refRows,
                         (size_t)snapJobs[i].boneCount * 3 * sizeof(HostFVec4)) == 0);
        }
        PortSkinQueueEnd(&snapQueue, &waited);
    }
    __atomic_store_n(&stopSnapWorker, 1, __ATOMIC_RELEASE);
    LightEvent_Signal(&snapQueue.work);
    pthread_join(worker, NULL);
}

struct PauseHarness {
    PortSkinPauseState pause;
    LightEvent workEvent;
    LightEvent pausedEvent;
    LightEvent resumeEvent;
    volatile int quit;
    volatile unsigned ticks;
};

void *PauseWorkerMain(void *arg)
{
    PauseHarness *h = (PauseHarness *)arg;
    for (;;) {
        if (__atomic_load_n(&h->quit, __ATOMIC_ACQUIRE))
            break;
        uint32_t epoch = PortSkinPauseLoadEpoch(h->pause);
        if (PortSkinPauseActive(epoch)) {
            PortSkinPauseAcknowledge(h->pause, epoch);
            LightEvent_Signal(&h->pausedEvent);
            for (;;) {
                if (__atomic_load_n(&h->quit, __ATOMIC_ACQUIRE))
                    break;
                uint32_t current = PortSkinPauseLoadEpoch(h->pause);
                if (!PortSkinPauseActive(current))
                    break;
                if (current != epoch) {
                    epoch = current;
                    PortSkinPauseAcknowledge(h->pause, epoch);
                    LightEvent_Signal(&h->pausedEvent);
                    continue;
                }
                LightEvent_Wait(&h->resumeEvent);
            }
            continue;
        }
        __atomic_add_fetch(&h->ticks, 1u, __ATOMIC_RELAXED);
        if ((__atomic_load_n(&h->ticks, __ATOMIC_RELAXED) & 63u) == 0u)
            sched_yield();
    }
    return NULL;
}

void HarnessSuspend(PauseHarness &h)
{
    uint32_t target = PortSkinPauseRequest(h.pause);
    while (!PortSkinPauseAcknowledged(h.pause, target) && !__atomic_load_n(&h.quit, __ATOMIC_ACQUIRE)) {
        LightEvent_Signal(&h.resumeEvent);
        LightEvent_Signal(&h.workEvent);
        LightEvent_WaitTimeout(&h.pausedEvent, 1000000LL);
    }
}

void HarnessResume(PauseHarness &h)
{
    PortSkinPauseRelease(h.pause);
    LightEvent_Signal(&h.resumeEvent);
}

void TestEpochSuspendAndShutdown()
{
    for (int shutdownWhilePaused = 0; shutdownWhilePaused < 2; shutdownWhilePaused++) {
        PauseHarness h;
        memset(&h, 0, sizeof(h));
        PortSkinPauseInit(h.pause);
        LightEvent_Init(&h.workEvent, RESET_ONESHOT);
        LightEvent_Init(&h.pausedEvent, RESET_ONESHOT);
        LightEvent_Init(&h.resumeEvent, RESET_ONESHOT);
        pthread_t worker;
        CHECK(pthread_create(&worker, NULL, PauseWorkerMain, &h) == 0);

        for (int round = 0; round < 300; round++) {
            HarnessSuspend(h);
            // Redundant suspend must be idempotent and never deadlock.
            if ((round & 7) == 0)
                HarnessSuspend(h);
            unsigned frozen = __atomic_load_n(&h.ticks, __ATOMIC_ACQUIRE);
            for (int spin = 0; spin < 8; spin++)
                sched_yield();
            CHECK(__atomic_load_n(&h.ticks, __ATOMIC_ACQUIRE) == frozen);

            HarnessResume(h);
            // Redundant resume must be idempotent.
            if ((round & 15) == 0)
                HarnessResume(h);
            // Rapid double-suspend exercises the stale-pause-ack race window.
            if ((round & 3) == 0) {
                HarnessSuspend(h);
                unsigned frozenAgain = __atomic_load_n(&h.ticks, __ATOMIC_ACQUIRE);
                for (int spin = 0; spin < 8; spin++)
                    sched_yield();
                CHECK(__atomic_load_n(&h.ticks, __ATOMIC_ACQUIRE) == frozenAgain);
                HarnessResume(h);
            } else {
                sched_yield();
            }
        }

        if (shutdownWhilePaused)
            HarnessSuspend(h);
        __atomic_store_n(&h.quit, 1, __ATOMIC_SEQ_CST);
        PortSkinPauseRelease(h.pause);
        LightEvent_Signal(&h.resumeEvent);
        LightEvent_Signal(&h.workEvent);
        pthread_join(worker, NULL);
    }
}

}  // namespace

extern "C" u64 svcGetSystemTick()
{
    return __sync_add_and_fetch(&hostTick, 1ULL);
}

extern "C" void LightEvent_Init(LightEvent *event, ResetType reset_type)
{
    event->signaled = 0;
    event->resetType = reset_type;
}

extern "C" void LightEvent_Signal(LightEvent *event)
{
    __sync_fetch_and_add(&signals, 1);
    __sync_lock_test_and_set(&event->signaled, 1);
}

// One-shot: consumes the signal
extern "C" void LightEvent_Wait(LightEvent *event)
{
    while (!__sync_bool_compare_and_swap(&event->signaled, 1, 0))
        sched_yield();
}

extern "C" int LightEvent_WaitTimeout(LightEvent *event, s64)
{
    for (int i = 0; i < 64; i++) {
        if (__sync_bool_compare_and_swap(&event->signaled, 1, 0))
            return 0;
        sched_yield();
    }
    return 1;
}

int main()
{
    Deterministic();
    HeldWorker();
    Threaded(false);
    Threaded(true);
    TestCameraBoneParityAndScheduling();
    TestCacheLineAlignAndDirtySpan();
    TestCameraBoneSnapshotIsolation();
    TestEpochSuspendAndShutdown();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all skin queue checks passed\n");
    return 0;
}
