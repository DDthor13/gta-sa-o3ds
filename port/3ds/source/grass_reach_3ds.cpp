// Grass reach (task-6.115)
// - task-6.120: apart from grass_3ds.cpp, host tested
// - default: decision-25's 30 to 50 m
#include "grass_3ds.h"

namespace {

// task-6.115: script reach, zero end when unset
// task-6.120: superseded, the game's reach by default
// float reachStart;
// float reachEnd;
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
