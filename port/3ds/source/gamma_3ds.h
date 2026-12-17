#ifndef GTASA_GAMMA_3DS_H
#define GTASA_GAMMA_3DS_H

#include "bottom_brightness_3ds.h"

// Adjust top and bottom display brightness using hardware LUTs and LCD backlight:
// - display hardware applies adjustments with zero frame cost
// - original hardware tables and backlight are restored on suspend and exit

// Register the APT hook before C3D_Init so GX stops first on suspend.
void PortGammaRegisterHook();
// Snapshot initial hardware LUTs and bottom LCD backlight after screens open.
void PortGammaStart();
// Restore original hardware LUTs and bottom LCD backlight before screens close.
void PortGammaStop();
// Restore hardware LUTs and release bottom LCD session before HOME or sleep.
void PortGammaSuspend();
// Reload active top and bottom brightness state after aptMainLoop resumes.
void PortGammaOnResumeFrame();
// Apply the top-screen PC brightness ratio; apply=true forces a reload.
void PortGammaSet(float gamma, bool apply);

#endif
