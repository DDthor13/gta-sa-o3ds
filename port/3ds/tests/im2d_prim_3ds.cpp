#include <math.h>
#include <stdio.h>
#include <string.h>

#include "im2d_prim_3ds.h"

namespace {

int failures;

void Check(bool ok, const char *what, int line)
{
    if (!ok) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Near(float a, float b, float eps = 1e-4f)
{
    return fabsf(a - b) <= eps;
}

RwIm2DVertex MakeVertex(float x, float y, float z, RwUInt32 color, float u, float v)
{
    RwIm2DVertex vert;
    memset(&vert, 0, sizeof(vert));
    vert.x = x;
    vert.y = y;
    vert.z = z;
    vert.rhw = 1.0f;
    vert.emissiveColor = color;
    vert.u = u;
    vert.v = v;
    return vert;
}

// Point-in-triangle check for rasterised pixel centres
bool PointInTriangle(float px, float py, const RwIm2DVertex &a, const RwIm2DVertex &b, const RwIm2DVertex &c)
{
    float d1 = (px - b.x) * (a.y - b.y) - (a.x - b.x) * (py - b.y);
    float d2 = (px - c.x) * (b.y - c.y) - (b.x - c.x) * (py - c.y);
    float d3 = (px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y);
    bool hasNeg = (d1 < -1e-5f) || (d2 < -1e-5f) || (d3 < -1e-5f);
    bool hasPos = (d1 > 1e-5f) || (d2 > 1e-5f) || (d3 > 1e-5f);
    return !(hasNeg && hasPos);
}

bool PointInQuad(float px, float py, const RwIm2DVertex quad[6])
{
    return PointInTriangle(px, py, quad[0], quad[1], quad[2]) || PointInTriangle(px, py, quad[3], quad[4], quad[5]);
}

void CheckClassificationAndCounts()
{
    CHECK(PortIm2DSupportedPrimitive(rwPRIMTYPETRILIST));
    CHECK(PortIm2DSupportedPrimitive(rwPRIMTYPETRISTRIP));
    CHECK(PortIm2DSupportedPrimitive(rwPRIMTYPETRIFAN));
    CHECK(PortIm2DSupportedPrimitive(rwPRIMTYPELINELIST));
    CHECK(PortIm2DSupportedPrimitive(rwPRIMTYPEPOLYLINE));
    CHECK(PortIm2DSupportedPrimitive(rwPRIMTYPEPOINTLIST));
    CHECK(!PortIm2DSupportedPrimitive(rwPRIMTYPENAPRIMTYPE));

    CHECK(!PortIm2DIsExpandedPrimitive(rwPRIMTYPETRILIST));
    CHECK(!PortIm2DIsExpandedPrimitive(rwPRIMTYPETRISTRIP));
    CHECK(!PortIm2DIsExpandedPrimitive(rwPRIMTYPETRIFAN));
    CHECK(PortIm2DIsExpandedPrimitive(rwPRIMTYPELINELIST));
    CHECK(PortIm2DIsExpandedPrimitive(rwPRIMTYPEPOLYLINE));
    CHECK(PortIm2DIsExpandedPrimitive(rwPRIMTYPEPOINTLIST));

    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPELINELIST, 0) == 0);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPELINELIST, 1) == 0);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPELINELIST, 2) == 1);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPELINELIST, 5) == 2);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPEPOLYLINE, 1) == 0);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPEPOLYLINE, 5) == 4);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPEPOINTLIST, 0) == 0);
    CHECK(PortIm2DPrimitiveCount(rwPRIMTYPEPOINTLIST, 7) == 7);

    CHECK(PortIm2DTriangleCount(rwPRIMTYPETRILIST, 6) == 2);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPETRISTRIP, 4) == 2);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPETRIFAN, 5) == 3);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPELINELIST, 4) == 4);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPELINELIST, 1) == 0);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPEPOLYLINE, 5) == 8);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPEPOLYLINE, 1) == 0);
    CHECK(PortIm2DTriangleCount(rwPRIMTYPEPOINTLIST, 3) == 6);
}

void CheckHorizontalAndVerticalLines()
{
    RwIm2DVertex a = MakeVertex(10.0f, 20.0f, 0.25f, 0xffff0000u, 0.1f, 0.2f);
    RwIm2DVertex b = MakeVertex(50.0f, 20.0f, 0.75f, 0xff00ff00u, 0.9f, 0.8f);
    RwIm2DVertex quad[6];
    PortIm2DExpandLine(a, b, 1.0f, 1.0f, quad);

    // Exact [10, 51] x [20, 21] horizontal strip
    float minX = quad[0].x, maxX = quad[0].x, minY = quad[0].y, maxY = quad[0].y;
    for (int i = 1; i < 6; i++) {
        if (quad[i].x < minX) minX = quad[i].x;
        if (quad[i].x > maxX) maxX = quad[i].x;
        if (quad[i].y < minY) minY = quad[i].y;
        if (quad[i].y > maxY) maxY = quad[i].y;
    }
    CHECK(Near(minX, 10.0f) && Near(maxX, 51.0f) && Near(minY, 20.0f) && Near(maxY, 21.0f));
    CHECK(PointInQuad(10.5f, 20.5f, quad));
    CHECK(PointInQuad(30.5f, 20.5f, quad));
    CHECK(PointInQuad(50.5f, 20.5f, quad));
    CHECK(!PointInQuad(10.5f, 19.5f, quad));
    CHECK(!PointInQuad(10.5f, 21.5f, quad));
    CHECK(quad[0].emissiveColor == a.emissiveColor && quad[1].emissiveColor == a.emissiveColor);
    CHECK(quad[2].emissiveColor == b.emissiveColor && quad[5].emissiveColor == b.emissiveColor);
    CHECK(Near(quad[0].z, 0.25f) && Near(quad[2].z, 0.75f));
    CHECK(Near(quad[0].u, 0.1f) && Near(quad[2].v, 0.8f));

    // Vertical strip [0, 1] x [0, 128]
    RwIm2DVertex v0 = MakeVertex(0.0f, 0.0f, 0.0f, 0xffffffffu, 0.0f, 0.0f);
    RwIm2DVertex v1 = MakeVertex(0.0f, 127.0f, 0.0f, 0xffffffffu, 0.0f, 0.0f);
    PortIm2DExpandLine(v0, v1, 1.0f, 1.0f, quad);
    CHECK(PointInQuad(0.5f, 0.5f, quad));
    CHECK(PointInQuad(0.5f, 127.5f, quad));
    CHECK(!PointInQuad(1.5f, 64.5f, quad));
}

void CheckDiagonalAndDegenerateLines()
{
    RwIm2DVertex a = MakeVertex(10.0f, 10.0f, 0.0f, 0xffff0000u, 0.0f, 0.0f);
    RwIm2DVertex b = MakeVertex(20.0f, 20.0f, 0.0f, 0xff0000ffu, 0.0f, 0.0f);
    RwIm2DVertex quad[6];
    PortIm2DExpandLine(a, b, 1.0f, 1.0f, quad);
    for (int k = 10; k <= 20; k++)
        CHECK(PointInQuad((float)k + 0.5f, (float)k + 0.5f, quad));
    CHECK(!PointInQuad(10.5f, 12.5f, quad));

    // Degenerate zero-length line falls back to a 1x1 pixel quad
    PortIm2DExpandLine(a, a, 1.0f, 1.0f, quad);
    CHECK(PointInQuad(10.5f, 10.5f, quad));
    CHECK(!PointInQuad(11.5f, 10.5f, quad));
    CHECK(!PointInQuad(10.5f, 11.5f, quad));

    // Scaled projection pixel width preserves screen pixel size
    RwIm2DVertex p = MakeVertex(100.0f, 50.0f, 0.0f, 0xffffffffu, 0.0f, 0.0f);
    PortIm2DExpandPoint(p, 1.6f, 1.0f, quad);
    CHECK(Near(quad[0].x, 100.0f) && Near(quad[1].x, 101.6f));
    CHECK(Near(quad[0].y, 50.0f) && Near(quad[5].y, 51.0f));
}

void CheckIndexedAndPlainExpansion()
{
    // Closed 4-corner polyline (RealTimeShadow.cpp pattern)
    RwIm2DVertex box[4];
    box[0] = MakeVertex(0.0f, 0.0f, 0.0f, 0xff111111u, 0.0f, 0.0f);
    box[1] = MakeVertex(127.0f, 0.0f, 0.0f, 0xff222222u, 0.0f, 0.0f);
    box[2] = MakeVertex(127.0f, 127.0f, 0.0f, 0xff333333u, 0.0f, 0.0f);
    box[3] = MakeVertex(0.0f, 127.0f, 0.0f, 0xff444444u, 0.0f, 0.0f);
    RwImVertexIndex boxIdx[5] = {0, 1, 2, 3, 0};

    RwIm2DVertex quad[6];
    CHECK(PortIm2DExpandPrimitive(rwPRIMTYPEPOLYLINE, box, boxIdx, 3, 1.0f, 1.0f, quad));
    CHECK(quad[0].emissiveColor == box[3].emissiveColor && quad[2].emissiveColor == box[0].emissiveColor);
    CHECK(PointInQuad(0.5f, 127.5f, quad) && PointInQuad(0.5f, 0.5f, quad));

    // Plain line list second segment
    CHECK(PortIm2DExpandPrimitive(rwPRIMTYPELINELIST, box, NULL, 1, 1.0f, 1.0f, quad));
    CHECK(quad[0].emissiveColor == box[2].emissiveColor && quad[2].emissiveColor == box[3].emissiveColor);
    CHECK(PointInQuad(64.5f, 127.5f, quad));

    // Indexed point list
    RwImVertexIndex ptIdx[2] = {2, 1};
    CHECK(PortIm2DExpandPrimitive(rwPRIMTYPEPOINTLIST, box, ptIdx, 0, 1.0f, 1.0f, quad));
    CHECK(quad[0].emissiveColor == box[2].emissiveColor);
    CHECK(PointInQuad(127.5f, 127.5f, quad) && !PointInQuad(126.5f, 127.5f, quad));
}

}  // namespace

int main()
{
    CheckClassificationAndCounts();
    CheckHorizontalAndVerticalLines();
    CheckDiagonalAndDegenerateLines();
    CheckIndexedAndPlainExpansion();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
