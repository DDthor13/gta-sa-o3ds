#ifndef GTASA_3DS_FRAME_TAIL_H
#define GTASA_3DS_FRAME_TAIL_H

#include <stdint.h>
#include <string.h>

// Piecewise-linear histogram recording frame-time tails across three resolution bands.
// - [0..79]: 0..40,000 us in 500 us steps
// - [80..111]: 40,000..104,000 us in 2,000 us steps
// - [112..126]: 104,000..344,000 us in 16,000 us steps
// - [127]: overflow above 344,000 us
enum {
    PORT_FRAME_TAIL_BUCKETS = 128,
    PORT_FRAME_TAIL_FINE_END = 80,
    PORT_FRAME_TAIL_MED_END = 112,
    PORT_FRAME_TAIL_COARSE_END = 127,
    PORT_FRAME_TAIL_FINE_STEP_US = 500,
    PORT_FRAME_TAIL_MED_STEP_US = 2000,
    PORT_FRAME_TAIL_COARSE_STEP_US = 16000,
    PORT_FRAME_TAIL_FINE_MAX_US = 40000,
    PORT_FRAME_TAIL_MED_MAX_US = 104000,
    PORT_FRAME_TAIL_COARSE_MAX_US = 344000,
    // Nominal 30.0 Hz frame budget
    PORT_FRAME_TAIL_OVER33_US = 33333,
    // Real 59.83 Hz 2-VBlank plus jitter margin
    PORT_FRAME_TAIL_MISS30_US = 34000
};

struct PortFrameTailHist {
    uint32_t frames;
    uint32_t over33;
    uint32_t miss30;
    uint32_t buckets[PORT_FRAME_TAIL_BUCKETS];
};

inline void PortFrameTailReset(PortFrameTailHist *h)
{
    memset(h, 0, sizeof(*h));
}

inline unsigned PortFrameTailBucketIndex(uint32_t us)
{
    if (us < PORT_FRAME_TAIL_FINE_MAX_US)
        return (unsigned)(us / PORT_FRAME_TAIL_FINE_STEP_US);
    if (us < PORT_FRAME_TAIL_MED_MAX_US)
        return PORT_FRAME_TAIL_FINE_END + (unsigned)((us - PORT_FRAME_TAIL_FINE_MAX_US) / PORT_FRAME_TAIL_MED_STEP_US);
    if (us < PORT_FRAME_TAIL_COARSE_MAX_US)
        return PORT_FRAME_TAIL_MED_END + (unsigned)((us - PORT_FRAME_TAIL_MED_MAX_US) / PORT_FRAME_TAIL_COARSE_STEP_US);
    return PORT_FRAME_TAIL_COARSE_END;
}

inline void PortFrameTailRecord(PortFrameTailHist *h, uint32_t us)
{
    h->frames++;
    if (us > PORT_FRAME_TAIL_OVER33_US) {
        h->over33++;
        if (us > PORT_FRAME_TAIL_MISS30_US)
            h->miss30++;
    }
    h->buckets[PortFrameTailBucketIndex(us)]++;
}

inline uint32_t PortFrameTailBucketUpperUs(unsigned idx, uint32_t maxUs = 0xFFFFFFFFu)
{
    if (idx < PORT_FRAME_TAIL_FINE_END)
        return (uint32_t)(idx + 1u) * PORT_FRAME_TAIL_FINE_STEP_US;
    if (idx < PORT_FRAME_TAIL_MED_END)
        return PORT_FRAME_TAIL_FINE_MAX_US +
               (uint32_t)(idx - PORT_FRAME_TAIL_FINE_END + 1u) * PORT_FRAME_TAIL_MED_STEP_US;
    if (idx < PORT_FRAME_TAIL_COARSE_END)
        return PORT_FRAME_TAIL_MED_MAX_US +
               (uint32_t)(idx - PORT_FRAME_TAIL_MED_END + 1u) * PORT_FRAME_TAIL_COARSE_STEP_US;
    return maxUs;
}

inline uint32_t PortFrameTailPercentileUs(const PortFrameTailHist *h, unsigned pct, uint32_t maxUs)
{
    if (!h || !h->frames || !pct)
        return 0;
    if (pct > 100)
        pct = 100;
    // Ceiling 1-based rank in 64-bit arithmetic
    uint32_t target = (uint32_t)(((unsigned long long)h->frames * pct + 99ull) / 100ull);
    uint32_t seen = 0;
    for (unsigned i = 0; i < PORT_FRAME_TAIL_BUCKETS; i++) {
        seen += h->buckets[i];
        if (seen >= target) {
            uint32_t upper = PortFrameTailBucketUpperUs(i, maxUs);
            return upper > maxUs ? maxUs : upper;
        }
    }
    return maxUs;
}

#endif
