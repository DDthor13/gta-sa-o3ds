#ifndef GTASA_GAMMA_3DS_H
#define GTASA_GAMMA_3DS_H

// Adjust display brightness using the top screen hardware colour table:
// - the display controller applies it, no frame cost
// - not in screenshots, not in the emulator

// After the screens open: keep the found table
void PortGammaStart();
// Before the screens close: put it back
void PortGammaStop();
// gamma: the setting over 512; apply: load even if equal
void PortGammaSet(float gamma, bool apply);

#endif
