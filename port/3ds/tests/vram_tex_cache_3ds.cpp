#include <stdio.h>
#include <string.h>

#include "vram_tex_cache_3ds.h"

namespace {

int failures;

void Check(bool ok, const char *what, int line)
{
    if (!ok) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

void CheckConstants()
{
    CHECK(PORT_VRAM_TEX_RESERVE_BYTES == 2048u * 1024u);
    CHECK(PORT_VRAM_TEX_CAP_BYTES == 2560u * 1024u);
    CHECK(PORT_VRAM_TEX_MIN_SINGLE_BYTES == 8192u);
    CHECK(PORT_VRAM_TEX_MAX_SINGLE_BYTES == 131072u);
    CHECK(PORT_VRAM_TEX_PROMOTE_HITS == 30u);
    CHECK(PORT_VRAM_TEX_PROMOTE_PER_FRAME == 4u);
    CHECK(PORT_VRAM_TEX_STALE_FRAMES == 600u);
    CHECK(PORT_VRAM_TEX_EVICT_PER_FRAME == 2u);
    CHECK(PORT_VRAM_TEX_PENDING_MAX == 16u);
    CHECK(PORT_VRAM_TEX_BLOCKED_RETRY_FRAMES == 16u);
    CHECK(PORT_VRAM_BANK_A_BASE == 0x1F000000u);
    CHECK(PORT_VRAM_BANK_B_BASE == 0x1F300000u);
    CHECK(PORT_VRAM_BANK_BYTES == 3072u * 1024u);
    CHECK(PORT_VRAM_CONTIG_RESERVE_BYTES == 1024u * 1024u);
}

void CheckPromotionPolicy()
{
    const size_t okBytes = 43696u;
    const size_t okFree = PORT_VRAM_TEX_RESERVE_BYTES + okBytes;

    // Candidate size eligibility enforces 8 KiB floor, 16-byte alignment, and 128 KiB cap.
    CHECK(!PortVramTexCandidateEligible(0u));
    CHECK(!PortVramTexCandidateEligible(16u));
    CHECK(!PortVramTexCandidateEligible(4096u));
    CHECK(!PortVramTexCandidateEligible(PORT_VRAM_TEX_MIN_SINGLE_BYTES - 16u));
    CHECK(!PortVramTexCandidateEligible(PORT_VRAM_TEX_MIN_SINGLE_BYTES + 8u));
    CHECK(PortVramTexCandidateEligible(PORT_VRAM_TEX_MIN_SINGLE_BYTES));
    CHECK(PortVramTexCandidateEligible(10912u));
    CHECK(PortVramTexCandidateEligible(okBytes));
    CHECK(PortVramTexCandidateEligible(PORT_VRAM_TEX_MAX_SINGLE_BYTES));
    CHECK(!PortVramTexCandidateEligible(PORT_VRAM_TEX_MAX_SINGLE_BYTES + 16u));

    // Baseline eligible hot texture promotes cleanly.
    CHECK(PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                   PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(PortVramTexShouldPromote(true, true, false, false, false, false, false, PORT_VRAM_TEX_MIN_SINGLE_BYTES,
                                   PORT_VRAM_TEX_PROMOTE_HITS + 50u,
                                   PORT_VRAM_TEX_RESERVE_BYTES + PORT_VRAM_TEX_MIN_SINGLE_BYTES,
                                   PORT_VRAM_TEX_CAP_BYTES - PORT_VRAM_TEX_MIN_SINGLE_BYTES));
    CHECK(PortVramTexShouldPromote(true, true, false, false, false, false, false, PORT_VRAM_TEX_MAX_SINGLE_BYTES,
                                   PORT_VRAM_TEX_PROMOTE_HITS,
                                   PORT_VRAM_TEX_RESERVE_BYTES + PORT_VRAM_TEX_MAX_SINGLE_BYTES,
                                   PORT_VRAM_TEX_CAP_BYTES - PORT_VRAM_TEX_MAX_SINGLE_BYTES));

    // Reject disabled, unallocated, special, substituted, and locked rasters.
    CHECK(!PortVramTexShouldPromote(false, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, false, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, true, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, true, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, true, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, true, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, true, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));

    // Reject sub-floor size, bad alignment, low hit count, cap overrun, and reserve breach.
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, 0u,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, 16u,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, PORT_VRAM_TEX_MIN_SINGLE_BYTES - 16u,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, PORT_VRAM_TEX_MIN_SINGLE_BYTES + 8u,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false,
                                    PORT_VRAM_TEX_MAX_SINGLE_BYTES + 16u, PORT_VRAM_TEX_PROMOTE_HITS,
                                    PORT_VRAM_TEX_RESERVE_BYTES + PORT_VRAM_TEX_MAX_SINGLE_BYTES + 16u, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS - 1u, okFree, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree - 16u, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, PORT_VRAM_TEX_RESERVE_BYTES - 1u, 0u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, PORT_VRAM_TEX_CAP_BYTES - okBytes + 16u));
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree, PORT_VRAM_TEX_CAP_BYTES + 16u));
    // Reject promotion when single-bank contiguity reserve fails despite high total free VRAM.
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                    PORT_VRAM_TEX_PROMOTE_HITS, okFree + 1024u * 1024u, 0u, false));
    CHECK(PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes,
                                   PORT_VRAM_TEX_PROMOTE_HITS, okFree, 0u, true));
}

void CheckPerFrameDedup()
{
    uint32_t lastFrame = 0u;
    uint32_t hits = 0u;
    const size_t okBytes = 32768u;
    const size_t okFree = PORT_VRAM_TEX_RESERVE_BYTES + okBytes;

    // Repeated draws within the same frame increment hits only once.
    for (int draw = 0; draw < 120; draw++) {
        hits = PortVramTexNextFrameHits(lastFrame, hits, 1u);
        lastFrame = 1u;
    }
    CHECK(hits == 1u);
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes, hits, okFree, 0u));

    // Distinct visible frames reach promotion only at the 30-frame threshold.
    for (uint32_t frame = 2u; frame < PORT_VRAM_TEX_PROMOTE_HITS; frame++) {
        hits = PortVramTexNextFrameHits(lastFrame, hits, frame);
        lastFrame = frame;
        hits = PortVramTexNextFrameHits(lastFrame, hits, frame);
    }
    CHECK(hits == PORT_VRAM_TEX_PROMOTE_HITS - 1u);
    CHECK(!PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes, hits, okFree, 0u));

    hits = PortVramTexNextFrameHits(lastFrame, hits, PORT_VRAM_TEX_PROMOTE_HITS);
    lastFrame = PORT_VRAM_TEX_PROMOTE_HITS;
    CHECK(hits == PORT_VRAM_TEX_PROMOTE_HITS);
    CHECK(PortVramTexShouldPromote(true, true, false, false, false, false, false, okBytes, hits, okFree, 0u));

    // Saturation prevents uint32 wraparound.
    CHECK(PortVramTexNextFrameHits(10u, 0xffffffffu, 11u) == 0xffffffffu);
}

void CheckDemoteAndLru()
{
    CHECK(PortVramTexNeedDemoteBytes(3000000u, 2000000u) == 0u);
    CHECK(PortVramTexNeedDemoteBytes(2000000u, 2000000u) == 0u);
    CHECK(PortVramTexNeedDemoteBytes(1500000u, 2000000u) == 500000u);
    CHECK(PortVramTexNeedDemoteBytes(0u, 1024u) == 1024u);

    CHECK(!PortVramTexIsStale(PORT_VRAM_TEX_STALE_FRAMES, 0u, PORT_VRAM_TEX_STALE_FRAMES));
    CHECK(PortVramTexIsStale(PORT_VRAM_TEX_STALE_FRAMES + 1u, 0u, PORT_VRAM_TEX_STALE_FRAMES));
    CHECK(!PortVramTexIsStale(10u, 20u, PORT_VRAM_TEX_STALE_FRAMES));

    const PortVramTexEntry entries[] = {
        {500u, 32768u, false},
        {850u, 65536u, true},
        {420u, 16384u, true},
        {410u, 0u, true},
        {700u, 32768u, true},
    };
    CHECK(PortVramTexLruVictim(NULL, 5u, 1000u) == -1);
    CHECK(PortVramTexLruVictim(entries, 0u, 1000u) == -1);
    CHECK(PortVramTexLruVictim(entries, 5u, 1000u) == 2);
    CHECK(PortVramTexLruVictim(entries, 5u, 1000u, 581u) == -1);
    CHECK(PortVramTexLruVictim(entries, 5u, 1000u, 580u) == 2);
    CHECK(PortVramTexLruVictim(entries, 5u, 1000u, 300u) == 2);
}

void CheckPendingRing()
{
    int tokens[20];
    for (int i = 0; i < 20; i++)
        tokens[i] = i;

    PortVramTexPendingRing ring;
    ring.Clear();
    CHECK(ring.count == 0u);
    CHECK(ring.Pop() == NULL);
    CHECK(!ring.Push(NULL));
    CHECK(!ring.Remove(&tokens[0]));

    for (size_t i = 0; i < PORT_VRAM_TEX_PENDING_MAX; i++) {
        CHECK(ring.Push(&tokens[i]));
        CHECK(!ring.Push(&tokens[i]));
        CHECK(ring.Contains(&tokens[i]));
    }
    CHECK(ring.count == PORT_VRAM_TEX_PENDING_MAX);
    CHECK(!ring.Push(&tokens[18]));

    // Verify wraparound pop, middle removal, and FIFO order preservation.
    CHECK(ring.Pop() == &tokens[0]);
    CHECK(ring.Pop() == &tokens[1]);
    CHECK(!ring.Contains(&tokens[0]));
    CHECK(ring.Push(&tokens[16]));
    CHECK(ring.Push(&tokens[17]));
    CHECK(ring.Remove(&tokens[5]));
    CHECK(!ring.Remove(&tokens[5]));
    CHECK(ring.Remove(&tokens[17]));
    CHECK(ring.count == PORT_VRAM_TEX_PENDING_MAX - 2u);

    for (int i = 2; i <= 16; i++) {
        if (i == 5)
            continue;
        CHECK(ring.Pop() == &tokens[i]);
    }
    CHECK(ring.count == 0u);
    CHECK(ring.Pop() == NULL);

    ring.Push(&tokens[0]);
    ring.Push(&tokens[1]);
    ring.Clear();
    CHECK(ring.count == 0u && !ring.Contains(&tokens[0]) && !ring.Contains(&tokens[1]));
}

void CheckBankContiguityAndEviction()
{
    // Classify virtual addresses across Bank A, Bank B, and outside VRAM.
    CHECK(PortVramAddressBank(0u) == PORT_VRAM_BANK_NONE);
    CHECK(PortVramAddressBank(PORT_VRAM_BANK_A_BASE - 16u) == PORT_VRAM_BANK_NONE);
    CHECK(PortVramAddressBank(PORT_VRAM_BANK_A_BASE) == PORT_VRAM_BANK_A);
    CHECK(PortVramAddressBank(PORT_VRAM_BANK_B_BASE - 16u) == PORT_VRAM_BANK_A);
    CHECK(PortVramAddressBank(PORT_VRAM_BANK_B_BASE) == PORT_VRAM_BANK_B);
    CHECK(PortVramAddressBank(PORT_VRAM_BANK_B_BASE + PORT_VRAM_BANK_BYTES - 16u) == PORT_VRAM_BANK_B);
    CHECK(PortVramAddressBank(PORT_VRAM_BANK_B_BASE + PORT_VRAM_BANK_BYTES) == PORT_VRAM_BANK_NONE);

    // Single-bank contiguous reserve covers at least 1 MiB and scales up to larger lazy targets.
    CHECK(PortVramTexRequiredContigBytes(0u, 0u) == PORT_VRAM_CONTIG_RESERVE_BYTES);
    CHECK(PortVramTexRequiredContigBytes(512u * 1024u, 375u * 1024u) == PORT_VRAM_CONTIG_RESERVE_BYTES);
    CHECK(PortVramTexRequiredContigBytes(1024u * 1024u, 750u * 1024u) == 1024u * 1024u);
    CHECK(PortVramTexRequiredContigBytes(1536u * 1024u, 750u * 1024u) == 1536u * 1024u);
    CHECK(PortVramTexRequiredContigBytes(4096u * 1024u, 0u) == PORT_VRAM_BANK_BYTES);

    // Split-bank fragmentation: 700 KiB + 700 KiB = 1.4 MiB total, yet neither bank fits 1 MiB.
    const size_t oneMiB = 1024u * 1024u;
    CHECK(!PortVramTexBankFits(700u * 1024u, 700u * 1024u, oneMiB));
    CHECK(PortVramTexBankFits(oneMiB, 512u * 1024u, oneMiB));
    CHECK(PortVramTexBankFits(512u * 1024u, oneMiB, oneMiB));

    // Placement prefers Bank B, spills to Bank A only while preserving 1 MiB contiguity, else rejects.
    CHECK(PortVramTexPickBank(65536u, 1536u * 1024u, 1536u * 1024u, oneMiB) == PORT_VRAM_BANK_B);
    CHECK(PortVramTexPickBank(65536u, 1536u * 1024u, 128u * 1024u, oneMiB) == PORT_VRAM_BANK_B);
    // Bank B full; spill to Bank A succeeds when Bank A still retains >= 1 MiB after allocation.
    CHECK(PortVramTexPickBank(65536u, oneMiB + 65536u, 32768u, oneMiB) == PORT_VRAM_BANK_A);
    // Bank B holds >= 1 MiB while Bank A has 256 KiB; Bank B preferred if Bank B keeps 1 MiB, else Bank A.
    CHECK(PortVramTexPickBank(65536u, 256u * 1024u, oneMiB + 65536u, oneMiB) == PORT_VRAM_BANK_B);
    CHECK(PortVramTexPickBank(65536u, 256u * 1024u, oneMiB, oneMiB) == PORT_VRAM_BANK_A);
    // Reject when placing in either bank would break the last 1 MiB contiguous hole.
    CHECK(PortVramTexPickBank(65536u, 960u * 1024u, oneMiB, oneMiB) == PORT_VRAM_BANK_A);
    CHECK(PortVramTexPickBank(65536u, 32768u, oneMiB, oneMiB) == PORT_VRAM_BANK_NONE);
    CHECK(PortVramTexPickBank(65536u, 768u * 1024u, 768u * 1024u, oneMiB) == PORT_VRAM_BANK_NONE);
    CHECK(PortVramTexPickBank(0u, 2u * oneMiB, 2u * oneMiB, oneMiB) == PORT_VRAM_BANK_NONE);

    // Demotion triggers on contiguity loss even when summed free VRAM exceeds total reserve.
    CHECK(!PortVramTexNeedDemote(3u * oneMiB, 2u * oneMiB, true));
    CHECK(PortVramTexNeedDemote(3u * oneMiB, 2u * oneMiB, false));
    CHECK(PortVramTexNeedDemote(1536u * 1024u, 2u * oneMiB, true));

    // Bank-aware LRU victim prefers Bank A entries when freeing Bank A contiguity, with LRU fallback.
    const PortVramTexEntry entries[] = {
        {100u, 32768u, true},
        {200u, 65536u, true},
        {150u, 32768u, true},
        {120u, 16384u, false},
    };
    const PortVramBank banks[] = {
        PORT_VRAM_BANK_B,
        PORT_VRAM_BANK_A,
        PORT_VRAM_BANK_A,
        PORT_VRAM_BANK_A,
    };
    // Oldest overall is index 0 (Bank B), but preferred Bank A selects oldest eligible Bank A (index 2).
    CHECK(PortVramTexBankLruVictim(entries, banks, 4u, 1000u, PORT_VRAM_BANK_A) == 2);
    CHECK(PortVramTexBankLruVictim(entries, banks, 4u, 1000u, PORT_VRAM_BANK_B) == 0);
    CHECK(PortVramTexBankLruVictim(entries, banks, 4u, 1000u, PORT_VRAM_BANK_NONE) == 0);
    // Min age filters out Bank A entries and falls back cleanly to oldest eligible Bank B entry.
    CHECK(PortVramTexBankLruVictim(entries, banks, 4u, 1000u, PORT_VRAM_BANK_A, 860u) == 0);
    // When no entries match age in either bank, returns -1.
    CHECK(PortVramTexBankLruVictim(entries, banks, 4u, 1000u, PORT_VRAM_BANK_A, 950u) == -1);
}

void CheckBlockedPassBackoff()
{
    const uint32_t retry = PORT_VRAM_TEX_BLOCKED_RETRY_FRAMES;
    PortVramTexBackoff backoff;
    backoff.Clear();
    CHECK(!backoff.blocked);
    CHECK(backoff.Due(0u) && backoff.Due(1000u));

    // A pass that refused candidates and changed nothing suspends the following passes.
    backoff.NotePass(100u, 0u, 0u, 3u, false);
    CHECK(backoff.blocked);
    for (uint32_t frame = 101u; frame < 100u + retry; frame++)
        CHECK(!backoff.Due(frame));
    CHECK(backoff.Due(100u + retry));

    // A promotion, an eviction or a failed placement keeps the pass running every frame.
    backoff.NotePass(200u, 1u, 0u, 5u, false);
    CHECK(!backoff.blocked && backoff.Due(201u));
    backoff.NotePass(200u, 0u, 1u, 5u, false);
    CHECK(!backoff.blocked && backoff.Due(201u));
    backoff.NotePass(200u, 0u, 0u, 5u, true);
    CHECK(!backoff.blocked && backoff.Due(201u));
    // A pass that only dropped dead candidates learned nothing about room.
    backoff.NotePass(200u, 0u, 0u, 0u, false);
    CHECK(!backoff.blocked && backoff.Due(201u));

    // A queue that stays blocked is inspected once per retry interval.
    backoff.Clear();
    uint32_t passes = 0u;
    uint32_t lastPass = 0u;
    uint32_t longestGap = 0u;
    for (uint32_t frame = 1u; frame <= 600u; frame++) {
        if (!backoff.Due(frame))
            continue;
        if (passes > 0u && frame - lastPass > longestGap)
            longestGap = frame - lastPass;
        lastPass = frame;
        passes++;
        backoff.NotePass(frame, 0u, 0u, 16u, false);
    }
    CHECK(passes == (600u + retry - 1u) / retry);
    CHECK(longestGap == retry);

    // Room found at a retry ends the suspension, so later passes run every frame again.
    backoff.Clear();
    backoff.NotePass(300u, 0u, 0u, 16u, false);
    CHECK(!backoff.Due(300u + retry - 1u));
    CHECK(backoff.Due(300u + retry));
    backoff.NotePass(300u + retry, 4u, 2u, 0u, false);
    CHECK(backoff.Due(300u + retry + 1u));

    // Clearing the queue state reopens the pass at once.
    backoff.NotePass(400u, 0u, 0u, 1u, false);
    CHECK(!backoff.Due(401u));
    backoff.Clear();
    CHECK(backoff.Due(401u));

    // The interval holds across a frame serial wraparound.
    backoff.NotePass(0xfffffff8u, 0u, 0u, 1u, false);
    CHECK(!backoff.Due(0xffffffffu));
    CHECK(!backoff.Due(retry - 9u));
    CHECK(backoff.Due(retry - 8u));
}

void CheckByteCount()
{
    PortVramTexByteCount count = {0u, false};
    CHECK(!count.known);
    count.Set(524288u);
    CHECK(count.known && count.bytes == 524288u);
    count.Forget();
    CHECK(!count.known);
    // A counted total of zero is known, so it needs no second count.
    count.Set(0u);
    CHECK(count.known && count.bytes == 0u);
}

}  // namespace

int main()
{
    CheckConstants();
    CheckPromotionPolicy();
    CheckPerFrameDedup();
    CheckDemoteAndLru();
    CheckPendingRing();
    CheckBankContiguityAndEviction();
    CheckBlockedPassBackoff();
    CheckByteCount();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
