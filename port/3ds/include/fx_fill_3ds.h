#ifndef GTASA_3DS_FX_FILL_H
#define GTASA_3DS_FX_FILL_H

struct PortFxFillTotals
{
    unsigned frames;
    unsigned particles;
    float screens;
    float largest;
    unsigned drawnParticles;
    float drawnScreens;
    unsigned sizeParticles[4];
    float sizeScreens[4];
};

// Particle screen-fill totals
float PortFxQuadScreens(float halfWidth, float halfHeight, float depth, float viewWindowX, float viewWindowY);
void PortFxFillSetCap(int percent);
void PortFxFillSetBudget(int tenths);
void PortFxFillBeginFrame();
bool PortFxFillTake(float screens);
// task-6.119: superseded, one window
// void PortFxFillWindow(PortFxFillTotals *totals);
// Reads and clears one window
// - snap: the snap's, else the report's
// - totals may be null: clear only
void PortFxFillWindow(PortFxFillTotals *totals, bool snap = false);

#endif
