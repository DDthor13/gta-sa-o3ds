#include <3ds.h>

#include "diagnostics_3ds.h"
#include "heap_rescue_3ds.h"
#include "memory_3ds.h"

#include <stdio.h>

extern "C" void *__wrap_malloc(size_t size);
void psFatalErrorMessage(const char *message);

namespace {

const int MAX_EVICTIONS = 32;
// Freed beyond the request, since freed blocks are rarely adjacent.
const size_t EVICTION_SPARE_BYTES = 64 * 1024;
const uint32_t REPORT_INTERVAL_MS = 10000;
const int64_t WORKER_SLEEP_NS = 50 * 1000 * 1000;
// Ten seconds for a main thread that is loading or waits for this worker.
const int WORKER_SLEEPS = 200;

const char MESSAGE[] = "The game has run out of memory\n"
                       "and has to close.\n"
                       "\n"
                       "Your last saved game is safe.\n"
                       "Progress made since then is lost.\n"
                       "\n"
                       "Start the game again and load your save.";

// Main thread only.
PortHeapEvictOne evictor;
unsigned int requiredDepth;
uint32_t loggedFailures;
uint32_t lastPollReportMs;

// Failures counted by the allocator that PortHeapShort dealt with itself.
uint32_t rescueFailures;
bool guardDue;
bool workerWaits;
bool messageShown;
uint32_t lastRescueReportMs;

struct Rescue {
    size_t size;
    uint32_t need;
    bool onMain;
    int evicted;
    const char *reserve;
};

bool ReportDue(uint32_t *lastReportMs)
{
    uint32_t now = (uint32_t)osGetTime() | 1u;
    uint32_t last = __atomic_load_n(lastReportMs, __ATOMIC_ACQUIRE);
    if (last && now - last < REPORT_INTERVAL_MS)
        return false;
    return __atomic_compare_exchange_n(lastReportMs, &last, now, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

// Formats into the stack and a static queue, so logging takes no heap.
void Report(const Rescue &rescue, const char *result)
{
    if (PortDiagHeldHere())
        return;
    static const char *const needNames[] = {"game", "optional", "renderware", "new"};
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    char detail[256];
    snprintf(detail, sizeof(detail),
             "size=%lu for=%s thread=%s evicted=%d reserve=%s used=%lu free=%lu unclaimed=%lu linearFree=%lu "
             "failed=%u result=%s",
             (unsigned long)rescue.size, needNames[rescue.need & 3u], rescue.onMain ? "main" : "worker",
             rescue.evicted, rescue.reserve, (unsigned long)PortMemoryHeapUsed(),
             (unsigned long)usage.freeHeap, (unsigned long)PortMemoryHeapUnclaimed(),
             (unsigned long)usage.freeLinear, usage.failedAllocations, result);
    PortDiagEvent("memory short", detail);
}

int EvictFor(size_t size)
{
    PortHeapEvictOne evictOne = evictor;
    if (!evictOne || requiredDepth)
        return 0;
    // Cleared for the pass: an allocation failing inside it must not start another.
    evictor = NULL;
    const uint64_t before = PortMemoryHeapUsed();
    int evicted = 0;
    while (evicted < MAX_EVICTIONS && PortMemoryHeapUsed() + (uint64_t)size + EVICTION_SPARE_BYTES > before &&
           evictOne(NULL))
        evicted++;
    PortRenderReleaseDeferred();
    evictor = evictOne;
    return evicted;
}

void ShowMessage()
{
    __atomic_store_n(&messageShown, true, __ATOMIC_RELEASE);
    psFatalErrorMessage(MESSAGE);
}

// The screens belong to the main thread, so a worker waits for it to show the message.
void WaitForMessage()
{
    __atomic_store_n(&workerWaits, true, __ATOMIC_RELEASE);
    for (int slept = 0; slept < WORKER_SLEEPS; slept++) {
        svcSleepThread(WORKER_SLEEP_NS);
        while (__atomic_load_n(&messageShown, __ATOMIC_ACQUIRE))
            svcSleepThread(WORKER_SLEEP_NS);
    }
    if (!PortDiagHeldHere())
        PortDiagFlush();
}

}  // namespace

PortHeapEvictScope::PortHeapEvictScope(PortHeapEvictOne evictOne) : previous(evictor)
{
    evictor = evictOne;
}

PortHeapEvictScope::~PortHeapEvictScope()
{
    evictor = previous;
}

PortHeapRequiredScope::PortHeapRequiredScope()
{
    requiredDepth++;
}

PortHeapRequiredScope::~PortHeapRequiredScope()
{
    requiredDepth--;
}

void *PortHeapShort(size_t size, uint32_t need)
{
    if (need == PORT_MEMORY_OPTIONAL)
        return NULL;

    Rescue rescue = {size, need, threadGetCurrent() == NULL, 0, "held"};
    if (PortMemoryDecoderRefuses(size)) {
        if (need == PORT_MEMORY_NEW)
            Report(rescue, "decoder budget");
        return NULL;
    }
    if (__atomic_load_n(&messageShown, __ATOMIC_ACQUIRE)) {
        if (!rescue.onMain)
            WaitForMessage();
        return NULL;
    }
    if (need == PORT_MEMORY_RETRIED && rescue.onMain && requiredDepth)
        need = PORT_MEMORY_REQUIRED;

    if (rescue.onMain)
        rescue.evicted = EvictFor(size);
    if (need != PORT_MEMORY_RETRIED)
        rescue.reserve = PortMemoryReserveRelease() ? "released" : "gone";
    __atomic_store_n(&guardDue, true, __ATOMIC_RELEASE);

    // The plain allocator, which returns NULL instead of coming back here.
    void *memory = __wrap_malloc(size);
    __atomic_add_fetch(&rescueFailures, memory ? 1u : 2u, __ATOMIC_ACQ_REL);
    if (memory) {
        // Evicted files may leave room for the next failure of the same load.
        if (rescue.evicted)
            PortMemoryReserveRefill();
        if (ReportDue(&lastRescueReportMs))
            Report(rescue, "retry worked");
        return memory;
    }
    if (need == PORT_MEMORY_RETRIED) {
        if (ReportDue(&lastRescueReportMs))
            Report(rescue, "load given up");
        return NULL;
    }
    Report(rescue, "message");
    if (rescue.onMain)
        ShowMessage();
    else
        WaitForMessage();
    return NULL;
}

void PortHeapPoll()
{
    if (__atomic_load_n(&workerWaits, __ATOMIC_ACQUIRE))
        ShowMessage();

    size_t lastBytes;
    uint32_t failures = PortMemoryFailedCount(&lastBytes) - __atomic_load_n(&rescueFailures, __ATOMIC_ACQUIRE);
    // Signed, since a worker's rescue may be between the two counters.
    if ((int32_t)(failures - loggedFailures) <= 0 || !ReportDue(&lastPollReportMs))
        return;
    char detail[96];
    snprintf(detail, sizeof(detail), "failed=%lu new=%lu lastSize=%lu result=handled by the caller",
             (unsigned long)failures, (unsigned long)(failures - loggedFailures), (unsigned long)lastBytes);
    loggedFailures = failures;
    PortDiagEvent("memory short", detail);
}

bool PortHeapGuardDue()
{
    return __atomic_exchange_n(&guardDue, false, __ATOMIC_ACQ_REL);
}
