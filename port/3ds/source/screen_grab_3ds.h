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

#endif
