// View aspect (task-6.117)
#include "view_aspect_3ds.h"

namespace {

int viewAspectMode = 1;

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
