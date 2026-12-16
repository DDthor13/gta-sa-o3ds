#ifndef GTASA_3DS_SKIN_QUEUE_H
#define GTASA_3DS_SKIN_QUEUE_H

#include <3ds.h>

// Fixed-size lock-free queue coordinating main and worker skinning jobs:
// - the main thread reserves, publishes, joins, ends
// - one worker takes queued jobs in slot order
// - a queued job the main thread reaches runs inline
// - slots are written only while free or claimed
const int PORT_SKIN_QUEUE_JOBS = 32;

enum PortSkinJobState {
    PORT_SKIN_JOB_FREE,
    PORT_SKIN_JOB_QUEUED,
    // Claimed by the worker or the main thread
    PORT_SKIN_JOB_RUNNING,
    PORT_SKIN_JOB_DONE
};

struct PortSkinQueue {
    volatile int state[PORT_SKIN_QUEUE_JOBS] __attribute__((aligned(32)));
    // Main thread: slots used by this batch, isolated on its own cache line.
    int used __attribute__((aligned(32)));
    // Main to worker: a job was published.
    LightEvent work __attribute__((aligned(32)));
    // Worker to main: a job finished.
    LightEvent done __attribute__((aligned(32)));
} __attribute__((aligned(32)));

void PortSkinQueueInit(PortSkinQueue *queue);
// Main: no slot left this batch
bool PortSkinQueueFull(const PortSkinQueue *queue);
// Main: next slot, -1 when full
int PortSkinQueueReserve(PortSkinQueue *queue);
// Main: the job is written; wakes the worker
void PortSkinQueuePublish(PortSkinQueue *queue, int job);
// Worker: claims the first queued job, -1 if none
int PortSkinQueueTake(PortSkinQueue *queue);
// Worker: sleeps until a publish
void PortSkinQueueSleep(PortSkinQueue *queue);
// Worker: output written and flushed
void PortSkinQueueDone(PortSkinQueue *queue, int job);
// Main, before the job's draw or submission
// - true: claimed; run inline, then Finish
// - false: done; waits while the worker runs it
// - waited: ticks spent waiting, added
bool PortSkinQueueJoin(PortSkinQueue *queue, int job, unsigned long long *waited);
// Main: an inline job's output is written
void PortSkinQueueFinish(PortSkinQueue *queue, int job);
// Cancel a still-queued job on the main thread before execution:
// - true: cancelled; false: taken already
bool PortSkinQueueCancel(PortSkinQueue *queue, int job);
// Main: cancels queued jobs, waits for running ones
// - every slot is free afterwards
// - returns the jobs cancelled
int PortSkinQueueEnd(PortSkinQueue *queue, unsigned long long *waited);

#endif
