#ifndef GTASA_3DS_GRASS_H
#define GTASA_3DS_GRASS_H

#include <rwcore.h>
#include <rpworld.h>

// Batch grass plant meshes into fewer draws within CPlantMgr::Render:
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
    // Retain transformed grass plant vertices in buffers across frames.
    PORT_GRASS_KEPT,
};

// Track one location triangle's instanced grass plant set:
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

// Manage retained grass geometry lifecycle from DrawTriPlants:
// - view: camera, near cut distance, wind bending
// - Plant: base point, scales, bend factor
// - Forget: the triangle's sets were released
void PortGrassKeptView(const RwV3d *camera, float nearLimit, float wind);
PortGrassKept PortGrassKeptBegin(const PortGrassTri &tri);
void PortGrassKeptPlant(const RwV3d *position, float scaleXY, float scaleZ, float bend);
void PortGrassKeptEnd();
void PortGrassForget(int firstSlot, int count);

// Override grass fade start and end distances in metres:
// - both zero: use the game's built-in reach
// - defaults match PC Medium preset (30 m to 50 m)
#define GTASA_3DS_GRASS_FADE_START_DEFAULT 30.0f
#define GTASA_3DS_GRASS_FADE_END_DEFAULT 50.0f
void PortGrassSetReach(float fadeStart, float fadeEnd);
// false: the game's reach; else start and fade length
bool PortGrassReach(float *fadeStart, float *fadeLength);

#endif
