#include <stdio.h>
#include <stdlib.h>

#include "gamma_table_3ds.h"

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static bool Near(float a, float b) { return fabsf(a - b) < 0.0005f; }

int main()
{
    // The PC's values: default 256, limits 0 and 384
    CHECK(Near(PortGammaExponent(256 / 512.0f), 0.85f));
    CHECK(Near(PortGammaExponent(0.0f), 1.2f));
    CHECK(Near(PortGammaExponent(384 / 512.0f), 0.675f));

    float exponents[] = {1.2f, 1.0f, 0.85f, 0.675f};
    for (unsigned e = 0; e < sizeof(exponents) / sizeof(exponents[0]); e++) {
        int last = -1;
        for (int i = 0; i < 256; i++) {
            int entry = PortGammaEntry(i, exponents[e]);
            CHECK(entry >= 0 && entry <= 255);
            // Never falling
            CHECK(entry >= last);
            last = entry;
        }
        // White stays white
        CHECK(PortGammaEntry(255, exponents[e]) == 255);
    }
    // Exponent 1 changes no level by more than one
    for (int i = 0; i < 256; i++)
        CHECK(abs(PortGammaEntry(i, 1.0f) - i) <= 1);
    // The default lifts the middle: 128/256 to the power 0.85
    CHECK(PortGammaEntry(127, 0.85f) == 141 || PortGammaEntry(127, 0.85f) == 142);
    // The top of the slider lifts it further
    CHECK(PortGammaEntry(127, 0.675f) > PortGammaEntry(127, 0.85f));
    // A dark level gains the most
    CHECK(PortGammaEntry(25, 0.675f) >= 2 * 25);

    // Bottom brightness clamping covers lower, in-range, and upper bounds.
    CHECK(PortBottomBrightnessClamp(-100) == PORT_BOTTOM_BRIGHTNESS_MIN);
    CHECK(PortBottomBrightnessClamp(-1) == PORT_BOTTOM_BRIGHTNESS_MIN);
    CHECK(PortBottomBrightnessClamp(0) == 0);
    CHECK(PortBottomBrightnessClamp(8) == 8);
    CHECK(PortBottomBrightnessClamp(16) == 16);
    CHECK(PortBottomBrightnessClamp(17) == PORT_BOTTOM_BRIGHTNESS_MAX);
    CHECK(PortBottomBrightnessClamp(999) == PORT_BOTTOM_BRIGHTNESS_MAX);

    // Bottom brightness scale clamps cleanly and rises monotonically from 0.10 to 1.00.
    CHECK(Near(PortBottomBrightnessScale(-5), 0.10f));
    CHECK(Near(PortBottomBrightnessScale(0), 0.10f));
    CHECK(PortBottomBrightnessScale(16) == 1.0f);
    CHECK(PortBottomBrightnessScale(24) == 1.0f);
    float prevScale = 0.0f;
    for (int level = 0; level <= PORT_BOTTOM_BRIGHTNESS_MAX; level++) {
        float scale = PortBottomBrightnessScale(level);
        CHECK(scale >= 0.10f && scale <= 1.0f);
        if (level > 0)
            CHECK(scale > prevScale);
        prevScale = scale;
    }
    // Perceptual curve keeps low-end steps finer than upper-end steps.
    CHECK(PortBottomBrightnessScale(8) > 0.10f && PortBottomBrightnessScale(8) < 0.55f);
    CHECK((PortBottomBrightnessScale(1) - PortBottomBrightnessScale(0)) <
          (PortBottomBrightnessScale(16) - PortBottomBrightnessScale(15)));

    // Bottom gamma colour preserves 24-bit stock identity and strips upper unused bits.
    const uint32_t sampleColors[] = {0x00000000u, 0x00FFFFFFu, 0x00FF0000u, 0x0000FF00u,
                                     0x000000FFu, 0x00F0C880u, 0x00123456u, 0x00ABCDEFu};
    for (unsigned i = 0; i < sizeof(sampleColors) / sizeof(sampleColors[0]); i++) {
        CHECK(PortBottomGammaColor(sampleColors[i], 16) == sampleColors[i]);
        CHECK(PortBottomGammaColor(sampleColors[i], 32) == sampleColors[i]);
        CHECK(PortBottomGammaColor(sampleColors[i] | 0xFF000000u, 16) == sampleColors[i]);
        CHECK((PortBottomGammaColor(sampleColors[i] | 0xA5000000u, 8) & 0xFF000000u) == 0u);
        CHECK((PortBottomGammaColor(sampleColors[i] | 0xA5000000u, 0) & 0xFF000000u) == 0u);
    }

    // Channel scaling remains isolated with zero cross-channel bleed across levels.
    const int probeLevels[] = {0, 4, 8, 12, 16};
    for (unsigned i = 0; i < sizeof(probeLevels) / sizeof(probeLevels[0]); i++) {
        int level = probeLevels[i];
        uint32_t c2Only = PortBottomGammaColor(0x00FF0000u, level);
        uint32_t c1Only = PortBottomGammaColor(0x0000FF00u, level);
        uint32_t c0Only = PortBottomGammaColor(0x000000FFu, level);
        CHECK((c2Only & 0xFF00FFFFu) == 0u);
        CHECK((c1Only & 0xFFFF00FFu) == 0u);
        CHECK((c0Only & 0xFFFFFF00u) == 0u);
        CHECK((c2Only >> 16) == ((c1Only >> 8) & 0xFFu));
        CHECK(((c1Only >> 8) & 0xFFu) == (c0Only & 0xFFu));

        // Combined mixed colour equals the bitwise OR of individually scaled channels.
        uint32_t combined = PortBottomGammaColor(0x00C86432u, level);
        uint32_t separate = PortBottomGammaColor(0x00C80000u, level) | PortBottomGammaColor(0x00006400u, level) |
                            PortBottomGammaColor(0x00000032u, level);
        CHECK(combined == separate);
    }
    CHECK(PortBottomGammaColor(0x00000000u, 0) == 0x00000000u);
    CHECK(PortBottomGammaColor(0x00FFFFFFu, 0) == 0x001A1A1Au);
    CHECK(PortBottomGammaColor(0x00FFFFFFu, -3) == PortBottomGammaColor(0x00FFFFFFu, 0));
    CHECK(PortBottomGammaColor(0x00C86432u, 0) == ((20u << 16) | (10u << 8) | 5u));
    uint32_t prevWhite = 0u;
    for (int level = 0; level <= PORT_BOTTOM_BRIGHTNESS_MAX; level++) {
        uint32_t white = PortBottomGammaColor(0x00FFFFFFu, level);
        if (level > 0)
            CHECK((white & 0xFFu) > (prevWhite & 0xFFu));
        prevWhite = white;
    }

    // Bottom backlight scaling preserves stock identity and respects the dim floor.
    const uint32_t highBacklights[] = {16u, 48u, 82u, 142u, 322u};
    for (unsigned i = 0; i < sizeof(highBacklights) / sizeof(highBacklights[0]); i++) {
        uint32_t saved = highBacklights[i];
        CHECK(PortBottomBacklightTarget(saved, 16) == saved);
        CHECK(PortBottomBacklightTarget(saved, 25) == saved);
        CHECK(PortBottomBacklightTarget(saved, 0) == (uint32_t)PORT_BOTTOM_BACKLIGHT_FLOOR);
        CHECK(PortBottomBacklightTarget(saved, -4) == (uint32_t)PORT_BOTTOM_BACKLIGHT_FLOOR);
        uint32_t prevTarget = saved;
        for (int level = PORT_BOTTOM_BRIGHTNESS_MAX - 1; level >= 0; level--) {
            uint32_t target = PortBottomBacklightTarget(saved, level);
            CHECK(target >= (uint32_t)PORT_BOTTOM_BACKLIGHT_FLOOR);
            CHECK(target <= prevTarget);
            prevTarget = target;
        }
    }
    // Midpoint stays strictly between the dim floor and saved backlight on high settings.
    CHECK(PortBottomBacklightTarget(142u, 8) > (uint32_t)PORT_BOTTOM_BACKLIGHT_FLOOR);
    CHECK(PortBottomBacklightTarget(142u, 8) < 74u);

    // Backlight readings already at or below the dim floor never brighten.
    const uint32_t lowBacklights[] = {0u, 1u, 4u, 6u};
    for (unsigned i = 0; i < sizeof(lowBacklights) / sizeof(lowBacklights[0]); i++) {
        uint32_t saved = lowBacklights[i];
        for (int level = -2; level <= 18; level++)
            CHECK(PortBottomBacklightTarget(saved, level) == saved);
    }
    CHECK(PortBottomBacklightTarget(0xFFFFFFFFu, 16) == 0xFFFFFFFFu);

    printf("gamma_3ds: ok\n");
    return 0;
}
