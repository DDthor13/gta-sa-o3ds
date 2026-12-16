#ifndef GTASA_3DS_VEHICLE_PIPE_H
#define GTASA_3DS_VEHICLE_PIPE_H

#include <rwcore.h>
#include <rpworld.h>

// Set combined vehicle environment-map and specular state, toggling the pass only on state changes.
void PortVehiclePipeSetMeshPass(bool *ioPassActive, RwTexture *envTexture, RwBool fromTexCoords1, const RwReal *u,
                                const RwReal *v, const RwReal *w, RwReal coefficient, RwReal blend, bool specular,
                                const RwV3d *specToLight, const float specColor[3], RwReal specPower);

// Clear vehicle pass fields and detach the renderer pass when currently active.
void PortVehiclePipeClearPass(bool *ioPassActive);

#endif
