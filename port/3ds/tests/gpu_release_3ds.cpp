#include "gpu_release_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const int FRAMES = 1000;
const int TEXTURES_PER_FRAME = 4;
const size_t TEXTURE_BYTES = 4096;
const unsigned char LIVE = 0x5a;
const unsigned char FREED = 0xdd;

int failures;
size_t accountedBytes;
size_t liveBytes;
unsigned long freedCount;
int releaseOrderExpected;
bool releaseOrderOk;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

struct OrderEntry {
    int id;
    bool freed;
};

void FreeOrderEntry(void *storage, size_t)
{
    OrderEntry *entry = (OrderEntry *)storage;
    if (entry->id != releaseOrderExpected)
        releaseOrderOk = false;
    releaseOrderExpected++;
    entry->freed = true;
}

struct Texture {
    unsigned char *storage;
    bool freed;
};

// GPU work recorded for one frame
struct GpuFrame {
    Texture *reads[TEXTURES_PER_FRAME * 2];
    int count;
};

Texture *CreateTexture()
{
    Texture *texture = new Texture;
    texture->storage = (unsigned char *)malloc(TEXTURE_BYTES);
    memset(texture->storage, LIVE, TEXTURE_BYTES);
    texture->freed = false;
    accountedBytes += TEXTURE_BYTES;
    liveBytes += TEXTURE_BYTES;
    return texture;
}

// Release callback: poison, then free
void FreeTexture(void *storage, size_t bytes)
{
    Texture *texture = (Texture *)storage;
    memset(texture->storage, FREED, TEXTURE_BYTES);
    texture->freed = true;
    accountedBytes -= bytes;
    freedCount++;
}

void DestroyTexture(Texture *texture)
{
    liveBytes -= TEXTURE_BYTES;
    CHECK(PortGpuReleaseDefer(FreeTexture, texture, TEXTURE_BYTES));
}

// The GPU reads every texture a frame bound
void ExecuteGpuFrame(GpuFrame *frame)
{
    for (int i = 0; i < frame->count; i++) {
        Texture *texture = frame->reads[i];
        CHECK(!texture->freed);
        CHECK(texture->storage[0] == LIVE && texture->storage[TEXTURE_BYTES - 1] == LIVE);
    }
    frame->count = 0;
}

void TestBoundTexturesDestroyedEveryFrame()
{
    GpuFrame gpu;
    gpu.count = 0;
    Texture *all[FRAMES * TEXTURES_PER_FRAME * 2];
    int created = 0;
    for (int frame = 0; frame < FRAMES; frame++) {
        // C3D_FrameBegin waits for the previous frame
        ExecuteGpuFrame(&gpu);
        PortGpuReleaseFrameBegin();
        PortGpuReleaseStats stats;
        PortGpuReleaseStatsGet(&stats);
        CHECK(stats.pending == 0 && stats.pendingBytes == 0);
        CHECK(accountedBytes == liveBytes);

        // Bound, drawn, then destroyed inside the frame
        for (int i = 0; i < TEXTURES_PER_FRAME; i++) {
            Texture *texture = CreateTexture();
            all[created++] = texture;
            gpu.reads[gpu.count++] = texture;
            DestroyTexture(texture);
            CHECK(!texture->freed);
        }
        // Frame submitted; destroyed after it, before the next
        Texture *late = CreateTexture();
        all[created++] = late;
        gpu.reads[gpu.count++] = late;
        DestroyTexture(late);

        PortGpuReleaseStatsGet(&stats);
        CHECK(stats.pending == TEXTURES_PER_FRAME + 1);
        CHECK(stats.pendingBytes == (TEXTURES_PER_FRAME + 1) * TEXTURE_BYTES);
        CHECK(accountedBytes == liveBytes + stats.pendingBytes);
    }
    ExecuteGpuFrame(&gpu);
    PortGpuReleaseFrameBegin();

    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0);
    CHECK(stats.peak == TEXTURES_PER_FRAME + 1);
    CHECK(stats.peakBytes == (TEXTURES_PER_FRAME + 1) * TEXTURE_BYTES);
    CHECK(stats.released == (unsigned long)created);
    CHECK(freedCount == (unsigned long)created);
    CHECK(accountedBytes == 0 && liveBytes == 0);
    for (int i = 0; i < created; i++) {
        free(all[i]->storage);
        delete all[i];
    }
}

void TestBurstWithinFixedCapacity()
{
    const int BURST = 1000;
    Texture *burst[BURST];
    for (int i = 0; i < BURST; i++) {
        burst[i] = CreateTexture();
        DestroyTexture(burst[i]);
    }
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    CHECK(stats.pending == (size_t)BURST);
    CHECK(stats.peak == (size_t)BURST);
    for (int i = 0; i < BURST; i++)
        CHECK(!burst[i]->freed);
    PortGpuReleaseFrameBegin();
    for (int i = 0; i < BURST; i++) {
        CHECK(burst[i]->freed);
        free(burst[i]->storage);
        delete burst[i];
    }
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0 && stats.pendingBytes == 0);
    CHECK(accountedBytes == 0);
}

void TestShouldReclaim()
{
    const size_t MIB = 1024 * 1024;
    const size_t SPARE = 4 * MIB;
    const size_t SOFT = 4 * MIB;
    const size_t MAX_SIZE = (size_t)-1;

    // Below or at soft threshold never forces a stall even with low headroom
    CHECK(!PortGpuReleaseShouldReclaim(0, 0, SPARE, SOFT));
    CHECK(!PortGpuReleaseShouldReclaim(SOFT - 1, 0, SPARE, SOFT));
    CHECK(!PortGpuReleaseShouldReclaim(SOFT, 0, SPARE, SOFT));
    CHECK(!PortGpuReleaseShouldReclaim(SOFT, SPARE, SPARE, SOFT));

    // Between soft and double soft avoids stalling when ample linear headroom remains
    CHECK(!PortGpuReleaseShouldReclaim(SOFT + 1, SPARE + SOFT + 1, SPARE, SOFT));
    CHECK(!PortGpuReleaseShouldReclaim(SOFT * 2, SPARE + SOFT + 1, SPARE, SOFT));
    CHECK(!PortGpuReleaseShouldReclaim(SOFT + 1, 20 * MIB, SPARE, SOFT));

    // Between soft and double soft stalls once linear headroom hits threshold or underflows spare
    CHECK(PortGpuReleaseShouldReclaim(SOFT + 1, SPARE + SOFT, SPARE, SOFT));
    CHECK(PortGpuReleaseShouldReclaim(SOFT * 2, SPARE + SOFT, SPARE, SOFT));
    CHECK(PortGpuReleaseShouldReclaim(SOFT + 1, SPARE, SPARE, SOFT));
    CHECK(PortGpuReleaseShouldReclaim(SOFT + 1, SPARE - 1, SPARE, SOFT));
    CHECK(PortGpuReleaseShouldReclaim(SOFT + 1, 0, SPARE, SOFT));

    // Unsigned overflow safety when linearSpareBytes + softThresholdBytes would wrap size_t
    CHECK(!PortGpuReleaseShouldReclaim(SOFT + 1, MAX_SIZE, MAX_SIZE - SOFT - 1, SOFT));
    CHECK(PortGpuReleaseShouldReclaim(SOFT + 1, MAX_SIZE - 1, MAX_SIZE - SOFT, SOFT));

    // Hard cap above double soft forces reclamation even with ample linear headroom
    CHECK(PortGpuReleaseShouldReclaim(SOFT * 2 + 1, 32 * MIB, SPARE, SOFT));
    CHECK(PortGpuReleaseShouldReclaim(SOFT * 2 + 1, MAX_SIZE, SPARE, SOFT));

    // Huge soft threshold avoids wrapping softThresholdBytes * 2 into false hard cap
    CHECK(!PortGpuReleaseShouldReclaim(MAX_SIZE - 1, MAX_SIZE, 0, MAX_SIZE - 2));
}

void TestReserveOverflowAndShutdown()
{
    PortGpuReleaseShutdown();
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    CHECK(PortGpuReleaseCapacity() == 0);
    CHECK(stats.pending == 0 && stats.pendingBytes == 0);
    CHECK(stats.peak == 0 && stats.peakBytes == 0 && stats.released == 0);

    // Pre-allocation reserves fixed startup capacity and ignores smaller or overflowing requests.
    CHECK(PORT_GPU_RELEASE_INITIAL_CAPACITY == 4096);
    CHECK(PortGpuReleaseReserve(PORT_GPU_RELEASE_INITIAL_CAPACITY));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    CHECK(PortGpuReleaseReserve(256));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    CHECK(!PortGpuReleaseReserve((size_t)-1));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);

    const size_t TOTAL = PORT_GPU_RELEASE_INITIAL_CAPACITY;
    OrderEntry *entries = new OrderEntry[TOTAL + 4];
    for (size_t i = 0; i < TOTAL + 4; i++) {
        entries[i].id = (int)i;
        entries[i].freed = false;
    }

    // Queueing up to the reserved capacity succeeds without reallocation.
    for (size_t i = 0; i < TOTAL; i++)
        CHECK(PortGpuReleaseDefer(FreeOrderEntry, &entries[i], 64));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == TOTAL);
    CHECK(stats.pendingBytes == TOTAL * 64);

    // Exceeding the fixed capacity rejects new defers without reallocating or corrupting entries.
    for (size_t i = TOTAL; i < TOTAL + 4; i++)
        CHECK(!PortGpuReleaseDefer(FreeOrderEntry, &entries[i], 64));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == TOTAL);
    CHECK(stats.pendingBytes == TOTAL * 64);
    for (size_t i = 0; i < TOTAL + 4; i++)
        CHECK(!entries[i].freed);

    // Shutdown drains queued entries in FIFO order, frees storage, and zeroes stats.
    releaseOrderExpected = 0;
    releaseOrderOk = true;
    PortGpuReleaseShutdown();
    CHECK(releaseOrderOk && releaseOrderExpected == (int)TOTAL);
    for (size_t i = 0; i < TOTAL; i++)
        CHECK(entries[i].freed);
    for (size_t i = TOTAL; i < TOTAL + 4; i++)
        CHECK(!entries[i].freed);
    CHECK(PortGpuReleaseCapacity() == 0);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0 && stats.pendingBytes == 0);
    CHECK(stats.peak == 0 && stats.peakBytes == 0 && stats.released == 0);

    // Repeated shutdown and smaller custom reservation enforce the reserved fixed capacity.
    PortGpuReleaseShutdown();
    CHECK(PortGpuReleaseCapacity() == 0);
    CHECK(PortGpuReleaseReserve(64));
    CHECK(PortGpuReleaseCapacity() == 64);
    entries[0].id = 0;
    entries[0].freed = false;
    releaseOrderExpected = 0;
    releaseOrderOk = true;
    CHECK(PortGpuReleaseDefer(FreeOrderEntry, &entries[0], 128));
    PortGpuReleaseFrameBegin();
    CHECK(entries[0].freed && releaseOrderOk && releaseOrderExpected == 1);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0 && stats.peak == 1 && stats.peakBytes == 128 && stats.released == 1);
    PortGpuReleaseShutdown();
    CHECK(PortGpuReleaseCapacity() == 0);
    delete[] entries;
}

struct ReentrantItem {
    int id;
    bool freed;
    size_t observedPending;
    size_t observedPendingBytes;
    bool deferFollowup;
    ReentrantItem *followupA;
    ReentrantItem *followupB;
    bool callFrameBegin;
};

int reentrantOrder[64];
int reentrantOrderCount;

void FreeReentrantItem(void *storage, size_t)
{
    ReentrantItem *item = (ReentrantItem *)storage;
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    item->observedPending = stats.pending;
    item->observedPendingBytes = stats.pendingBytes;
    item->freed = true;
    if (reentrantOrderCount < 64)
        reentrantOrder[reentrantOrderCount++] = item->id;
    if (item->callFrameBegin)
        PortGpuReleaseFrameBegin();
    if (item->deferFollowup) {
        if (item->followupA)
            CHECK(PortGpuReleaseDefer(FreeReentrantItem, item->followupA, 400));
        if (item->followupB)
            CHECK(PortGpuReleaseDefer(FreeReentrantItem, item->followupB, 500));
    }
}

void TestReentrantDeferDuringFrameBegin()
{
    PortGpuReleaseShutdown();
    CHECK(PortGpuReleaseReserve(8));
    CHECK(PortGpuReleaseCapacity() == 8);

    ReentrantItem items[5];
    memset(items, 0, sizeof(items));
    for (int i = 0; i < 5; i++)
        items[i].id = i + 1;
    items[1].deferFollowup = true;
    items[1].followupA = &items[3];
    items[1].followupB = &items[4];
    items[1].callFrameBegin = true;

    CHECK(PortGpuReleaseDefer(FreeReentrantItem, &items[0], 100));
    CHECK(PortGpuReleaseDefer(FreeReentrantItem, &items[1], 200));
    CHECK(PortGpuReleaseDefer(FreeReentrantItem, &items[2], 300));

    reentrantOrderCount = 0;
    PortGpuReleaseFrameBegin();

    // First pass zeroes pending bytes before callbacks and isolates re-entrant defers cleanly.
    CHECK(reentrantOrderCount == 3);
    CHECK(reentrantOrder[0] == 1 && reentrantOrder[1] == 2 && reentrantOrder[2] == 3);
    CHECK(items[0].freed && items[1].freed && items[2].freed);
    CHECK(!items[3].freed && !items[4].freed);
    CHECK(items[0].observedPending == 0 && items[0].observedPendingBytes == 0);
    CHECK(items[1].observedPending == 0 && items[1].observedPendingBytes == 0);
    CHECK(items[2].observedPending == 2 && items[2].observedPendingBytes == 900);

    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 2 && stats.pendingBytes == 900 && stats.released == 3);

    // Second pass drains the re-entrantly deferred entries in FIFO order.
    PortGpuReleaseFrameBegin();
    CHECK(reentrantOrderCount == 5);
    CHECK(reentrantOrder[3] == 4 && reentrantOrder[4] == 5);
    CHECK(items[3].freed && items[4].freed);
    CHECK(items[3].observedPending == 0 && items[3].observedPendingBytes == 0);
    CHECK(items[4].observedPending == 0 && items[4].observedPendingBytes == 0);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0 && stats.pendingBytes == 0 && stats.released == 5);

    // Filling the entire queue still allows every callback to defer into the fresh half.
    ReentrantItem fullFirst[8];
    ReentrantItem fullSecond[8];
    memset(fullFirst, 0, sizeof(fullFirst));
    memset(fullSecond, 0, sizeof(fullSecond));
    for (int i = 0; i < 8; i++) {
        fullFirst[i].id = 10 + i;
        fullSecond[i].id = 20 + i;
        fullFirst[i].deferFollowup = true;
        fullFirst[i].followupA = &fullSecond[i];
        CHECK(PortGpuReleaseDefer(FreeReentrantItem, &fullFirst[i], 64));
    }
    CHECK(!PortGpuReleaseDefer(FreeReentrantItem, &fullSecond[0], 64));

    // Shutdown drains both the initial full batch and the re-entrantly deferred follow-ups.
    reentrantOrderCount = 0;
    PortGpuReleaseShutdown();
    CHECK(reentrantOrderCount == 16);
    for (int i = 0; i < 8; i++) {
        CHECK(fullFirst[i].freed && fullSecond[i].freed);
        CHECK(reentrantOrder[i] == 10 + i);
        CHECK(reentrantOrder[8 + i] == 20 + i);
    }
    CHECK(PortGpuReleaseCapacity() == 0);
}

}  // namespace

int main()
{
    TestBoundTexturesDestroyedEveryFrame();
    TestBurstWithinFixedCapacity();
    TestShouldReclaim();
    TestReserveOverflowAndShutdown();
    TestReentrantDeferDuringFrameBegin();
    if (failures)
        return 1;
    printf("gpu_release_3ds: ok\n");
    return 0;
}
