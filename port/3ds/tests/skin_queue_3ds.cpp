#include "skin_queue_3ds.h"
#define PORT_SKIN_BONE_MATH_ONLY
#include "skin_3ds.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

int failures;
volatile unsigned long long hostTick;
int signals;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

// Threaded model: outputs and run counts per slot
const int ROUNDS = 3000;
PortSkinQueue queue;
volatile int output[PORT_SKIN_QUEUE_JOBS];
volatile int expected[PORT_SKIN_QUEUE_JOBS];
volatile int runs[PORT_SKIN_QUEUE_JOBS];
volatile int stopWorker;
volatile unsigned workerRuns;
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

void *WorkerMain(void *)
{
    unsigned local = 777;
    while (!stopWorker) {
        int job = PortSkinQueueTake(&queue);
        if (job < 0) {
            PortSkinQueueSleep(&queue);
            continue;
        }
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

// Worker thread against the main thread's joins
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
        memset(drawn, 0, sizeof(drawn));
        for (int i = 0; i < joins; i++) {
            if (Next() % 8 == 0)
                continue;
            drawn[i] = true;
            if (atSubmission) {
                // The draw takes the address only
                Spin(Next() % 30);
                continue;
            }
            if (PortSkinQueueJoin(&queue, i, &waited)) {
                output[i] = expected[i];
                __sync_fetch_and_add(&runs[i], 1);
                PortSkinQueueFinish(&queue, i);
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
                    output[i] = expected[i];
                    __sync_fetch_and_add(&runs[i], 1);
                    PortSkinQueueFinish(&queue, i);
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
    }
    stopWorker = 1;
    LightEvent_Signal(&queue.work);
    pthread_join(worker, NULL);
    CHECK(workerRuns + mainRuns + cancelledTotal == queuedTotal);
    CHECK(inlined > 0 && joinedDone > 0 && cancelledTotal > 0);
    CHECK(waited > 0);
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

int main()
{
    Deterministic();
    Threaded(false);
    Threaded(true);
    TestCameraBoneParityAndScheduling();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all skin queue checks passed\n");
    return 0;
}
