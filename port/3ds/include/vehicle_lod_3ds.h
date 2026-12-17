#ifndef GTASA_3DS_VEHICLE_LOD_H
#define GTASA_3DS_VEHICLE_LOD_H

#include "draw_distance_3ds.h"

// Scale vehicle low-detail switch distances relative to screen height:
// - read once at start-up from user/vehicle-lod
// - default: 240 rows of the 448 tuned for
// - 1.0 keeps the desktop and PS2 distances
// - apart from the draw distance scale
#define GTASA_3DS_VEHICLE_LOD_ROWS 448.0f
#define GTASA_3DS_VEHICLE_LOD_MIN 0.3f
#define GTASA_3DS_VEHICLE_LOD_MAX 1.0f

// text is the file content, NULL when the file is absent
PortDrawDistanceSource PortVehicleLodLoad(const char *text);
float PortVehicleLodScale();
// Test scripts: this scale from now on
void PortVehicleLodSet(float scale);
// Scale effective vehicle LOD switch distance tighter during stereoscopic 3D output.
void PortVehicleLodSetStereo(bool active);
// Log and screen text, for example "0.536 default"
void PortVehicleLodDescribe(char *text, unsigned size);

// Control whether low-detail distant vehicles draw separate wheel atomics:
// - default: not drawn, 12 to 16 draws each
// - user/vehicle-far-wheels draws them, as on PC
void PortVehicleLodSetFarWheels(bool draw);
bool PortVehicleLodFarWheels();

// Batch a vehicle's wheel atomics into a single draw:
// - default: on; user/vehicle-wheels-apart turns off
// - Begin false: drawn with its group, skip
// - in source/pipeline_3ds.cpp
struct RpAtomic;
void PortVehicleLodSetWheelSets(bool draw);
bool PortVehicleLodWheelSets();
bool PortVehicleWheelSetBegin(RpAtomic *atomic);
void PortVehicleWheelSetEnd();

#endif
