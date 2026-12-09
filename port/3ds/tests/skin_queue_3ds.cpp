#include "skin_queue_3ds.h"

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

    // task-6.55: cancel only what nobody took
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
// - task-6.55: or drawn jobs completed at submission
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
    // task-6.55: superseded, per-draw joins only
    // Threaded();
    Threaded(false);
    Threaded(true);
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all skin queue checks passed\n");
    return 0;
}
