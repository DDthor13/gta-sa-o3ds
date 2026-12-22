#include "radar_roads_3ds.h"

#include <math.h>
#include <stdio.h>

namespace {

int failures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL line %d: %s\n", __LINE__, #cond);                                                             \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

bool Near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

void CheckProjectionAndRotation()
{
    PortRadarRoadTransform xf;
    // North-up: 380m range across 160px half-span at center (160, 120).
    PortRadarRoadInitTransform(2495.0f, -1668.0f, 380.0f, 0.0f, 1.0f, 160.0f, 120.0f, 160.0f, 0.0f, 0.0f, 320.0f,
                               240.0f, &xf);
    float sx = 0.0f, sy = 0.0f;
    PortRadarRoadProjectPoint(xf, 2495.0f, -1668.0f, &sx, &sy);
    CHECK(Near(sx, 160.0f, 0.01f));
    CHECK(Near(sy, 120.0f, 0.01f));

    // +380m east maps to +160px X; +380m north maps to -160px Y (up on screen).
    PortRadarRoadProjectPoint(xf, 2495.0f + 380.0f, -1668.0f, &sx, &sy);
    CHECK(Near(sx, 320.0f, 0.01f));
    CHECK(Near(sy, 120.0f, 0.01f));

    PortRadarRoadProjectPoint(xf, 2495.0f, -1668.0f + 380.0f, &sx, &sy);
    CHECK(Near(sx, 160.0f, 0.01f));
    CHECK(Near(sy, -40.0f, 0.01f));

    // Rotated 90 deg (sin=1, cos=0): +Y world moves right (+X screen).
    PortRadarRoadInitTransform(0.0f, 0.0f, 200.0f, 1.0f, 0.0f, 160.0f, 120.0f, 100.0f, 0.0f, 0.0f, 320.0f, 240.0f,
                               &xf);
    PortRadarRoadProjectPoint(xf, 0.0f, 200.0f, &sx, &sy);
    CHECK(Near(sx, 260.0f, 0.01f));
    CHECK(Near(sy, 120.0f, 0.01f));
}

void CheckClassificationWidthsAndVisibility()
{
    CHECK(PortRadarRoadClassify(1, 0) == PORT_RADAR_ROAD_MINOR);
    CHECK(PortRadarRoadClassify(2, 1) == PORT_RADAR_ROAD_STREET);
    CHECK(PortRadarRoadClassify(4, 1) == PORT_RADAR_ROAD_AVENUE);
    CHECK(PortRadarRoadClassify(2, 2) == PORT_RADAR_ROAD_AVENUE);
    CHECK(PortRadarRoadClassify(3, 2) == PORT_RADAR_ROAD_HIGHWAY);
    CHECK(PortRadarRoadClassify(2, 3) == PORT_RADAR_ROAD_HIGHWAY);

    const float pxPerM = 160.0f / 380.0f;
    float fMinor = 0.0f, cMinor = 0.0f;
    float fStreet = 0.0f, cStreet = 0.0f;
    float fHighway = 0.0f, cHighway = 0.0f;
    PortRadarRoadWidthsPx(PORT_RADAR_ROAD_MINOR, 1, pxPerM, &fMinor, &cMinor);
    PortRadarRoadWidthsPx(PORT_RADAR_ROAD_STREET, 2, pxPerM, &fStreet, &cStreet);
    PortRadarRoadWidthsPx(PORT_RADAR_ROAD_HIGHWAY, 4, pxPerM, &fHighway, &cHighway);
    CHECK(cMinor > fMinor && fMinor > 0.0f);
    CHECK(fStreet > fMinor);
    CHECK(fHighway > fStreet);
    CHECK(cHighway > fHighway);

    PortRadarRoadTransform xf;
    PortRadarRoadInitTransform(0.0f, 0.0f, 380.0f, 0.0f, 1.0f, 160.0f, 120.0f, 160.0f, 10.0f, 10.0f, 310.0f, 230.0f,
                               &xf);
    CHECK(PortRadarRoadSegmentVisible(xf, 100.0f, 100.0f, 200.0f, 150.0f, 6.0f));
    CHECK(PortRadarRoadSegmentVisible(xf, -50.0f, 120.0f, 350.0f, 120.0f, 6.0f));
    CHECK(!PortRadarRoadSegmentVisible(xf, -50.0f, 100.0f, -20.0f, 150.0f, 6.0f));
    CHECK(!PortRadarRoadSegmentVisible(xf, 100.0f, 250.0f, 200.0f, 280.0f, 6.0f));
}

void CheckQuadAndColors()
{
    PortRadarRoadQuad q;
    CHECK(!PortRadarRoadBuildQuad(10.0f, 10.0f, 10.0f, 10.0f, 2.0f, 0.5f, &q));
    CHECK(!PortRadarRoadBuildQuad(10.0f, 10.0f, 20.0f, 10.0f, 0.0f, 0.5f, &q));
    CHECK(PortRadarRoadBuildQuad(10.0f, 20.0f, 30.0f, 20.0f, 3.0f, 1.0f, &q));
    CHECK(Near(q.x[0], 9.0f, 0.01f) && Near(q.y[0], 23.0f, 0.01f));
    CHECK(Near(q.x[1], 31.0f, 0.01f) && Near(q.y[1], 23.0f, 0.01f));
    CHECK(Near(q.x[2], 31.0f, 0.01f) && Near(q.y[2], 17.0f, 0.01f));
    CHECK(Near(q.x[3], 9.0f, 0.01f) && Near(q.y[3], 17.0f, 0.01f));

    // Through roads match the art's black, and alleys are a distinct dark grey.
    uint8_t edge[4], fill[4];
    PortRadarRoadColors(PORT_RADAR_ROAD_HIGHWAY, edge, fill);
    CHECK(fill[0] == 0 && fill[1] == 0 && fill[2] == 0 && fill[3] == 255);
    CHECK(edge[3] > 0 && edge[3] < 255);
    PortRadarRoadColors(PORT_RADAR_ROAD_MINOR, edge, fill);
    CHECK(fill[0] > 0 && fill[0] < 96 && fill[3] == 255 && edge[0] == fill[0]);
}

PortRadarRoadCache cache;

void CheckSegmentCache()
{
    const uint64_t regions = ((uint64_t)1 << 63) | 5u;
    CHECK(!PortRadarRoadCacheCurrent(cache, 0.0f, 0.0f, 500.0f, regions));
    PortRadarRoadCacheBegin(&cache, 1000.0f, -2000.0f, 500.0f, regions);
    CHECK(PortRadarRoadCacheCurrent(cache, 1000.0f, -2000.0f, 500.0f, regions));
    CHECK(PortRadarRoadCacheCurrent(cache, 1059.0f, -2059.0f, 500.0f, regions));
    CHECK(!PortRadarRoadCacheCurrent(cache, 1061.0f, -2000.0f, 500.0f, regions));
    CHECK(!PortRadarRoadCacheCurrent(cache, 1000.0f, -2000.0f, 540.0f, regions));
    CHECK(!PortRadarRoadCacheCurrent(cache, 1000.0f, -2000.0f, 500.0f, 5u));

    CHECK(PortRadarRoadCacheAdd(&cache, 8000, -16000, 8400, -16000, 2, 1));
    // The refresh margin keeps segments that travel can bring into view.
    CHECK(PortRadarRoadCacheAdd(&cache, 12440, -16000, 12800, -16000, 4, 1));
    CHECK(!PortRadarRoadCacheAdd(&cache, 12500, -16000, 12800, -16000, 4, 1));
    CHECK(!PortRadarRoadCacheAdd(&cache, 8000, -11000, 8400, -11000, 2, 1));
    CHECK(!PortRadarRoadCacheAdd(&cache, 12000, -12000, 12100, -12000, 2, 1));
    // A long segment crossing the window counts although both ends lie outside.
    CHECK(PortRadarRoadCacheAdd(&cache, 1000, -16000, 15000, -16000, 2, 3));
    CHECK(cache.count == 3 && cache.dropped == 0);
    CHECK(cache.links[0].x1 == 8400 && cache.links[0].tier == PORT_RADAR_ROAD_STREET);
    CHECK(cache.links[1].tier == PORT_RADAR_ROAD_AVENUE && cache.links[1].lanes == 4);
    CHECK(cache.links[2].tier == PORT_RADAR_ROAD_HIGHWAY);

    while (cache.count < PORT_RADAR_ROAD_MAX_LINKS)
        CHECK(PortRadarRoadCacheAdd(&cache, 8000, -16000, 8400, -16000, 2, 1));
    CHECK(!PortRadarRoadCacheAdd(&cache, 8000, -16000, 8400, -16000, 2, 1));
    CHECK(cache.count == PORT_RADAR_ROAD_MAX_LINKS && cache.dropped == 1);
    PortRadarRoadCacheBegin(&cache, 0.0f, 0.0f, 500.0f, regions);
    CHECK(cache.count == 0 && cache.dropped == 0);
}

}  // namespace

int main()
{
    // The overlay ships switched off.
    CHECK(!PORT_RADAR_ROADS_DEFAULT);
    CheckProjectionAndRotation();
    CheckClassificationWidthsAndVisibility();
    CheckQuadAndColors();
    CheckSegmentCache();
    if (failures) {
        fprintf(stderr, "%d radar_roads_3ds check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
