#include "threads_3ds.h"

#include <3ds.h>

#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"

bool PortTestCore0Requested();

namespace {

// Second application core of a New 3DS
const int CORE_2 = 2;
// Core 0 cap: above the polling 0x30 main thread
const int CORE_0_PRIORITY = 0x2f;
const char *const NAMES[PORT_THREADS] = {"mixer", "reader", "stream", "skin"};
// Bottom-screen labels
const char *const LABELS[PORT_THREADS] = {"mix", "cd", "ogg", "sk"};

int cores[PORT_THREADS] = {-1, -1, -1, -1};
// Marker state: 0 unread, 1 absent, 2 present
int core0Marker;

bool Core0Forced()
{
    if (!core0Marker)
        core0Marker = PortTestCore0Requested() ? 2 : 1;
    return core0Marker == 2;
}

// Cores row, then the busy row if given
void Show(const char *busy)
{
    char text[96];
    size_t used = (size_t)snprintf(text, sizeof(text), "cores:");
    for (int i = 0; i < PORT_THREADS && used < sizeof(text); i++) {
        if (cores[i] < 0)
            used += (size_t)snprintf(text + used, sizeof(text) - used, " %s -", LABELS[i]);
        else
            used += (size_t)snprintf(text + used, sizeof(text) - used, " %s %d", LABELS[i], cores[i]);
    }
    if (busy && used < sizeof(text))
        snprintf(text + used, sizeof(text) - used, "\n%s", busy);
    PortDiagScreenThreads(text);
}

// core0: retry on core 0 when core 2 fails
Thread Create(PortThread which, ThreadFunc entry, void *argument, size_t stackBytes, int priority, bool detached,
              PortWorkerStackWatermark *watermark, bool core0)
{
    // Why core 2 was not used
    const char *reason = NULL;
    bool new3ds = false;
    if (R_FAILED(APT_CheckNew3DS(&new3ds)) || !new3ds)
        reason = "not a New 3DS";
    else if (Core0Forced())
        reason = "core0-only test switch";

    Thread thread = NULL;
    if (!reason) {
        thread = threadCreate(entry, argument, stackBytes, priority, CORE_2, detached);
        if (!thread) {
            reason = "core 2 refused";
            // The failed try consumed the paint request
            if (watermark)
                PortMemoryWorkerStackPrepare(watermark, stackBytes);
        }
    }
    int core = CORE_2;
    if (!thread && core0) {
        core = 0;
        if (priority > CORE_0_PRIORITY)
            priority = CORE_0_PRIORITY;
        thread = threadCreate(entry, argument, stackBytes, priority, 0, detached);
    }

    char detail[96];
    if (!thread && !core0 && reason)
        snprintf(detail, sizeof(detail), "%s not started, %s", NAMES[which], reason);
    else if (!thread)
        snprintf(detail, sizeof(detail), "%s not started", NAMES[which]);
    else if (reason)
        snprintf(detail, sizeof(detail), "%s on core 0 priority 0x%x, %s", NAMES[which], priority, reason);
    else
        snprintf(detail, sizeof(detail), "%s on core 2 priority 0x%x", NAMES[which], priority);
    cores[which] = thread ? core : -1;
    PortDiagEvent("thread", detail);
    Show(NULL);
    return thread;
}

}  // namespace

Thread PortThreadCreate(PortThread which, ThreadFunc entry, void *argument, size_t stackBytes, int priority,
                        bool detached, PortWorkerStackWatermark *watermark)
{
    return Create(which, entry, argument, stackBytes, priority, detached, watermark, true);
}

Thread PortThreadCreateCore2Only(PortThread which, ThreadFunc entry, void *argument, size_t stackBytes, int priority,
                                 bool detached, PortWorkerStackWatermark *watermark)
{
    return Create(which, entry, argument, stackBytes, priority, detached, watermark, false);
}

int PortThreadCore(PortThread which)
{
    return cores[which];
}

namespace {

// Retired threads awaiting kernel exit before threadFree can run:
// - kernel handle is captured while running because threadGetHandle returns ~0 once finished
// - higher-priority workers may run before the creator stores the handle
struct RetiredThread {
    Thread thread;
    Handle handle;
};
const int RETIRED_SLOTS = 16;
LightLock retiredLock;
RetiredThread retired[RETIRED_SLOTS];

// Frees the thread once the kernel ended it
bool FreeEnded(const RetiredThread &entry, s64 timeoutNs)
{
    // Not threadJoin: it trusts the flag set before exit
    // - a timeout is 0x09401BFE, not a failure code
    if (svcWaitSynchronization(entry.handle, timeoutNs) != 0)
        return false;
    threadFree(entry.thread);
    return true;
}

}  // namespace

bool PortThreadRetire(Thread thread)
{
    if (!thread)
        return false;
    RetiredThread entry = {thread, threadGetHandle(thread)};
    // No wait could end on these
    // - 0: the creator has not stored it yet
    // - ~0: finished already set
    if (entry.handle == 0 || entry.handle == ~(Handle)0)
        return false;
    bool listed = false;
    LightLock_Lock(&retiredLock);
    for (int i = 0; i < RETIRED_SLOTS && !listed; i++) {
        if (!retired[i].thread) {
            retired[i] = entry;
            listed = true;
        }
    }
    LightLock_Unlock(&retiredLock);
    return listed;
}

void PortThreadReap(Thread waitFor)
{
    RetiredThread waited = {NULL, 0};
    LightLock_Lock(&retiredLock);
    for (int i = 0; i < RETIRED_SLOTS; i++) {
        if (!retired[i].thread)
            continue;
        if (retired[i].thread == waitFor) {
            waited = retired[i];
            retired[i].thread = NULL;
        } else if (FreeEnded(retired[i], 0)) {
            retired[i].thread = NULL;
        }
    }
    LightLock_Unlock(&retiredLock);
    // Listed, so only its exit remains
    if (waited.thread)
        FreeEnded(waited, -1);
}

bool PortThreadFreeEnded(Thread thread, uint32_t handle)
{
    if (!thread || handle == 0 || handle == ~(uint32_t)0)
        return false;
    RetiredThread entry = {thread, (Handle)handle};
    return FreeEnded(entry, -1);
}

#ifdef GTASA_3DS_COUNTERS

namespace {

// Padded per thread to keep worker counters on separate cache lines.
struct ThreadStat {
    volatile unsigned busyUs;
    volatile unsigned wakes;
} __attribute__((aligned(32)));

typedef char ThreadStatSizeCheck[sizeof(ThreadStat) == 32 ? 1 : -1] __attribute__((unused));

// Added by each thread, drained per interval
ThreadStat threadStats[PORT_THREADS];
// Sums for the log line, main thread
unsigned long long loggedUs[PORT_THREADS];
unsigned long long loggedWakes[PORT_THREADS];
unsigned long long loggedTicks;

unsigned long long TicksToUs(unsigned long long ticks)
{
    return ticks * 1000000ULL / SYSCLOCK_ARM11;
}

}  // namespace

unsigned long long PortThreadsNow()
{
    return svcGetSystemTick();
}

void PortThreadsBusy(PortThread which, unsigned long long start)
{
    __sync_fetch_and_add(&threadStats[which].busyUs, (unsigned)TicksToUs(svcGetSystemTick() - start));
    __sync_fetch_and_add(&threadStats[which].wakes, 1u);
}

void PortThreadsInterval(unsigned long long ticks, bool log)
{
    unsigned long long intervalUs = TicksToUs(ticks);
    char busy[64];
    size_t used = (size_t)snprintf(busy, sizeof(busy), "busy %%:");
    for (int i = 0; i < PORT_THREADS; i++) {
        unsigned threadUs = __sync_lock_test_and_set(&threadStats[i].busyUs, 0u);
        loggedUs[i] += threadUs;
        loggedWakes[i] += __sync_lock_test_and_set(&threadStats[i].wakes, 0u);
        // Tenths of a percent of one core
        unsigned long tenths = intervalUs ? (unsigned long)(threadUs * 1000ULL / intervalUs) : 0;
        if (used < sizeof(busy))
            used += (size_t)snprintf(busy + used, sizeof(busy) - used, " %s %lu.%lu", LABELS[i], tenths / 10,
                                     tenths % 10);
    }
    loggedTicks += ticks;
    Show(busy);
    if (!log)
        return;

    // Per second: core, busy microseconds, wakes
    unsigned long long loggedTotalUs = TicksToUs(loggedTicks);
    char detail[240];
    used = 0;
    for (int i = 0; i < PORT_THREADS && used < sizeof(detail); i++) {
        unsigned long perSecond = loggedTotalUs ? (unsigned long)(loggedUs[i] * 1000000ULL / loggedTotalUs) : 0;
        unsigned long wakeTenths = loggedTotalUs ? (unsigned long)(loggedWakes[i] * 10000000ULL / loggedTotalUs) : 0;
        used += (size_t)snprintf(detail + used, sizeof(detail) - used, "%s%s core=%d busy=%luus/s wakes=%lu.%lu/s",
                                 i ? "; " : "", NAMES[i], cores[i], perSecond, wakeTenths / 10, wakeTenths % 10);
        loggedUs[i] = 0;
        loggedWakes[i] = 0;
    }
    loggedTicks = 0;
    PortDiagReport("threads", detail);
}

#endif
