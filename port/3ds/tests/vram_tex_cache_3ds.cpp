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

}  // namespace

int main()
{
    CheckConstants();
    CheckPromotionPolicy();
    CheckPerFrameDedup();
    CheckDemoteAndLru();
    CheckPendingRing();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
