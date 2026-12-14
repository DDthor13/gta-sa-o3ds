#ifndef GTASA_3DS_DECODED_TEX_H
#define GTASA_3DS_DECODED_TEX_H

#include <stddef.h>
#include <stdint.h>

// Upper bound on scaled pool demand per dictionary to prevent single-load eviction thrashing.
const uint32_t GTASA_3DS_DECODED_DEMAND_CAP = 6u * 1024u * 1024u;

// Return initial top mip levels skipped when decoding an uncached texture.
inline uint32_t PortDecodedTexInitialSkip(uint32_t width, uint32_t height, uint32_t numMipLevels, bool isRadar)
{
    if (isRadar || numMipLevels <= 1u || width == 0u || height == 0u)
        return 0u;
    uint32_t maxDim = width > height ? width : height;
    if (maxDim >= 1024u && numMipLevels > 2u && (width >> 2) >= 8u && (height >> 2) >= 8u)
        return 2u;
    if (maxDim >= 256u && numMipLevels > 1u && (width >> 1) >= 8u && (height >> 1) >= 8u)
        return 1u;
    return 0u;
}

// Return next higher mip skip while shifted dimensions stay at or above 8x8.
inline uint32_t PortDecodedTexNextSkip(uint32_t width, uint32_t height, uint32_t numMipLevels, uint32_t currentSkip)
{
    if (width == 0u || height == 0u || numMipLevels <= 1u)
        return 0u;
    uint32_t next = currentSkip + 1u;
    if (next >= 31u || next >= numMipLevels)
        return 0u;
    if ((width >> next) < 8u || (height >> next) < 8u)
        return 0u;
    return next;
}

// Compute decoded dimensions after skipping top mip levels, clamped at one pixel.
inline void PortDecodedTexShiftedDims(uint32_t width, uint32_t height, uint32_t skip, uint32_t *outW, uint32_t *outH)
{
    uint32_t w = 0u;
    uint32_t h = 0u;
    if (width > 0u) {
        w = skip < 31u ? (width >> skip) : 0u;
        if (w == 0u)
            w = 1u;
    }
    if (height > 0u) {
        h = skip < 31u ? (height >> skip) : 0u;
        if (h == 0u)
            h = 1u;
    }
    if (outW)
        *outW = w;
    if (outH)
        *outH = h;
}

// Compute remaining mip level count after skipping top levels.
inline uint32_t PortDecodedTexLevelCount(uint32_t numMipLevels, uint32_t skip)
{
    uint32_t total = numMipLevels ? numMipLevels : 1u;
    return skip < total ? total - skip : 1u;
}

// Estimate texture-pool eviction demand from dictionary byte size and cache availability.
inline uint32_t PortDecodedTexPoolDemand(uint32_t imageBytes, bool cacheActive)
{
    if (cacheActive || imageBytes == 0u)
        return imageBytes;
    uint64_t scaled = ((uint64_t)imageBytes * 5u) / 2u;
    uint64_t cap =
        imageBytes > GTASA_3DS_DECODED_DEMAND_CAP ? (uint64_t)imageBytes : (uint64_t)GTASA_3DS_DECODED_DEMAND_CAP;
    if (scaled > cap)
        scaled = cap;
    if (scaled > 0xffffffffu)
        scaled = 0xffffffffu;
    return (uint32_t)scaled;
}

// Return true when the pre-converted texture cache is open and active.
bool PortTexCacheIsActive();

#endif
