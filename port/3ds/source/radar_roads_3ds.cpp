#include "radar_roads_3ds.h"

#include <math.h>
#include <stddef.h>

namespace {

float ClampFloat(float v, float lo, float hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

}  // namespace

void PortRadarRoadInitTransform(float originX, float originY, float rangeMeters, float sinA, float cosA, float centerX,
                                float centerY, float scalePx, float clipLeft, float clipTop, float clipRight,
                                float clipBottom, PortRadarRoadTransform *outXf)
{
    if (!outXf)
        return;
    outXf->originX = originX;
    outXf->originY = originY;
    outXf->centerX = centerX;
    outXf->centerY = centerY;
    outXf->pxPerMeter = rangeMeters > 1.0f ? (scalePx / rangeMeters) : scalePx;
    outXf->cosA = cosA;
    outXf->sinA = sinA;
    outXf->clipLeft = clipLeft;
    outXf->clipTop = clipTop;
    outXf->clipRight = clipRight;
    outXf->clipBottom = clipBottom;
}

void PortRadarRoadProjectPoint(const PortRadarRoadTransform &xf, float worldX, float worldY, float *outSx,
                               float *outSy)
{
    const float dx = worldX - xf.originX;
    const float dy = worldY - xf.originY;
    const float rx = xf.cosA * dx + xf.sinA * dy;
    const float ry = -xf.sinA * dx + xf.cosA * dy;
    if (outSx)
        *outSx = xf.centerX + xf.pxPerMeter * rx;
    if (outSy)
        *outSy = xf.centerY - xf.pxPerMeter * ry;
}

uint8_t PortRadarRoadClassify(int totalLanes, int speedClass)
{
    if (speedClass >= 3 || (speedClass >= 2 && totalLanes >= 3))
        return PORT_RADAR_ROAD_HIGHWAY;
    if (totalLanes >= 3 || speedClass >= 2)
        return PORT_RADAR_ROAD_AVENUE;
    if (totalLanes <= 1 && speedClass == 0)
        return PORT_RADAR_ROAD_MINOR;
    return PORT_RADAR_ROAD_STREET;
}

void PortRadarRoadWidthsPx(uint8_t tier, int totalLanes, float pxPerMeter, float *outFillHalf, float *outEdgeHalf)
{
    // Widths follow the map art, without covering flyover shoulders.
    float worldWidthM = totalLanes == 1 ? 7.0f : 11.0f;
    float minFillHalf = 1.0f;
    if (tier == PORT_RADAR_ROAD_HIGHWAY) {
        worldWidthM = 12.0f;
        minFillHalf = 1.5f;
    } else if (tier == PORT_RADAR_ROAD_AVENUE) {
        worldWidthM = 15.0f;
        minFillHalf = 1.3f;
    } else if (tier == PORT_RADAR_ROAD_MINOR) {
        worldWidthM = 6.0f;
        minFillHalf = 0.6f;
    }

    const float fillHalf = ClampFloat(0.5f * worldWidthM * pxPerMeter, minFillHalf, 16.0f);
    if (outFillHalf)
        *outFillHalf = fillHalf;
    if (outEdgeHalf)
        *outEdgeHalf = fillHalf + 0.6f;
}

bool PortRadarRoadSegmentVisible(const PortRadarRoadTransform &xf, float x0, float y0, float x1, float y1, float padPx)
{
    const float minX = x0 < x1 ? x0 : x1;
    const float maxX = x0 > x1 ? x0 : x1;
    const float minY = y0 < y1 ? y0 : y1;
    const float maxY = y0 > y1 ? y0 : y1;

    if (maxX < xf.clipLeft - padPx || minX > xf.clipRight + padPx)
        return false;
    if (maxY < xf.clipTop - padPx || minY > xf.clipBottom + padPx)
        return false;
    return true;
}

bool PortRadarRoadBuildQuad(float x0, float y0, float x1, float y1, float halfWidth, float capExtend,
                            PortRadarRoadQuad *outQuad)
{
    if (!outQuad || halfWidth <= 0.0f)
        return false;
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-4f)
        return false;

    const float invLen = 1.0f / sqrtf(lenSq);
    const float tx = dx * invLen;
    const float ty = dy * invLen;
    const float nx = -ty * halfWidth;
    const float ny = tx * halfWidth;

    const float ax = x0 - tx * capExtend;
    const float ay = y0 - ty * capExtend;
    const float bx = x1 + tx * capExtend;
    const float by = y1 + ty * capExtend;

    outQuad->x[0] = ax + nx;
    outQuad->y[0] = ay + ny;
    outQuad->x[1] = bx + nx;
    outQuad->y[1] = by + ny;
    outQuad->x[2] = bx - nx;
    outQuad->y[2] = by - ny;
    outQuad->x[3] = ax - nx;
    outQuad->y[3] = ay - ny;
    return true;
}

void PortRadarRoadColors(uint8_t tier, uint8_t outEdgeRgba[4], uint8_t outFillRgba[4])
{
    // Alleys stay dark grey, so through roads read first; edges fade over about one pixel.
    const uint8_t grey = tier == PORT_RADAR_ROAD_MINOR ? 56 : 0;
    for (int i = 0; i < 3; i++) {
        outEdgeRgba[i] = grey;
        outFillRgba[i] = grey;
    }
    outEdgeRgba[3] = 112;
    outFillRgba[3] = 255;
}

bool PortRadarRoadCacheCurrent(const PortRadarRoadCache &cache, float originX, float originY, float reach,
                               uint64_t regions)
{
    return cache.valid && cache.regions == regions && cache.reach == reach &&
           fabsf(cache.originX - originX) <= PORT_RADAR_ROAD_REFRESH_METERS &&
           fabsf(cache.originY - originY) <= PORT_RADAR_ROAD_REFRESH_METERS;
}

void PortRadarRoadCacheBegin(PortRadarRoadCache *cache, float originX, float originY, float reach, uint64_t regions)
{
    cache->valid = true;
    cache->originX = originX;
    cache->originY = originY;
    cache->reach = reach;
    cache->regions = regions;
    cache->count = 0;
    cache->dropped = 0;
}

bool PortRadarRoadCacheAdd(PortRadarRoadCache *cache, int x0, int y0, int x1, int y1, int lanes, int speedClass)
{
    const float margin = cache->reach + PORT_RADAR_ROAD_REFRESH_METERS;
    const float midX = 0.5f * (float)(x0 + x1) * PORT_RADAR_ROAD_COORD_SCALE;
    const float midY = 0.5f * (float)(y0 + y1) * PORT_RADAR_ROAD_COORD_SCALE;
    const float dx = midX - cache->originX;
    const float dy = midY - cache->originY;
    const float lengthX = (float)(x1 - x0) * PORT_RADAR_ROAD_COORD_SCALE;
    const float lengthY = (float)(y1 - y0) * PORT_RADAR_ROAD_COORD_SCALE;
    // The rotating map frame sweeps a circle, so corners beyond it never show.
    const float limit = margin + 0.5f * sqrtf(lengthX * lengthX + lengthY * lengthY);
    if (dx * dx + dy * dy > limit * limit)
        return false;
    if (cache->count >= PORT_RADAR_ROAD_MAX_LINKS) {
        cache->dropped++;
        return false;
    }
    PortRadarRoadLink &link = cache->links[cache->count++];
    link.x0 = (int16_t)x0;
    link.y0 = (int16_t)y0;
    link.x1 = (int16_t)x1;
    link.y1 = (int16_t)y1;
    link.tier = PortRadarRoadClassify(lanes, speedClass);
    link.lanes = (uint8_t)lanes;
    return true;
}
