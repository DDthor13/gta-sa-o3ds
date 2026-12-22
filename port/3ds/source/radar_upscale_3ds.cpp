#include "radar_upscale_3ds.h"

#include "dxt_3ds.h"

namespace {

const uint32_t MIX_SHIFT = 16u;

inline char LowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

inline int AbsInt(int v)
{
    return v < 0 ? -v : v;
}

inline int Channel(uint32_t pixel, int shift)
{
    return (int)((pixel >> shift) & 255u);
}

// Offset of a texel in 8x8 Morton tiles stored row by row.
inline uint32_t TiledOffset(uint32_t x, uint32_t y, uint32_t width)
{
    const uint32_t morton =
        (x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) | ((y & 2u) << 2) | ((x & 4u) << 2) | ((y & 4u) << 3);
    return ((y >> 3) * (width >> 3) + (x >> 3)) * 64u + morton;
}

inline uint32_t Expand565(uint16_t texel)
{
    const uint32_t r = (texel >> 11) & 31u;
    const uint32_t g = (texel >> 5) & 63u;
    const uint32_t b = texel & 31u;
    return ((r << 3) | (r >> 2)) | (((g << 2) | (g >> 4)) << 8) | (((b << 3) | (b >> 2)) << 16);
}

// Perceptual colour distance scaled to 0..223, the edge weight table's index range.
inline int ColorDist(uint32_t a, uint32_t b)
{
    const int dr = AbsInt(Channel(a, 0) - Channel(b, 0));
    const int dg = AbsInt(Channel(a, 8) - Channel(b, 8));
    const int db = AbsInt(Channel(a, 16) - Channel(b, 16));
    return (dr * 2 + dg * 4 + db) >> 3;
}

void LoadRow(const uint16_t *tiled, uint32_t y, uint32_t *row)
{
    for (uint32_t x = 0; x < PORT_RADAR_TILE_DIM; x++)
        row[x] = Expand565(tiled[TiledOffset(x, y, PORT_RADAR_TILE_DIM)]);
}

// Blend one output texel from centre e, its nearer vertical and horizontal neighbours, and corner c.
uint32_t BlendCorner(const PortRadarUpscaleWork &work, uint32_t e, uint32_t v, uint32_t h, uint32_t c)
{
    if (e == v && e == h && e == c)
        return e;
    const int dV = ColorDist(e, v);
    const int dH = ColorDist(e, h);
    const int dC = ColorDist(e, c);
    const int dVH = ColorDist(v, h);

    int wE = 9 * 16;
    int wV = 0;
    int wH = 0;
    int wC = 0;
    if (dC < dV && dC < dH && dC + 20 < (dV + dH) / 2) {
        // Keep thin diagonal roads through e and c connected.
        wE = 11;
        wC = 4;
        if (dV + dH < 90) {
            wV = 1;
            wH = 1;
        }
    } else if (dVH + 20 < dV && dVH + 20 < dH && dVH < dC) {
        // Bevel diagonal borders that cut between e and both neighbours.
        wE = 10;
        wV = 3;
        wH = 3;
    } else {
        // Weights fall with distance, so street borders stay crisp.
        wV = 3 * work.edgeWeight[dV];
        wH = 3 * work.edgeWeight[dH];
        wC = work.edgeWeight[dC];
    }

    const uint32_t sum = (uint32_t)(wE + wV + wH + wC);
    const uint32_t scale = work.reciprocal[sum];
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const uint32_t mixed = (uint32_t)(wE * Channel(e, shift) + wV * Channel(v, shift) + wH * Channel(h, shift) +
                                          wC * Channel(c, shift));
        uint32_t value = ((mixed + (sum >> 1)) * scale) >> MIX_SHIFT;
        out |= (value > 255u ? 255u : value) << shift;
    }
    return out;
}

void ScaleRow(const PortRadarUpscaleWork &work, const uint32_t *up, const uint32_t *mid, const uint32_t *down,
              uint32_t *outUpper, uint32_t *outLower)
{
    for (uint32_t x = 0; x < PORT_RADAR_TILE_DIM; x++) {
        const uint32_t left = x > 0u ? x - 1u : 0u;
        const uint32_t right = x + 1u < PORT_RADAR_TILE_DIM ? x + 1u : x;
        const uint32_t e = mid[x];
        outUpper[x * 2u] = BlendCorner(work, e, up[x], mid[left], up[left]);
        outUpper[x * 2u + 1u] = BlendCorner(work, e, up[x], mid[right], up[right]);
        outLower[x * 2u] = BlendCorner(work, e, down[x], mid[left], down[left]);
        outLower[x * 2u + 1u] = BlendCorner(work, e, down[x], mid[right], down[right]);
    }
}

// Sharpen a texel against its cross neighbours, clamped to their range to avoid halos.
uint32_t Sharpen(uint32_t mid, uint32_t up, uint32_t down, uint32_t left, uint32_t right)
{
    if (mid == up && mid == down && mid == left && mid == right)
        return mid;
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const int c = Channel(mid, shift);
        const int n[4] = {Channel(up, shift), Channel(down, shift), Channel(left, shift), Channel(right, shift)};
        int lo = c;
        int hi = c;
        int diff = 4 * c;
        for (int i = 0; i < 4; i++) {
            if (n[i] < lo)
                lo = n[i];
            if (n[i] > hi)
                hi = n[i];
            diff -= n[i];
        }
        int value = c + diff * 3 / 16;
        if (value < lo)
            value = lo;
        if (value > hi)
            value = hi;
        out |= (uint32_t)value << shift;
    }
    return out;
}

void StoreSharpenedRow(const uint32_t *up, const uint32_t *mid, const uint32_t *down, uint32_t y, uint16_t *tiled)
{
    for (uint32_t x = 0; x < PORT_RADAR_UPSCALE_DIM; x++) {
        const uint32_t left = x > 0u ? x - 1u : 0u;
        const uint32_t right = x + 1u < PORT_RADAR_UPSCALE_DIM ? x + 1u : x;
        const uint32_t p = Sharpen(mid[x], up[x], down[x], mid[left], mid[right]);
        tiled[TiledOffset(x, y, PORT_RADAR_UPSCALE_DIM)] = PortPackRgb565Dither(
            (unsigned char)Channel(p, 0), (unsigned char)Channel(p, 8), (unsigned char)Channel(p, 16), x, y);
    }
}

void InitWork(PortRadarUpscaleWork *work)
{
    work->reciprocal[0] = 0u;
    for (uint32_t i = 1u; i <= 256u; i++)
        work->reciprocal[i] = ((1u << MIX_SHIFT) + i / 2u) / i;
    for (uint32_t i = 0u; i < 224u; i++)
        work->edgeWeight[i] = (uint8_t)(256u / (16u + i));
}

}  // namespace

bool PortIsRadarTileName(const char *name)
{
    static const char prefix[] = "radar";
    if (!name)
        return false;
    for (int i = 0; i < 5; i++)
        if (LowerAscii(name[i]) != prefix[i])
            return false;
    int digits = 0;
    int value = 0;
    for (const char *c = name + 5; *c; c++) {
        if (*c < '0' || *c > '9' || ++digits > 3)
            return false;
        value = value * 10 + (*c - '0');
    }
    return digits >= 2 && value < 144;
}

bool PortRadarRangeWantsUpscale(float rangeMeters)
{
    return rangeMeters <= PORT_RADAR_UPSCALE_MAX_RANGE + 0.5f;
}

bool PortRadarCanUpscaleTile(uint32_t upscaledCount, size_t poolFreeBytes, size_t poolReserve,
                             size_t linearFreeBytes, size_t linearReserve)
{
    if (upscaledCount >= PORT_RADAR_UPSCALE_MAX_TILES)
        return false;
    if (poolFreeBytes < poolReserve || poolFreeBytes - poolReserve < PORT_RADAR_UPSCALE_BYTES)
        return false;
    return linearFreeBytes >= linearReserve && linearFreeBytes - linearReserve >= PORT_RADAR_UPSCALE_BYTES;
}

void PortRadarDecodeDxt1(const uint8_t *blocks, uint16_t *tiled)
{
    const uint32_t blocksPerRow = PORT_RADAR_TILE_DIM / 4u;
    for (uint32_t by = 0; by < blocksPerRow; by++) {
        // Image rows run top to bottom while texture storage runs bottom to top.
        const uint32_t storedY = PORT_RADAR_TILE_DIM - 4u - by * 4u;
        for (uint32_t bx = 0; bx < blocksPerRow; bx++, blocks += 8) {
            const unsigned short first = (unsigned short)(blocks[0] | (blocks[1] << 8));
            const unsigned short second = (unsigned short)(blocks[2] | (blocks[3] << 8));
            uint32_t indices = (uint32_t)blocks[4] | ((uint32_t)blocks[5] << 8) | ((uint32_t)blocks[6] << 16) |
                               ((uint32_t)blocks[7] << 24);
            const uint32_t ends[2] = {Expand565(first), Expand565(second)};
            unsigned char colors[4][4];
            for (int i = 0; i < 2; i++)
                for (int channel = 0; channel < 3; channel++)
                    colors[i][channel] = (unsigned char)Channel(ends[i], channel * 8);
            PortDxtInterpolate(first, second, false, false, colors);
            uint16_t packed[4] = {first, second, 0, 0};
            for (int i = 2; i < 4; i++)
                packed[i] = (uint16_t)((((colors[i][0] * 31u + 127u) / 255u) << 11) |
                                       (((colors[i][1] * 63u + 127u) / 255u) << 5) |
                                       ((colors[i][2] * 31u + 127u) / 255u));
            // A 4x4 block is one contiguous Morton run in tiled storage.
            uint16_t *run = tiled + TiledOffset(bx * 4u, storedY, PORT_RADAR_TILE_DIM);
            for (uint32_t row = 0; row < 4u; row++) {
                const uint32_t y = 3u - row;
                for (uint32_t x = 0; x < 4u; x++, indices >>= 2)
                    run[(x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) | ((y & 2u) << 2)] = packed[indices & 3u];
            }
        }
    }
}

void PortRadarUpscaleTile(const uint16_t *tiledSource, uint16_t *tiledOutput, PortRadarUpscaleWork *work)
{
    InitWork(work);
    LoadRow(tiledSource, 0, work->source[0]);
    for (uint32_t y = 0; y < PORT_RADAR_TILE_DIM; y++) {
        const bool last = y + 1u == PORT_RADAR_TILE_DIM;
        if (!last)
            LoadRow(tiledSource, y + 1u, work->source[(y + 1u) % 3u]);
        const uint32_t *mid = work->source[y % 3u];
        const uint32_t *up = y ? work->source[(y - 1u) % 3u] : mid;
        const uint32_t *down = last ? mid : work->source[(y + 1u) % 3u];
        const uint32_t row = y * 2u;
        ScaleRow(*work, up, mid, down, work->scaled[row & 3u], work->scaled[(row + 1u) & 3u]);

        // Sharpen each row once both of its neighbours exist in the ring.
        if (row)
            StoreSharpenedRow(work->scaled[(row - 2u) & 3u], work->scaled[(row - 1u) & 3u], work->scaled[row & 3u],
                              row - 1u, tiledOutput);
        StoreSharpenedRow(work->scaled[(row ? row - 1u : 0u) & 3u], work->scaled[row & 3u],
                          work->scaled[(row + 1u) & 3u], row, tiledOutput);
        if (last)
            StoreSharpenedRow(work->scaled[row & 3u], work->scaled[(row + 1u) & 3u], work->scaled[(row + 1u) & 3u],
                              row + 1u, tiledOutput);
    }
}
