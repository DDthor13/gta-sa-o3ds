#ifndef GTASA_3DS_RADAR_ROADS_H
#define GTASA_3DS_RADAR_ROADS_H

#include <stdint.h>

// Road hierarchy tiers controlling layering order, width, and palette on the bottom map.
enum PortRadarRoadTier {
    PORT_RADAR_ROAD_MINOR = 0,
    PORT_RADAR_ROAD_STREET = 1,
    PORT_RADAR_ROAD_AVENUE = 2,
    PORT_RADAR_ROAD_HIGHWAY = 3
};

// Draw loaded vehicle roads over the bottom map tiles.
const bool PORT_RADAR_ROADS_DEFAULT = false;
// Largest number of road segments kept around the map origin (20 KiB).
const int PORT_RADAR_ROAD_MAX_LINKS = 2048;
// Path node coordinates are stored in eighths of a metre.
const float PORT_RADAR_ROAD_COORD_SCALE = 0.125f;
// Origin travel in metres before the segment cache is collected again.
const float PORT_RADAR_ROAD_REFRESH_METERS = 60.0f;

// One road segment between two path nodes, copied out of streamed path data.
struct PortRadarRoadLink {
    int16_t x0;
    int16_t y0;
    int16_t x1;
    int16_t y1;
    uint8_t tier;
    uint8_t lanes;
};

// Road segments near one map origin, valid for one set of loaded path regions.
struct PortRadarRoadCache {
    bool valid;
    float originX;
    float originY;
    float reach;
    uint64_t regions;
    int count;
    int dropped;
    PortRadarRoadLink links[PORT_RADAR_ROAD_MAX_LINKS];
};

// Precomputed world-to-bottom-screen affine projection for fast road node mapping.
struct PortRadarRoadTransform {
    float originX;
    float originY;
    float centerX;
    float centerY;
    float pxPerMeter;
    float cosA;
    float sinA;
    float clipLeft;
    float clipTop;
    float clipRight;
    float clipBottom;
};

// Four 2D screen vertices forming an oriented quad ribbon for one road segment.
struct PortRadarRoadQuad {
    float x[4];
    float y[4];
};

// Build world-to-screen projection and clip rectangle from bottom map frame parameters.
void PortRadarRoadInitTransform(float originX, float originY, float rangeMeters, float sinA, float cosA, float centerX,
                                float centerY, float scalePx, float clipLeft, float clipTop, float clipRight,
                                float clipBottom, PortRadarRoadTransform *outXf);

// Project one world coordinate onto bottom-screen pixels using a precomputed transform.
void PortRadarRoadProjectPoint(const PortRadarRoadTransform &xf, float worldX, float worldY, float *outSx,
                               float *outSy);

// Classify road tier from lane count and CPathNode speed class (0..3).
uint8_t PortRadarRoadClassify(int totalLanes, int speedClass);

// Compute screen-space fill and soft edge half-widths for one road tier at the current zoom.
void PortRadarRoadWidthsPx(uint8_t tier, int totalLanes, float pxPerMeter, float *outFillHalf, float *outEdgeHalf);

// Return true when the segment bounding box intersects the expanded map clip rectangle.
bool PortRadarRoadSegmentVisible(const PortRadarRoadTransform &xf, float x0, float y0, float x1, float y1,
                                 float padPx);

// Expand a screen-space road segment into a four-corner ribbon quad with subtle endcaps.
bool PortRadarRoadBuildQuad(float x0, float y0, float x1, float y1, float halfWidth, float capExtend,
                            PortRadarRoadQuad *outQuad);

// Return the soft edge and solid fill RGBA colours matching the radar art's black roads.
void PortRadarRoadColors(uint8_t tier, uint8_t outEdgeRgba[4], uint8_t outFillRgba[4]);

// Return true when the cached segments still cover the map window and loaded path regions.
bool PortRadarRoadCacheCurrent(const PortRadarRoadCache &cache, float originX, float originY, float reach,
                               uint64_t regions);
// Empty the cache and record the window that its segments will cover.
void PortRadarRoadCacheBegin(PortRadarRoadCache *cache, float originX, float originY, float reach, uint64_t regions);
// Return true when a node-to-node box touches the cached window.
bool PortRadarRoadCacheAdd(PortRadarRoadCache *cache, int x0, int y0, int x1, int y1, int lanes, int speedClass);

#endif
