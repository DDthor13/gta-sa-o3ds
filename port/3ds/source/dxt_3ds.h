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

#endif
