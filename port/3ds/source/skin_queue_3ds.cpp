// Lock-free skinning job queue synchronizing producer and worker threads:
// - state changes are atomic, with full barriers
// - one-shot events: a stale signal only rechecks
#include "skin_queue_3ds.h"

namespace {

// Waits until the worker marks the job done
void WaitDone(PortSkinQueue *queue, int job, unsigned long long *waited)
{
    if (queue->state[job] != PORT_SKIN_JOB_RUNNING)
        return;
    unsigned long long start = svcGetSystemTick();
    while (queue->state[job] == PORT_SKIN_JOB_RUNNING)
        LightEvent_Wait(&queue->done);
    *waited += svcGetSystemTick() - start;
}

}  // namespace

void PortSkinQueueInit(PortSkinQueue *queue)
{
    for (int i = 0; i < PORT_SKIN_QUEUE_JOBS; i++)
        queue->state[i] = PORT_SKIN_JOB_FREE;
    queue->used = 0;
    LightEvent_Init(&queue->work, RESET_ONESHOT);
    LightEvent_Init(&queue->done, RESET_ONESHOT);
}

bool PortSkinQueueFull(const PortSkinQueue *queue)
{
    return queue->used >= PORT_SKIN_QUEUE_JOBS;
}

int PortSkinQueueReserve(PortSkinQueue *queue)
{
    if (PortSkinQueueFull(queue) || queue->state[queue->used] != PORT_SKIN_JOB_FREE)
        return -1;
    return queue->used++;
}

void PortSkinQueuePublish(PortSkinQueue *queue, int job)
{
    // Job data before state, and state visible before waking the worker
    __sync_synchronize();
    queue->state[job] = PORT_SKIN_JOB_QUEUED;
    __sync_synchronize();
    LightEvent_Signal(&queue->work);
}

int PortSkinQueueTake(PortSkinQueue *queue)
{
    for (int i = 0; i < PORT_SKIN_QUEUE_JOBS; i++) {
        if (queue->state[i] == PORT_SKIN_JOB_QUEUED &&
            __sync_bool_compare_and_swap(&queue->state[i], PORT_SKIN_JOB_QUEUED, PORT_SKIN_JOB_RUNNING))
            return i;
    }
    return -1;
}

void PortSkinQueueSleep(PortSkinQueue *queue)
{
    LightEvent_Wait(&queue->work);
}

void PortSkinQueueDone(PortSkinQueue *queue, int job)
{
    // Output before state, and state visible before waking the waiter
    __sync_synchronize();
    queue->state[job] = PORT_SKIN_JOB_DONE;
    __sync_synchronize();
    LightEvent_Signal(&queue->done);
}

bool PortSkinQueueJoin(PortSkinQueue *queue, int job, unsigned long long *waited)
{
    if (__sync_bool_compare_and_swap(&queue->state[job], PORT_SKIN_JOB_QUEUED, PORT_SKIN_JOB_RUNNING))
        return true;
    WaitDone(queue, job, waited);
    __sync_synchronize();
    return false;
}

void PortSkinQueueFinish(PortSkinQueue *queue, int job)
{
    queue->state[job] = PORT_SKIN_JOB_DONE;
}

bool PortSkinQueueCancel(PortSkinQueue *queue, int job)
{
    return __sync_bool_compare_and_swap(&queue->state[job], PORT_SKIN_JOB_QUEUED, PORT_SKIN_JOB_FREE);
}

int PortSkinQueueEnd(PortSkinQueue *queue, unsigned long long *waited)
{
    int cancelled = 0;
    for (int i = 0; i < queue->used; i++) {
        if (__sync_bool_compare_and_swap(&queue->state[i], PORT_SKIN_JOB_QUEUED, PORT_SKIN_JOB_FREE)) {
            cancelled++;
            continue;
        }
        WaitDone(queue, i, waited);
        __sync_synchronize();
        queue->state[i] = PORT_SKIN_JOB_FREE;
    }
    queue->used = 0;
    return cancelled;
}
