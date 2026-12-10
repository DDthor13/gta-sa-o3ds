// Particle screen-fill totals
#include "fx_fill_3ds.h"

namespace {

unsigned fxParticles;
float fxScreens;
float fxLargest;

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

void PortFxFillAdd(float screens)
{
    fxParticles++;
    fxScreens += screens;
    if (screens > fxLargest)
        fxLargest = screens;
}

void PortFxFillFrame(unsigned *particles, float *screens, float *largest)
{
    if (particles)
        *particles = fxParticles;
    if (screens)
        *screens = fxScreens;
    if (largest)
        *largest = fxLargest;
    fxParticles = 0;
    fxScreens = 0.0f;
    fxLargest = 0.0f;
}
