#ifndef GTASA_3DS_WATER_TUNING_H
#define GTASA_3DS_WATER_TUNING_H

// Handheld high-detail water radius is an even multiple of the 2m grid stride.
const int PORT_3DS_DETAILED_WATER_DIST = 24;

// Single-layer water matches the combined opacity of the two-pass desktop blend.
inline int Port3dsWaterSingleLayerAlpha(float timeCycleWaterAlpha)
{
    if (!(timeCycleWaterAlpha > 0.0f))
        return 0;
    if (timeCycleWaterAlpha >= 255.0f)
        return 255;
    int alpha = (int)(timeCycleWaterAlpha + 0.5f);
    return alpha > 255 ? 255 : alpha;
}

// Restrict outside-world ocean and seabed rendering to the main exterior map area.
inline bool Port3dsWaterDrawsExteriorOcean(int currArea, int mainMapArea)
{
    return currArea == mainMapArea;
}

#endif
