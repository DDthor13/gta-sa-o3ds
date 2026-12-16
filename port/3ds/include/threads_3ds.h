#ifndef GTASA_3DS_THREADS_H
#define GTASA_3DS_THREADS_H

#include <stddef.h>
#include <stdint.h>

struct PortWorkerStackWatermark;
// libctru's Thread is a struct Thread_tag pointer
struct Thread_tag;

// Port worker threads scheduled across cores 1 and 2 with per-thread busy-time accounting.
enum PortThread {
    PORT_THREAD_MIXER,
    PORT_THREAD_READER,
    PORT_THREAD_STREAM,
    // Skinning worker pinned exclusively to core 2.
    PORT_THREAD_SKIN,
    PORT_THREADS
};

// Main thread: places I/O workers on core 1, mixer on core 2, with fallback:
// - core 1 requests a 30% app CPU time limit once on New 3DS
// - reader and stream fall back from core 1 to core 2, then core 0
// - mixer falls back from core 2 to core 0
// - on core 0 at most priority 0x2f
// - the user/core0-only marker skips cores 1 and 2
// - re-arms the stack watermark before each retry
// - logs and shows the core it got
struct Thread_tag *PortThreadCreate(PortThread which, void (*entry)(void *), void *argument, size_t stackBytes,
                                    int priority, bool detached, PortWorkerStackWatermark *watermark);
// Create worker strictly on core 2, returning NULL instead of falling back to core 0.
struct Thread_tag *PortThreadCreateCore2Only(PortThread which, void (*entry)(void *), void *argument,
                                             size_t stackBytes, int priority, bool detached,
                                             PortWorkerStackWatermark *watermark);
// Core the thread runs on, -1 before creation
int PortThreadCore(PortThread which);

typedef void (*PortAudioMixerTickFn)(void *context);
#ifdef __cplusplus
extern "C" {
#endif
// Register or clear the callback invoked on each mixer service wake.
void PortAudioSetMixerTickCallback(PortAudioMixerTickFn callback, void *context);
#ifdef __cplusplus
}
#endif

#ifndef __3DS__
// Install a host-test hook overriding Core 1 limit requests and reset state.
void PortThreadsSetHostCore1Limit(int (*hook)(uint32_t percent));
#endif

// Enqueue a finished non-detached thread for deferred freeing by another thread:
// - avoids libctru's detached exit freeing its own active stack
// - returns false if the retirement list is full or the handle is unavailable
bool PortThreadRetire(struct Thread_tag *thread);
// Other threads: frees the listed threads that ended
// - waitFor, if listed, is waited for and freed
void PortThreadReap(struct Thread_tag *waitFor);

// Wait on the captured kernel handle until thread exit finishes, then free the struct:
// - returns false without freeing if the handle is 0 or ~0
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
