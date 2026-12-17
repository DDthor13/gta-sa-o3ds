#include "vehicle_lod_3ds.h"

#include <stdio.h>

namespace {

// The top screen's rows
const float SCREEN_ROWS = 240.0f;
const float DEFAULT_SCALE = SCREEN_ROWS / GTASA_3DS_VEHICLE_LOD_ROWS;

float vehicleLodScale = DEFAULT_SCALE;
PortDrawDistanceSource vehicleLodSource = PORT_DRAW_DISTANCE_DEFAULT;
// Set by a test script step
bool vehicleLodScripted;
// Draw wheels on low-detail vehicles when enabled.
bool vehicleFarWheels;
// Combine a vehicle's wheel atomics into batched wheel sets.
bool vehicleWheelSets = true;
// Tighten vehicle LOD distance multiplier during stereoscopic 3D output.
bool vehicleLodStereo;

float Clamp(float scale, bool *clamped)
{
    *clamped = scale < GTASA_3DS_VEHICLE_LOD_MIN || scale > GTASA_3DS_VEHICLE_LOD_MAX;
    if (scale < GTASA_3DS_VEHICLE_LOD_MIN)
        return GTASA_3DS_VEHICLE_LOD_MIN;
    if (scale > GTASA_3DS_VEHICLE_LOD_MAX)
        return GTASA_3DS_VEHICLE_LOD_MAX;
    return scale;
}

}  // namespace

PortDrawDistanceSource PortVehicleLodLoad(const char *text)
{
    vehicleLodScale = DEFAULT_SCALE;
    vehicleLodSource = PORT_DRAW_DISTANCE_DEFAULT;
    vehicleLodScripted = false;
    if (!text)
        return vehicleLodSource;

    double value = 0.0;
    if (!PortParseDecimal(text, &value)) {
        vehicleLodSource = PORT_DRAW_DISTANCE_MALFORMED;
        return vehicleLodSource;
    }
    bool clamped = false;
    vehicleLodScale = Clamp((float)value, &clamped);
    vehicleLodSource = clamped ? PORT_DRAW_DISTANCE_CLAMPED : PORT_DRAW_DISTANCE_FILE;
    return vehicleLodSource;
}

float PortVehicleLodScale()
{
    return vehicleLodStereo ? vehicleLodScale * 0.75f : vehicleLodScale;
}

void PortVehicleLodSetStereo(bool active)
{
    vehicleLodStereo = active;
}

void PortVehicleLodSet(float scale)
{
    bool clamped = false;
    vehicleLodScale = Clamp(scale, &clamped);
    vehicleLodScripted = true;
}

void PortVehicleLodDescribe(char *text, unsigned size)
{
    static const char *const names[] = {"default", "file", "clamped", "malformed"};
    unsigned thousandths = (unsigned)(vehicleLodScale * 1000.0f + 0.5f);
    snprintf(text, size, "%u.%03u %s", thousandths / 1000, thousandths % 1000,
             vehicleLodScripted ? "script" : names[vehicleLodSource]);
}

void PortVehicleLodSetFarWheels(bool draw)
{
    vehicleFarWheels = draw;
}

bool PortVehicleLodFarWheels()
{
    return vehicleFarWheels;
}

void PortVehicleLodSetWheelSets(bool draw)
{
    vehicleWheelSets = draw;
}

bool PortVehicleLodWheelSets()
{
    return vehicleWheelSets;
}
