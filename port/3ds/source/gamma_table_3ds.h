#ifndef GTASA_GAMMA_TABLE_3DS_H
#define GTASA_GAMMA_TABLE_3DS_H

#include <math.h>

// Compute the PC gamma exponent matching CGamma::setGamma.
// - gamma: the brightness setting over 512
static inline float PortGammaExponent(float gamma) { return 1.0f - gamma * 0.7f + 0.2f; }

// One of 256 levels, 0 to 255
static inline int PortGammaEntry(int index, float exponent)
{
    float value = powf((index + 1) * (1.0f / 256.0f), exponent) * 255.0f + 0.5f;
    if (value >= 255.0f)
        return 255;
    return value > 0.0f ? (int)value : 0;
}

#endif
