#ifndef GTASA_3DS_DXT_H
#define GTASA_3DS_DXT_H

// S3TC colour selection, interpolation truncated
inline void PortDxtInterpolate(unsigned short first, unsigned short second, bool fourColor, bool punchThrough,
                               unsigned char colors[4][4])
{
    if (fourColor || first > second) {
        for (int channel = 0; channel < 3; channel++) {
            colors[2][channel] = (unsigned char)((2 * colors[0][channel] + colors[1][channel]) / 3);
            colors[3][channel] = (unsigned char)((colors[0][channel] + 2 * colors[1][channel]) / 3);
        }
        colors[2][3] = colors[3][3] = 255;
    } else {
        for (int channel = 0; channel < 3; channel++) {
            colors[2][channel] = (unsigned char)((colors[0][channel] + colors[1][channel]) / 2);
            colors[3][channel] = 0;
        }
        colors[2][3] = 255;
        colors[3][3] = punchThrough ? 0 : 255;
    }
}

// Pack RGB565 and RGBA4 texels with 2x2 Bayer dithering.
inline unsigned short PortPackRgb565Dither(unsigned char red, unsigned char green, unsigned char blue,
                                           unsigned int x, unsigned int y)
{
    static const unsigned int bayer[2][2] = {{1, 5}, {7, 3}};
    unsigned int t = bayer[y & 1][x & 1] * 255u;
    unsigned int r5 = ((unsigned int)red * 248u + t) / 2040u;
    unsigned int g6 = ((unsigned int)green * 504u + t) / 2040u;
    unsigned int b5 = ((unsigned int)blue * 248u + t) / 2040u;
    return (unsigned short)((r5 << 11) | (g6 << 5) | b5);
}

inline unsigned short PortPackRgba4Dither(unsigned char red, unsigned char green, unsigned char blue,
                                          unsigned char alpha, unsigned int x, unsigned int y)
{
    static const unsigned int bayer[2][2] = {{1, 5}, {7, 3}};
    unsigned int t = bayer[y & 1][x & 1] * 255u;
    unsigned int r4 = ((unsigned int)red * 120u + t) / 2040u;
    unsigned int g4 = ((unsigned int)green * 120u + t) / 2040u;
    unsigned int b4 = ((unsigned int)blue * 120u + t) / 2040u;
    unsigned int a4 = alpha == 0 ? 0u : (alpha == 255 ? 15u : ((unsigned int)alpha * 15u + 127u) / 255u);
    return (unsigned short)((r4 << 12) | (g4 << 8) | (b4 << 4) | a4);
}

// Pack texels into PICA200 GPU_RGBA8 byte order (A, B, G, R).
inline unsigned int PortPackRgba8(unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha)
{
    return ((unsigned int)red << 24) | ((unsigned int)green << 16) | ((unsigned int)blue << 8) | (unsigned int)alpha;
}

inline void PortUnpackRgba8Bgra(unsigned int pixel, bool alpha, unsigned char out[4])
{
    out[0] = (unsigned char)((pixel >> 8) & 0xffu);
    out[1] = (unsigned char)((pixel >> 16) & 0xffu);
    out[2] = (unsigned char)((pixel >> 24) & 0xffu);
    out[3] = alpha ? (unsigned char)(pixel & 0xffu) : 255;
}

#endif
