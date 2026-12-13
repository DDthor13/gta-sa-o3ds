#ifndef GTASA_3DS_SKIN_H
#define GTASA_3DS_SKIN_H

#include <rwcore.h>
#include <rpworld.h>
#include <rpskin.h>

#include "render_3ds.h"

// CPU skinning for the native atomic node (decision-11)
// - four weights per vertex, bone indices checked
// - vertices camera-relative, in a per-frame ring
// - the ring returns once the GPU finished the frame

// Skinned vertices for this frame, or NULL
// - NULL: not drawn this frame, counted
const PortWorldVertex *PortSkinAtomic(RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin);

// task-64: GPU vertex-shader skinning eligibility and camera-space bone matrices
bool PortSkinGpuEligible(RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin);
bool PortSkinPrepareCameraBones(RpAtomic *atomic, RpSkin *skin, const float viewRotation[3][3], const RwV3d &origin,
                                int *outCount);
void PortSkinGatherBatchBones(const RwUInt8 *boneMap, int boneCount, C3D_FVec *outRows);

#endif
