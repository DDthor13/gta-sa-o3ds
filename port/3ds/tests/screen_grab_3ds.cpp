#include <stdio.h>
#include <string.h>
#include <vector>

#include "screen_grab_3ds.h"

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

void PutBgrPixel(std::vector<unsigned char> &fb, int srcFbW, int col, int row, unsigned char r, unsigned char g,
                 unsigned char b)
{
    size_t offset = ((size_t)col * (size_t)srcFbW + (size_t)row) * 3u;
    fb[offset + 0] = b;
    fb[offset + 1] = g;
    fb[offset + 2] = r;
}

bool PixelMatches(const std::vector<unsigned char> &rgbx, int dstW, int x, int y, unsigned char r, unsigned char g,
                  unsigned char b)
{
    size_t offset = ((size_t)y * (size_t)dstW + (size_t)x) * 4u;
    return rgbx[offset + 0] == r && rgbx[offset + 1] == g && rgbx[offset + 2] == b && rgbx[offset + 3] == 255;
}

void CheckRejections()
{
    unsigned char src[24] = {0};
    unsigned char dst[32] = {0};
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(NULL, 2, 4, dst, 4, 2));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 2, 4, NULL, 4, 2));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 2, 4, dst, 0, 2));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 2, 4, dst, 4, 0));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 3, 4, dst, 4, 2));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 2, 5, dst, 4, 2));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 2, 6, dst, 4, 2));
    CHECK(!PortScreenGrabUnrotateBgr8ToRgbx(src, 2, 12, dst, 4, 2));
}

// Verify 400x240 corner orientation, full-frame pixel mapping, and BGR-to-RGBX channel order.
void CheckNormal400x240()
{
    const int dstW = 400;
    const int dstH = 240;
    const int srcFbW = dstH;
    const int srcFbH = dstW;
    std::vector<unsigned char> src((size_t)srcFbW * (size_t)srcFbH * 3u, 0);
    std::vector<unsigned char> dst((size_t)dstW * (size_t)dstH * 4u, 0x55);

    for (int y = 0; y < dstH; y++) {
        int srcRow = srcFbW - 1 - y;
        for (int x = 0; x < dstW; x++) {
            unsigned char r = (unsigned char)((x * 3 + y * 5 + 17) & 0xff);
            unsigned char g = (unsigned char)((x * 7 + y * 11 + 53) & 0xff);
            unsigned char b = (unsigned char)((x * 13 + y * 17 + 97) & 0xff);
            PutBgrPixel(src, srcFbW, x, srcRow, r, g, b);
        }
    }

    // Override four corners with distinct asymmetric RGB values to catch swaps or flips.
    PutBgrPixel(src, srcFbW, 0, srcFbW - 1, 250, 10, 20);
    PutBgrPixel(src, srcFbW, dstW - 1, srcFbW - 1, 30, 240, 40);
    PutBgrPixel(src, srcFbW, 0, 0, 50, 60, 230);
    PutBgrPixel(src, srcFbW, dstW - 1, 0, 210, 120, 35);

    CHECK(PortScreenGrabUnrotateBgr8ToRgbx(&src[0], srcFbW, srcFbH, &dst[0], dstW, dstH));

    CHECK(PixelMatches(dst, dstW, 0, 0, 250, 10, 20));
    CHECK(PixelMatches(dst, dstW, dstW - 1, 0, 30, 240, 40));
    CHECK(PixelMatches(dst, dstW, 0, dstH - 1, 50, 60, 230));
    CHECK(PixelMatches(dst, dstW, dstW - 1, dstH - 1, 210, 120, 35));

    int mismatches = 0;
    for (int y = 0; y < dstH; y++) {
        for (int x = 0; x < dstW; x++) {
            if ((x == 0 || x == dstW - 1) && (y == 0 || y == dstH - 1))
                continue;
            unsigned char r = (unsigned char)((x * 3 + y * 5 + 17) & 0xff);
            unsigned char g = (unsigned char)((x * 7 + y * 11 + 53) & 0xff);
            unsigned char b = (unsigned char)((x * 13 + y * 17 + 97) & 0xff);
            if (!PixelMatches(dst, dstW, x, y, r, g, b))
                mismatches++;
        }
    }
    CHECK(mismatches == 0);
}

// Verify 800x240 wide mode 2:1 horizontal averaging, half-up rounding, and channel ordering.
void CheckWide800x240()
{
    const int dstW = 400;
    const int dstH = 240;
    const int srcFbW = dstH;
    const int srcFbH = dstW * 2;
    std::vector<unsigned char> src((size_t)srcFbW * (size_t)srcFbH * 3u, 0);
    std::vector<unsigned char> dst((size_t)dstW * (size_t)dstH * 4u, 0xaa);

    for (int y = 0; y < dstH; y++) {
        int srcRow = srcFbW - 1 - y;
        for (int x = 0; x < dstW; x++) {
            unsigned char r0 = (unsigned char)((x * 5 + y * 3) & 0xff);
            unsigned char g0 = (unsigned char)((x * 9 + y * 7 + 1) & 0xff);
            unsigned char b0 = (unsigned char)((x * 11 + y * 13 + 2) & 0xff);
            unsigned char r1 = (unsigned char)((x * 3 + y * 11 + 29) & 0xff);
            unsigned char g1 = (unsigned char)((x * 7 + y * 5 + 61) & 0xff);
            unsigned char b1 = (unsigned char)((x * 13 + y * 9 + 113) & 0xff);
            PutBgrPixel(src, srcFbW, x * 2, srcRow, r0, g0, b0);
            PutBgrPixel(src, srcFbW, x * 2 + 1, srcRow, r1, g1, b1);
        }
    }

    // Exercise odd/even sums and 255 boundaries at all four corners of wide output.
    PutBgrPixel(src, srcFbW, 0, srcFbW - 1, 0, 1, 254);
    PutBgrPixel(src, srcFbW, 1, srcFbW - 1, 1, 2, 255);

    PutBgrPixel(src, srcFbW, 798, srcFbW - 1, 10, 100, 200);
    PutBgrPixel(src, srcFbW, 799, srcFbW - 1, 20, 101, 200);

    PutBgrPixel(src, srcFbW, 0, 0, 255, 0, 127);
    PutBgrPixel(src, srcFbW, 1, 0, 255, 0, 128);

    PutBgrPixel(src, srcFbW, 798, 0, 0, 255, 10);
    PutBgrPixel(src, srcFbW, 799, 0, 255, 0, 11);

    CHECK(PortScreenGrabUnrotateBgr8ToRgbx(&src[0], srcFbW, srcFbH, &dst[0], dstW, dstH));

    CHECK(PixelMatches(dst, dstW, 0, 0, 1, 2, 255));
    CHECK(PixelMatches(dst, dstW, dstW - 1, 0, 15, 101, 200));
    CHECK(PixelMatches(dst, dstW, 0, dstH - 1, 255, 0, 128));
    CHECK(PixelMatches(dst, dstW, dstW - 1, dstH - 1, 128, 128, 11));

    int mismatches = 0;
    for (int y = 0; y < dstH; y++) {
        for (int x = 0; x < dstW; x++) {
            if ((x == 0 || x == dstW - 1) && (y == 0 || y == dstH - 1))
                continue;
            unsigned r0 = (unsigned)((x * 5 + y * 3) & 0xff);
            unsigned g0 = (unsigned)((x * 9 + y * 7 + 1) & 0xff);
            unsigned b0 = (unsigned)((x * 11 + y * 13 + 2) & 0xff);
            unsigned r1 = (unsigned)((x * 3 + y * 11 + 29) & 0xff);
            unsigned g1 = (unsigned)((x * 7 + y * 5 + 61) & 0xff);
            unsigned b1 = (unsigned)((x * 13 + y * 9 + 113) & 0xff);
            unsigned char expR = (unsigned char)((r0 + r1 + 1u) >> 1);
            unsigned char expG = (unsigned char)((g0 + g1 + 1u) >> 1);
            unsigned char expB = (unsigned char)((b0 + b1 + 1u) >> 1);
            if (!PixelMatches(dst, dstW, x, y, expR, expG, expB))
                mismatches++;
        }
    }
    CHECK(mismatches == 0);
}

}  // namespace

int main()
{
    CheckRejections();
    CheckNormal400x240();
    CheckWide800x240();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
