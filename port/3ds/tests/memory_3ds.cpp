#include "memory_3ds.h"
#include "gpu_release_3ds.h"
#include "heap_rescue_3ds.h"

#include <3ds.h>
#include <malloc.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct _reent;

extern "C" {
void *__wrap_malloc(size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_realloc(void *memory, size_t size);
void __wrap_free(void *memory);
void *__wrap_memalign(size_t alignment, size_t size);
void __wrap__free_r(struct _reent *reent, void *memory);
char __start__[1];
char __end__[1];
const size_t __tdata_align = 8;
unsigned char *portMainStackBottom;
unsigned char *portMainStackTop;
}

// Mach-O targets prefix C linkage symbols with a leading underscore
#ifdef __APPLE__
asm(".globl ___tls_start\n"
    ".globl ___tls_end\n"
    "___tls_start:\n"
    ".space 64\n"
    "___tls_end:\n");
#else
asm(".section .bss\n"
    ".globl __tls_start\n"
    ".globl __tls_end\n"
    "__tls_start:\n"
    ".space 64\n"
    "__tls_end:\n"
    ".previous\n");
#endif

namespace {

const size_t STRUCT_BYTES = 256;
const size_t TLS_BYTES = 64;
const size_t STACK_BYTES = 16 * 1024;
const size_t TOTAL_BYTES = STRUCT_BYTES + STACK_BYTES + TLS_BYTES;
const unsigned char SENTINEL = 0x5a;
int failures;
char lastEvent[512];
char heapEvent[512];
char streamingEvent[512];
char rendererEvent[512];
char decoderEvent[512];
// Track live allocator base pointers and detect invalid or nested frees
void *liveBases[64];
size_t liveBaseCount;
struct HostAllocSize {
    void *ptr;
    size_t usable;
};
HostAllocSize hostAllocSizes[64];
size_t hostAllocSizeCount;
size_t hostCallocFallbackUsable;
size_t hostMallocLastSize;
bool hostReallocNestedHeaderless;
int badFreeCount;
int freeRCount;
void *nestedFreeProbe;
int nestedFreeHits;
size_t hostMemalignLastSize;
bool hostReallocForceFail;
bool hostMallocForceFail;
int rescueCalls;
size_t rescueSize;
uint32_t rescueNeed;
void *rescueAnswer;
uint32_t hostReallocObservedMagic;
size_t fakeMallinfoArena = 1024 * 1024;
size_t fakeMallinfoFordblks = 12345;

size_t AlignUsableSize(size_t size)
{
    size_t aligned = (size + 7u) & ~(size_t)7u;
    return aligned < 8u ? 8u : aligned;
}

void RecordHostUsable(void *ptr, size_t usable)
{
    if (!ptr)
        return;
    for (size_t i = 0; i < hostAllocSizeCount; i++) {
        if (hostAllocSizes[i].ptr == ptr) {
            hostAllocSizes[i].usable = usable;
            return;
        }
    }
    if (hostAllocSizeCount < sizeof(hostAllocSizes) / sizeof(hostAllocSizes[0])) {
        hostAllocSizes[hostAllocSizeCount].ptr = ptr;
        hostAllocSizes[hostAllocSizeCount].usable = usable;
        hostAllocSizeCount++;
    }
}

void RemoveHostUsable(void *ptr)
{
    for (size_t i = 0; i < hostAllocSizeCount; i++) {
        if (hostAllocSizes[i].ptr == ptr) {
            hostAllocSizes[i] = hostAllocSizes[--hostAllocSizeCount];
            return;
        }
    }
}

size_t HostUsableSize(void *ptr)
{
    if (!ptr)
        return 0;
    for (size_t i = 0; i < hostAllocSizeCount; i++) {
        if (hostAllocSizes[i].ptr == ptr)
            return hostAllocSizes[i].usable;
    }
    return hostCallocFallbackUsable;
}

void TrackLiveBase(void *ptr)
{
    if (ptr && liveBaseCount < sizeof(liveBases) / sizeof(liveBases[0]))
        liveBases[liveBaseCount++] = ptr;
}

bool UntrackLiveBase(void *ptr)
{
    for (size_t i = 0; i < liveBaseCount; i++) {
        if (liveBases[i] == ptr) {
            liveBases[i] = liveBases[--liveBaseCount];
            return true;
        }
    }
    return false;
}

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

void CheckRange(const unsigned char *memory, size_t size, unsigned char expected)
{
    for (size_t i = 0; i < size; i++)
        CHECK(memory[i] == expected);
}

void TestMainWatermark()
{
    static unsigned char stack[STACK_BYTES];
    memset(stack, 0xa5, sizeof(stack));
    portMainStackBottom = stack;
    portMainStackTop = stack + sizeof(stack);

    PortMemorySnapshot("main-empty");
    CHECK(strstr(lastEvent, "mainUsed=0 mainHW=0 mainSize=16384") != NULL);
    stack[sizeof(stack) - 4096] = 0;
    PortMemorySnapshot("main-partial");
    CHECK(strstr(lastEvent, "mainUsed=4096 mainHW=4096 mainSize=16384") != NULL);
    // Periodic reports reuse last stack watermark scan until re-checked
    stack[sizeof(stack) - 8192] = 0;
    PortMemoryReport("main-periodic");
    CHECK(strstr(lastEvent, "mainUsed=4096 mainHW=4096 mainSize=16384") != NULL);
    PortMemoryStackCheck();
    PortMemoryReport("main-checked");
    CHECK(strstr(lastEvent, "mainUsed=8192 mainHW=8192 mainSize=16384") != NULL);
    stack[0] = 0;
    PortMemorySnapshot("main-full");
    CHECK(strstr(lastEvent, "mainUsed=16384 mainHW=16384 mainSize=16384") != NULL);
    portMainStackBottom = NULL;
    portMainStackTop = NULL;
}

void TestWorkerWatermarks()
{
    PortWorkerStackWatermark watermark;
    PortMemoryWorkerStackPrepare(&watermark, STACK_BYTES);
    unsigned char *memory = (unsigned char *)__wrap_memalign(8, TOTAL_BYTES);
    CHECK(memory != NULL);
    CHECK(watermark.bottom == memory + STRUCT_BYTES);
    CHECK(watermark.entry == memory + STRUCT_BYTES + STACK_BYTES);
    CHECK(watermark.measured == STACK_BYTES);
    CHECK(watermark.reserve == 0);
    CheckRange(memory, STRUCT_BYTES, SENTINEL);
    CheckRange(watermark.bottom, STACK_BYTES, 0xa5);
    CheckRange(watermark.entry, TLS_BYTES, SENTINEL);
    watermark.bottom[0] = SENTINEL;
    CHECK(PortMemoryWorkerStackLeave(&watermark) == STACK_BYTES);
    __wrap_free(memory);

    PortMemoryWorkerStackPrepare(&watermark, STACK_BYTES);
    memory = (unsigned char *)__wrap_memalign(8, TOTAL_BYTES);
    CHECK(memory != NULL);
    watermark.entry[-4096] = 0;
    CHECK(PortMemoryWorkerStackLeave(&watermark) == 4096);
    PortMemorySnapshot("host-test");
    CHECK(strstr(lastEvent, "usedLast=4096 usedHW=16384") != NULL);
    __wrap_free(memory);

    PortMemoryWorkerStackPrepare(&watermark, STACK_BYTES);
    PortMemoryWorkerStackCancel(&watermark);
    memory = (unsigned char *)__wrap_memalign(8, TOTAL_BYTES);
    CHECK(memory != NULL);
    CHECK(watermark.bottom == NULL);
    CheckRange(memory, TOTAL_BYTES, SENTINEL);
    CHECK(PortMemoryWorkerStackLeave(&watermark) == 0);
    __wrap_free(memory);
}

void TestReservationBudgets()
{
    const size_t referenceHeapSize = (124 - 8 - 60) * 1024 * 1024;
    CHECK(referenceHeapSize == 56 * 1024 * 1024);
    CHECK(GTASA_3DS_LINEAR_HEAP_SIZE == 60 * 1024 * 1024);
    CHECK(GTASA_3DS_TEXTURE_BUDGET == 34 * 1024 * 1024);
    CHECK(GTASA_3DS_STREAMING_MEMORY_BUDGET == 22 * 1024 * 1024);
    CHECK(GTASA_3DS_LINEAR_SPARE == 8 * 1024 * 1024);
    CHECK(GTASA_3DS_HEAP_BUDGET + GTASA_3DS_MAIN_STACK_SIZE <= referenceHeapSize);
    CHECK(GTASA_3DS_STREAMING_MEMORY_BUDGET + GTASA_3DS_DECODER_BUDGET +
              GTASA_3DS_AUDIO_PCM_BUDGET + GTASA_3DS_LOCKED_TEXTURE_BUDGET +
              GTASA_3DS_TEXTURE_CONVERSION_BUDGET + GTASA_3DS_WORKER_STACK_BUDGET <=
          GTASA_3DS_HEAP_BUDGET);
    CHECK(GTASA_3DS_TEXTURE_BUDGET +
              GTASA_3DS_AUDIO_OUTPUT_FRAMES * GTASA_3DS_AUDIO_OUTPUT_BUFFERS * 4 + 256 * 1024 <=
          GTASA_3DS_LINEAR_HEAP_SIZE);
    CHECK(GTASA_3DS_TEXTURE_BUDGET + GTASA_3DS_LINEAR_SPARE <= GTASA_3DS_LINEAR_HEAP_SIZE);
    PortMemorySnapshot("reservations");
    CHECK(strstr(heapEvent, "heapSize=58720256 linearSize=62914560") != NULL);
    CHECK(strstr(heapEvent, "/50331648") != NULL);
    CHECK(strstr(streamingEvent, "residentHW=0/23068672") != NULL);
    CHECK(strstr(rendererEvent, "textureHW=0/35651584") != NULL);
}

void TestAllocator()
{
    unsigned char *memory = (unsigned char *)__wrap_malloc(100);
    CHECK(memory != NULL);
    memset(memory, 0x33, 100);
    memory = (unsigned char *)__wrap_realloc(memory, 200);
    CHECK(memory != NULL);
    for (int i = 0; i < 100; i++)
        CHECK(memory[i] == 0x33);
    __wrap_free(memory);

    unsigned char *zeroed = (unsigned char *)__wrap_calloc(32, 4);
    CHECK(zeroed != NULL);
    for (int i = 0; i < 128; i++)
        CHECK(zeroed[i] == 0);
    __wrap_free(zeroed);

    void *aligned = __wrap_memalign(64, 333);
    CHECK(aligned != NULL);
    CHECK(((uintptr_t)aligned & 63) == 0);
    __wrap_free(aligned);

    CHECK(PortMemoryCapStreamingBuffer(1536) == 1536);
    CHECK(PortMemoryCapStreamingBuffer(1537) == 1536);

    PortMemoryStreamingResident(2048);
    PortMemoryStreamingBufferAlloc(4096);
    PortMemoryTextureDegraded(4096);
    PortMemoryTextureDegraded(1024);
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    CHECK(usage.degradedTextures == 2);
    CHECK(usage.degradedBytes == 5120);
    size_t mainStack = portMainStackTop > portMainStackBottom && portMainStackBottom
                           ? (size_t)(portMainStackTop - portMainStackBottom) : 0;
    CHECK(usage.freeHeap == 55 * 1024 * 1024 - mainStack + 12345);
    CHECK(usage.freeLinear == 60 * 1024 * 1024);
    CHECK(usage.freeVram == 4 * 1024 * 1024);
    CHECK(usage.streamingResident == 2048);
    CHECK(usage.streamingBuffers == 4096);
    PortMemoryStreamingBufferFree(4096);

    PortMemoryDecoderEnter();
    void *decoder = __wrap_malloc(3 * 1024 * 1024);
    CHECK(decoder != NULL);
    errno = 0;
    CHECK(__wrap_malloc(2 * 1024 * 1024) == NULL);
    CHECK(errno == ENOMEM);
    __wrap_free(decoder);
    PortMemoryDecoderLeave();
}

}  // namespace

// Simulate newlib free routing through _free_r and validate live base pointers
extern "C" void *hostMalloc(size_t size)
{
    if (hostMallocForceFail)
        return NULL;
    hostMallocLastSize = size;
    void *memory = malloc(size);
    TrackLiveBase(memory);
    RecordHostUsable(memory, AlignUsableSize(size));
    return memory;
}

extern "C" void *hostMemalign(size_t alignment, size_t size)
{
    hostMemalignLastSize = size;
    void *memory = NULL;
    if (posix_memalign(&memory, alignment, size) != 0)
        return NULL;
    memset(memory, SENTINEL, size);
    TrackLiveBase(memory);
    RecordHostUsable(memory, AlignUsableSize(size));
    return memory;
}

extern "C" void *hostRealloc(void *memory, size_t size)
{
    hostReallocObservedMagic = memory ? *(const uint32_t *)memory : 0xffffffffu;
    if (hostReallocForceFail)
        return NULL;
    if (memory && !UntrackLiveBase(memory))
        badFreeCount++;
    if (nestedFreeProbe) {
        if (hostReallocNestedHeaderless)
            PortMemoryHostHeaderlessFreeR(NULL, nestedFreeProbe);
        else
            __wrap__free_r(NULL, nestedFreeProbe);
    }
    size_t oldUsable = memory ? HostUsableSize(memory) : 0;
    if (memory)
        RemoveHostUsable(memory);
    void *replacement = realloc(memory, size);
    if (replacement) {
        TrackLiveBase(replacement);
        RecordHostUsable(replacement, AlignUsableSize(size));
    } else if (memory) {
        TrackLiveBase(memory);
        RecordHostUsable(memory, oldUsable);
    }
    return replacement;
}

extern "C" void hostFree(void *memory)
{
    __wrap__free_r(NULL, memory);
}

extern "C" void hostFreeR(struct _reent *, void *memory)
{
    if (!memory)
        return;
    freeRCount++;
    if (memory == nestedFreeProbe) {
        nestedFreeHits++;
        return;
    }
    RemoveHostUsable(memory);
    if (!UntrackLiveBase(memory)) {
        badFreeCount++;
        return;
    }
    free(memory);
}

extern "C" struct mallinfo mallinfo()
{
    struct mallinfo info = {};
    info.arena = fakeMallinfoArena;
    info.fordblks = fakeMallinfoFordblks;
    return info;
}

extern "C" u32 osGetMemRegionFree(MemRegion) { return 96 * 1024 * 1024; }
extern "C" u32 envGetHeapSize() { return 56 * 1024 * 1024; }
extern "C" u32 envGetLinearHeapSize() { return 60 * 1024 * 1024; }
// Configurable fake linear free space for linear room tests
u32 fakeLinearFree = 60 * 1024 * 1024;
extern "C" u32 linearSpaceFree() { return fakeLinearFree; }
extern "C" u32 vramSpaceFree() { return 4 * 1024 * 1024; }

void PortDiagEvent(const char *event, const char *detail)
{
    snprintf(lastEvent, sizeof(lastEvent), "%s: %s", event, detail);
    if (strcmp(event, "memory heap") == 0)
        snprintf(heapEvent, sizeof(heapEvent), "%s: %s", event, detail);
    if (strcmp(event, "memory streaming") == 0)
        snprintf(streamingEvent, sizeof(streamingEvent), "%s: %s", event, detail);
    if (strcmp(event, "memory renderer") == 0)
        snprintf(rendererEvent, sizeof(rendererEvent), "%s: %s", event, detail);
    if (strcmp(event, "memory decoder") == 0)
        snprintf(decoderEvent, sizeof(decoderEvent), "%s: %s", event, detail);
}

void PortDiagFailure(const char *, const char *, int) {}

void *PortHeapShort(size_t size, uint32_t need)
{
    rescueCalls++;
    rescueSize = size;
    rescueNeed = need;
    return rescueAnswer;
}

void PortDiagReport(const char *event, const char *detail)
{
    PortDiagEvent(event, detail);
}

// Verify texture pool headroom includes queued GPU releases
void TestTexturePool()
{
    CHECK(PortMemoryTextureBudget() == GTASA_3DS_TEXTURE_BUDGET);
    CHECK(PortMemoryStreamingBudget() == GTASA_3DS_STREAMING_MEMORY_BUDGET);
    CHECK(PortMemoryTextureBudget() == 34 * 1024 * 1024);
    CHECK(PortMemoryStreamingBudget() == 22 * 1024 * 1024);
    CHECK(PortMemoryTexturePoolFree() == 34 * 1024 * 1024);
    PortMemorySetBudgets(17494016, 21 * 1024 * 1024);
    CHECK(PortMemoryTextureBudget() == 17494016 && PortMemoryStreamingBudget() == 21 * 1024 * 1024);
    CHECK(PortMemoryTexturePoolFree() == 17494016);
    PortMemorySetBudgets(1000, 500);
    CHECK(PortMemoryTextureBudget() == 1000 && PortMemoryStreamingBudget() == 500);
    PortMemoryTextureAlloc(800, 0);
    CHECK(PortMemoryTexturePoolFree() == 200);
    PortMemoryTextureQueued(300);
    CHECK(PortMemoryTexturePoolFree() == 500);
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    CHECK(usage.textureUsed == 800 && usage.textureQueued == 300 && usage.textureBudget == 1000);
    CHECK(usage.streamingBudget == 500);
    PortMemoryTextureDequeued(300);
    PortMemoryTextureFree(300, 0);
    CHECK(PortMemoryTexturePoolFree() == 500);
    // Over the limit leaves no room
    PortMemoryTextureAlloc(700, 0);
    CHECK(PortMemoryTexturePoolFree() == 0);
    PortMemoryTextureFree(1200, 0);
    PortMemorySnapshot("pool");
    CHECK(strstr(lastEvent, "memory workers") != NULL);
    PortMemorySetBudgets(GTASA_3DS_TEXTURE_BUDGET, GTASA_3DS_STREAMING_MEMORY_BUDGET);
}

void KeepStorage(void *, size_t) {}

// Verify texture pool caps available room to spare linear memory
void TestLinearRoom()
{
    PortMemorySetBudgets(1000, 500);
    PortMemoryTextureAlloc(200, 0);
    CHECK(PortMemoryTexturePoolFree() == 800);
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 300;
    CHECK(PortMemoryLinearRoom() == 300);
    CHECK(PortMemoryTexturePoolFree() == 300);
    // Pending releases count as free
    CHECK(PortGpuReleaseDefer(KeepStorage, NULL, 400));
    CHECK(PortMemoryLinearRoom() == 700);
    CHECK(PortMemoryTexturePoolFree() == 700);
    PortGpuReleaseFrameBegin();
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE - 1;
    CHECK(PortMemoryLinearRoom() == 0 && PortMemoryTexturePoolFree() == 0);
    fakeLinearFree = 60 * 1024 * 1024;
    CHECK(PortMemoryTexturePoolFree() == 800);
    PortMemoryTextureFree(200, 0);
    PortMemorySetBudgets(GTASA_3DS_TEXTURE_BUDGET, GTASA_3DS_STREAMING_MEMORY_BUDGET);
}

struct FragRecoverySim {
    size_t maxContig;
    size_t bytesPerEvict;
    size_t pendingReleaseBytes;
    unsigned int evictBudget;
    unsigned int evicts;
    unsigned int flushes;
    unsigned int flushToCoalesce;
    size_t coalescedContig;
    unsigned int probeCalls;
};

FragRecoverySim *activeFragSim;

bool FakeCanAllocProbe(size_t bytes)
{
    if (!activeFragSim)
        return fakeLinearFree >= bytes;
    activeFragSim->probeCalls++;
    return activeFragSim->maxContig >= bytes;
}

void ReleaseSimulatedLinear(void *, size_t bytes)
{
    fakeLinearFree += (u32)bytes;
}

bool FakeEvictOne(void *user)
{
    FragRecoverySim *sim = (FragRecoverySim *)user;
    if (sim->evicts >= sim->evictBudget)
        return false;
    sim->evicts++;
    if (sim->bytesPerEvict) {
        PortGpuReleaseDefer(ReleaseSimulatedLinear, NULL, sim->bytesPerEvict);
        sim->pendingReleaseBytes += sim->bytesPerEvict;
    }
    return true;
}

bool FakeReleaseDeferred(void *user)
{
    FragRecoverySim *sim = (FragRecoverySim *)user;
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (!stats.pending)
        return false;
    PortGpuReleaseFrameBegin();
    sim->pendingReleaseBytes = 0;
    sim->flushes++;
    if (sim->flushToCoalesce && sim->flushes >= sim->flushToCoalesce)
        sim->maxContig = sim->coalescedContig;
    return true;
}

// Verify shortfall draining, contiguous probing, and bounded fragmentation recovery
void TestLinearFragmentationRecovery()
{
    size_t largest = 999;
    CHECK(PortMemoryDrainLinearShortfall(&largest) == 0 && largest == 0);
    PortMemoryLinearShortfall(0);
    CHECK(PortMemoryDrainLinearShortfall(&largest) == 0 && largest == 0);
    PortMemoryLinearShortfall(32768);
    PortMemoryLinearShortfall(131072);
    PortMemoryLinearShortfall(65536);
    CHECK(PortMemoryDrainLinearShortfall(&largest) == 32768 + 131072 + 65536);
    CHECK(largest == 131072);
    CHECK(PortMemoryDrainLinearShortfall(&largest) == 0 && largest == 0);

    // Default host probe uses linearSpaceFree when no hook is installed
    fakeLinearFree = 128 * 1024;
    CHECK(PortMemoryLinearCanAlloc(0));
    CHECK(PortMemoryLinearCanAlloc(128 * 1024));
    CHECK(!PortMemoryLinearCanAlloc(128 * 1024 + 1));

    // Fragmented heap with plenty of total room still evicts and flushes until contiguous block coalesces
    FragRecoverySim sim;
    memset(&sim, 0, sizeof(sim));
    activeFragSim = &sim;
    PortMemorySetHostLinearCanAlloc(FakeCanAllocProbe);
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 4 * 1024 * 1024;
    sim.maxContig = 32 * 1024;
    sim.bytesPerEvict = 256 * 1024;
    sim.evictBudget = 40;
    sim.flushToCoalesce = 2;
    sim.coalescedContig = 256 * 1024;
    CHECK(PortMemoryLinearRoom() == 4 * 1024 * 1024);
    CHECK(!PortMemoryLinearCanAlloc(131072));
    CHECK(PortMemoryRecoverLinearSpace(131072, 131072, FakeEvictOne, FakeReleaseDeferred, &sim));
    CHECK(sim.evicts == 8);
    CHECK(sim.flushes == 2);
    CHECK(PortMemoryTakeLinearShortfall() == 0);

    // Pending deferred frees clear fragmentation on initial drain with zero evictions
    memset(&sim, 0, sizeof(sim));
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 2 * 1024 * 1024;
    sim.maxContig = 16 * 1024;
    sim.evictBudget = 16;
    sim.flushToCoalesce = 1;
    sim.coalescedContig = 131072;
    CHECK(PortGpuReleaseDefer(ReleaseSimulatedLinear, NULL, 131072));
    CHECK(PortMemoryRecoverLinearSpace(131072, 131072, FakeEvictOne, FakeReleaseDeferred, &sim));
    CHECK(sim.evicts == 0);
    CHECK(sim.flushes == 1);
    CHECK(PortMemoryTakeLinearShortfall() == 0);

    // Per-frame eviction cap (32 models) stops cleanly and re-arms shortfall for the next frame
    memset(&sim, 0, sizeof(sim));
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 2 * 1024 * 1024;
    sim.maxContig = 16 * 1024;
    sim.bytesPerEvict = 64 * 1024;
    sim.evictBudget = 100;
    sim.flushToCoalesce = 0;
    CHECK(!PortMemoryRecoverLinearSpace(131072, 131072, FakeEvictOne, FakeReleaseDeferred, &sim));
    CHECK(sim.evicts == 32);
    CHECK(sim.flushes == 8);
    CHECK(PortMemoryDrainLinearShortfall(&largest) == 131072 && largest == 131072);

    // Per-frame 4 MiB byte cap stops mid-recovery and re-arms shortfall
    memset(&sim, 0, sizeof(sim));
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 1024 * 1024;
    sim.maxContig = 16 * 1024;
    sim.bytesPerEvict = 512 * 1024;
    sim.evictBudget = 100;
    sim.flushToCoalesce = 0;
    CHECK(!PortMemoryRecoverLinearSpace(131072, 131072, FakeEvictOne, FakeReleaseDeferred, &sim));
    CHECK(sim.evicts == 8);
    CHECK(sim.flushes == 2);
    CHECK(PortMemoryDrainLinearShortfall(&largest) == 131072 && largest == 131072);

    // Evictor stall flushes trailing partial batch and avoids infinite shortfall re-arm
    memset(&sim, 0, sizeof(sim));
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 1024 * 1024;
    sim.maxContig = 16 * 1024;
    sim.bytesPerEvict = 64 * 1024;
    sim.evictBudget = 2;
    sim.flushToCoalesce = 0;
    CHECK(!PortMemoryRecoverLinearSpace(131072, 131072, FakeEvictOne, FakeReleaseDeferred, &sim));
    CHECK(sim.evicts == 2);
    CHECK(sim.flushes == 1);
    CHECK(PortMemoryTakeLinearShortfall() == 0);

    // Zero probe bytes keeps proactive streaming fast path free of contiguous probe overhead
    memset(&sim, 0, sizeof(sim));
    fakeLinearFree = GTASA_3DS_LINEAR_SPARE + 512 * 1024;
    sim.maxContig = 0;
    sim.evictBudget = 10;
    CHECK(PortMemoryRecoverLinearSpace(256 * 1024, 0, FakeEvictOne, FakeReleaseDeferred, &sim));
    CHECK(sim.evicts == 0 && sim.flushes == 0 && sim.probeCalls == 0);

    PortMemorySetHostLinearCanAlloc(NULL);
    activeFragSim = NULL;
    PortGpuReleaseFrameBegin();
    fakeLinearFree = 60 * 1024 * 1024;
}

struct HeapRecoverySim {
    size_t unclaimed;
    size_t trimGain;
    size_t trimGainPerEvict;
    size_t pendingTrimGain;
    unsigned int evictBudget;
    unsigned int evicts;
    unsigned int flushes;
    unsigned int trims;
};

HeapRecoverySim *activeHeapSim;

size_t FakeHeapUnclaimed()
{
    return activeHeapSim ? activeHeapSim->unclaimed : 0;
}

bool FakeHeapTrim()
{
    if (!activeHeapSim)
        return false;
    activeHeapSim->trims++;
    if (activeHeapSim->pendingTrimGain > 0) {
        activeHeapSim->unclaimed += activeHeapSim->pendingTrimGain;
        activeHeapSim->pendingTrimGain = 0;
        return true;
    }
    if (activeHeapSim->trimGain > 0) {
        activeHeapSim->unclaimed += activeHeapSim->trimGain;
        activeHeapSim->trimGain = 0;
        return true;
    }
    return false;
}

bool FakeHeapEvictOne(void *user)
{
    HeapRecoverySim *sim = (HeapRecoverySim *)user;
    if (sim->evicts >= sim->evictBudget)
        return false;
    sim->evicts++;
    sim->pendingTrimGain += sim->trimGainPerEvict;
    return true;
}

bool FakeHeapReleaseDeferred(void *user)
{
    HeapRecoverySim *sim = (HeapRecoverySim *)user;
    sim->flushes++;
    return true;
}

// Verify unclaimed sbrk ceiling math, hysteresis thresholds, trim-only, and bounded eviction recovery.
void TestHeapHeadroomRecovery()
{
    CHECK(GTASA_3DS_HEAP_HEADROOM_LOW == 3u * 1024u * 1024u);
    CHECK(GTASA_3DS_HEAP_HEADROOM_RESUME == 4u * 1024u * 1024u);
    CHECK(GTASA_3DS_HEAP_HEADROOM_RESUME > GTASA_3DS_HEAP_HEADROOM_LOW);

    // Default host queries subtract main stack and arena from heapSize and leave trim inactive.
    CHECK(PortMemoryHeapUnclaimed() == 55u * 1024u * 1024u);
    static unsigned char fakeStack[STACK_BYTES];
    portMainStackBottom = fakeStack;
    portMainStackTop = fakeStack + sizeof(fakeStack);
    CHECK(PortMemoryHeapUnclaimed() == 55u * 1024u * 1024u - STACK_BYTES);
    portMainStackBottom = NULL;
    portMainStackTop = NULL;
    CHECK(!PortMemoryHeapTrim());

    HeapRecoverySim sim;
    activeHeapSim = &sim;
    PortMemorySetHostHeapUnclaimed(FakeHeapUnclaimed);
    PortMemorySetHostHeapTrim(FakeHeapTrim);

    // Normal headroom at or above resume threshold stays unpaused with zero recovery work.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 8u * 1024u * 1024u;
    sim.evictBudget = 32u;
    bool paused = false;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(!paused && sim.trims == 0 && sim.evicts == 0 && sim.flushes == 0);

    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_RESUME;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(!paused && sim.trims == 0 && sim.evicts == 0 && sim.flushes == 0);

    // Hysteresis band preserves capture pause state in both directions without trimming or evicting.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_LOW + 512u * 1024u;
    sim.evictBudget = 32u;
    paused = false;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(!paused && sim.trims == 0 && sim.evicts == 0 && sim.flushes == 0);

    paused = true;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 0 && sim.evicts == 0 && sim.flushes == 0);

    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_LOW;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 0 && sim.evicts == 0 && sim.flushes == 0);

    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_RESUME - 1u;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 0 && sim.evicts == 0 && sim.flushes == 0);

    // Low headroom recoverable by heap trim alone pauses capture without evicting resident models.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 2u * 1024u * 1024u + 512u * 1024u;
    sim.trimGain = 1024u * 1024u;
    sim.evictBudget = 32u;
    paused = false;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused);
    CHECK(sim.unclaimed == 3u * 1024u * 1024u + 512u * 1024u);
    CHECK(sim.trims == 1u && sim.evicts == 0u && sim.flushes == 0u);

    // Exact byte below low watermark triggers pause and trim recovery.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_LOW - 1u;
    sim.trimGain = 4096u;
    sim.evictBudget = 16u;
    paused = false;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 1u && sim.evicts == 0u && sim.flushes == 0u);

    // Insufficient initial trim runs batched LRU evictions with deferred flushes and trims until recovered.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 2u * 1024u * 1024u;
    sim.trimGain = 256u * 1024u;
    sim.trimGainPerEvict = 128u * 1024u;
    sim.evictBudget = 40u;
    paused = false;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused);
    CHECK(sim.evicts == 8u && sim.flushes == 2u && sim.trims == 3u);
    CHECK(sim.unclaimed == 3u * 1024u * 1024u + 256u * 1024u);

    // Evictor running dry mid-batch flushes and trims the trailing partial eviction batch.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 2u * 1024u * 1024u + 768u * 1024u;
    sim.trimGainPerEvict = 256u * 1024u;
    sim.evictBudget = 2u;
    paused = false;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused);
    CHECK(sim.evicts == 2u && sim.flushes == 1u && sim.trims == 2u);
    CHECK(sim.unclaimed == 3u * 1024u * 1024u + 256u * 1024u);

    // Pinned sbrk heap stops after 16 bounded evictions across four flush-and-trim batches.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 1024u * 1024u + 512u * 1024u;
    sim.evictBudget = 100u;
    paused = false;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused);
    CHECK(sim.evicts == 16u && sim.flushes == 4u && sim.trims == 5u);
    CHECK(sim.unclaimed == 1024u * 1024u + 512u * 1024u);

    // Capture stays paused inside hysteresis zone and resumes once unclaimed reaches 4 MiB.
    sim.evicts = 0u;
    sim.flushes = 0u;
    sim.trims = 0u;
    sim.unclaimed = 3u * 1024u * 1024u + 768u * 1024u;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 0u && sim.evicts == 0u && sim.flushes == 0u);

    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_RESUME;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(!paused && sim.trims == 0u && sim.evicts == 0u && sim.flushes == 0u);

    // Null output state and null callbacks run trim safely without dereferencing null pointers.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 2u * 1024u * 1024u;
    CHECK(PortMemoryRecoverHeapHeadroom(NULL, NULL, NULL, NULL));
    CHECK(sim.trims == 1u && sim.evicts == 0u && sim.flushes == 0u);

    // Ample internal free arena chunks suppress LRU evictions even below low sbrk headroom.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 1024u * 1024u;
    sim.evictBudget = 32u;
    fakeMallinfoFordblks = 5u * 1024u * 1024u;
    paused = false;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 1u && sim.evicts == 0u && sim.flushes == 0u);
    fakeMallinfoFordblks = 15u * 1024u * 1024u;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.trims == 2u && sim.evicts == 0u && sim.flushes == 0u);
    fakeMallinfoFordblks = 12345;

    // Pinned top-of-heap backs off for ten guard intervals after trim fails to shrink arena.
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 1024u * 1024u;
    sim.evictBudget = 100u;
    paused = false;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.evicts == 16u && sim.flushes == 4u && sim.trims == 5u);
    for (int i = 0; i < 10; i++) {
        sim.evicts = 0u;
        sim.flushes = 0u;
        sim.trims = 0u;
        CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
        CHECK(paused && sim.evicts == 0u && sim.flushes == 0u && sim.trims == 1u);
    }
    sim.evicts = 0u;
    sim.flushes = 0u;
    sim.trims = 0u;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.evicts == 16u && sim.flushes == 4u && sim.trims == 5u);

    // Recovering unclaimed headroom resets the pinned-heap cooldown immediately.
    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_RESUME;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(!paused);
    memset(&sim, 0, sizeof(sim));
    sim.unclaimed = 1024u * 1024u;
    sim.evictBudget = 32u;
    CHECK(PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(paused && sim.evicts == 16u);
    sim.unclaimed = GTASA_3DS_HEAP_HEADROOM_RESUME;
    CHECK(!PortMemoryRecoverHeapHeadroom(&paused, FakeHeapEvictOne, FakeHeapReleaseDeferred, &sim));
    CHECK(!paused);

    PortMemorySetHostHeapUnclaimed(NULL);
    PortMemorySetHostHeapTrim(NULL);
    activeHeapSim = NULL;
}

// Verify realloc clears magic before moving blocks and memalign avoids double-padding waste.
void TestReallocMagicAndMemalignPadding()
{
    unsigned char *block = (unsigned char *)__wrap_malloc(128);
    CHECK(block != NULL);
    memset(block, 0x42, 128);

    hostReallocObservedMagic = 0xffffffffu;
    block = (unsigned char *)__wrap_realloc(block, 512);
    CHECK(block != NULL);
    CHECK(hostReallocObservedMagic == 0);
    for (int i = 0; i < 128; i++)
        CHECK(block[i] == 0x42);

    // Failed realloc clears magic before calling real realloc and restores it on NULL return.
    hostReallocForceFail = true;
    hostReallocObservedMagic = 0xffffffffu;
    errno = 0;
    CHECK(__wrap_realloc(block, 1024) == NULL);
    CHECK(errno == ENOMEM);
    CHECK(hostReallocObservedMagic == 0);
    hostReallocForceFail = false;

    __wrap_free(block);
    CHECK(badFreeCount == 0 && liveBaseCount == 0);
    PortMemorySnapshot("realloc-magic");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Measure header size from an 8-byte-aligned empty allocation, then check larger alignments.
    void *probe = __wrap_memalign(8, 0);
    CHECK(probe != NULL);
    size_t headerSize = hostMemalignLastSize;
    CHECK(headerSize > 0 && (headerSize & 7u) == 0);
    __wrap_free(probe);

    const size_t alignments[] = {8, 16, 32, 64, 128, 4096};
    for (size_t i = 0; i < sizeof(alignments) / sizeof(alignments[0]); i++) {
        size_t align = alignments[i];
        size_t expectedPrefix = (headerSize + align - 1) & ~(align - 1);
        unsigned char *aligned = (unsigned char *)__wrap_memalign(align, 333);
        CHECK(aligned != NULL);
        CHECK(((uintptr_t)aligned & (align - 1)) == 0);
        CHECK(hostMemalignLastSize == expectedPrefix + 333);
        memset(aligned, (unsigned char)(0x10 + i), 333);

        aligned = (unsigned char *)__wrap_realloc(aligned, 777);
        CHECK(aligned != NULL);
        CHECK(((uintptr_t)aligned & (align - 1)) == 0);
        CHECK(hostMemalignLastSize == expectedPrefix + 777);
        for (int j = 0; j < 333; j++)
            CHECK(aligned[j] == (unsigned char)(0x10 + i));

        if (i & 1)
            __wrap__free_r(NULL, aligned);
        else
            __wrap_free(aligned);
    }
    CHECK(badFreeCount == 0 && liveBaseCount == 0);
    PortMemorySnapshot("memalign-padding");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);
}

// Verify newlib stdio and tzset allocations free cleanly via _free_r
void TestNewlibFreeR()
{
    // Buffered setvbuf(NULL) takes wrapped malloc; fclose calls _free_r
    unsigned char *stdioBuf = (unsigned char *)__wrap_malloc(65536);
    CHECK(stdioBuf != NULL);
    memset(stdioBuf, 0x77, 65536);
    int beforeFreeR = freeRCount;
    __wrap__free_r(NULL, stdioBuf);
    CHECK(freeRCount == beforeFreeR + 1);
    CHECK(badFreeCount == 0);
    CHECK(liveBaseCount == 0);
    PortMemorySnapshot("free-r-stdio");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Aligned wrapped block freed via _free_r
    void *aligned = __wrap_memalign(64, 1024);
    CHECK(aligned != NULL);
    __wrap__free_r(NULL, aligned);
    CHECK(badFreeCount == 0);
    CHECK(liveBaseCount == 0);
    PortMemorySnapshot("free-r-aligned");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Decoder-tagged wrapped block freed via _free_r
    PortMemoryDecoderEnter();
    void *decBuf = __wrap_malloc(4096);
    PortMemoryDecoderLeave();
    CHECK(decBuf != NULL);
    __wrap__free_r(NULL, decBuf);
    CHECK(badFreeCount == 0);
    CHECK(liveBaseCount == 0);
    PortMemorySnapshot("free-r-decoder");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);
    CHECK(strstr(decoderEvent, "decoder=0 ") != NULL);

    // Unwrapped _malloc_r freed via _free_r and via free (tzset)
    void *anchorLo = __wrap_malloc(128);
    void *rawA = hostMalloc(256);
    void *rawB = hostMalloc(64);
    void *anchorHi = __wrap_malloc(128);
    CHECK(anchorLo && rawA && rawB && anchorHi);
    __wrap__free_r(NULL, rawA);
    __wrap_free(rawB);
    __wrap_free(anchorLo);
    __wrap_free(anchorHi);
    CHECK(badFreeCount == 0);
    CHECK(liveBaseCount == 0);
    PortMemorySnapshot("free-r-unwrapped");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Nested _free_r inside real realloc bypasses header stripping
    unsigned char *probe = (unsigned char *)__wrap_malloc(64);
    unsigned char *growing = (unsigned char *)__wrap_malloc(64);
    CHECK(probe && growing);
    nestedFreeProbe = probe;
    nestedFreeHits = 0;
    growing = (unsigned char *)__wrap_realloc(growing, 256);
    nestedFreeProbe = NULL;
    CHECK(growing != NULL);
    CHECK(nestedFreeHits == 1);
    __wrap_free(growing);
    __wrap_free(probe);
    CHECK(badFreeCount == 0);
    CHECK(liveBaseCount == 0);
    PortMemorySnapshot("free-r-nested");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    __wrap__free_r(NULL, NULL);
    __wrap_free(NULL);
    CHECK(badFreeCount == 0);
}

// Verify headerless usable-size accounting, zero prefix overhead, realloc, and underflow safety.
void TestHeaderlessAllocator()
{
    PortMemorySetHostUsableSize(HostUsableSize);

    // Malloc forwards exact requested size without any AllocationHeader prefix.
    hostMallocLastSize = 0;
    unsigned char *block = (unsigned char *)PortMemoryHostHeaderlessMalloc(100);
    CHECK(block != NULL);
    CHECK(hostMallocLastSize == 100);
    memset(block, 0x2a, 100);
    PortMemorySnapshot("hdrless-malloc");
    CHECK(strstr(heapEvent, "heap=104 ") != NULL);

    // Realloc grow and shrink update live bytes using pre- and post-realloc usable sizes.
    block = (unsigned char *)PortMemoryHostHeaderlessRealloc(block, 200);
    CHECK(block != NULL);
    for (int i = 0; i < 100; i++)
        CHECK(block[i] == 0x2a);
    PortMemorySnapshot("hdrless-grow");
    CHECK(strstr(heapEvent, "heap=200 ") != NULL);

    block = (unsigned char *)PortMemoryHostHeaderlessRealloc(block, 48);
    CHECK(block != NULL);
    for (int i = 0; i < 48; i++)
        CHECK(block[i] == 0x2a);
    PortMemorySnapshot("hdrless-shrink");
    CHECK(strstr(heapEvent, "heap=48 ") != NULL);

    // Failed realloc leaves live counter intact and increments failed allocation count.
    PortMemoryUsage beforeFail;
    PortMemoryGetUsage(&beforeFail);
    hostReallocForceFail = true;
    errno = 0;
    CHECK(PortMemoryHostHeaderlessRealloc(block, 4096) == NULL);
    CHECK(errno == ENOMEM);
    hostReallocForceFail = false;
    PortMemoryUsage afterFail;
    PortMemoryGetUsage(&afterFail);
    CHECK(afterFail.failedAllocations == beforeFail.failedAllocations + 1);
    PortMemorySnapshot("hdrless-realloc-fail");
    CHECK(strstr(heapEvent, "heap=48 ") != NULL);

    // Nested _free_r inside real realloc skips double accounting while realAllocatorDepth is active.
    unsigned char *probe = (unsigned char *)PortMemoryHostHeaderlessMalloc(64);
    CHECK(probe != NULL);
    nestedFreeProbe = probe;
    nestedFreeHits = 0;
    hostReallocNestedHeaderless = true;
    block = (unsigned char *)PortMemoryHostHeaderlessRealloc(block, 128);
    hostReallocNestedHeaderless = false;
    nestedFreeProbe = NULL;
    CHECK(block != NULL);
    CHECK(nestedFreeHits == 1);
    PortMemorySnapshot("hdrless-nested");
    CHECK(strstr(heapEvent, "heap=192 ") != NULL);

    // Realloc to zero frees the block; realloc(NULL, n) allocates cleanly.
    CHECK(PortMemoryHostHeaderlessRealloc(block, 0) == NULL);
    PortMemoryHostHeaderlessFreeR(NULL, probe);
    PortMemorySnapshot("hdrless-freed");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    void *fromNull = PortMemoryHostHeaderlessRealloc(NULL, 72);
    CHECK(fromNull != NULL);
    PortMemorySnapshot("hdrless-realloc-null");
    CHECK(strstr(heapEvent, "heap=72 ") != NULL);
    PortMemoryHostHeaderlessFree(fromNull);
    PortMemorySnapshot("hdrless-realloc-null-free");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Calloc forwards directly, rejects overflow, and accounts usable bytes accurately.
    errno = 0;
    CHECK(PortMemoryHostHeaderlessCalloc((size_t)-1, 2) == NULL);
    CHECK(errno == ENOMEM);
    hostCallocFallbackUsable = 128;
    unsigned char *zeroed = (unsigned char *)PortMemoryHostHeaderlessCalloc(32, 4);
    CHECK(zeroed != NULL);
    for (int i = 0; i < 128; i++)
        CHECK(zeroed[i] == 0);
    PortMemorySnapshot("hdrless-calloc");
    CHECK(strstr(heapEvent, "heap=128 ") != NULL);
    TrackLiveBase(zeroed);
    PortMemoryHostHeaderlessFree(zeroed);
    hostCallocFallbackUsable = 0;
    PortMemorySnapshot("hdrless-calloc-free");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Memalign requests exact size with zero header prefix and still paints worker stacks.
    errno = 0;
    CHECK(PortMemoryHostHeaderlessMemalign(0, 64) == NULL && errno == EINVAL);
    errno = 0;
    CHECK(PortMemoryHostHeaderlessMemalign(24, 64) == NULL && errno == EINVAL);
    PortWorkerStackWatermark watermark;
    PortMemoryWorkerStackPrepare(&watermark, STACK_BYTES);
    hostMemalignLastSize = 0;
    unsigned char *stackMem = (unsigned char *)PortMemoryHostHeaderlessMemalign(64, TOTAL_BYTES);
    CHECK(stackMem != NULL);
    CHECK(((uintptr_t)stackMem & 63u) == 0);
    CHECK(hostMemalignLastSize == TOTAL_BYTES);
    CHECK(watermark.bottom == stackMem + STRUCT_BYTES);
    CHECK(watermark.entry == stackMem + STRUCT_BYTES + STACK_BYTES);
    CHECK(watermark.measured == STACK_BYTES);
    CheckRange(stackMem, STRUCT_BYTES, SENTINEL);
    CheckRange(watermark.bottom, STACK_BYTES, 0xa5);
    CheckRange(watermark.entry, TLS_BYTES, SENTINEL);
    watermark.entry[-2048] = 0;
    CHECK(PortMemoryWorkerStackLeave(&watermark) == 2048);
    PortMemoryHostHeaderlessFree(stackMem);
    PortMemorySnapshot("hdrless-memalign-free");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Freeing unwrapped allocations when heap=0 saturates cleanly at zero without underflow.
    void *unwrappedA = hostMalloc(256);
    void *unwrappedB = hostMalloc(128);
    CHECK(unwrappedA && unwrappedB);
    PortMemoryHostHeaderlessFree(unwrappedA);
    PortMemoryHostHeaderlessFreeR(NULL, unwrappedB);
    PortMemoryHostHeaderlessFree(NULL);
    PortMemoryHostHeaderlessFreeR(NULL, NULL);
    PortMemorySnapshot("hdrless-underflow-guard");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);

    // Decoder scope enforces 4 MiB budget on malloc and realloc growth and releases cleanly.
    PortMemoryDecoderEnter();
    void *dec = PortMemoryHostHeaderlessMalloc(3u * 1024u * 1024u);
    CHECK(dec != NULL);
    errno = 0;
    CHECK(PortMemoryHostHeaderlessMalloc(2u * 1024u * 1024u) == NULL);
    CHECK(errno == ENOMEM);
    errno = 0;
    CHECK(PortMemoryHostHeaderlessRealloc(dec, 5u * 1024u * 1024u) == NULL);
    CHECK(errno == ENOMEM);
    dec = PortMemoryHostHeaderlessRealloc(dec, 3u * 1024u * 1024u + 512u * 1024u);
    CHECK(dec != NULL);
    dec = PortMemoryHostHeaderlessRealloc(dec, 1024u * 1024u);
    CHECK(dec != NULL);
    PortMemorySnapshot("hdrless-decoder-live");
    CHECK(strstr(decoderEvent, "decoder=1048576 ") != NULL);
    PortMemoryHostHeaderlessFree(dec);
    PortMemoryDecoderLeave();
    PortMemorySnapshot("hdrless-decoder-free");
    CHECK(strstr(heapEvent, "heap=0 ") != NULL);
    CHECK(strstr(decoderEvent, "decoder=0 ") != NULL);

    CHECK(badFreeCount == 0 && liveBaseCount == 0);
    PortMemorySetHostUsableSize(NULL);
}

// A failure reaches the rescue once with its size and need; a success never does.
void TestRescueHook()
{
    size_t lastBytes = 0;
    uint32_t failedBefore = PortMemoryFailedCount(&lastBytes);
    rescueCalls = 0;
    rescueAnswer = NULL;

    void *memory = PortMemoryMalloc(64, PORT_MEMORY_REQUIRED);
    CHECK(memory != NULL && rescueCalls == 0);
    __wrap_free(memory);

    hostMallocForceFail = true;
    CHECK(PortMemoryMalloc(100, PORT_MEMORY_RETRIED) == NULL);
    CHECK(rescueCalls == 1 && rescueSize == 100 && rescueNeed == PORT_MEMORY_RETRIED);
    CHECK(PortMemoryFailedCount(&lastBytes) == failedBefore + 1 && lastBytes == 100);
    unsigned char block[8];
    rescueAnswer = block;
    CHECK(PortMemoryMalloc(8, PORT_MEMORY_NEW) == block && rescueCalls == 2);
    // The plain allocator only counts, so its callers keep their own fallback.
    CHECK(__wrap_malloc(24) == NULL && rescueCalls == 2);
    CHECK(PortMemoryFailedCount(&lastBytes) == failedBefore + 3 && lastBytes == 24);
    PortMemoryReserveRefill();
    CHECK(!PortMemoryReserveRelease());
    hostMallocForceFail = false;

    PortMemoryReserveRefill();
    size_t live = liveBaseCount;
    CHECK(live == 1);
    PortMemoryReserveRefill();
    CHECK(liveBaseCount == live);
    CHECK(PortMemoryReserveRelease() && liveBaseCount == 0);
    CHECK(!PortMemoryReserveRelease());

    CHECK(!PortMemoryDecoderRefuses(64u * 1024u * 1024u));
    PortMemoryDecoderEnter();
    CHECK(!PortMemoryDecoderRefuses(1024) && PortMemoryDecoderRefuses(GTASA_3DS_DECODER_BUDGET));
    PortMemoryDecoderLeave();
}

int main()
{
    TestRescueHook();
    TestReservationBudgets();
    TestTexturePool();
    TestLinearRoom();
    TestLinearFragmentationRecovery();
    TestHeapHeadroomRecovery();
    TestAllocator();
    TestReallocMagicAndMemalignPadding();
    TestNewlibFreeR();
    TestHeaderlessAllocator();
    TestMainWatermark();
    TestWorkerWatermarks();
    CHECK(badFreeCount == 0);
    CHECK(liveBaseCount == 0);
    CHECK(PortMemoryWorkerStackAlloc(GTASA_3DS_WORKER_STACK_BUDGET));
    CHECK(!PortMemoryWorkerStackAlloc(1));
    PortMemoryWorkerStackFree(GTASA_3DS_WORKER_STACK_BUDGET);
    CHECK(PortMemoryWorkerStackAlloc(GTASA_3DS_MIXER_STACK_SIZE));
    PortMemoryWorkerStackFree(GTASA_3DS_MIXER_STACK_SIZE);

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all memory and non-destructive stack watermark checks passed\n");
    return 0;
}
