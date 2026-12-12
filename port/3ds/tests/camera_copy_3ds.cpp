#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "camera_copy_3ds.h"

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

bool Near(float a, float b, float eps = 1e-5f)
{
    return fabsf(a - b) <= eps;
}

uint32_t TiledOffset(uint32_t x, uint32_t y, uint32_t width)
{
    uint32_t morton = (x & 1u) | ((y & 1u) << 1) | ((x & 2u) << 1) | ((y & 2u) << 2) |
                      ((x & 4u) << 2) | ((y & 4u) << 3);
    return ((y >> 3) * (width >> 3) + (x >> 3)) * 64u + morton;
}

// Byte-exact simulation of PICA200 GX_TextureCopy with 16-byte line/gap units
void SimulateGXTextureCopy(const uint8_t *src, uint16_t inLineUnits, uint16_t inGapUnits, uint8_t *dst,
                           uint16_t outLineUnits, uint16_t outGapUnits, size_t copyBytes)
{
    size_t inLine = (size_t)inLineUnits * 16u;
    size_t inGap = (size_t)inGapUnits * 16u;
    size_t outLine = (size_t)outLineUnits * 16u;
    size_t outGap = (size_t)outGapUnits * 16u;
    size_t copied = 0;
    size_t inPos = 0;
    size_t outPos = 0;
    size_t inChunkLeft = inLine;
    size_t outChunkLeft = outLine;
    while (copied < copyBytes) {
        size_t step = copyBytes - copied;
        if (inChunkLeft < step)
            step = inChunkLeft;
        if (outChunkLeft < step)
            step = outChunkLeft;
        memcpy(dst + outPos, src + inPos, step);
        copied += step;
        inPos += step;
        outPos += step;
        inChunkLeft -= step;
        outChunkLeft -= step;
        if (inChunkLeft == 0) {
            inPos += inGap;
            inChunkLeft = inLine;
        }
        if (outChunkLeft == 0) {
            outPos += outGap;
            outChunkLeft = outLine;
        }
    }
}

void CheckLayoutAndRejections()
{
    PortCameraCopyLayout layout;
    CHECK(PortCameraCopyBuildLayout(400, 240, 512, 256, &layout));
    CHECK(layout.texWidth == 256 && layout.texHeight == 512);
    CHECK(layout.tileRows == 50 && layout.rowOffsetTiles == 0);
    CHECK(layout.inLineUnits == 480 && layout.inGapUnits == 0);
    CHECK(layout.outLineUnits == 480 && layout.outGapUnits == 32);
    CHECK(layout.outByteOffset == 0u);
    CHECK(layout.copyBytes == 240u * 400u * 4u);
    CHECK(layout.totalBytes == 256u * 512u * 4u);
    CHECK(layout.outByteOffset + (size_t)layout.tileRows * ((size_t)layout.outLineUnits + layout.outGapUnits) * 16u <=
          layout.totalBytes);

    // Reject unaligned or out-of-range inputs
    CHECK(!PortCameraCopyBuildLayout(0, 240, 512, 256, &layout));
    CHECK(!PortCameraCopyBuildLayout(400, 240, 0, 256, &layout));
    CHECK(!PortCameraCopyBuildLayout(401, 240, 512, 256, &layout));
    CHECK(!PortCameraCopyBuildLayout(400, 239, 512, 256, &layout));
    CHECK(!PortCameraCopyBuildLayout(1032, 240, 512, 256, &layout));
    CHECK(!PortCameraCopyBuildLayout(400, 240, 512, 256, NULL));
}

void CheckCornerUVs()
{
    PortCameraCopyLayout layout;
    CHECK(PortCameraCopyBuildLayout(400, 240, 512, 256, &layout));
    float u = 0.0f, v = 0.0f;

    // Top-left (0.5, 0.5)
    PortCameraCopyRemapUV(layout, 0.5f / 512.0f, 0.5f / 256.0f, &u, &v);
    CHECK(Near(u, 239.5f / 256.0f) && Near(v, 511.5f / 512.0f));

    // Top-right (399.5, 0.5)
    PortCameraCopyRemapUV(layout, 399.5f / 512.0f, 0.5f / 256.0f, &u, &v);
    CHECK(Near(u, 239.5f / 256.0f) && Near(v, 112.5f / 512.0f));

    // Bottom-left (0.5, 239.5)
    PortCameraCopyRemapUV(layout, 0.5f / 512.0f, 239.5f / 256.0f, &u, &v);
    CHECK(Near(u, 0.5f / 256.0f) && Near(v, 511.5f / 512.0f));

    // Bottom-right (399.5, 239.5)
    PortCameraCopyRemapUV(layout, 399.5f / 512.0f, 239.5f / 256.0f, &u, &v);
    CHECK(Near(u, 0.5f / 256.0f) && Near(v, 112.5f / 512.0f));
}

// Round-trip every 400x240 screen pixel through Morton tiling, GX_TextureCopy, and PICA sampling
void CheckFullScreenRoundTrip()
{
    PortCameraCopyLayout layout;
    CHECK(PortCameraCopyBuildLayout(400, 240, 512, 256, &layout));

    std::vector<uint32_t> topTarget(240u * 400u, 0u);
    std::vector<uint32_t> texture(256u * 512u, 0xdeadbeefu);

    // Mtx_OrthoTilt places game pixel (x, y) at fbX = 239 - y, fbY = x
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 400; x++) {
            uint32_t fbX = (uint32_t)(239 - y);
            uint32_t fbY = (uint32_t)x;
            uint32_t tag = 0xff000000u | ((uint32_t)x << 12) | (uint32_t)y;
            topTarget[TiledOffset(fbX, fbY, 240u)] = tag;
        }
    }

    SimulateGXTextureCopy((const uint8_t *)&topTarget[0], layout.inLineUnits, layout.inGapUnits,
                          (uint8_t *)&texture[0] + layout.outByteOffset, layout.outLineUnits, layout.outGapUnits,
                          layout.copyBytes);

    // Sample every screen pixel (x + 0.5, y + 0.5) via RW UVs -> RemapUV -> PICA texture lookup
    int mismatches = 0;
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 400; x++) {
            float rwU = ((float)x + 0.5f) / 512.0f;
            float rwV = ((float)y + 0.5f) / 256.0f;
            float texU = 0.0f, texV = 0.0f;
            PortCameraCopyRemapUV(layout, rwU, rwV, &texU, &texV);
            int memX = (int)floorf(texU * (float)layout.texWidth);
            // PICA200 samples v = 0 from the last stored row (height - 1)
            int memY = (int)floorf((1.0f - texV) * (float)layout.texHeight);
            if (memX < 0 || memX >= layout.texWidth || memY < 0 || memY >= layout.texHeight) {
                mismatches++;
                continue;
            }
            uint32_t got = texture[TiledOffset((uint32_t)memX, (uint32_t)memY, (uint32_t)layout.texWidth)];
            uint32_t expected = 0xff000000u | ((uint32_t)x << 12) | (uint32_t)y;
            if (got != expected)
                mismatches++;
        }
    }
    CHECK(mismatches == 0);
}

}  // namespace

int main()
{
    CheckLayoutAndRejections();
    CheckCornerUVs();
    CheckFullScreenRoundTrip();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
