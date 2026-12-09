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
// threadCreate model: refuse core 2, refuse all
bool refuseCore2;
bool refuseAll;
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

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

void Entry(void *) {}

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

extern "C" Thread threadCreate(ThreadFunc, void *, size_t stack_size, int prio, int core_id, bool detached)
{
    if (createCalls < 4) {
        createCores[createCalls] = core_id;
        createStacks[createCalls] = stack_size;
        createPriorities[createCalls] = prio;
        createDetached[createCalls] = detached;
    }
    createCalls++;
    if (refuseAll || (refuseCore2 && core_id == 2))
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
    new3ds = false;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_READER, Entry, NULL, 0x10000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 0);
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
    CHECK(markerReads == 0);
    new3dsResult = 0;
}

void Granted()
{
    Reset();
    new3ds = true;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_MIXER, Entry, &watermark, 0x4000, 0x2f, false, &watermark);
    CHECK(thread == FAKE_THREAD);
    CHECK(createCalls == 1);
    CHECK(createCores[0] == 2);
    CHECK(createStacks[0] == 0x4000);
    CHECK(createPriorities[0] == 0x2f);
    CHECK(!createDetached[0]);
    CHECK(prepareCalls == 0);
    CHECK(markerReads == 1);
    CHECK(PortThreadCore(PORT_THREAD_MIXER) == 2);
    CHECK(strcmp(lastEvent, "thread: mixer on core 2 priority 0x2f") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk -") == 0);

    // A lower priority stays on core 2
    Reset();
    PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, &watermark);
    CHECK(createCores[0] == 2);
    CHECK(createPriorities[0] == 0x31);
    CHECK(strcmp(lastEvent, "thread: stream on core 2 priority 0x31") == 0);
    // A higher one is kept on core 0
    Reset();
    new3ds = false;
    PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x28, true, &watermark);
    CHECK(createPriorities[0] == 0x28);
    new3ds = true;
}

void Refused()
{
    Reset();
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
    refuseCore2 = false;
}

void Failed()
{
    Reset();
    refuseAll = true;
    PortWorkerStackWatermark watermark;
    Thread thread = PortThreadCreate(PORT_THREAD_STREAM, Entry, NULL, 0x20000, 0x31, true, &watermark);
    CHECK(thread == NULL);
    CHECK(createCalls == 2);
    CHECK(PortThreadCore(PORT_THREAD_STREAM) == -1);
    CHECK(strcmp(lastEvent, "thread: stream not started") == 0);
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk -") == 0);
    refuseAll = false;
}

// task-6.43: core 2 or nothing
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
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk -") == 0);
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
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk 2") == 0);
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
    // task-6.43: skin worker, one 4 ms job
    start = PortThreadsNow();
    hostTick += SYSCLOCK_ARM11 / 250;
    PortThreadsBusy(PORT_THREAD_SKIN, start);

    lastReport[0] = '\0';
    PortThreadsInterval(SYSCLOCK_ARM11, false);
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk 2\nbusy %: mix 0.9 cd 0.1 ogg 0.0 sk 0.3") == 0);
    CHECK(lastReport[0] == '\0');

    // Drained: the next interval starts at zero
    PortThreadsInterval(SYSCLOCK_ARM11, true);
    CHECK(strcmp(screenText, "cores: mix 2 cd 0 ogg - sk 2\nbusy %: mix 0.0 cd 0.0 ogg 0.0 sk 0.0") == 0);
    // Two seconds: per-second figures halve
    CHECK(strcmp(lastReport, "threads: mixer core=2 busy=4999us/s wakes=1.0/s; reader core=0 busy=999us/s "
                             "wakes=0.5/s; stream core=-1 busy=0us/s wakes=0.0/s; skin core=2 busy=1999us/s "
                             "wakes=0.5/s") == 0);

    // The log sums restart after a log line
    lastReport[0] = '\0';
    PortThreadsInterval(SYSCLOCK_ARM11, true);
    CHECK(strcmp(lastReport, "threads: mixer core=2 busy=0us/s wakes=0.0/s; reader core=0 busy=0us/s "
                             "wakes=0.0/s; stream core=-1 busy=0us/s wakes=0.0/s; skin core=2 busy=0us/s "
                             "wakes=0.0/s") == 0);
}

void Marker()
{
    Reset();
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
    CHECK(markerReads == 1);
    // task-6.43: the marker keeps skinning off core 2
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
        Refused();
        Failed();
        Core2Only();
        Busy();
    }
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("threads_3ds: all checks passed\n");
    return 0;
}
