#ifndef GTASA_3DS_SCREEN_GRAB_H
#define GTASA_3DS_SCREEN_GRAB_H

#include <stddef.h>

// Unrotate a 3DS BGR8 top framebuffer into row-major RGBX8, downscaling wide 2:1 columns.
inline bool PortScreenGrabUnrotateBgr8ToRgbx(const unsigned char *src, int srcFbW, int srcFbH,
                                             unsigned char *rgbxOut, int dstW, int dstH)
{
    if (!src || !rgbxOut || dstW <= 0 || dstH <= 0 || srcFbW != dstH)
        return false;
    bool wide = false;
    if (srcFbH != dstW) {
        if ((srcFbH & 1) != 0 || srcFbH / 2 != dstW)
            return false;
        wide = true;
    }
    for (int y = 0; y < dstH; y++) {
        int srcRow = srcFbW - 1 - y;
        unsigned char *dst = rgbxOut + (size_t)y * (size_t)dstW * 4u;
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
    return true;
}

// Unrotate a 3DS RGB565 framebuffer into row-major RGBX8 of the same size.
inline bool PortScreenGrabUnrotateRgb565ToRgbx(const unsigned short *src, int srcFbW, int srcFbH,
                                               unsigned char *rgbxOut, int dstW, int dstH)
{
    if (!src || !rgbxOut || dstW <= 0 || dstH <= 0 || srcFbW != dstH || srcFbH != dstW)
        return false;
    for (int y = 0; y < dstH; y++) {
        int srcRow = srcFbW - 1 - y;
        unsigned char *dst = rgbxOut + (size_t)y * (size_t)dstW * 4u;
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
    return true;
}

enum
{
    PORT_SCREEN_GRAB_BMP_HEADER = 54,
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

#endif
