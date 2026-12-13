#include "../source/dxt_3ds.h"

#include <stdio.h>

static int failures;

static void CheckPixel(const char *name, const unsigned char pixel[4], int red, int green, int blue, int alpha)
{
    if (pixel[0] != red || pixel[1] != green || pixel[2] != blue || pixel[3] != alpha) {
        fprintf(stderr, "%s: got %u,%u,%u,%u expected %d,%d,%d,%d\n", name, pixel[0], pixel[1], pixel[2], pixel[3], red,
                green, blue, alpha);
        failures++;
    }
}

static void CheckThreeColor(bool punchThrough)
{
    unsigned char colors[4][4] = {
        {8, 0, 0, 255}, {255, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0x0800, 0xf800, false, punchThrough, colors);
    CheckPixel("three-color midpoint", colors[2], 131, 0, 0, 255);
    CheckPixel(punchThrough ? "punch-through index 3" : "opaque index 3", colors[3], 0, 0, 0,
               punchThrough ? 0 : 255);
}

static void CheckFourColorTruncation()
{
    unsigned char colors[4][4] = {
        {255, 0, 0, 255}, {8, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0xf800, 0x0800, false, false, colors);
    CheckPixel("four-color first interpolation", colors[2], 172, 0, 0, 255);
    CheckPixel("four-color second interpolation", colors[3], 90, 0, 0, 255);
}

static void CheckSharedFourColor()
{
    unsigned char colors[4][4] = {
        {8, 0, 0, 255}, {255, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0x0800, 0xf800, true, false, colors);
    CheckPixel("shared four-color first interpolation", colors[2], 90, 0, 0, 255);
    CheckPixel("shared four-color second interpolation", colors[3], 172, 0, 0, 255);
}

static void CheckEqualEndpoints()
{
    unsigned char colors[4][4] = {
        {8, 0, 0, 255}, {8, 0, 0, 255}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };
    PortDxtInterpolate(0x0800, 0x0800, false, false, colors);
    CheckPixel("equal DXT1 midpoint", colors[2], 8, 0, 0, 255);
    CheckPixel("equal DXT1 index 3", colors[3], 0, 0, 0, 255);

    PortDxtInterpolate(0x0800, 0x0800, true, false, colors);
    CheckPixel("equal shared midpoint", colors[2], 8, 0, 0, 255);
    CheckPixel("equal shared index 3", colors[3], 8, 0, 0, 255);
}

static void CheckTexelPacking()
{
    // Pure black and white stay exact at all Bayer positions
    for (unsigned int y = 0; y < 2; y++) {
        for (unsigned int x = 0; x < 2; x++) {
            if (PortPackRgb565Dither(0, 0, 0, x, y) != 0x0000 ||
                PortPackRgb565Dither(255, 255, 255, x, y) != 0xffff ||
                PortPackRgba4Dither(0, 0, 0, 0, x, y) != 0x0000 ||
                PortPackRgba4Dither(255, 255, 255, 255, x, y) != 0xffff) {
                fprintf(stderr, "endpoint mismatch at %u,%u\n", x, y);
                failures++;
            }
        }
    }
    // Alpha 0 and 255 stay exact; intermediate alpha rounds without dithering
    for (int a = 0; a < 256; a++) {
        unsigned int expected = a == 0 ? 0u : (a == 255 ? 15u : ((unsigned int)a * 15u + 127u) / 255u);
        for (unsigned int y = 0; y < 2; y++) {
            for (unsigned int x = 0; x < 2; x++) {
                unsigned int got = PortPackRgba4Dither(128, 128, 128, (unsigned char)a, x, y) & 15u;
                if (got != expected) {
                    fprintf(stderr, "alpha %d at %u,%u: got %u expected %u\n", a, x, y, got, expected);
                    failures++;
                }
            }
        }
    }
    // Zero global bias across 0..255 on 5-bit, 6-bit, and 4-bit channels
    long sum5 = 0, sum6 = 0, sum4 = 0;
    for (int c = 0; c < 256; c++) {
        for (unsigned int y = 0; y < 2; y++) {
            for (unsigned int x = 0; x < 2; x++) {
                unsigned short p565 = PortPackRgb565Dither((unsigned char)c, (unsigned char)c, (unsigned char)c, x, y);
                unsigned short p4444 = PortPackRgba4Dither((unsigned char)c, (unsigned char)c, (unsigned char)c, 255, x, y);
                sum5 += (p565 >> 11) & 31;
                sum6 += (p565 >> 5) & 63;
                sum4 += (p4444 >> 12) & 15;
            }
        }
    }
    if (sum5 != 4L * 256L * 31L / 2L || sum6 != 4L * 256L * 63L / 2L || sum4 != 4L * 256L * 15L / 2L) {
        fprintf(stderr, "dither bias mismatch: %ld %ld %ld\n", sum5, sum6, sum4);
        failures++;
    }
    // GPU_RGBA8 word layout: R bits 31..24, G 23..16, B 15..8, A 7..0
    unsigned int packed = PortPackRgba8(0x11, 0x22, 0x33, 0x44);
    if (packed != 0x11223344u) {
        fprintf(stderr, "rgba8 pack: got 0x%08x\n", packed);
        failures++;
    }
    unsigned char bgra[4];
    PortUnpackRgba8Bgra(packed, true, bgra);
    CheckPixel("rgba8 unpack bgra alpha", bgra, 0x33, 0x22, 0x11, 0x44);
    PortUnpackRgba8Bgra(packed, false, bgra);
    CheckPixel("rgba8 unpack bgra opaque", bgra, 0x33, 0x22, 0x11, 255);
}

int main()
{
    CheckThreeColor(false);
    CheckThreeColor(true);
    CheckFourColorTruncation();
    CheckSharedFourColor();
    CheckEqualEndpoints();
    CheckTexelPacking();
    if (failures)
        return 1;
    printf("dxt color ok\n");
    return 0;
}
