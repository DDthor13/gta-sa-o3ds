// Grass draw fade range configuration tested independently on host:
// - defaults to 30 m start and 50 m end
#include "grass_3ds.h"

namespace {

// Active grass fade start and end distances; zero disables override.
float reachStart = GTASA_3DS_GRASS_FADE_START_DEFAULT;
float reachEnd = GTASA_3DS_GRASS_FADE_END_DEFAULT;

}  // namespace

void PortGrassSetReach(float fadeStart, float fadeEnd)
{
    reachStart = fadeStart;
    reachEnd = fadeEnd;
}

bool PortGrassReach(float *fadeStart, float *fadeLength)
{
    if (reachEnd <= 0.0f)
        return false;
    *fadeStart = reachStart;
    *fadeLength = reachEnd - reachStart;
    return true;
}
