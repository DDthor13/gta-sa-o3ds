// Particle screen-fill totals
#include "fx_fill_3ds.h"

#include <string.h>

namespace {

// task-6.119: superseded, one window
// PortFxFillTotals fxTotals;
// Windows: 0 periodic report, 1 snap
PortFxFillTotals fxTotals[2];
float fxFrameDrawn;
// task-6.128: superseded, cut off
// int fxCap;
// decision-29: skip above a quarter
int fxCap = 25;
int fxBudget;

}  // namespace

float PortFxQuadScreens(float halfWidth, float halfHeight, float depth, float viewWindowX, float viewWindowY)
{
    if (depth <= 0.05f || viewWindowX <= 0.0f || viewWindowY <= 0.0f)
        return 0.0f;

    float horizontal = halfWidth / (viewWindowX * depth);
    float vertical = halfHeight / (viewWindowY * depth);
    if (horizontal > 1.0f)
        horizontal = 1.0f;
    if (vertical > 1.0f)
        vertical = 1.0f;
    return horizontal * vertical;
}

void PortFxFillSetCap(int percent)
{
    fxCap = percent < 0 ? 0 : percent > 100 ? 100 : percent;
}

void PortFxFillSetBudget(int tenths)
{
    fxBudget = tenths < 0 ? 0 : tenths;
}

void PortFxFillBeginFrame()
{
    // task-6.119: superseded
    // fxTotals.frames++;
    for (PortFxFillTotals &totals : fxTotals)
        totals.frames++;
    fxFrameDrawn = 0.0f;
}

// task-6.119: superseded, one window
// bool PortFxFillTake(float screens)
// {
//     fxTotals.particles++;
//     fxTotals.screens += screens;
//     if (screens > fxTotals.largest)
//         fxTotals.largest = screens;
//     int sizeClass = screens < 1.0f / 16.0f ? 0 : screens < 1.0f / 4.0f ? 1 : screens < 1.0f / 2.0f ? 2 : 3;
//     fxTotals.sizeParticles[sizeClass]++;
//     fxTotals.sizeScreens[sizeClass] += screens;
//
//     if (fxCap && screens > fxCap / 100.0f)
//         return false;
//     if (fxBudget && fxFrameDrawn >= fxBudget / 10.0f)
//         return false;
//     fxTotals.drawnParticles++;
//     fxTotals.drawnScreens += screens;
//     fxFrameDrawn += screens;
//     return true;
// }
bool PortFxFillTake(float screens)
{
    int sizeClass = screens < 1.0f / 16.0f ? 0 : screens < 1.0f / 4.0f ? 1 : screens < 1.0f / 2.0f ? 2 : 3;
    bool drawn = !(fxCap && screens > fxCap / 100.0f) && !(fxBudget && fxFrameDrawn >= fxBudget / 10.0f);
    for (PortFxFillTotals &totals : fxTotals) {
        totals.particles++;
        totals.screens += screens;
        if (screens > totals.largest)
            totals.largest = screens;
        totals.sizeParticles[sizeClass]++;
        totals.sizeScreens[sizeClass] += screens;
        if (drawn) {
            totals.drawnParticles++;
            totals.drawnScreens += screens;
        }
    }
    if (drawn)
        fxFrameDrawn += screens;
    return drawn;
}

// task-6.119: superseded
// void PortFxFillAdd(float screens)
// {
//     fxParticles++;
//     fxScreens += screens;
//     if (screens > fxLargest)
//         fxLargest = screens;
// }

// task-6.119: superseded, one window
// void PortFxFillWindow(PortFxFillTotals *totals)
// {
//     *totals = fxTotals;
//     memset(&fxTotals, 0, sizeof(fxTotals));
// }
void PortFxFillWindow(PortFxFillTotals *totals, bool snap)
{
    PortFxFillTotals &window = fxTotals[snap ? 1 : 0];
    if (totals)
        *totals = window;
    memset(&window, 0, sizeof(window));
}

// task-6.119: superseded
// void PortFxFillFrame(unsigned *particles, float *screens, float *largest)
// {
//     if (particles)
//         *particles = fxParticles;
//     if (screens)
//         *screens = fxScreens;
//     if (largest)
//         *largest = fxLargest;
//     fxParticles = 0;
//     fxScreens = 0.0f;
//     fxLargest = 0.0f;
// }
