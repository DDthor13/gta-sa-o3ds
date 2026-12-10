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
    // task-6.78: plant vertices kept across frames
    PORT_GRASS_KEPT,
};

// task-6.78: one location triangle's plant set
// - slot: triangle index times sets, plus the set
// - atomic: the set's model, material already set
// - bendLimit: largest bend factor the set can draw
struct PortGrassTri {
    int slot;
    RpAtomic *atomic;
    int plants;
    float seed;
    RwV3d center;
    float bendLimit;
};

enum PortGrassKept {
    // Not kept: the plants take the batch path
    PORT_GRASS_KEPT_NONE,
    // Kept vertices queued; skip the plants
    PORT_GRASS_KEPT_DRAWN,
    // New: pass every plant, then call End
    PORT_GRASS_KEPT_BUILD,
};

// Startup: the test switch files choose
void PortGrassSetMode(PortGrassMode mode);
void PortGrassBegin();
// Queues one plant at its frame and material
// - false: draw it alone; pending plants were drawn
bool PortGrassAdd(RpAtomic *atomic);
// Draws the queued plants
void PortGrassFlush();

// task-6.78: kept mode, from DrawTriPlants
// - view: camera, near cut distance, wind bending
// - Plant: base point, scales, bend factor
// - Forget: the triangle's sets were released
void PortGrassKeptView(const RwV3d *camera, float nearLimit, float wind);
PortGrassKept PortGrassKeptBegin(const PortGrassTri &tri);
void PortGrassKeptPlant(const RwV3d *position, float scaleXY, float scaleZ, float bend);
void PortGrassKeptEnd();
void PortGrassForget(int firstSlot, int count);

// task-6.115: grass reach from a test script step
// - fade start and end in metres
// - both zero: the game's own reach
// task-6.120: default reach, the PC's Medium
// - decision-25
#define GTASA_3DS_GRASS_FADE_START_DEFAULT 30.0f
#define GTASA_3DS_GRASS_FADE_END_DEFAULT 50.0f
void PortGrassSetReach(float fadeStart, float fadeEnd);
// false: the game's reach; else start and fade length
bool PortGrassReach(float *fadeStart, float *fadeLength);

#endif
