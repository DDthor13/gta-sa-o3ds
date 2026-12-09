#ifndef GTASA_3DS_GRASS_H
#define GTASA_3DS_GRASS_H

#include <rwcore.h>
#include <rpworld.h>

// task-6.53: grass plants drawn in batches
// - CPlantMgr::Render brackets the plants with Begin and Flush
// - each plant atomic is transformed on the CPU, camera-relative
// - plant colour and alpha go into the vertex colour
enum PortGrassMode {
    // Consecutive plants of one texture per draw
    PORT_GRASS_RUNS,
    // One draw per texture; reorders plants
    PORT_GRASS_GROUPS,
    // One draw per plant, as PC
    PORT_GRASS_PER_PLANT,
};

// Startup: the test switch files choose
void PortGrassSetMode(PortGrassMode mode);
void PortGrassBegin();
// Queues one plant at its frame and material
// - false: draw it alone; pending plants were drawn
bool PortGrassAdd(RpAtomic *atomic);
// Draws the queued plants
void PortGrassFlush();

#endif
