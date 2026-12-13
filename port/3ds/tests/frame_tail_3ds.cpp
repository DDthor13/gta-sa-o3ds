// Host unit tests for frame-time tail histogram buckets and percentiles
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_tail_3ds.h"

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

namespace {

void TestEmptyAndReset()
{
    PortFrameTailHist h;
    memset(&h, 0x5A, sizeof(h));
    PortFrameTailReset(&h);

    PortFrameTailHist zero = {};
    CHECK(memcmp(&h, &zero, sizeof(h)) == 0);
    CHECK(PortFrameTailPercentileUs(&h, 50, 33333) == 0);
    CHECK(PortFrameTailPercentileUs(&h, 90, 33333) == 0);
    CHECK(PortFrameTailPercentileUs(&h, 99, 33333) == 0);
    CHECK(PortFrameTailPercentileUs(NULL, 99, 33333) == 0);

    PortFrameTailRecord(&h, 50000);
    CHECK(h.frames == 1 && h.over33 == 1 && h.miss30 == 1);
    PortFrameTailReset(&h);
    CHECK(memcmp(&h, &zero, sizeof(h)) == 0);
}

void TestBucketBoundaries()
{
    struct BoundaryCase {
        uint32_t us;
        unsigned bucket;
        uint32_t upper;
        uint32_t over33;
        uint32_t miss30;
    };

    const BoundaryCase cases[] = {
        {0u, 0u, 500u, 0u, 0u},
        {499u, 0u, 500u, 0u, 0u},
        {500u, 1u, 1000u, 0u, 0u},
        {33333u, 66u, 33500u, 0u, 0u},
        {33334u, 66u, 33500u, 1u, 0u},
        {34000u, 68u, 34500u, 1u, 0u},
        {34001u, 68u, 34500u, 1u, 1u},
        {39999u, 79u, 40000u, 1u, 1u},
        {40000u, 80u, 42000u, 1u, 1u},
        {103999u, 111u, 104000u, 1u, 1u},
        {104000u, 112u, 120000u, 1u, 1u},
        {343999u, 126u, 344000u, 1u, 1u},
        {344000u, 127u, 900000u, 1u, 1u},
        {900000u, 127u, 900000u, 1u, 1u},
    };
    const size_t count = sizeof(cases) / sizeof(cases[0]);

    for (size_t i = 0; i < count; i++) {
        const BoundaryCase &c = cases[i];
        CHECK(PortFrameTailBucketIndex(c.us) == c.bucket);
        CHECK(PortFrameTailBucketUpperUs(c.bucket, 900000u) == c.upper);

        PortFrameTailHist h;
        PortFrameTailReset(&h);
        PortFrameTailRecord(&h, c.us);
        CHECK(h.frames == 1u);
        CHECK(h.over33 == c.over33);
        CHECK(h.miss30 == c.miss30);
        CHECK(h.buckets[c.bucket] == 1u);
        // Single sample clamps percentile to maxUs
        CHECK(PortFrameTailPercentileUs(&h, 50, c.us) == c.us);
        CHECK(PortFrameTailPercentileUs(&h, 90, c.us) == c.us);
        CHECK(PortFrameTailPercentileUs(&h, 99, c.us) == c.us);
    }

    // Default overflow upper bound is UINT32_MAX
    CHECK(PortFrameTailBucketUpperUs(127u) == 0xFFFFFFFFu);

    // Every bucket upper bound increases strictly through 126
    for (unsigned idx = 1; idx < 127u; idx++)
        CHECK(PortFrameTailBucketUpperUs(idx) > PortFrameTailBucketUpperUs(idx - 1u));
}

void TestOver33AndMiss30Counts()
{
    PortFrameTailHist h;
    PortFrameTailReset(&h);

    // Boundary mix: 33333, 33427 (2-VBlank), 34000, 34001 us
    for (int i = 0; i < 10; i++)
        PortFrameTailRecord(&h, 33333u);
    for (int i = 0; i < 5; i++)
        PortFrameTailRecord(&h, 33427u);
    for (int i = 0; i < 3; i++)
        PortFrameTailRecord(&h, 34000u);
    for (int i = 0; i < 2; i++)
        PortFrameTailRecord(&h, 34001u);

    CHECK(h.frames == 20u);
    CHECK(h.over33 == 10u);
    CHECK(h.miss30 == 2u);
}

void TestPercentilesAndMonotonicity()
{
    PortFrameTailHist h;
    PortFrameTailReset(&h);

    // 270 steady frames, 25 medium, 4 coarse, 1 overflow
    for (int i = 0; i < 270; i++)
        PortFrameTailRecord(&h, 33427u);
    for (int i = 0; i < 25; i++)
        PortFrameTailRecord(&h, 45000u);
    for (int i = 0; i < 4; i++)
        PortFrameTailRecord(&h, 125000u);
    PortFrameTailRecord(&h, 900000u);

    CHECK(h.frames == 300u);
    CHECK(h.over33 == 300u);
    CHECK(h.miss30 == 30u);

    // Ranks: p50=150, p90=270 (33.5 ms), p99=297 (136 ms)
    uint32_t p50 = PortFrameTailPercentileUs(&h, 50, 900000u);
    uint32_t p90 = PortFrameTailPercentileUs(&h, 90, 900000u);
    uint32_t p99 = PortFrameTailPercentileUs(&h, 99, 900000u);
    uint32_t p100 = PortFrameTailPercentileUs(&h, 100, 900000u);

    CHECK(p50 == 33500u);
    CHECK(p90 == 33500u);
    CHECK(p99 == 136000u);
    CHECK(p100 == 900000u);
    CHECK(p50 <= p90 && p90 <= p99 && p99 <= 900000u);

    // Overflow spike reaching p99 returns exact maxUs
    PortFrameTailReset(&h);
    for (int i = 0; i < 98; i++)
        PortFrameTailRecord(&h, 33200u);
    PortFrameTailRecord(&h, 400000u);
    PortFrameTailRecord(&h, 900000u);
    CHECK(PortFrameTailPercentileUs(&h, 50, 900000u) == 33500u);
    CHECK(PortFrameTailPercentileUs(&h, 90, 900000u) == 33500u);
    CHECK(PortFrameTailPercentileUs(&h, 99, 900000u) == 900000u);

    // Clamping to maxUs below bucket upper bound
    PortFrameTailReset(&h);
    for (int i = 0; i < 100; i++)
        PortFrameTailRecord(&h, 33200u);
    CHECK(PortFrameTailPercentileUs(&h, 50, 33200u) == 33200u);
    CHECK(PortFrameTailPercentileUs(&h, 90, 33200u) == 33200u);
    CHECK(PortFrameTailPercentileUs(&h, 99, 33200u) == 33200u);

    // Monotonicity across 1..100 for mixed distribution
    PortFrameTailReset(&h);
    const uint32_t samples[] = {1000u, 16667u, 33333u, 33427u, 39999u, 40000u, 60000u, 104000u, 250000u, 500000u};
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++)
        PortFrameTailRecord(&h, samples[i]);
    uint32_t prev = 0;
    for (unsigned pct = 1; pct <= 100; pct++) {
        uint32_t cur = PortFrameTailPercentileUs(&h, pct, 500000u);
        CHECK(cur >= prev);
        CHECK(cur <= 500000u);
        prev = cur;
    }
    CHECK(prev == 500000u);
}

}  // namespace

int main()
{
    TestEmptyAndReset();
    TestBucketBoundaries();
    TestOver33AndMiss30Counts();
    TestPercentilesAndMonotonicity();
    printf("frame_tail_3ds: ok\n");
    return 0;
}
