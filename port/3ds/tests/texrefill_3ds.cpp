#include <stdio.h>

#include "texrefill_3ds.h"

namespace {

int gFailures = 0;

void Check(bool cond, const char *label, int line)
{
    if (!cond) {
        fprintf(stderr, "FAIL line %d: %s\n", line, label);
        gFailures++;
    }
}

#define CHECK(cond) Check((cond), #cond, __LINE__)

int gSlotRasters[1030];

struct SlotTable {
    int32_t slots[1030];
    uint32_t moveCalls;
};

int RasterIndex(const void *raster)
{
    const int *p = (const int *)raster;
    if (p < gSlotRasters || p >= gSlotRasters + 1030)
        return -1;
    return (int)(p - gSlotRasters);
}

void RecordSlotMove(void *raster, int32_t slot, void *user)
{
    SlotTable *table = (SlotTable *)user;
    int idx = RasterIndex(raster);
    if (idx >= 0)
        table->slots[idx] = slot;
    table->moveCalls++;
}

PortTexRefillEntry MakeEntry(int rasterIdx, uint32_t cdPosn, uint16_t skip, uint32_t bytes)
{
    PortTexRefillEntry entry;
    entry.raster = &gSlotRasters[rasterIdx];
    entry.cdPosn = cdPosn;
    entry.bytes = bytes;
    entry.seq = 0;
    entry.width = 64;
    entry.height = 64;
    entry.skip = skip;
    entry.levels = 1;
    entry.flags = 0;
    return entry;
}

void CheckLocationCalculation()
{
    uint32_t cdPosn = 0;
    uint16_t skip = 0;

    CHECK(PortTexRefillComputeLocation((3u << 24) | 100u, 0u, 4096u, &cdPosn, &skip));
    CHECK(cdPosn == ((3u << 24) | 100u));
    CHECK(skip == 0u);

    CHECK(PortTexRefillComputeLocation((3u << 24) | 100u, 2048u * 5u + 317u, 1000u, &cdPosn, &skip));
    CHECK(cdPosn == ((3u << 24) | 105u));
    CHECK(skip == 317u);

    // Reject missing inputs or offsets overflowing the 24-bit sector field.
    CHECK(!PortTexRefillComputeLocation(0u, 0u, 2048u, &cdPosn, &skip));
    CHECK(!PortTexRefillComputeLocation((1u << 24) | 10u, 0u, 0u, &cdPosn, &skip));
    CHECK(!PortTexRefillComputeLocation((1u << 24) | 10u, 0u, 2048u, NULL, &skip));
    CHECK(!PortTexRefillComputeLocation((1u << 24) | 10u, 0u, 2048u, &cdPosn, NULL));
    CHECK(!PortTexRefillComputeLocation((1u << 24) | 0xffffffu, 2048u, 512u, &cdPosn, &skip));
    CHECK(!PortTexRefillComputeLocation((1u << 24) | 0xffffffu, 100u, 2048u, &cdPosn, &skip));

    // Exact boundary spanning sectors 0xfffffe and 0xffffff remains valid.
    CHECK(PortTexRefillComputeLocation((1u << 24) | 0xfffffeu, 0u, 4096u, &cdPosn, &skip));
    CHECK(cdPosn == ((1u << 24) | 0xfffffeu));
    CHECK(skip == 0u);
}

void CheckQueueAndSwapRemove()
{
    PortTexRefillQueue *queue = new PortTexRefillQueue;
    queue->Init();
    SlotTable table;
    for (int i = 0; i < 1030; i++)
        table.slots[i] = -1;
    table.moveCalls = 0;

    // Reject refill entries missing a raster, location, dimensions, or payload size.
    PortTexRefillEntry bad = MakeEntry(0, (1u << 24) | 10u, 0u, 1024u);
    bad.raster = NULL;
    CHECK(queue->Enqueue(bad) == -1);
    bad = MakeEntry(0, 0u, 0u, 1024u);
    CHECK(queue->Enqueue(bad) == -1);
    bad = MakeEntry(0, (1u << 24) | 10u, 2048u, 1024u);
    CHECK(queue->Enqueue(bad) == -1);
    bad = MakeEntry(0, (1u << 24) | 10u, 0u, 0u);
    CHECK(queue->Enqueue(bad) == -1);
    CHECK(queue->count == 0u);

    table.slots[0] = queue->Enqueue(MakeEntry(0, (1u << 24) | 10u, 0u, 1024u));
    table.slots[1] = queue->Enqueue(MakeEntry(1, (1u << 24) | 20u, 0u, 1024u));
    table.slots[2] = queue->Enqueue(MakeEntry(2, (1u << 24) | 30u, 0u, 1024u));
    CHECK(table.slots[0] == 0);
    CHECK(table.slots[1] == 1);
    CHECK(table.slots[2] == 2);

    // Removing the middle slot swaps the tail entry into slot 1 and notifies it.
    CHECK(queue->RemoveSlot((uint32_t)table.slots[1], RecordSlotMove, &table));
    table.slots[1] = -1;
    CHECK(queue->count == 2u);
    CHECK(table.moveCalls == 1u);
    CHECK(table.slots[2] == 1);
    CHECK(queue->FindByRaster(&gSlotRasters[2]) == 1);

    CHECK(queue->RemoveSlot((uint32_t)table.slots[0], RecordSlotMove, &table));
    table.slots[0] = -1;
    CHECK(queue->count == 1u);
    CHECK(table.moveCalls == 2u);
    CHECK(table.slots[2] == 0);

    CHECK(queue->RemoveSlot((uint32_t)table.slots[2], RecordSlotMove, &table));
    table.slots[2] = -1;
    CHECK(queue->count == 0u);
    CHECK(table.moveCalls == 2u);
    CHECK(!queue->RemoveSlot(0u, RecordSlotMove, &table));

    delete queue;
}

void CheckQueueBound1024()
{
    PortTexRefillQueue *queue = new PortTexRefillQueue;
    queue->Init();

    for (uint32_t i = 0; i < GTASA_3DS_TEXREFILL_MAX; i++) {
        int32_t slot = queue->Enqueue(MakeEntry((int)i, (1u << 24) | (100u + i * 2u), 0u, 2048u));
        CHECK(slot == (int32_t)i);
    }
    CHECK(queue->count == GTASA_3DS_TEXREFILL_MAX);
    CHECK(queue->droppedFull == 0u);

    CHECK(queue->Enqueue(MakeEntry(1024, (1u << 24) | 5000u, 0u, 2048u)) == -1);
    CHECK(queue->count == GTASA_3DS_TEXREFILL_MAX);
    CHECK(queue->droppedFull == 1u);

    CHECK(queue->Enqueue(MakeEntry(1025, (1u << 24) | 5002u, 0u, 2048u)) == -1);
    CHECK(queue->droppedFull == 2u);

    CHECK(queue->RemoveSlot(500u, NULL, NULL));
    CHECK(queue->count == GTASA_3DS_TEXREFILL_MAX - 1u);
    CHECK(queue->Enqueue(MakeEntry(1024, (1u << 24) | 5000u, 0u, 2048u)) ==
          (int32_t)(GTASA_3DS_TEXREFILL_MAX - 1u));
    CHECK(queue->count == GTASA_3DS_TEXREFILL_MAX);

    delete queue;
}

void CheckStalePointerProtection()
{
    PortTexRefillQueue *queue = new PortTexRefillQueue;
    queue->Init();

    int32_t slotA = queue->Enqueue(MakeEntry(5, (1u << 24) | 40u, 0u, 2048u));
    CHECK(slotA == 0);
    uint32_t seqA = queue->entries[0].seq;
    CHECK(seqA != 0u);

    CHECK(queue->RemoveSlot((uint32_t)slotA, NULL, NULL));

    // Reuse the same pointer address for a newly substituted texture.
    int32_t slotB = queue->Enqueue(MakeEntry(5, (1u << 24) | 80u, 0u, 2048u));
    CHECK(slotB == 0);
    uint32_t seqB = queue->entries[0].seq;
    CHECK(seqB != seqA);

    CHECK(queue->FindSlot(&gSlotRasters[5], seqA, 0u) == -1);
    CHECK(queue->FindSlot(&gSlotRasters[5], seqB, 0u) == 0);
    CHECK(queue->FindSlot(&gSlotRasters[5], seqB, 999u) == 0);

    delete queue;
}

void CheckBatchCoalescingAndOffsets()
{
    PortTexRefillQueue *queue = new PortTexRefillQueue;
    queue->Init();

    // Seed at sector 10, nearby entries within 128 sectors, one beyond cap, one in image 2.
    queue->Enqueue(MakeEntry(0, (2u << 24) | 500u, 0u, 2048u));
    queue->Enqueue(MakeEntry(1, (1u << 24) | 20u, 100u, 4000u));
    queue->Enqueue(MakeEntry(2, (1u << 24) | 10u, 512u, 2000u));
    queue->Enqueue(MakeEntry(3, (1u << 24) | 138u, 0u, 2048u));
    queue->Enqueue(MakeEntry(4, (1u << 24) | 137u, 0u, 2048u));

    PortTexRefillBatch batch;
    CHECK(PortTexRefillBuildBatch(*queue, 64u * 1024u, 2u * 1024u * 1024u, &batch));
    CHECK(batch.startCdPosn == ((1u << 24) | 10u));
    CHECK(batch.sectorCount == 128u);
    CHECK(batch.readBytes == 128u * 2048u);
    CHECK(batch.readBytes == GTASA_3DS_TEXREFILL_STAGING_BYTES);
    CHECK(PortTexRefillFitsReusableStaging(batch, GTASA_3DS_TEXREFILL_STAGING_BYTES));
    CHECK(!PortTexRefillFitsReusableStaging(batch, 0u));
    CHECK(batch.count == 3u);

    size_t offset = 0;
    CHECK(PortTexRefillItemOffset(batch, queue->entries[2], &offset));
    CHECK(offset == 512u);
    CHECK(PortTexRefillItemOffset(batch, queue->entries[1], &offset));
    CHECK(offset == 10u * 2048u + 100u);
    CHECK(PortTexRefillItemOffset(batch, queue->entries[4], &offset));
    CHECK(offset == 127u * 2048u);

    // Entries outside the coalesced image or 128-sector span fail offset checks cleanly.
    CHECK(!PortTexRefillItemOffset(batch, queue->entries[0], &offset));
    CHECK(!PortTexRefillItemOffset(batch, queue->entries[3], &offset));

    // Skip an oversized lower-sector entry when pool room fits only smaller textures.
    queue->Init();
    queue->Enqueue(MakeEntry(10, (1u << 24) | 10u, 0u, 64u * 1024u));
    queue->Enqueue(MakeEntry(11, (1u << 24) | 50u, 0u, 8192u));
    CHECK(PortTexRefillBuildBatch(*queue, 16u * 1024u, 1024u * 1024u, &batch));
    CHECK(batch.count == 1u);
    CHECK(batch.items[0].raster == &gSlotRasters[11]);
    CHECK(batch.sectorCount == 4u);
    CHECK(PortTexRefillFitsReusableStaging(batch, GTASA_3DS_TEXREFILL_STAGING_BYTES));

    // Allow a single 512x512 ETC1A4 entry exceeding 256 KiB without pulling nearby entries.
    const uint32_t etc1a4MipBytes = 349504u;
    queue->Init();
    queue->Enqueue(MakeEntry(12, (1u << 24) | 10u, 0u, etc1a4MipBytes));
    queue->Enqueue(MakeEntry(13, (1u << 24) | 185u, 0u, 2048u));
    CHECK(PortTexRefillBuildBatch(*queue, 512u * 1024u, 2u * 1024u * 1024u, &batch));
    CHECK(batch.count == 1u);
    CHECK(batch.sectorCount == 171u);
    CHECK(batch.readBytes == 171u * 2048u);
    CHECK(!PortTexRefillFitsReusableStaging(batch, GTASA_3DS_TEXREFILL_STAGING_BYTES));
    CHECK(PortTexRefillPoolTargetBytes(*queue, 64u * 1024u, 2u * 1024u * 1024u) == 0u);
    queue->RemoveSlot(1u, NULL, NULL);
    CHECK(PortTexRefillPoolTargetBytes(*queue, 64u * 1024u, 2u * 1024u * 1024u) == etc1a4MipBytes);

    // Allow a single entry exceeding 512 KiB without pulling additional entries.
    queue->Init();
    queue->Enqueue(MakeEntry(14, (1u << 24) | 10u, 0u, 600u * 1024u));
    queue->Enqueue(MakeEntry(15, (1u << 24) | 320u, 0u, 2048u));
    CHECK(PortTexRefillBuildBatch(*queue, 1024u * 1024u, 2u * 1024u * 1024u, &batch));
    CHECK(batch.count == 1u);
    CHECK(batch.sectorCount == 300u);
    CHECK(batch.readBytes == 600u * 1024u);
    CHECK(!PortTexRefillFitsReusableStaging(batch, GTASA_3DS_TEXREFILL_STAGING_BYTES));

    delete queue;
}

void CheckGatingAndBudget()
{
    const size_t reserve = 1024u * 1024u;
    const uint64_t t0 = (uint64_t)5000000u;

    CHECK(!PortTexRefillTimeLeft(0u, 100u));
    CHECK(PortTexRefillTimeLeft(1000u, 900u));
    CHECK(!PortTexRefillTimeLeft(1000u, 1000u));
    CHECK(!PortTexRefillTimeLeft(1000u, 1200u));
    CHECK(PortTexRefillTimeLeft(50u, 0xffffff00u));
    CHECK(!PortTexRefillTimeLeft(0xffffff00u, 50u));

    CHECK(!PortTexRefillPressureCooldownActive(false, t0, t0 + 10u));
    CHECK(PortTexRefillPressureCooldownActive(true, t0, t0 + 999999u));
    CHECK(!PortTexRefillPressureCooldownActive(true, t0, t0 + GTASA_3DS_TEXREFILL_COOLDOWN_US));

    CHECK(PortTexRefillCanApply(reserve + 4096u, reserve, 4096u, false, false, 0u, t0));
    CHECK(!PortTexRefillCanApply(reserve + 4095u, reserve, 4096u, false, false, 0u, t0));
    CHECK(!PortTexRefillCanApply(reserve + 4096u, reserve, 4096u, true, false, 0u, t0));
    CHECK(!PortTexRefillCanApply(reserve + 4096u, reserve, 4096u, false, true, t0, t0 + 500u));
    CHECK(PortTexRefillCanApply(reserve + 4096u, reserve, 4096u, false, true, t0, t0 + GTASA_3DS_TEXREFILL_COOLDOWN_US));

    const size_t minHeap = GTASA_3DS_TEXREFILL_HEAP_RESERVE + 65536u;
    CHECK(PortTexRefillCanStartRead(0, minHeap, 65536u, false, false, 0u, t0));
    CHECK(!PortTexRefillCanStartRead(1, minHeap, 65536u, false, false, 0u, t0));
    CHECK(!PortTexRefillCanStartRead(0, minHeap - 1u, 65536u, false, false, 0u, t0));
    CHECK(!PortTexRefillCanStartRead(0, minHeap, 65536u, true, false, 0u, t0));
    CHECK(!PortTexRefillCanStartRead(0, minHeap, 65536u, false, true, t0, t0 + 500000u));
    CHECK(PortTexRefillCanStartRead(0, minHeap, 65536u, false, true, t0, t0 + GTASA_3DS_TEXREFILL_COOLDOWN_US));

    PortTexRefillQueue *queue = new PortTexRefillQueue;
    queue->Init();
    CHECK(PortTexRefillPoolTargetBytes(*queue, 0u, 65536u) == 0u);
    queue->Enqueue(MakeEntry(0, (1u << 24) | 10u, 0u, 32768u));
    queue->Enqueue(MakeEntry(1, (1u << 24) | 40u, 0u, 8192u));
    CHECK(PortTexRefillPoolTargetBytes(*queue, 0u, 4096u) == 0u);
    CHECK(PortTexRefillPoolTargetBytes(*queue, 4096u, 8192u) == 8192u);
    CHECK(PortTexRefillPoolTargetBytes(*queue, 4096u, 65536u) == 40960u);
    CHECK(PortTexRefillPoolTargetBytes(*queue, 8192u, 65536u) == 0u);
    // Multi-item pool target caps at the 256 KiB batch staging budget.
    queue->Init();
    queue->Enqueue(MakeEntry(0, (1u << 24) | 10u, 0u, 160u * 1024u));
    queue->Enqueue(MakeEntry(1, (1u << 24) | 100u, 0u, 160u * 1024u));
    CHECK(PortTexRefillPoolTargetBytes(*queue, 64u * 1024u, 1024u * 1024u) == GTASA_3DS_TEXREFILL_STAGING_BYTES);
    delete queue;
}

size_t gLinearMaxContig;
size_t gLinearAfterDrain;
int gLinearDrainCalls;

bool FakeLinearCanAlloc(size_t bytes)
{
    return gLinearMaxContig >= bytes;
}

bool FakeLinearReleaseDeferred()
{
    gLinearDrainCalls++;
    if (gLinearAfterDrain > gLinearMaxContig) {
        gLinearMaxContig = gLinearAfterDrain;
        return true;
    }
    return false;
}

void CheckLinearReadiness()
{
    PortTexRefillBatch batch;
    memset(&batch, 0, sizeof(batch));
    CHECK(PortTexRefillBatchProbeBytes(batch) == 0u);

    batch.items[0] = MakeEntry(0, (1u << 24) | 10u, 0u, 4096u);
    batch.items[1] = MakeEntry(1, (1u << 24) | 20u, 0u, 65536u);
    batch.items[2] = MakeEntry(2, (1u << 24) | 40u, 0u, 16384u);
    batch.count = 3u;
    CHECK(PortTexRefillBatchProbeBytes(batch) == 65536u);

    // Direct contiguous fit passes without draining deferred releases.
    size_t shortfall = 123u;
    gLinearMaxContig = 65536u;
    gLinearAfterDrain = 65536u;
    gLinearDrainCalls = 0;
    CHECK(PortTexRefillLinearReady(batch, FakeLinearCanAlloc, FakeLinearReleaseDeferred, &shortfall));
    CHECK(shortfall == 0u && gLinearDrainCalls == 0);

    // Fragmentation resolved by draining pending deferred releases succeeds cleanly.
    gLinearMaxContig = 16384u;
    gLinearAfterDrain = 65536u;
    gLinearDrainCalls = 0;
    CHECK(PortTexRefillLinearReady(batch, FakeLinearCanAlloc, FakeLinearReleaseDeferred, &shortfall));
    CHECK(shortfall == 0u && gLinearDrainCalls == 1);

    // Unresolved fragmentation blocks SD read and reports the largest item shortfall.
    gLinearMaxContig = 16384u;
    gLinearAfterDrain = 32768u;
    gLinearDrainCalls = 0;
    CHECK(!PortTexRefillLinearReady(batch, FakeLinearCanAlloc, FakeLinearReleaseDeferred, &shortfall));
    CHECK(shortfall == 65536u && gLinearDrainCalls == 1);
}

} // namespace

int main()
{
    CheckLocationCalculation();
    CheckQueueAndSwapRemove();
    CheckQueueBound1024();
    CheckStalePointerProtection();
    CheckBatchCoalescingAndOffsets();
    CheckGatingAndBudget();
    CheckLinearReadiness();
    if (gFailures != 0) {
        fprintf(stderr, "texrefill_3ds_test: %d failure(s)\n", gFailures);
        return 1;
    }
    return 0;
}
