#ifndef GTASA_3DS_RASTER_TEXELS_H
#define GTASA_3DS_RASTER_TEXELS_H

#include <rwcore.h>

// Direct in-place texel access for 16-bit allocated textures:
// - level 0 of an allocated 16-bit texture, unpadded
// - no lock: no CPU copy, readback or conversion pass
// - the caller writes every texel, then calls Written
struct PortRasterTexels {
    RwUInt16 *texels;
    RwUInt32 width;
    RwUInt32 height;
    bool rgb565;
    bool alpha;
};

// false: locked, degraded, ETC, padded or another format
bool PortRasterTexelsGet(RwRaster *raster, PortRasterTexels *out);
// Flushes the texels for the GPU, rebinds the texture
void PortRasterTexelsWritten(RwRaster *raster);

// Texel of (x, y): row part plus column part
// - PICA rows run bottom to top, in 8x8 Morton tiles
static inline RwUInt32 PortRasterTexelRow(const PortRasterTexels &t, RwUInt32 y)
{
    RwUInt32 ty = t.height - 1 - y;
    return (ty >> 3) * (t.width >> 3) * 64 + (((ty & 1) << 1) | ((ty & 2) << 2) | ((ty & 4) << 3));
}

static inline RwUInt32 PortRasterTexelColumn(RwUInt32 x)
{
    return (x >> 3) * 64 + ((x & 1) | ((x & 2) << 1) | ((x & 4) << 2));
}

// What unlocking writes for bytes v, v, v, v
static inline RwUInt16 PortRasterGrayTexel(const PortRasterTexels &t, RwUInt8 v)
{
    if (t.rgb565)
        return (RwUInt16)(((v >> 3) << 11) | ((v >> 2) << 5) | (v >> 3));
    RwUInt16 nibble = (RwUInt16)(v >> 4);
    return (RwUInt16)((nibble << 12) | (nibble << 8) | (nibble << 4) | (t.alpha ? nibble : 15));
}

// Manage scoped RGBA8 texture allocation and CPU mipmap generation.
void Port3dsPushRgba8Textures(bool enable);
void Port3dsGenerateMipmaps(RwRaster *raster);

#endif
