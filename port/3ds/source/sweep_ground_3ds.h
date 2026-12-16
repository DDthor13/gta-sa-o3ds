#ifndef GTASA_3DS_SWEEP_GROUND_H
#define GTASA_3DS_SWEEP_GROUND_H

// Compute the per-frame climb limit from horizontal step distance and slope bounds.
inline float Port3dsSweepStepClimb(float stepDist, float maxClimb)
{
    const float maxSlope = 0.85f;
    const float slopeEps = 0.25f;
    const float minStepClimb = 0.35f;
    if (maxClimb <= 0.0f)
        return 0.0f;
    float dist = stepDist > 0.0f ? stepDist : 0.0f;
    float climb = dist * maxSlope + slopeEps;
    if (climb < minStepClimb)
        climb = minStepClimb;
    if (climb > maxClimb)
        climb = maxClimb;
    return climb;
}

// Select the sweep ground height from vertical probe hits below lastZ + maxClimb.
// - Prefer the highest hit within the slope climb budget above lastZ.
// - Fall back to the lowest hit above that budget when no road lies below.
inline bool Port3dsSweepSelectGroundZ(const float *hits, int hitCount, float lastZ, float stepDist, float maxClimb,
                                      float *outZ)
{
    if (!hits || hitCount <= 0 || !outZ)
        return false;
    float climbLimit = lastZ + Port3dsSweepStepClimb(stepDist, maxClimb);
    float maxLimit = lastZ + (maxClimb > 0.0f ? maxClimb : 0.0f);
    bool hasLow = false;
    float bestLow = 0.0f;
    bool hasHigh = false;
    float bestHigh = 0.0f;
    for (int i = 0; i < hitCount; i++) {
        float z = hits[i];
        if (z > maxLimit)
            continue;
        if (z <= climbLimit) {
            if (!hasLow || z > bestLow) {
                hasLow = true;
                bestLow = z;
            }
        } else if (!hasHigh || z < bestHigh) {
            hasHigh = true;
            bestHigh = z;
        }
    }
    if (hasLow) {
        *outZ = bestLow;
        return true;
    }
    if (hasHigh) {
        *outZ = bestHigh;
        return true;
    }
    return false;
}

// Select the highest vertical hit within halfWindow of the guided height.
inline bool Port3dsSweepSelectGuidedZ(const float *hits, int hitCount, float refZ, float halfWindow, float *outZ)
{
    if (!hits || hitCount <= 0 || halfWindow < 0.0f || !outZ)
        return false;
    float minZ = refZ - halfWindow;
    float maxZ = refZ + halfWindow;
    bool found = false;
    float best = 0.0f;
    for (int i = 0; i < hitCount; i++) {
        float z = hits[i];
        if (z < minZ || z > maxZ)
            continue;
        if (!found || z > best) {
            found = true;
            best = z;
        }
    }
    if (!found)
        return false;
    *outZ = best;
    return true;
}

#endif
