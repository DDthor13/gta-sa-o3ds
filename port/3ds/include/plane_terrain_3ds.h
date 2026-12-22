#ifndef GTASA_3DS_PLANE_TERRAIN_H
#define GTASA_3DS_PLANE_TERRAIN_H

const float PORT_3DS_PLANE_PI = 3.1415927f;

// Ground at this height or above blocks a heading.
const float PORT_3DS_PLANE_BLOCKED_HEIGHT = 150.0f;

// Order of the rays under one heading, which does not change their highest hit:
// - The climbing ray comes first, since its hit alone blocks the heading.
// - The steepest ray follows, since it reaches high ground below soonest.
inline int Port3dsPlaneRay(int cast, int numRays)
{
    return cast == 0 ? 0 : numRays - cast;
}

// Pick the heading offset and height that the two-pass search of the game ends with:
// - A clear heading of the second pass replaces the first pass's, so that pass runs first.
// - The first pass matters only when the second finds no clear heading.
inline void Port3dsSearchPlaneHeading(float planeOrientation, float desiredOrientation, float minHeightAboveTerrain,
                                      float lowestFlightHeight, int numTries,
                                      float (*queryHeight)(float orientation, void *ctx), void *ctx,
                                      float *outHeadingOffset, float *outDesiredHeight)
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

    for (int pass = 1; pass >= 0; pass--) {
        for (int c = 1; c < numTries; c++) {
            float orientationOffset;
            if (c & 1)
                orientationOffset = (PORT_3DS_PLANE_PI / 12.0f) * (c / 2);
            else
                orientationOffset = -(PORT_3DS_PLANE_PI / 12.0f) * (c / 2);

            bool withinAngles = (orientationOffset < 0.0f && orientationOffset > angleDiff) ||
                                (orientationOffset > 0.0f && orientationOffset < angleDiff);
            if (withinAngles != (pass == 0))
                continue;

            float flightHeightFound = queryHeight(desiredOrientation + orientationOffset, ctx);
            if (flightHeightFound < PORT_3DS_PLANE_BLOCKED_HEIGHT) {
                float targetHeight = flightHeightFound + minHeightAboveTerrain;
                *outHeadingOffset = orientationOffset * 1.1f;
                *outDesiredHeight = targetHeight > lowestFlightHeight ? targetHeight : lowestFlightHeight;
                return;
            }
        }
    }

    *outHeadingOffset = PORT_3DS_PLANE_PI;
    *outDesiredHeight = 500.0f;
}

#endif
