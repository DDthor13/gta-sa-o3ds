// View aspect (task-6.117)
#include "view_aspect_3ds.h"

namespace {

int viewAspectMode = 1;
int hudLayoutMode = 1;

bool SameAspect(float left, float right)
{
    float difference = left - right;
    if (difference < 0.0f)
        difference = -difference;
    return difference <= 0.001f;
}

}  // namespace

void PortViewAspectSetMode(int mode)
{
    viewAspectMode = mode == 0 ? 0 : 1;
}

int PortViewAspectMode()
{
    return viewAspectMode;
}

void PortHudLayoutSetMode(int mode)
{
    hudLayoutMode = mode == 0 ? 0 : 1;
}

int PortHudLayoutMode()
{
    return hudLayoutMode;
}

float PortHudMultX(float screenWidth, float screenHeight, bool frontend)
{
    float oldMult = screenWidth / 640.0f;
    if (hudLayoutMode == 0 || frontend || screenWidth <= 0.0f || screenHeight <= 0.0f)
        return oldMult;

    float mult = (screenHeight * 4.0f / 3.0f) / 640.0f;
    return mult < oldMult ? mult : oldMult;
}

float PortHudCanvasLeft(float screenWidth, float screenHeight, bool frontend)
{
    if (hudLayoutMode == 0 || frontend || screenWidth <= 0.0f || screenHeight <= 0.0f)
        return 0.0f;

    float left = (screenWidth - screenHeight * 4.0f / 3.0f) / 2.0f;
    return left > 0.0f ? left : 0.0f;
}

void PortHudSqueezeRange(float screenWidth, float screenHeight, bool frontend, float *left, float *right)
{
    *left = 0.0f;
    *right = screenWidth;
    if (hudLayoutMode == 0 || !frontend || screenWidth <= 0.0f || screenHeight <= 0.0f)
        return;

    float s = (screenHeight * 4.0f / 3.0f) / screenWidth;
    if (s >= 1.0f)
        return;
    float margin = screenWidth * (1.0f - s) / 2.0f;
    *left = -margin / s;
    *right = screenWidth + margin / s;
}

void PortHudCanvasSpan(float *left, float *right, float screenWidth, float screenHeight, bool frontend)
{
    if (*left <= 0.0f && *right >= 640.0f) {
        float mult = screenWidth / 640.0f;
        *left *= mult;
        *right *= mult;
        return;
    }

    float canvasLeft = PortHudCanvasLeft(screenWidth, screenHeight, frontend);
    float mult = PortHudMultX(screenWidth, screenHeight, frontend);
    *left = canvasLeft + *left * mult;
    *right = canvasLeft + *right * mult;
}

float PortViewAspect(float gameAspect, float screenWidth, float screenHeight)
{
    if (viewAspectMode == 0 || screenWidth <= 0.0f || screenHeight <= 0.0f)
        return gameAspect;

    float screenAspect = screenWidth / screenHeight;
    if (SameAspect(gameAspect, 4.0f / 3.0f) || SameAspect(gameAspect, 16.0f / 9.0f))
        return screenAspect;
    return screenAspect * (gameAspect / (4.0f / 3.0f));
}

float PortViewSpriteHeight(float screenWidth, float screenHeight)
{
    if (viewAspectMode == 0)
        return screenHeight;
    return screenWidth * 0.75f;
}
