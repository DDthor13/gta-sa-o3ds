#ifndef GTASA_3DS_FRAME_LIMIT_H
#define GTASA_3DS_FRAME_LIMIT_H

// Clamp persisted or external frame caps to the supported 3DS VBlank divisors.
inline int Port3dsSanitizeFrameLimit(int limit)
{
    return limit == 20 ? 20 : 30;
}

// Compute the active VBlank interval for 60 Hz fades or gameplay limits.
inline unsigned int Port3dsFrameLimitVBlanks(int limit, bool titleFade)
{
    return titleFade ? 1u : (limit == 20 ? 3u : 2u);
}

// Toggle the frame limiter setting between 30 FPS and 20 FPS.
inline int Port3dsCycleFrameLimit(int current)
{
    return Port3dsSanitizeFrameLimit(current) == 30 ? 20 : 30;
}

// Update the renderer gameplay frame cap and active VBlank pacing interval.
void PortRenderSetFrameLimit(int limit);

#endif
