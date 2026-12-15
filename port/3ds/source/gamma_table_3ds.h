#ifndef GTASA_GAMMA_TABLE_3DS_H
#define GTASA_GAMMA_TABLE_3DS_H

#include <math.h>
#include <stdint.h>

#include "../include/bottom_brightness_3ds.h"

// Minimum raw bottom LCD backlight value kept visible in low-light rooms.
enum {
    PORT_BOTTOM_BACKLIGHT_FLOOR = 6
};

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

// Clamp bottom-screen brightness levels to the valid hardware slider bounds.
static inline int PortBottomBrightnessClamp(int level)
{
    if (level < PORT_BOTTOM_BRIGHTNESS_MIN)
        return PORT_BOTTOM_BRIGHTNESS_MIN;
    if (level > PORT_BOTTOM_BRIGHTNESS_MAX)
        return PORT_BOTTOM_BRIGHTNESS_MAX;
    return level;
}

// Map bottom brightness levels onto a perceptual multiplier from 0.10 to 1.00.
static inline float PortBottomBrightnessScale(int level)
{
    const int clamped = PortBottomBrightnessClamp(level);
    if (clamped <= PORT_BOTTOM_BRIGHTNESS_MIN)
        return 0.10f;
    if (clamped >= PORT_BOTTOM_BRIGHTNESS_MAX)
        return 1.0f;
    const float t = (float)clamped * (1.0f / (float)PORT_BOTTOM_BRIGHTNESS_MAX);
    return 0.10f + 0.90f * t * sqrtf(t);
}

// Scale one 8-bit colour LUT channel with rounding and range clamping.
static inline uint32_t PortBottomScaleChannel(uint32_t channel, float scale)
{
    int scaled = (int)((float)channel * scale + 0.5f);
    if (scaled <= 0)
        return 0u;
    if (scaled >= 255)
        return 255u;
    return (uint32_t)scaled;
}

// Scale each 8-bit channel of a 24-bit LUT entry while preserving channel order.
static inline uint32_t PortBottomGammaColor(uint32_t baseColor, int level)
{
    const uint32_t masked = baseColor & 0x00FFFFFFu;
    const int clamped = PortBottomBrightnessClamp(level);
    if (clamped >= PORT_BOTTOM_BRIGHTNESS_MAX)
        return masked;
    const float scale = PortBottomBrightnessScale(clamped);
    const uint32_t c0 = PortBottomScaleChannel(masked & 0xFFu, scale);
    const uint32_t c1 = PortBottomScaleChannel((masked >> 8) & 0xFFu, scale);
    const uint32_t c2 = PortBottomScaleChannel((masked >> 16) & 0xFFu, scale);
    return (c2 << 16) | (c1 << 8) | c0;
}

// Compute the target bottom LCD raw backlight level without exceeding savedBacklight.
static inline uint32_t PortBottomBacklightTarget(uint32_t savedBacklight, int level)
{
    const int clamped = PortBottomBrightnessClamp(level);
    if (clamped >= PORT_BOTTOM_BRIGHTNESS_MAX)
        return savedBacklight;
    const uint32_t floorValue =
        savedBacklight < (uint32_t)PORT_BOTTOM_BACKLIGHT_FLOOR ? savedBacklight : (uint32_t)PORT_BOTTOM_BACKLIGHT_FLOOR;
    if (savedBacklight <= floorValue || clamped <= PORT_BOTTOM_BRIGHTNESS_MIN)
        return floorValue;
    const float t = (float)clamped * (1.0f / (float)PORT_BOTTOM_BRIGHTNESS_MAX);
    const double curve = (double)t * (double)sqrtf(t);
    const double span = (double)(savedBacklight - floorValue);
    uint32_t target = floorValue + (uint32_t)(span * curve + 0.5);
    if (target < floorValue)
        target = floorValue;
    if (target > savedBacklight)
        target = savedBacklight;
    return target;
}

#endif
