#include "threads_3ds.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"

namespace {

int failures;
// Console model answers
bool new3ds = true;
Result new3dsResult = 0;
bool markerPresent;
int markerReads;
// threadCreate model: refuse core 1, refuse core 2, refuse all
bool refuseCore1;
bool refuseCore2;
bool refuseAll;
int core1LimitCalls;
uint32_t lastCore1LimitPercent;
int core1LimitResult;
int createCalls;
int createCores[4];
size_t createStacks[4];
int createPriorities[4];
bool createDetached[4];
// Prepare calls between the two tries
int prepareCalls;
int prepareAtCall;
size_t prepareBytes;
PortWorkerStackWatermark *prepareWatermark;
char lastEvent[160];
char lastReport[320];
char screenText[160];
u64 hostTick;
struct Thread_tag *const FAKE_THREAD = (struct Thread_tag *)0x1000;
// Capacity of simulated ending threads for reaping and join tests
const int ENDING_THREADS = 20;
// Not negative: R_FAILED misses it
const Result WAIT_TIMED_OUT = 0x09401BFE;
const Result INVALID_HANDLE = (Result)0xD8E007F7;
s64 lastTimeout;
int lockDepth;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

void Entry(void *) {}

int FakeCore1Limit(uint32_t percent)
{
    core1LimitCalls++;
    lastCore1LimitPercent = percent;
    return core1LimitResult;
}

void Reset()
{
    createCalls = 0;
    prepareCalls = 0;
    prepareAtCall = -1;
    prepareBytes = 0;
    prepareWatermark = NULL;
    lastEvent[0] = '\0';
}

}  // namespace

// Model libctru and kernel thread state transitions during exit:
// - finished: set by threadExit before the exit
// - ended: the kernel handle is signaled
// - stored: the creator wrote the handle after the svc
struct Thread_tag {
    bool finished;
    bool ended;
    int freed;
    bool stored;
};

namespace {

Thread_tag ending[ENDING_THREADS];

void ResetEnding()
{
    for (int i = 0; i < ENDING_THREADS; i++) {
        ending[i].finished = false;
        ending[i].ended = false;
        ending[i].freed = 0;
        ending[i].stored = true;
    }
}

}  // namespace

// libctru: ~0 once finished is set
// - returns 0 until the creator thread stores the handle
extern "C" Handle threadGetHandle(Thread thread)
{
    if (thread->finished)
        return ~(Handle)0;
    return thread->stored ? (Handle)(thread - ending) + 1 : 0;
}

// Signaled only once the kernel ended the thread
// - an infinite wait outlasts the worker thread exit
extern "C" Result svcWaitSynchronization(Handle handle, s64 nanoseconds)
{
    lastTimeout = nanoseconds;
    CHECK(handle >= 1 && handle <= (Handle)ENDING_THREADS);
    if (handle < 1 || handle > (Handle)ENDING_THREADS)
        return INVALID_HANDLE;
    if (nanoseconds < 0 && ending[handle - 1].finished)
        ending[handle - 1].ended = true;
    return ending[handle - 1].ended ? 0 : WAIT_TIMED_OUT;
}

// A free before the end would pull its running stack
extern "C" void threadFree(Thread thread)
{
    CHECK(thread->finished);
    CHECK(thread->ended);
    thread->freed++;
}

extern "C" void LightLock_Init(LightLock *) {}
extern "C" void LightLock_Lock(LightLock *) { lockDepth++; }
extern "C" void LightLock_Unlock(LightLock *) { lockDepth--; }

extern "C" Thread threadCreate(ThreadFunc, void *, size_t stack_size, int prio, int core_id, bool detached)
{
    if (createCalls < 4) {
        createCores[createCalls] = core_id;
        createStacks[createCalls] = stack_size;
        createPriorities[createCalls] = prio;
        createDetached[createCalls] = detached;
    }
    createCalls++;
    if (refuseAll || (refuseCore1 && core_id == 1) || (refuseCore2 && core_id == 2))
        return NULL;
    return FAKE_THREAD;
}

extern "C" Result APT_CheckNew3DS(bool *out)
{
    *out = new3ds;
    return new3dsResult;
}

extern "C" u64 svcGetSystemTick() { return hostTick; }

extern "C" void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *watermark, size_t stackBytes)
{
    prepareCalls++;
    prepareAtCall = createCalls;
    prepareBytes = stackBytes;
    prepareWatermark = watermark;
}

bool PortTestCore0Requested()
{
    markerReads++;
    return markerPresent;
}

void PortDiagEvent(const char *event, const char *detail)
{
    snprintf(lastEvent, sizeof(lastEvent), "%s: %s", event, detail ? detail : "");
}

void PortDiagReport(const char *event, const char *detail)
{
    snprintf(lastReport, sizeof(lastReport), "%s: %s", event, detail ? detail : "");
}

void PortDiagScreenThreads(const char *text)
{
    snprintf(screenText, sizeof(screenText), "%s", text ? text : "");
}

namespace {

void OldConsole()
{
    Reset();
    core1LimitCalls = 0;
    core1LimitResult = 0;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    new3ds = false;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 0);
    CHECK(core1LimitCalls == 0);
    CHECK(prepareCalls == 0);
    CHECK(markerReads == 0);
    CHECK(PortThreadCore(PORT_THREAD_READER) == 0);
    CHECK(strcmp(lastEvent, "thread: reader on core 0 priority 0x2f, not a New 3DS") == 0);
    CHECK(strcmp(screenText, "cores: mix - cd 0 ogg - sk -") == 0);

    // A failed check counts as an Old 3DS
    Reset();
    new3ds = true;
    new3dsResult = -1;
    PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 0);
    CHECK(core1LimitCalls == 0);
    CHECK(markerReads == 0);
    new3dsResult = 0;
}

void Granted()
{
    Reset();
    core1LimitCalls = 0;
    lastCore1LimitPercent = 0;
    core1LimitResult = 0;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    new3ds = true;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_MIXER, Entry, &watermark, 0x4000, 0x2d, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 2);
    CHECK(createStacks[0] == 0x4000);
    CHECK(createPriorities[0] == 0x2d);
    CHECK(!createDetached[0]);
    CHECK(core1LimitCalls == 0);
    CHECK(prepareCalls == 0);
    CHECK(markerReads == 1);
    CHECK(PortThreadCore(PORT_THREAD_MIXER) == 2);
    CHECK(strcmp(lastEvent, "thread: mixer on core 2 priority 0x2d") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk -") == 0);

    // Reader requests Core 1 with 30% limit once on New 3DS.
    Reset();
    thread = PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 1);
    CHECK(createPriorities[0] == 0x2f);
    CHECK(core1LimitCalls == 1);
    CHECK(lastCore1LimitPercent == 30u);
    CHECK(PortThreadCore(PORT_THREAD_READER) == 1);
    CHECK(strcmp(lastEvent, "thread: reader on core 1 priority 0x2f") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg - sk -") == 0);

    // Stream reuses the cached Core 1 grant without re-calling APT.
    Reset();
    thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 1);
    CHECK(createPriorities[0] == 0x31);
    CHECK(core1LimitCalls == 1);
    CHECK(PortThreadCore(PORT_THREAD_STREAM) == 1);
    CHECK(strcmp(lastEvent, "thread: stream on core 1 priority 0x31") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg 1 sk -") == 0);

    // A higher priority is kept on core 0 on Old 3DS.
    Reset();
    new3ds = false;
    PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x28, true, &watermark);
    CHECK(createCores[0] == 0);
    CHECK(createPriorities[0] == 0x28);
    new3ds = true;
}

void Core1Fallback()
{
    PortWorkerStackWatermark watermark;

    // Limit denied: skip Core 1 creation and fall back cleanly to Core 2.
    Reset();
    core1LimitCalls = 0;
    lastCore1LimitPercent = 0;
    core1LimitResult = -1;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    Thread thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x2e, true, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(core1LimitCalls == 1);
    CHECK(lastCore1LimitPercent == 30u);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 2);
    CHECK(createPriorities[0] == 0x2e);
    CHECK(prepareCalls == 0);
    CHECK(PortThreadCore(PORT_THREAD_STREAM) == 2);
    CHECK(strcmp(lastEvent, "thread: stream on core 2 priority 0x2e, core 1 limit refused") == 0);

    // Cached limit denial avoids retrying APT on subsequent Core 1 requests.
    Reset();
    thread = PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(core1LimitCalls == 1);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 2);
    CHECK(PortThreadCore(PORT_THREAD_READER) == 2);
    CHECK(strcmp(lastEvent, "thread: reader on core 2 priority 0x2f, core 1 limit refused") == 0);

    // Limit granted but Core 1 threadCreate refused: re-arm watermark and retry on Core 2.
    Reset();
    core1LimitCalls = 0;
    core1LimitResult = 0;
    refuseCore1 = true;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    thread = PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(core1LimitCalls == 1);
    CHECK(createCalls == 2);
    CHECK(createCores[0] == 1);
    CHECK(createCores[1] == 2);
    CHECK(createPriorities[1] == 0x2f);
    CHECK(prepareCalls == 1);
    CHECK(prepareAtCall == 1);
    CHECK(prepareBytes == 0x10000);
    CHECK(prepareWatermark == &watermark);
    CHECK(PortThreadCore(PORT_THREAD_READER) == 2);
    CHECK(strcmp(lastEvent, "thread: reader on core 2 priority 0x2f, core 1 refused") == 0);

    // Without a watermark, retrying on Core 2 does not call prepare.
    Reset();
    thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x2e, true, NULL);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 2);
    CHECK(createCores[0] == 1);
    CHECK(createCores[1] == 2);
    CHECK(prepareCalls == 0);

    // Both Core 1 and Core 2 refused: fall back to Core 0 with priority cap.
    Reset();
    refuseCore2 = true;
    thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 3);
    CHECK(createCores[0] == 1);
    CHECK(createCores[1] == 2);
    CHECK(createCores[2] == 0);
    CHECK(createPriorities[0] == 0x31);
    CHECK(createPriorities[1] == 0x31);
    CHECK(createPriorities[2] == 0x2f);
    CHECK(prepareCalls == 2);
    CHECK(prepareAtCall == 2);
    CHECK(PortThreadCore(PORT_THREAD_STREAM) == 0);
    CHECK(strcmp(lastEvent, "thread: stream on core 0 priority 0x2f, core 2 refused") == 0);

    refuseCore1 = false;
    refuseCore2 = false;
}

void Refused()
{
    Reset();
    core1LimitResult = -1;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    refuseCore2 = true;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 2);
    CHECK(createCores[0] == 2);
    CHECK(createCores[1] == 0);
    CHECK(createStacks[1] == 0x20000);
    // Core 2 keeps 0x31; core 0 runs above main
    CHECK(createPriorities[0] == 0x31);
    CHECK(createPriorities[1] == 0x2f);
    CHECK(createDetached[1]);
    // Re-armed after the first try, before the second
    CHECK(prepareCalls == 1);
    CHECK(prepareAtCall == 1);
    CHECK(prepareBytes == 0x20000);
    CHECK(prepareWatermark == &watermark);
    // The marker is read once
    CHECK(markerReads == 1);
    CHECK(PortThreadCore(PORT_THREAD_STREAM) == 0);
    CHECK(strcmp(lastEvent, "thread: stream on core 0 priority 0x2f, core 2 refused") == 0);

    // Without a watermark nothing is re-armed
    Reset();
    PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, NULL);
    CHECK(createCalls == 2);
    CHECK(prepareCalls == 0);

    // Mixer also falls back directly from Core 2 to Core 0 without touching Core 1.
    Reset();
    core1LimitCalls = 0;
    core1LimitResult = 0;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    thread = PortThreadCreate(PORT_THREAD_MIXER, Entry, NULL, 0x4000, 0x2d, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(core1LimitCalls == 0);
    CHECK(createCalls == 2);
    CHECK(createCores[0] == 2);
    CHECK(createCores[1] == 0);
    CHECK(PortThreadCore(PORT_THREAD_MIXER) == 0);

    refuseCore2 = false;
    // Restore mixer on Core 2 and reader on Core 1 for subsequent tests.
    Reset();
    PortThreadCreate(PORT_THREAD_MIXER, Entry, NULL, 0x4000, 0x2d, false, &watermark);
    PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
}

void Failed()
{
    Reset();
    core1LimitResult = 0;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    refuseAll = true;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, &watermark);
    CHECK(thread == NULL);
    CHECK(createCalls == 3);
    CHECK(createCores[0] == 1);
    CHECK(createCores[1] == 2);
    CHECK(createCores[2] == 0);
    CHECK(PortThreadCore(PORT_THREAD_STREAM) == -1);
    CHECK(strcmp(lastEvent, "thread: stream not started") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg - sk -") == 0);
    // Out-of-range thread ids fail cleanly without array indexing.
    CHECK(PortThreadCreate(PORT_THREADS, Entry, NULL, 0x4000, 0x30, false, &watermark) == NULL);
    CHECK(PortThreadCore(PORT_THREADS) == -1);
    refuseAll = false;
}

// Verify core-2-only thread creation fails cleanly when core 2 unavailable
void Core2Only()
{
    Reset();
    new3ds = false;
    PortWorkerStackWatermark watermark;
    CHECK(PortThreadCreateCore2Only(PORT_THREAD_SKIN, Entry, NULL, 0x4000, 0x30, false, &watermark) == NULL);
    CHECK(createCalls == 0);
    CHECK(PortThreadCore(PORT_THREAD_SKIN) == -1);
    CHECK(strcmp(lastEvent, "thread: skin not started, not a New 3DS") == 0);

    // Refused: no core 0 retry
    Reset();
    new3ds = true;
    refuseCore2 = true;
    CHECK(PortThreadCreateCore2Only(PORT_THREAD_SKIN, Entry, NULL, 0x4000, 0x30, false, &watermark) == NULL);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 2);
    CHECK(PortThreadCore(PORT_THREAD_SKIN) == -1);
    CHECK(strcmp(lastEvent, "thread: skin not started, core 2 refused") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg - sk -") == 0);
    refuseCore2 = false;

    // Granted: core 2, priority kept
    Reset();
    Thread thread = PortThreadCreateCore2Only(PORT_THREAD_SKIN, Entry, NULL, 0x4000, 0x30, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 2);
    CHECK(createPriorities[0] == 0x30);
    CHECK(PortThreadCore(PORT_THREAD_SKIN) == 2);
    CHECK(strcmp(lastEvent, "thread: skin on core 2 priority 0x30") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg - sk 2") == 0);
}

void Busy()
{
    // Mixer: two 5 ms services; reader: one 2 ms
    hostTick = 1000;
    unsigned long long start = PortThreadsNow();
    CHECK(start == 1000);
    hostTick += SYSCLOCK_ARM11 / 200;
    PortThreadsBusy(PORT_THREAD_MIXER, start);
    start = PortThreadsNow();
    hostTick += SYSCLOCK_ARM11 / 200;
    PortThreadsBusy(PORT_THREAD_MIXER, start);
    start = PortThreadsNow();
    hostTick += SYSCLOCK_ARM11 / 500;
    PortThreadsBusy(PORT_THREAD_READER, start);
    // Record one 4 ms busy interval for the skinning worker
    start = PortThreadsNow();
    hostTick += SYSCLOCK_ARM11 / 250;
    PortThreadsBusy(PORT_THREAD_SKIN, start);
    // Out-of-range id is safely ignored.
    PortThreadsBusy(PORT_THREADS, start);

    lastReport[0] = '\0';
    PortThreadsInterval(SYSCLOCK_ARM11, false);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg - sk 2\nbusy %: mix 0.9 cd 0.1 ogg 0.0 sk 0.3") == 0);
    CHECK(lastReport[0] == '\0');

    // Drained: the next interval starts at zero
    PortThreadsInterval(SYSCLOCK_ARM11, true);
    CHECK(strcmp(screenText, "cores: mix 2 cd 1 ogg - sk 2\nbusy %: mix 0.0 cd 0.0 ogg 0.0 sk 0.0") == 0);
    // Two seconds: per-second figures halve
    CHECK(strcmp(lastReport, "threads: mixer core=2 busy=4999us/s wakes=1.0/s; reader core=1 busy=999us/s "
                             "wakes=0.5/s; stream core=-1 busy=0us/s wakes=0.0/s; skin core=2 busy=1999us/s "
                             "wakes=0.5/s") == 0);

    // The log sums restart after a log line
    lastReport[0] = '\0';
    PortThreadsInterval(SYSCLOCK_ARM11, true);
    CHECK(strcmp(lastReport, "threads: mixer core=2 busy=0us/s wakes=0.0/s; reader core=1 busy=0us/s "
                             "wakes=0.0/s; stream core=-1 busy=0us/s wakes=0.0/s; skin core=2 busy=0us/s "
                             "wakes=0.0/s") == 0);
}

// Retired threads are freed only after kernel marks them ended
// The thread's exit, as threadExit runs it
void End(Thread thread)
{
    thread->finished = true;
    thread->ended = true;
}

void Reaping()
{
    ResetEnding();
    Thread first = &ending[0];
    Thread second = &ending[1];
    Thread third = &ending[2];
    CHECK(!PortThreadRetire(NULL));
    CHECK(PortThreadRetire(first));
    CHECK(PortThreadRetire(second));
    CHECK(PortThreadRetire(third));
    // Finished but not ended: still running
    first->finished = true;
    PortThreadReap(NULL);
    CHECK(first->freed == 0);
    CHECK(second->freed == 0);
    CHECK(lastTimeout == 0);
    // The handle kept from before finished
    first->ended = true;
    End(second);
    PortThreadReap(NULL);
    CHECK(first->freed == 1);
    CHECK(second->freed == 1);
    CHECK(third->freed == 0);
    // Freed once, then off the list
    PortThreadReap(NULL);
    CHECK(first->freed == 1);
    CHECK(second->freed == 1);
    // A waited thread waits without a timeout
    End(third);
    PortThreadReap(third);
    CHECK(third->freed == 1);
    CHECK(lastTimeout == -1);
    // Not listed: nothing to wait for
    PortThreadReap(third);
    CHECK(third->freed == 1);
    CHECK(lockDepth == 0);

    // No wait could end: not stored, or finished
    ResetEnding();
    ending[0].stored = false;
    CHECK(!PortThreadRetire(&ending[0]));
    ending[1].finished = true;
    CHECK(!PortThreadRetire(&ending[1]));
    End(&ending[0]);
    End(&ending[1]);
    PortThreadReap(NULL);
    CHECK(ending[0].freed == 0);
    CHECK(ending[1].freed == 0);
    CHECK(lockDepth == 0);

    // A full list leaves the thread unfreed
    ResetEnding();
    for (int i = 0; i < 16; i++)
        CHECK(PortThreadRetire(&ending[i]));
    CHECK(!PortThreadRetire(&ending[16]));
    for (int i = 0; i < ENDING_THREADS; i++)
        End(&ending[i]);
    PortThreadReap(NULL);
    for (int i = 0; i < 16; i++)
        CHECK(ending[i].freed == 1);
    CHECK(ending[16].freed == 0);
    // Slots come back once freed
    ending[16].finished = false;
    CHECK(PortThreadRetire(&ending[16]));
    End(&ending[16]);
    PortThreadReap(NULL);
    CHECK(ending[16].freed == 1);
    CHECK(lockDepth == 0);
}

// Verify owner frees worker resources only after thread fully ends
void FreeAfterEnd()
{
    ResetEnding();
    // Read while running, then the stop
    Handle handle = threadGetHandle(&ending[0]);
    ending[0].finished = true;
    // threadJoin would return here, before the end
    CHECK(!ending[0].ended);
    CHECK(PortThreadFreeEnded(&ending[0], handle));
    CHECK(ending[0].ended);
    CHECK(ending[0].freed == 1);
    CHECK(lastTimeout == -1);
    // Read too late, or never stored: kept
    ending[1].finished = true;
    CHECK(!PortThreadFreeEnded(&ending[1], threadGetHandle(&ending[1])));
    ending[2].stored = false;
    CHECK(!PortThreadFreeEnded(&ending[2], threadGetHandle(&ending[2])));
    CHECK(!PortThreadFreeEnded(NULL, 1));
    CHECK(ending[1].freed == 0);
    CHECK(ending[2].freed == 0);
    CHECK(lockDepth == 0);
}

void Marker()
{
    Reset();
    core1LimitCalls = 0;
    core1LimitResult = 0;
    PortThreadsSetHostCore1Limit(FakeCore1Limit);
    new3ds = true;
    markerPresent = true;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_MIXER, Entry, NULL, 0x4000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 0);
    CHECK(prepareCalls == 0);
    CHECK(strcmp(lastEvent, "thread: mixer on core 0 priority 0x2f, core0-only test switch") == 0);
    PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(createCores[1] == 0);
    CHECK(core1LimitCalls == 0);
    CHECK(markerReads == 1);
    // Verify core0-only marker prevents core-2-only skinning worker creation
    CHECK(PortThreadCreateCore2Only(PORT_THREAD_SKIN, Entry, NULL, 0x4000, 0x30, false, &watermark) == NULL);
    CHECK(createCalls == 2);
    CHECK(strcmp(lastEvent, "thread: skin not started, core0-only test switch") == 0);
}

}  // namespace

int main(int argc, char **argv)
{
    // The marker is read once per process
    if (argc > 1 && strcmp(argv[1], "marker") == 0) {
        Marker();
    } else {
        OldConsole();
        Granted();
        Core1Fallback();
        Refused();
        Failed();
        Core2Only();
        Busy();
        Reaping();
        FreeAfterEnd();
    }
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("threads_3ds: all checks passed\n");
    return 0;
}
