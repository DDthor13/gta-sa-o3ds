#ifndef GTASA_3DS_PLANE_TERRAIN_H
#define GTASA_3DS_PLANE_TERRAIN_H

#include <stddef.h>

const int PORT_3DS_PLANE_TERRAIN_MAX_TRIES = 8;
const float PORT_3DS_PLANE_PI = 3.1415927f;

// Accept terrain below 150 m above the plane ray origin, minimum 150 m.
inline float Port3dsPlaneClearanceLimit(float originZ)
{
    float limit = originZ + 150.0f;
    return limit > 150.0f ? limit : 150.0f;
}

// Climb above the plane ray origin when no tested heading clears terrain.
inline float Port3dsPlaneFallbackHeight(float originZ, float minHeightAboveTerrain)
{
    float climbed = originZ + minHeightAboveTerrain;
    return climbed > 500.0f ? climbed : 500.0f;
}

// Search alternating 15-degree headings in two passes, bounded by maxProbes total calls.
inline bool Port3dsSearchPlaneHeading(float planeOrientation, float desiredOrientation, float originZ,
                                      float minHeightAboveTerrain, float lowestFlightHeight, int numTries,
                                      int maxProbes, float (*queryHeight)(float orientation, void *ctx), void *ctx,
                                      float *outDirection, float *outDesiredHeight, int *outProbes = NULL,
                                      float *outOffset = NULL)
{
    const float twoPi = PORT_3DS_PLANE_PI * 2.0f;
    float angleDiff = planeOrientation - desiredOrientation;
    while (angleDiff > PORT_3DS_PLANE_PI)
        angleDiff -= twoPi;
    while (angleDiff < -PORT_3DS_PLANE_PI)
        angleDiff += twoPi;

    float absAngleDiff = angleDiff < 0.0f ? -angleDiff : angleDiff;
    if (absAngleDiff < PORT_3DS_PLANE_PI / 6.0f)
        angleDiff = 0.0f;
    else
        angleDiff *= 1.5f;

    float clearanceLimit = Port3dsPlaneClearanceLimit(originZ);
    int probes = 0;

    if (queryHeight && maxProbes > 0) {
        for (int pass = 0; pass < 2; pass++) {
            for (int c = 1; c < numTries; c++) {
                float orientationOffset;
                if (c & 1)
                    orientationOffset = (PORT_3DS_PLANE_PI / 12.0f) * (c / 2);
                else
                    orientationOffset = -(PORT_3DS_PLANE_PI / 12.0f) * (c / 2);

                bool withinAngles = (orientationOffset < 0.0f && orientationOffset > angleDiff) ||
                                    (orientationOffset > 0.0f && orientationOffset < angleDiff);

                if ((pass == 0 && withinAngles) || (pass == 1 && !withinAngles)) {
                    if (probes >= maxProbes)
                        break;
                    probes++;
                    float flightHeightFound = queryHeight(desiredOrientation + orientationOffset, ctx);
                    if (flightHeightFound < clearanceLimit) {
                        float offset = orientationOffset * 1.1f;
                        float targetHeight = flightHeightFound + minHeightAboveTerrain;
                        if (outDirection)
                            *outDirection = desiredOrientation + offset;
                        if (outDesiredHeight)
                            *outDesiredHeight = targetHeight > lowestFlightHeight ? targetHeight : lowestFlightHeight;
                        if (outProbes)
                            *outProbes = probes;
                        if (outOffset)
                            *outOffset = offset;
                        return true;
                    }
                }
            }
            if (probes >= maxProbes)
                break;
        }
    }

    if (outDirection)
        *outDirection = desiredOrientation + PORT_3DS_PLANE_PI;
    if (outDesiredHeight)
        *outDesiredHeight = Port3dsPlaneFallbackHeight(originZ, minHeightAboveTerrain);
    if (outProbes)
        *outProbes = probes;
    if (outOffset)
        *outOffset = PORT_3DS_PLANE_PI;
    return false;
}

#endif
