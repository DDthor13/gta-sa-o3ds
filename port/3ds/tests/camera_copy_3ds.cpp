#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "camera_copy_3ds.h"
#include "../include/render_post_3ds.h"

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
    CHECK(!PortCameraCopyBuildScaledLayout(800, 240, 0, 240, 512, 256, &layout));
    CHECK(!PortCameraCopyBuildScaledLayout(800, 240, 400, 0, 512, 256, &layout));
}

void CheckScaledTargetRoundTrip(int srcWidth, int srcHeight, int expectTexW, int expectTexH)
{
    PortCameraCopyLayout layout;
    CHECK(PortCameraCopyBuildScaledLayout(srcWidth, srcHeight, 400, 240, 512, 256, &layout));
    CHECK(layout.texWidth == expectTexW && layout.texHeight == expectTexH);
    CHECK(layout.copyBytes == (size_t)srcWidth * (size_t)srcHeight * 4u);
    CHECK(layout.totalBytes == (size_t)expectTexW * (size_t)expectTexH * 4u);

    std::vector<uint32_t> topTarget((size_t)srcHeight * (size_t)srcWidth, 0u);
    std::vector<uint32_t> texture((size_t)expectTexW * (size_t)expectTexH, 0xdeadbeefu);

    for (int y = 0; y < srcHeight; y++) {
        for (int x = 0; x < srcWidth; x++) {
            uint32_t fbX = (uint32_t)(srcHeight - 1 - y);
            uint32_t fbY = (uint32_t)x;
            uint32_t tag = 0xff000000u | ((uint32_t)x << 12) | (uint32_t)y;
            topTarget[TiledOffset(fbX, fbY, (uint32_t)srcHeight)] = tag;
        }
    }

    SimulateGXTextureCopy((const uint8_t *)&topTarget[0], layout.inLineUnits, layout.inGapUnits,
                          (uint8_t *)&texture[0] + layout.outByteOffset, layout.outLineUnits, layout.outGapUnits,
                          layout.copyBytes);

    int mismatches = 0;
    int scaleX = srcWidth / 400;
    int scaleY = srcHeight / 240;
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 400; x++) {
            int sx = x * scaleX;
            int sy = y * scaleY;
            float rwU = ((float)x + 0.25f) / 512.0f;
            float rwV = ((float)y + 0.25f) / 256.0f;
            float texU = 0.0f, texV = 0.0f;
            PortCameraCopyRemapUV(layout, rwU, rwV, &texU, &texV);
            int memX = (int)floorf(texU * (float)layout.texWidth);
            int memY = (int)floorf((1.0f - texV) * (float)layout.texHeight);
            if (memX < 0 || memX >= layout.texWidth || memY < 0 || memY >= layout.texHeight) {
                mismatches++;
                continue;
            }
            uint32_t got = texture[TiledOffset((uint32_t)memX, (uint32_t)memY, (uint32_t)layout.texWidth)];
            uint32_t expected = 0xff000000u | ((uint32_t)sx << 12) | (uint32_t)sy;
            if (got != expected)
                mismatches++;
        }
    }
    CHECK(mismatches == 0);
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

void CheckBloomBlurKernel()
{
    CHECK(PORT_BLOOM_BLUR_TAPS == 3);
    CHECK(Near(PortBloomBlurOffset(0), 0.0f));
    CHECK(PortBloomBlurOffset(1) > 1.0f && PortBloomBlurOffset(1) < 2.0f);
    CHECK(Near(PortBloomBlurOffset(2), -PortBloomBlurOffset(1)));
    CHECK(Near(PortBloomBlurWeight(1), PortBloomBlurWeight(2)));

    float sum = 0.0f;
    int sum8 = 0;
    for (int i = 0; i < PORT_BLOOM_BLUR_TAPS; i++) {
        CHECK(PortBloomBlurWeight(i) > 0.0f);
        sum += PortBloomBlurWeight(i);
        sum8 += (int)(PortBloomBlurWeight(i) * 255.0f + 0.5f);
    }
    CHECK(Near(sum, 1.0f));
    CHECK(sum8 == 255);

    // Reconstruct the 5 discrete texel weights produced under hardware bilinear filtering.
    float frac = PortBloomBlurOffset(1) - 1.0f;
    float w0 = PortBloomBlurWeight(0);
    float w1 = PortBloomBlurWeight(1) * (1.0f - frac);
    float w2 = PortBloomBlurWeight(1) * frac;
    CHECK(w0 > w1 && w1 > w2 && w2 > 0.0f);
    CHECK(Near(w0 + 2.0f * (w1 + w2), 1.0f));
}

void CheckColourFilterSkip()
{
    // Black RGB with non-zero alpha produces zero additive colour contribution.
    PortPostColourFilterParams black = PortPostComputeColourFilter(0, 0, 0, 128, 0, 0, 0, 128, false);
    CHECK(!black.drawLift && !black.drawTint);
    PortPostColourFilterParams blackStereo = PortPostComputeColourFilter(0, 0, 0, 200, 0, 0, 0, 200, true);
    CHECK(!blackStereo.drawLift && !blackStereo.drawTint);

    // Zero alpha skips both quads regardless of RGB channels.
    PortPostColourFilterParams zeroAlpha = PortPostComputeColourFilter(255, 200, 150, 0, 120, 80, 40, 0, false);
    CHECK(!zeroAlpha.drawLift && !zeroAlpha.drawTint);

    // Sub-threshold RGB that truncates to zero skips both quads even with non-zero tint alpha.
    PortPostColourFilterParams truncZero = PortPostComputeColourFilter(1, 1, 1, 128, 1, 1, 1, 128, false);
    CHECK(!truncZero.drawLift && !truncZero.drawTint);

    // Low lift draws in mono, skips lift in stereo, and skips tint when tint alpha is zero.
    PortPostColourFilterParams lowMono = PortPostComputeColourFilter(200, 100, 50, 16, 0, 0, 0, 0, false);
    CHECK(lowMono.drawLift && !lowMono.drawTint);
    PortPostColourFilterParams lowStereo = PortPostComputeColourFilter(200, 100, 50, 16, 0, 0, 0, 0, true);
    CHECK(!lowStereo.drawLift && !lowStereo.drawTint);

    // Typical warm daylight grading enables both lift and tint quads with clamped values.
    PortPostColourFilterParams warm = PortPostComputeColourFilter(200, 150, 100, 64, 120, 90, 60, 64, true);
    CHECK(warm.drawLift && warm.drawTint);
    CHECK(warm.liftR == 60 && warm.liftG == 44 && warm.liftB == 30);
    CHECK(warm.tintR == 80 && warm.tintG == 59 && warm.tintB == 40 && warm.tintA == 4);
}

}  // namespace

int main()
{
    CheckLayoutAndRejections();
    CheckCornerUVs();
    CheckFullScreenRoundTrip();
    CheckScaledTargetRoundTrip(400, 480, 512, 512);
    CheckScaledTargetRoundTrip(800, 240, 256, 1024);
    CheckBloomBlurKernel();
    CheckColourFilterSkip();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
