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

// Verify bottom-screen orientation, 5-6-5 channel order, and expansion to full range.
void CheckRgb565Bottom()
{
    const int dstW = 320;
    const int dstH = 240;
    const int srcFbW = dstH;
    const int srcFbH = dstW;
    std::vector<unsigned short> src((size_t)srcFbW * (size_t)srcFbH, 0);
    std::vector<unsigned char> dst((size_t)dstW * (size_t)dstH * 4u, 0x55);
    // Screen pixel (x, y) lives in framebuffer column x at row 239 - y.
    src[(size_t)0 * srcFbW + (srcFbW - 1)] = 0xf800;
    src[(size_t)(dstW - 1) * srcFbW + (srcFbW - 1)] = 0x07e0;
    src[(size_t)0 * srcFbW + 0] = 0x001f;
    src[(size_t)(dstW - 1) * srcFbW + 0] = 0xffff;
    src[(size_t)10 * srcFbW + (srcFbW - 1 - 20)] = (unsigned short)((16u << 11) | (32u << 5) | 8u);

    for (int y = 0; y < dstH; y++)
        PortScreenGrabRgb565Row(&src[0], srcFbW, y, &dst[(size_t)y * dstW * 4u], dstW);
    CHECK(PixelMatches(dst, dstW, 0, 0, 255, 0, 0));
    CHECK(PixelMatches(dst, dstW, dstW - 1, 0, 0, 255, 0));
    CHECK(PixelMatches(dst, dstW, 0, dstH - 1, 0, 0, 255));
    CHECK(PixelMatches(dst, dstW, dstW - 1, dstH - 1, 255, 255, 255));
    CHECK(PixelMatches(dst, dstW, 10, 20, 132, 130, 66));
    CHECK(PixelMatches(dst, dstW, 11, 20, 0, 0, 0));
}

unsigned long ReadLe32(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

// Verify the BMP header fields, row padding, and RGBX-to-BGR row conversion.
void CheckBmp()
{
    unsigned char header[PORT_SCREEN_GRAB_BMP_HEADER];
    memset(header, 0xaa, sizeof(header));
    CHECK(PortScreenGrabBmpRowBytes(400) == 1200);
    CHECK(PortScreenGrabBmpRowBytes(320) == 960);
    CHECK(PortScreenGrabBmpRowBytes(3) == 12);
    CHECK(PortScreenGrabBmpRowBytes(0) == 0);
    CHECK(PortScreenGrabBmpHeader(header, 400, 240));
    CHECK(header[0] == 'B' && header[1] == 'M');
    CHECK(ReadLe32(header + 2) == 54ul + 1200ul * 240ul);
    CHECK(ReadLe32(header + 6) == 0);
    CHECK(ReadLe32(header + 10) == 54);
    CHECK(ReadLe32(header + 14) == 40);
    CHECK(ReadLe32(header + 18) == 400);
    CHECK(ReadLe32(header + 22) == 240);
    CHECK(header[26] == 1 && header[27] == 0 && header[28] == 24 && header[29] == 0);
    CHECK(ReadLe32(header + 30) == 0);
    CHECK(ReadLe32(header + 34) == 1200ul * 240ul);
    CHECK(ReadLe32(header + 38) == 0 && ReadLe32(header + 42) == 0);
    CHECK(ReadLe32(header + 46) == 0 && ReadLe32(header + 50) == 0);
    CHECK(!PortScreenGrabBmpHeader(NULL, 400, 240));
    CHECK(!PortScreenGrabBmpHeader(header, 0, 240));
    CHECK(!PortScreenGrabBmpHeader(header, 400, -1));

    const unsigned char rgbx[12] = {1, 2, 3, 255, 4, 5, 6, 255, 7, 8, 9, 255};
    unsigned char row[12];
    memset(row, 0xaa, sizeof(row));
    PortScreenGrabBmpRow(rgbx, 3, row);
    const unsigned char expected[12] = {3, 2, 1, 6, 5, 4, 9, 8, 7, 0, 0, 0};
    CHECK(memcmp(row, expected, sizeof(expected)) == 0);
}

// Compare a written picture file with the header and rows of the RGBX8 picture.
bool BmpFileMatches(const void *fb, bool rgb565, int fbW, int fbH, const std::vector<unsigned char> &rgbx, int width,
                    int height)
{
    const size_t rowBytes = PortScreenGrabBmpRowBytes(width);
    std::vector<unsigned char> expected(PORT_SCREEN_GRAB_BMP_HEADER + rowBytes * height);
    PortScreenGrabBmpHeader(&expected[0], width, height);
    for (int y = 0; y < height; y++)
        PortScreenGrabBmpRow(&rgbx[(size_t)(height - 1 - y) * width * 4u], width,
                             &expected[PORT_SCREEN_GRAB_BMP_HEADER + rowBytes * y]);
    FILE *file = tmpfile();
    if (!file)
        return false;
    std::vector<unsigned char> read(expected.size() + 1);
    bool ok = PortScreenGrabWriteBmp(file, fb, rgb565, fbW, fbH, width, height);
    rewind(file);
    ok = fread(&read[0], 1, read.size(), file) == expected.size() && ok;
    fclose(file);
    return ok && memcmp(&read[0], &expected[0], expected.size()) == 0;
}

// Verify picture files of both top modes and the bottom screen, and refused sizes.
void CheckBmpFile()
{
    std::vector<unsigned char> top(800 * 240 * 3);
    for (size_t i = 0; i < top.size(); i++)
        top[i] = (unsigned char)(i * 31u + (i >> 8) * 7u);
    std::vector<unsigned char> rgbx(400 * 240 * 4);
    CHECK(PortScreenGrabUnrotateBgr8ToRgbx(&top[0], 240, 400, &rgbx[0], 400, 240));
    CHECK(BmpFileMatches(&top[0], false, 240, 400, rgbx, 400, 240));
    CHECK(PortScreenGrabUnrotateBgr8ToRgbx(&top[0], 240, 800, &rgbx[0], 400, 240));
    CHECK(BmpFileMatches(&top[0], false, 240, 800, rgbx, 400, 240));

    std::vector<unsigned short> bottom(320 * 240);
    for (size_t i = 0; i < bottom.size(); i++)
        bottom[i] = (unsigned short)(i * 257u + 13u);
    rgbx.assign(320 * 240 * 4, 0);
    for (int y = 0; y < 240; y++)
        PortScreenGrabRgb565Row(&bottom[0], 240, y, &rgbx[(size_t)y * 320 * 4u], 320);
    CHECK(BmpFileMatches(&bottom[0], true, 240, 320, rgbx, 320, 240));

    FILE *file = tmpfile();
    CHECK(file != NULL);
    if (!file)
        return;
    CHECK(!PortScreenGrabWriteBmp(NULL, &top[0], false, 240, 400, 400, 240));
    CHECK(!PortScreenGrabWriteBmp(file, NULL, false, 240, 400, 400, 240));
    CHECK(!PortScreenGrabWriteBmp(file, &top[0], false, 240, 320, 400, 240));
    CHECK(!PortScreenGrabWriteBmp(file, &top[0], false, 200, 400, 400, 240));
    CHECK(!PortScreenGrabWriteBmp(file, &bottom[0], true, 240, 640, 320, 240));
    CHECK(!PortScreenGrabWriteBmp(file, &top[0], false, 240, 800, 800, 240));
    CHECK(ftell(file) == 0);
    fclose(file);
}

int main()
{
    CheckRejections();
    CheckNormal400x240();
    CheckWide800x240();
    CheckRgb565Bottom();
    CheckBmp();
    CheckBmpFile();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
