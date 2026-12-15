#ifndef GTASA_BOTTOM_BRIGHTNESS_3DS_H
#define GTASA_BOTTOM_BRIGHTNESS_3DS_H

#ifndef __cplusplus
#include <stdbool.h>
#endif

// Independent bottom-screen brightness control for New Nintendo 3DS hardware.
// Level range spans 0 for dimmest low-light viewing to 16 for stock brightness.
enum {
    PORT_BOTTOM_BRIGHTNESS_MIN = 0,
    PORT_BOTTOM_BRIGHTNESS_MAX = 16,
    PORT_BOTTOM_BRIGHTNESS_DEFAULT = 16
};

#ifdef __cplusplus
extern "C" {
#endif

// Apply the bottom-screen brightness level after clamping it to the supported range.
// Passing apply=true forces a hardware reload even when the level is unchanged.
void PortBottomBrightnessSet(int level, bool apply);

// Return the current requested bottom-screen brightness level in the supported range.
int PortBottomBrightnessGet(void);

#ifdef __cplusplus
}
#endif

#endif
