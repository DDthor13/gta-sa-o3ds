#ifndef GTASA_3DS_SKIN_H
#define GTASA_3DS_SKIN_H

// Affine 3x4 transform with one row per output axis.
struct PortSkinAffine {
    float m[3][4];
};

// Compose two affine transforms with second applied after first.
inline void PortSkinAffineCompose(PortSkinAffine &out, const PortSkinAffine &first, const PortSkinAffine &second)
{
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            out.m[r][c] = second.m[r][0] * first.m[0][c] + second.m[r][1] * first.m[1][c] +
                          second.m[r][2] * first.m[2][c];
        }
        out.m[r][3] += second.m[r][3];
    }
}

// Multiply a camera-relative world bone by the view rotation matrix.
template <typename Vec4>
inline void PortSkinMultiplyViewRotation(Vec4 *dstRows, const PortSkinAffine &worldBone,
                                         const float viewRotation[3][3])
{
    for (int r = 0; r < 3; r++) {
        float rx = viewRotation[r][0];
        float ry = viewRotation[r][1];
        float rz = viewRotation[r][2];
        dstRows[r].x = rx * worldBone.m[0][0] + ry * worldBone.m[1][0] + rz * worldBone.m[2][0];
        dstRows[r].y = rx * worldBone.m[0][1] + ry * worldBone.m[1][1] + rz * worldBone.m[2][1];
        dstRows[r].z = rx * worldBone.m[0][2] + ry * worldBone.m[1][2] + rz * worldBone.m[2][2];
        dstRows[r].w = rx * worldBone.m[0][3] + ry * worldBone.m[1][3] + rz * worldBone.m[2][3];
    }
}

// Compose one skin bone and rotate it into camera-space rows.
template <typename Vec4>
inline void PortSkinComposeCameraBone(Vec4 *dstRows, const PortSkinAffine &toBone, const PortSkinAffine &bone,
                                      const PortSkinAffine &atomicLtm, bool localSpace, const float origin[3],
                                      const float viewRotation[3][3])
{
    PortSkinAffine worldBone;
    if (localSpace) {
        PortSkinAffine local;
        PortSkinAffineCompose(local, toBone, bone);
        PortSkinAffineCompose(worldBone, local, atomicLtm);
    } else {
        PortSkinAffineCompose(worldBone, toBone, bone);
    }
    worldBone.m[0][3] -= origin[0];
    worldBone.m[1][3] -= origin[1];
    worldBone.m[2][3] -= origin[2];
    PortSkinMultiplyViewRotation(dstRows, worldBone, viewRotation);
}

#ifndef PORT_SKIN_BONE_MATH_ONLY

#include <rwcore.h>
#include <rpworld.h>
#include <rpskin.h>

#include "render_3ds.h"

// CPU skinning for the native atomic renderer node:
// - four weights per vertex, bone indices checked
// - vertices camera-relative, in a per-frame ring
// - the ring returns once the GPU finished the frame

// Skinned vertices for this frame, or NULL
// - NULL: not drawn this frame, counted
const PortWorldVertex *PortSkinAtomic(RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin);

// Check GPU skinning eligibility and prepare camera-space bone matrices.
bool PortSkinGpuEligible(RpAtomic *atomic, RpGeometry *geometry, RpSkin *skin);
bool PortSkinPrepareCameraBones(RpAtomic *atomic, RpSkin *skin, const float viewRotation[3][3], const RwV3d &origin,
                                int *outCount);
void PortSkinGatherBatchBones(const RwUInt8 *boneMap, int boneCount, C3D_FVec *outRows);

#endif
#endif
