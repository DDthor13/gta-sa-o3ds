#ifndef GTASA_3DS_STREAM_TUNING_H
#define GTASA_3DS_STREAM_TUNING_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>

// Extra headroom cleared from zero-ref TXDs once texture-pool eviction triggers.
const size_t PORT_STREAM_TEXPOOL_HYSTERESIS_BYTES = 512u * 1024u;

// Queue depth above which SD reads trim audio yield waits under pressure.
const int32_t PORT_STREAM_HIGH_PRESSURE_REQUESTS = 16;

// Smooth trailing frame duration with an exponential average that rejects single-frame spikes.
inline uint32_t PortStreamSmoothRestUs(uint32_t prevRestUs, uint32_t measuredRestUs)
{
    if (prevRestUs == 0u)
        return measuredRestUs;
    return (uint32_t)(((uint64_t)prevRestUs * 3u + (uint64_t)measuredRestUs) / 4u);
}

// Raise the minimum conversion budget at slow frame pacing when requests accumulate.
inline uint32_t PortStreamEffectiveMinBudgetUs(uint32_t framePeriodUs, int32_t numRequested, uint32_t minUs,
                                               uint32_t maxUs)
{
    uint64_t effectiveMinUs = minUs;
    if (framePeriodUs >= 42000u && numRequested >= 10)
        effectiveMinUs += 2500u;
    if (effectiveMinUs > maxUs)
        effectiveMinUs = maxUs;
    return (uint32_t)effectiveMinUs;
}

// Compute the bounded per-frame streaming conversion budget in microseconds for current pacing.
inline uint32_t PortStreamBudgetUs(int32_t leftUs, uint32_t restUs, uint32_t framePeriodUs, int32_t numRequested,
                                   uint32_t marginUs, uint32_t minUs, uint32_t maxUs)
{
    uint32_t effectiveMinUs = PortStreamEffectiveMinBudgetUs(framePeriodUs, numRequested, minUs, maxUs);
    int64_t spareUs = (int64_t)leftUs - (int64_t)restUs - (int64_t)marginUs;
    if (spareUs <= (int64_t)effectiveMinUs)
        return effectiveMinUs;
    if (spareUs >= (int64_t)maxUs)
        return maxUs;
    return (uint32_t)spareUs;
}

// Shift the streaming ring smoothly ahead along velocity, clamped to half the streaming radius.
inline void PortStreamRingOffsetXY(float velX, float velY, float streamingRadius, float *outDx, float *outDy)
{
    const float minSpeed = 12.0f;
    const float absMaxShift = 45.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    float maxShift = streamingRadius > 0.0f ? streamingRadius * 0.5f : 0.0f;
    if (maxShift > absMaxShift)
        maxShift = absMaxShift;
    float speedSq = velX * velX + velY * velY;
    if (maxShift > 0.0f && speedSq > minSpeed * minSpeed) {
        float speed = sqrtf(speedSq);
        float shift = speed - minSpeed;
        if (shift > maxShift)
            shift = maxShift;
        float scale = shift / speed;
        dx = velX * scale;
        dy = velY * scale;
    }
    if (outDx)
        *outDx = dx;
    if (outDy)
        *outDy = dy;
}

// Widen streaming hint buckets to 32 m at aircraft speeds to coalesce seeks.
inline int PortStreamHintShift(float horizSpeed)
{
    return horizSpeed > 35.0f ? 5 : 3;
}

// Scale maximum forward streaming lead linearly from 60 m to 120 m while flying.
inline float PortStreamLeadMax(float horizSpeed)
{
    if (!(horizSpeed > 35.0f))
        return 60.0f;
    if (horizSpeed >= 70.0f)
        return 120.0f;
    float ratio = (horizSpeed - 35.0f) / (70.0f - 35.0f);
    return 60.0f + ratio * (120.0f - 60.0f);
}

// Compute the texture-pool free-byte target including a 512 KiB hysteresis band.
inline size_t PortStreamTexPoolHysteresisTarget(size_t needBytes, size_t reserveBytes)
{
    const size_t maxSize = (size_t)-1;
    size_t base = needBytes > maxSize - reserveBytes ? maxSize : needBytes + reserveBytes;
    return base > maxSize - PORT_STREAM_TEXPOOL_HYSTERESIS_BYTES ? maxSize
                                                                 : base + PORT_STREAM_TEXPOOL_HYSTERESIS_BYTES;
}

// Halve SD audio-yield waits under high streaming queue pressure, keeping at least two.
inline int PortStreamAudioYieldMaxWaits(int defaultWaits, bool highPressure)
{
    if (defaultWaits <= 0)
        return 0;
    if (!highPressure || defaultWaits < 2)
        return defaultWaits;
    int trimmed = defaultWaits / 2;
    return trimmed < 2 ? 2 : trimmed;
}

// Signal whether the streaming request queue is under heavy load for SD scheduling.
void PortCdStreamSetHighPressure(bool high);

// Return whether a valid streaming channel is idle or errored without clearing errors.
bool PortCdStreamIsReady(int cid);

#endif
