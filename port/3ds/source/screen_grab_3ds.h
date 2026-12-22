#ifndef GTASA_3DS_SCREEN_GRAB_H
#define GTASA_3DS_SCREEN_GRAB_H

#include <stddef.h>
#include <stdio.h>

// Unrotate picture row y of a BGR8 framebuffer, averaging column pairs when wide.
inline void PortScreenGrabBgr8Row(const unsigned char *src, int srcFbW, bool wide, int y, unsigned char *dst, int dstW)
{
    int srcRow = srcFbW - 1 - y;
    for (int x = 0; x < dstW; x++) {
        if (wide) {
            const unsigned char *p0 = src + ((size_t)(x * 2) * (size_t)srcFbW + (size_t)srcRow) * 3u;
            const unsigned char *p1 = src + ((size_t)(x * 2 + 1) * (size_t)srcFbW + (size_t)srcRow) * 3u;
            dst[0] = (unsigned char)(((unsigned)p0[2] + (unsigned)p1[2] + 1u) >> 1);
            dst[1] = (unsigned char)(((unsigned)p0[1] + (unsigned)p1[1] + 1u) >> 1);
            dst[2] = (unsigned char)(((unsigned)p0[0] + (unsigned)p1[0] + 1u) >> 1);
        } else {
            const unsigned char *p = src + ((size_t)x * (size_t)srcFbW + (size_t)srcRow) * 3u;
            dst[0] = p[2];
            dst[1] = p[1];
            dst[2] = p[0];
        }
        dst[3] = 255;
        dst += 4;
    }
}

// Unrotate a 3DS BGR8 top framebuffer into row-major RGBX8, downscaling wide 2:1 columns.
inline bool PortScreenGrabUnrotateBgr8ToRgbx(const unsigned char *src, int srcFbW, int srcFbH,
                                             unsigned char *rgbxOut, int dstW, int dstH)
{
    if (!src || !rgbxOut || dstW <= 0 || dstH <= 0 || srcFbW != dstH || (srcFbH != dstW && srcFbH != dstW * 2))
        return false;
    for (int y = 0; y < dstH; y++)
        PortScreenGrabBgr8Row(src, srcFbW, srcFbH != dstW, y, rgbxOut + (size_t)y * (size_t)dstW * 4u, dstW);
    return true;
}

// Unrotate picture row y of an RGB565 framebuffer into RGBX8.
inline void PortScreenGrabRgb565Row(const unsigned short *src, int srcFbW, int y, unsigned char *dst, int dstW)
{
    int srcRow = srcFbW - 1 - y;
    for (int x = 0; x < dstW; x++) {
        unsigned p = src[(size_t)x * (size_t)srcFbW + (size_t)srcRow];
        unsigned r = (p >> 11) & 31u;
        unsigned g = (p >> 5) & 63u;
        unsigned b = p & 31u;
        // Repeat the high bits in the low ones so full white stays 255.
        dst[0] = (unsigned char)((r << 3) | (r >> 2));
        dst[1] = (unsigned char)((g << 2) | (g >> 4));
        dst[2] = (unsigned char)((b << 3) | (b >> 2));
        dst[3] = 255;
        dst += 4;
    }
}

enum
{
    PORT_SCREEN_GRAB_BMP_HEADER = 54,
    PORT_SCREEN_GRAB_MAX_WIDTH = 400,
};

// Bytes in one 24-bit BMP pixel row, padded to a multiple of four.
inline size_t PortScreenGrabBmpRowBytes(int width)
{
    return width > 0 ? (((size_t)width * 3u + 3u) & ~(size_t)3u) : 0u;
}

// Fill the header of an uncompressed 24-bit BMP whose rows run bottom to top.
inline bool PortScreenGrabBmpHeader(unsigned char *out, int width, int height)
{
    if (!out || width <= 0 || height <= 0)
        return false;
    size_t pixels = PortScreenGrabBmpRowBytes(width) * (size_t)height;
    size_t total = (size_t)PORT_SCREEN_GRAB_BMP_HEADER + pixels;
    const unsigned long fields[] = {
        (unsigned long)total, 0ul, (unsigned long)PORT_SCREEN_GRAB_BMP_HEADER, 40ul, (unsigned long)width,
        (unsigned long)height,
    };
    out[0] = 'B';
    out[1] = 'M';
    for (int i = 0; i < 6; i++)
        for (int b = 0; b < 4; b++)
            out[2 + i * 4 + b] = (unsigned char)(fields[i] >> (8 * b));
    // One colour plane, 24 bits per pixel.
    out[26] = 1;
    out[27] = 0;
    out[28] = 24;
    out[29] = 0;
    for (int i = 30; i < PORT_SCREEN_GRAB_BMP_HEADER; i++)
        out[i] = 0;
    for (int b = 0; b < 4; b++)
        out[34 + b] = (unsigned char)((unsigned long)pixels >> (8 * b));
    return true;
}

// Convert one RGBX8 row into a padded BGR row of a 24-bit BMP.
inline void PortScreenGrabBmpRow(const unsigned char *rgbxRow, int width, unsigned char *out)
{
    size_t bytes = PortScreenGrabBmpRowBytes(width);
    for (int x = 0; x < width; x++) {
        out[x * 3 + 0] = rgbxRow[x * 4 + 2];
        out[x * 3 + 1] = rgbxRow[x * 4 + 1];
        out[x * 3 + 2] = rgbxRow[x * 4 + 0];
    }
    for (size_t i = (size_t)width * 3u; i < bytes; i++)
        out[i] = 0;
}

// Write a framebuffer as an upright 24-bit BMP, one row at a time.
inline bool PortScreenGrabWriteBmp(FILE *file, const void *fb, bool rgb565, int fbW, int fbH, int width, int height)
{
    unsigned char header[PORT_SCREEN_GRAB_BMP_HEADER];
    unsigned char rgbx[PORT_SCREEN_GRAB_MAX_WIDTH * 4];
    unsigned char row[PORT_SCREEN_GRAB_MAX_WIDTH * 3 + 3];
    const bool wide = !rgb565 && fbH == width * 2;
    if (!file || !fb || width > PORT_SCREEN_GRAB_MAX_WIDTH || fbW != height || (fbH != width && !wide) ||
        !PortScreenGrabBmpHeader(header, width, height))
        return false;
    if (fwrite(header, 1, sizeof(header), file) != sizeof(header))
        return false;
    const size_t rowBytes = PortScreenGrabBmpRowBytes(width);
    for (int y = height - 1; y >= 0; y--) {
        if (rgb565)
            PortScreenGrabRgb565Row((const unsigned short *)fb, fbW, y, rgbx, width);
        else
            PortScreenGrabBgr8Row((const unsigned char *)fb, fbW, wide, y, rgbx, width);
        PortScreenGrabBmpRow(rgbx, width, row);
        if (fwrite(row, 1, rowBytes, file) != rowBytes)
            return false;
    }
    return true;
}

#endif
