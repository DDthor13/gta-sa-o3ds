#ifndef GTASA_3DS_THREADS_H
#define GTASA_3DS_THREADS_H

#include <stddef.h>
#include <stdint.h>

struct PortWorkerStackWatermark;
// libctru's Thread is a struct Thread_tag pointer
struct Thread_tag;

// task-8.9: port threads placed on core 2
// - each has a core and a busy-time account
enum PortThread {
    PORT_THREAD_MIXER,
    PORT_THREAD_READER,
    PORT_THREAD_STREAM,
    // task-6.43: skinning jobs, core 2 only
    PORT_THREAD_SKIN,
    PORT_THREADS
};

// Main thread: threadCreate on core 2, else core 0
// - core 2 only on a New 3DS
// - core 0 when core 2 is refused
// - on core 0 at most priority 0x2f
// - the user/core0-only marker skips core 2
// - re-arms the stack watermark for the retry
// - logs and shows the core it got
struct Thread_tag *PortThreadCreate(PortThread which, void (*entry)(void *), void *argument, size_t stackBytes,
                                    int priority, bool detached, PortWorkerStackWatermark *watermark);
// task-6.43: as above, but core 2 or nothing
// - NULL where PortThreadCreate would use core 0
struct Thread_tag *PortThreadCreateCore2Only(PortThread which, void (*entry)(void *), void *argument,
                                             size_t stackBytes, int priority, bool detached,
                                             PortWorkerStackWatermark *watermark);
// Core the thread runs on, -1 before creation
int PortThreadCore(PortThread which);

// task-6.63: non-detached threads, freed by another thread
// - libctru's detached exit frees the stack it runs on
// - the kernel handle signals only after the exit
// The ending thread lists itself; false: list full
// - keeps the handle: threadGetHandle fails once finished
// - the creator stores the handle after svcCreateThread returns
// - so the thread first passes a gate the creator held
// - false also for a handle not stored or finished
bool PortThreadRetire(struct Thread_tag *thread);
// Other threads: frees the listed threads that ended
// - waitFor, if listed, is waited for and freed
void PortThreadReap(struct Thread_tag *waitFor);

// task-6.66: the owner's free after its stop request
// - threadJoin returns once finished is set, before the exit
// - handle: threadGetHandle while the thread still runs
// - waits for the kernel's end, then frees
// false: handle 0 or ~0, the block stays allocated
bool PortThreadFreeEnded(struct Thread_tag *thread, uint32_t handle);

#ifdef GTASA_3DS_COUNTERS
// Tick read, not counted as counter overhead
unsigned long long PortThreadsNow();
// Any thread: one service from start to now
void PortThreadsBusy(PortThread which, unsigned long long start);
// Counters interval end, main thread
// - ticks: the interval's length
// - log: also write the 10 s log line
void PortThreadsInterval(unsigned long long ticks, bool log);
#else
static inline unsigned long long PortThreadsNow()
{
    return 0;
}
static inline void PortThreadsBusy(PortThread, unsigned long long) {}
static inline void PortThreadsInterval(unsigned long long, bool) {}
#endif

#endif
