#ifndef GTASA_3DS_SKIN_H
#define GTASA_3DS_SKIN_H

#include <stddef.h>
#include <stdint.h>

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

// Round byte counts up to 32-byte ARM11 cache-line boundaries.
inline size_t PortSkinAlignCacheLine(size_t bytes)
{
    return (bytes + 31u) & ~(size_t)31u;
}

// Per-block dirty byte span [flushedOffset, writtenOffset) pending a Core 0 cache flush.
struct PortSkinDirtySpan {
    size_t flushedOffset;
    size_t writtenOffset;
};

inline void PortSkinDirtySpanReset(PortSkinDirtySpan &span)
{
    span.flushedOffset = 0;
    span.writtenOffset = 0;
}

// Expand the block dirty span to cover one newly completed output slice.
inline void PortSkinDirtySpanMark(PortSkinDirtySpan &span, size_t offset, size_t bytes)
{
    if (!bytes)
        return;
    size_t end = offset + bytes;
    if (span.writtenOffset <= span.flushedOffset) {
        span.flushedOffset = offset;
        span.writtenOffset = end;
        return;
    }
    if (offset < span.flushedOffset)
        span.flushedOffset = offset;
    if (end > span.writtenOffset)
        span.writtenOffset = end;
}

// Consume the pending dirty span for one coalesced cache flush.
inline bool PortSkinDirtySpanTake(PortSkinDirtySpan &span, size_t *outOffset, size_t *outBytes)
{
    if (span.writtenOffset <= span.flushedOffset)
        return false;
    *outOffset = span.flushedOffset;
    *outBytes = span.writtenOffset - span.flushedOffset;
    span.flushedOffset = span.writtenOffset;
    return true;
}

// Monotonic odd/even pause epoch handshake between Core 0 and Core 2.
struct PortSkinPauseState {
    volatile uint32_t pauseEpoch __attribute__((aligned(32)));
    volatile uint32_t pausedEpoch __attribute__((aligned(32)));
} __attribute__((aligned(32)));

inline void PortSkinPauseInit(PortSkinPauseState &state)
{
    __atomic_store_n(&state.pauseEpoch, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&state.pausedEpoch, 0u, __ATOMIC_RELEASE);
}

// Advance to an odd pause epoch and return the target epoch to await.
inline uint32_t PortSkinPauseRequest(PortSkinPauseState &state)
{
    uint32_t current = __atomic_load_n(&state.pauseEpoch, __ATOMIC_ACQUIRE);
    uint32_t target = (current & 1u) != 0u ? current : current + 1u;
    if (target != current)
        __atomic_store_n(&state.pauseEpoch, target, __ATOMIC_SEQ_CST);
    return target;
}

// Return true once the worker has acknowledged the requested pause epoch.
inline bool PortSkinPauseAcknowledged(const PortSkinPauseState &state, uint32_t target)
{
    return __atomic_load_n(&state.pausedEpoch, __ATOMIC_ACQUIRE) == target;
}

// Advance from an odd pause epoch back to an even running epoch.
inline void PortSkinPauseRelease(PortSkinPauseState &state)
{
    uint32_t current = __atomic_load_n(&state.pauseEpoch, __ATOMIC_ACQUIRE);
    if ((current & 1u) != 0u)
        __atomic_store_n(&state.pauseEpoch, current + 1u, __ATOMIC_SEQ_CST);
}

inline uint32_t PortSkinPauseLoadEpoch(const PortSkinPauseState &state)
{
    return __atomic_load_n(&state.pauseEpoch, __ATOMIC_ACQUIRE);
}

inline bool PortSkinPauseActive(uint32_t epoch)
{
    return (epoch & 1u) != 0u;
}

inline void PortSkinPauseAcknowledge(PortSkinPauseState &state, uint32_t epoch)
{
    __atomic_store_n(&state.pausedEpoch, epoch, __ATOMIC_RELEASE);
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
// Return monotonic generation tag for the most recently gathered GPU skin bone palette.
uint32_t PortSkinBatchBonesGen(void);

// Stop the Core 2 skinning worker and release its thread handle.
void PortSkinShutdown(void);

#endif
#endif
