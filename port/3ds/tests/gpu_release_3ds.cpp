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

void TestBurstGrowsQueue()
{
    const int BURST = 1000;
    Texture *burst[BURST];
    for (int i = 0; i < BURST; i++) {
        burst[i] = CreateTexture();
        DestroyTexture(burst[i]);
    }
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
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

    // Pre-allocation reserves 2048 slots upfront and ignores smaller or overflowing requests.
    CHECK(PortGpuReleaseReserve(PORT_GPU_RELEASE_INITIAL_CAPACITY));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    CHECK(PortGpuReleaseReserve(256));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    CHECK(!PortGpuReleaseReserve((size_t)-1));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);

    const size_t TOTAL = PORT_GPU_RELEASE_INITIAL_CAPACITY + 52;
    OrderEntry *entries = new OrderEntry[TOTAL];
    for (size_t i = 0; i < TOTAL; i++) {
        entries[i].id = (int)i;
        entries[i].freed = false;
    }

    // Queueing up to the reserved capacity must not trigger reallocation.
    for (size_t i = 0; i < PORT_GPU_RELEASE_INITIAL_CAPACITY; i++)
        CHECK(PortGpuReleaseDefer(FreeOrderEntry, &entries[i], 64));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == PORT_GPU_RELEASE_INITIAL_CAPACITY);
    CHECK(stats.pendingBytes == PORT_GPU_RELEASE_INITIAL_CAPACITY * 64);

    // Exceeding the reserved capacity safely grows the queue without losing entries.
    for (size_t i = PORT_GPU_RELEASE_INITIAL_CAPACITY; i < TOTAL; i++)
        CHECK(PortGpuReleaseDefer(FreeOrderEntry, &entries[i], 64));
    CHECK(PortGpuReleaseCapacity() == PORT_GPU_RELEASE_INITIAL_CAPACITY * 2);
    for (size_t i = 0; i < TOTAL; i++)
        CHECK(!entries[i].freed);

    // Shutdown drains queued entries in FIFO order, frees storage, and zeroes stats.
    releaseOrderExpected = 0;
    releaseOrderOk = true;
    PortGpuReleaseShutdown();
    CHECK(releaseOrderOk && releaseOrderExpected == (int)TOTAL);
    for (size_t i = 0; i < TOTAL; i++)
        CHECK(entries[i].freed);
    CHECK(PortGpuReleaseCapacity() == 0);
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0 && stats.pendingBytes == 0);
    CHECK(stats.peak == 0 && stats.peakBytes == 0 && stats.released == 0);

    // Repeated shutdown and subsequent reservation work cleanly from a reset state.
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

}  // namespace

int main()
{
    TestBoundTexturesDestroyedEveryFrame();
    TestBurstGrowsQueue();
    TestShouldReclaim();
    TestReserveOverflowAndShutdown();
    if (failures)
        return 1;
    printf("gpu_release_3ds: ok\n");
    return 0;
}
