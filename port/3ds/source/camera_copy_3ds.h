#ifndef GTASA_CAMERA_COPY_3DS_H
#define GTASA_CAMERA_COPY_3DS_H

#include <stddef.h>
#include <stdint.h>

// Describe rotated PICA200 framebuffer-to-texture copy layout and strides.
struct PortCameraCopyLayout {
    int srcWidth;
    int srcHeight;
    int logicalWidth;
    int logicalHeight;
    int rwWidth;
    int rwHeight;
    int texWidth;
    int texHeight;
    int tileRows;
    int rowOffsetTiles;
    uint16_t inLineUnits;
    uint16_t inGapUnits;
    uint16_t outLineUnits;
    uint16_t outGapUnits;
    size_t outByteOffset;
    size_t copyBytes;
    size_t totalBytes;
};

inline int PortCameraCopyNextPow2(int value)
{
    int size = 8;
    while (size < value && size < 1024)
        size <<= 1;
    return size;
}

// Rotated target (srcHeight x srcWidth) into power-of-two RGBA8 texture with logical UV scale.
inline bool PortCameraCopyBuildScaledLayout(int srcWidth, int srcHeight, int logicalWidth, int logicalHeight,
                                            int rwWidth, int rwHeight, PortCameraCopyLayout *out)
{
    if (!out || srcWidth <= 0 || srcHeight <= 0 || logicalWidth <= 0 || logicalHeight <= 0 || rwWidth <= 0 ||
        rwHeight <= 0)
        return false;
    if ((srcWidth & 7) != 0 || (srcHeight & 7) != 0)
        return false;
    int texWidth = PortCameraCopyNextPow2(srcHeight);
    int texHeight = PortCameraCopyNextPow2(srcWidth);
    if (texWidth < srcHeight || texHeight < srcWidth || texWidth > 1024 || texHeight > 1024)
        return false;
    // Tile-row stride: 8 rows x width x 4 BPP, in 16-byte GX units
    const int bytesPerTile = 8 * 8 * 4;
    int srcTilesX = srcHeight >> 3;
    int dstTilesX = texWidth >> 3;
    int tileRows = srcWidth >> 3;
    int rowOffsetTiles = 0;
    int inLineBytes = srcTilesX * bytesPerTile;
    int outGapBytes = (dstTilesX - srcTilesX) * bytesPerTile;
    int outRowBytes = dstTilesX * bytesPerTile;
    if (inLineBytes <= 0 || outGapBytes < 0 || (inLineBytes & 15) != 0 || (outGapBytes & 15) != 0)
        return false;
    if ((inLineBytes >> 4) > 0xffff || (outGapBytes >> 4) > 0xffff)
        return false;
    size_t outByteOffset = 0;
    size_t copyBytes = (size_t)tileRows * (size_t)inLineBytes;
    size_t totalBytes = (size_t)texWidth * (size_t)texHeight * 4u;
    if (outByteOffset + (size_t)tileRows * (size_t)outRowBytes > totalBytes)
        return false;
    out->srcWidth = srcWidth;
    out->srcHeight = srcHeight;
    out->logicalWidth = logicalWidth;
    out->logicalHeight = logicalHeight;
    out->rwWidth = rwWidth;
    out->rwHeight = rwHeight;
    out->texWidth = texWidth;
    out->texHeight = texHeight;
    out->tileRows = tileRows;
    out->rowOffsetTiles = rowOffsetTiles;
    out->inLineUnits = (uint16_t)(inLineBytes >> 4);
    out->inGapUnits = 0;
    out->outLineUnits = (uint16_t)(inLineBytes >> 4);
    out->outGapUnits = (uint16_t)(outGapBytes >> 4);
    out->outByteOffset = outByteOffset;
    out->copyBytes = copyBytes;
    out->totalBytes = totalBytes;
    return true;
}

// Rotated target (srcHeight x srcWidth) into power-of-two RGBA8 texture
inline bool PortCameraCopyBuildLayout(int srcWidth, int srcHeight, int rwWidth, int rwHeight,
                                      PortCameraCopyLayout *out)
{
    return PortCameraCopyBuildScaledLayout(srcWidth, srcHeight, srcWidth, srcHeight, rwWidth, rwHeight, out);
}

// Map RW (u, v) on rwWidth x rwHeight to rotated PICA texWidth x texHeight
inline void PortCameraCopyRemapUV(const PortCameraCopyLayout &layout, float u, float v, float *outU, float *outV)
{
    float xGame = u * (float)layout.rwWidth;
    float yGame = v * (float)layout.rwHeight;
    if (layout.logicalWidth > 0 && layout.logicalWidth != layout.srcWidth)
        xGame *= (float)layout.srcWidth / (float)layout.logicalWidth;
    if (layout.logicalHeight > 0 && layout.logicalHeight != layout.srcHeight)
        yGame *= (float)layout.srcHeight / (float)layout.logicalHeight;
    *outU = ((float)layout.srcHeight - yGame) / (float)layout.texWidth;
    *outV = ((float)layout.texHeight - xGame) / (float)layout.texHeight;
}

#endif
