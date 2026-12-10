#ifndef GTASA_3DS_FX_FILL_H
#define GTASA_3DS_FX_FILL_H

// Particle screen-fill totals
float PortFxQuadScreens(float halfWidth, float halfHeight, float depth, float viewWindowX, float viewWindowY);
void PortFxFillAdd(float screens);
void PortFxFillFrame(unsigned *particles, float *screens, float *largest);

#endif
