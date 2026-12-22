#include "heap_rescue_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"

#include <3ds.h>

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;
#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

const size_t KIB = 1024;

// Model heap: an allocation succeeds when it fits into the free bytes
size_t freeBytes;
size_t usedBytes;
size_t reserveBytes;
uint32_t failedCount;
size_t lastFailedBytes;
int allocations;
char block[1];

bool decoderRefuses;
bool onWorker;
bool holdsLog;
int unusedFiles;
size_t fileBytes;
int evictions;
int releases;
bool allocateInsideEviction;

int events;
char lastEvent[64];
char lastDetail[512];
int messages;
char lastMessage[512];
int flushes;
int sleeps;
bool pollWhileSleeping;
jmp_buf messageEnd;
bool leaveAtMessage;
uint64_t clockMs = 1000;

void Reset(size_t available)
{
    // Past the report interval, so every case may log
    clockMs += 60000;
    freeBytes = available;
    usedBytes = 40 * 1024 * KIB;
    reserveBytes = 128 * KIB;
    decoderRefuses = onWorker = holdsLog = allocateInsideEviction = false;
    unusedFiles = 0;
    fileBytes = 0;
    allocations = evictions = releases = events = messages = flushes = sleeps = 0;
    pollWhileSleeping = leaveAtMessage = false;
    lastEvent[0] = lastDetail[0] = lastMessage[0] = '\0';
    PortHeapGuardDue();
}

// The failed first attempt of PortMemoryMalloc, followed by its call to the rescue
void *AllocateFor(size_t size, uint32_t need);

bool EvictOne(void *)
{
    if (allocateInsideEviction) {
        int before = evictions;
        CHECK(AllocateFor(1024 * KIB, PORT_MEMORY_RETRIED) == NULL);
        CHECK(evictions == before);
    }
    if (!unusedFiles)
        return false;
    unusedFiles--;
    evictions++;
    freeBytes += fileBytes;
    usedBytes -= fileBytes;
    return true;
}

}  // namespace

extern "C" void *__wrap_malloc(size_t size)
{
    allocations++;
    if (size > freeBytes) {
        failedCount++;
        lastFailedBytes = size;
        return NULL;
    }
    return block;
}

namespace {

void *AllocateFor(size_t size, uint32_t need)
{
    void *memory = __wrap_malloc(size);
    return memory ? memory : PortHeapShort(size, need);
}

}  // namespace

bool PortMemoryReserveRelease()
{
    if (!reserveBytes)
        return false;
    freeBytes += reserveBytes;
    reserveBytes = 0;
    return true;
}

void PortMemoryReserveRefill()
{
    if (reserveBytes || freeBytes < 128 * KIB)
        return;
    freeBytes -= 128 * KIB;
    reserveBytes = 128 * KIB;
}

bool PortMemoryDecoderRefuses(size_t) { return decoderRefuses; }
size_t PortMemoryHeapUsed() { return usedBytes; }
size_t PortMemoryHeapUnclaimed() { return 0; }
uint32_t PortMemoryFailedCount(size_t *lastBytes)
{
    *lastBytes = lastFailedBytes;
    return failedCount;
}
extern "C" void PortMemoryGetUsage(PortMemoryUsage *usage)
{
    memset(usage, 0, sizeof(*usage));
    usage->freeHeap = freeBytes;
    usage->failedAllocations = failedCount;
}
bool PortRenderReleaseDeferred()
{
    releases++;
    return false;
}

void PortDiagEvent(const char *event, const char *detail)
{
    events++;
    snprintf(lastEvent, sizeof(lastEvent), "%s", event);
    snprintf(lastDetail, sizeof(lastDetail), "%s", detail);
}
bool PortDiagHeldHere() { return holdsLog; }
void PortDiagFlush() { flushes++; }

void psFatalErrorMessage(const char *message)
{
    messages++;
    snprintf(lastMessage, sizeof(lastMessage), "%s", message);
    if (leaveAtMessage)
        longjmp(messageEnd, 1);
}

extern "C" u64 osGetTime() { return clockMs; }
extern "C" Thread threadGetCurrent() { return onWorker ? (Thread)block : NULL; }
extern "C" void svcSleepThread(int64_t)
{
    sleeps++;
    if (pollWhileSleeping) {
        onWorker = false;
        PortHeapPoll();
    }
}

namespace {

void TestSuccessAfterFreeing()
{
    // The reserve alone is enough for a caller that cannot go on
    Reset(0);
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_NEW) == block);
    CHECK(allocations == 2 && reserveBytes == 0 && evictions == 0 && messages == 0);
    CHECK(events == 1 && strcmp(lastEvent, "memory short") == 0);
    CHECK(strstr(lastDetail, "size=4096 for=new thread=main evicted=0 reserve=released") != NULL);
    CHECK(strstr(lastDetail, "result=retry worked") != NULL);
    CHECK(PortHeapGuardDue() && !PortHeapGuardDue());

    // Inside a conversion, unused files go until the request and its spare are covered
    Reset(0);
    unusedFiles = 10;
    fileBytes = 100 * KIB;
    {
        PortHeapEvictScope scope(EvictOne);
        CHECK(AllocateFor(200 * KIB, PORT_MEMORY_REQUIRED) == block);
    }
    CHECK(allocations == 2 && evictions == 3 && releases == 1 && messages == 0);
    // The reserve is taken back from what the eviction freed
    CHECK(reserveBytes == 128 * KIB && strstr(lastDetail, "evicted=3 reserve=released") != NULL);

    // Outside a conversion nothing is evicted
    Reset(0);
    unusedFiles = 10;
    fileBytes = 100 * KIB;
    CHECK(AllocateFor(KIB, PORT_MEMORY_REQUIRED) == block);
    CHECK(evictions == 0 && releases == 0);

    // A second rescue within ten seconds is not logged
    events = 0;
    freeBytes = 0;
    reserveBytes = 128 * KIB;
    CHECK(AllocateFor(KIB, PORT_MEMORY_REQUIRED) == block);
    CHECK(events == 0);
}

void TestAllowedToFail()
{
    Reset(0);
    PortHeapPoll();
    Reset(0);
    unusedFiles = 10;
    fileBytes = 100 * KIB;
    PortHeapEvictScope scope(EvictOne);
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_OPTIONAL) == NULL);
    CHECK(allocations == 1 && evictions == 0 && reserveBytes != 0 && events == 0 && messages == 0);
    CHECK(!PortHeapGuardDue());
    PortHeapPoll();
    CHECK(events == 1 && strstr(lastDetail, "new=1 lastSize=4096 result=handled by the caller") != NULL);
    PortHeapPoll();
    CHECK(events == 1);

    // The decoder budget keeps its refusal, and only operator new leaves a line
    Reset(0);
    decoderRefuses = true;
    CHECK(PortHeapShort(KIB, PORT_MEMORY_REQUIRED) == NULL);
    CHECK(allocations == 0 && events == 0 && reserveBytes != 0);
    CHECK(PortHeapShort(KIB, PORT_MEMORY_NEW) == NULL);
    CHECK(allocations == 0 && events == 1 && messages == 0 && strstr(lastDetail, "decoder budget") != NULL);
}

void TestRequestedAgain()
{
    // A load keeps the reserve, tries twice and gives up without a message
    Reset(0);
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_RETRIED) == NULL);
    CHECK(allocations == 2 && reserveBytes != 0 && messages == 0);
    CHECK(events == 1 && strstr(lastDetail, "evicted=0 reserve=held") != NULL);
    CHECK(strstr(lastDetail, "for=renderware") != NULL && strstr(lastDetail, "load given up") != NULL);

    // The same call while an entity is created uses the reserve and evicts nothing
    Reset(0);
    unusedFiles = 10;
    fileBytes = 100 * KIB;
    PortHeapEvictScope scope(EvictOne);
    {
        PortHeapRequiredScope required;
        CHECK(AllocateFor(4 * KIB, PORT_MEMORY_RETRIED) == block);
    }
    CHECK(evictions == 0 && reserveBytes == 0);
}

void TestNoRecursion()
{
    Reset(0);
    unusedFiles = 40;
    fileBytes = 1;
    allocateInsideEviction = true;
    PortHeapEvictScope scope(EvictOne);
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_RETRIED) == NULL);
    CHECK(evictions == 32 && releases == 1);
    // The scope is usable again after the pass
    allocateInsideEviction = false;
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_RETRIED) == NULL);
    CHECK(evictions == 40);
}

void TestWorkerWithoutMainThread()
{
    // A worker never evicts; without the main thread it gives up after ten seconds
    Reset(0);
    onWorker = true;
    unusedFiles = 10;
    fileBytes = 1024 * KIB;
    PortHeapEvictScope scope(EvictOne);
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_NEW) == block);
    CHECK(evictions == 0 && sleeps == 0);
    CHECK(AllocateFor(1024 * KIB, PORT_MEMORY_NEW) == NULL);
    CHECK(evictions == 0 && sleeps == 200 && flushes == 1 && messages == 0);
    CHECK(strstr(lastDetail, "thread=worker") != NULL && strstr(lastDetail, "result=message") != NULL);
}

void TestMessage()
{
    // The main thread shows the message a worker asked for
    Reset(0);
    onWorker = pollWhileSleeping = leaveAtMessage = true;
    if (!setjmp(messageEnd)) {
        AllocateFor(1024 * KIB, PORT_MEMORY_NEW);
        CHECK(false);
    }
    CHECK(sleeps == 1 && messages == 1);

    const char *line = lastMessage;
    int lines = 0;
    CHECK(strstr(lastMessage, "run out of memory") != NULL && strstr(lastMessage, "last saved game is safe") != NULL);
    while (line) {
        const char *end = strchr(line, '\n');
        CHECK((end ? (size_t)(end - line) : strlen(line)) <= 41);
        line = end ? end + 1 : NULL;
        lines++;
    }
    CHECK(lines <= 10);

    // Failures while the message is up neither log nor show it again
    Reset(0);
    CHECK(AllocateFor(4 * KIB, PORT_MEMORY_NEW) == NULL);
    CHECK(allocations == 1 && messages == 0 && events == 0 && reserveBytes != 0);
}

void TestSecondFailure()
{
    // Logged at once although the last line is less than ten seconds old
    Reset(0);
    CHECK(AllocateFor(KIB, PORT_MEMORY_REQUIRED) == block);
    freeBytes = 0;
    CHECK(events == 1);
    CHECK(AllocateFor(300 * KIB, PORT_MEMORY_REQUIRED) == NULL);
    CHECK(messages == 1 && events == 2);
    CHECK(strstr(lastDetail, "size=307200 for=game thread=main evicted=0 reserve=gone") != NULL);
    CHECK(strstr(lastDetail, "result=message") != NULL);
}

}  // namespace

// A shown message is final for the process, so it comes last or in a run of its own.
int main(int argc, char **)
{
    if (argc > 1) {
        TestMessage();
    } else {
        TestSuccessAfterFreeing();
        TestAllowedToFail();
        TestRequestedAgain();
        TestNoRecursion();
        TestWorkerWithoutMainThread();
        TestSecondFailure();
    }
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all heap rescue checks passed\n");
    return 0;
}
