#include <math.h>
#include <stdio.h>
#include <string.h>

#include "im3d_lines_3ds.h"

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

bool Near(float a, float b, float eps = 1e-3f)
{
    return fabsf(a - b) <= eps;
}

bool Finite(float v)
{
    return v == v && fabsf(v) < 1e20f;
}

PortIm3DViewBasis IdentityView(float vwX, float vwY, float nearPlane)
{
    PortIm3DViewBasis view;
    memset(&view, 0, sizeof(view));
    view.rotation[0][0] = 1.0f;
    view.rotation[1][1] = 1.0f;
    view.rotation[2][2] = 1.0f;
    view.viewWindowX = vwX;
    view.viewWindowY = vwY;
    view.nearPlane = nearPlane;
    return view;
}

PortIm3DEndpoint MakeEndpoint(float x, float y, float z, RwUInt8 r, RwUInt8 g, RwUInt8 b, RwUInt8 a, float u = 0.0f,
                              float v = 0.0f)
{
    PortIm3DEndpoint ep;
    ep.pos[0] = x;
    ep.pos[1] = y;
    ep.pos[2] = z;
    ep.u = u;
    ep.v = v;
    ep.color.red = r;
    ep.color.green = g;
    ep.color.blue = b;
    ep.color.alpha = a;
    return ep;
}

void ProjectPixel(const PortIm3DEndpoint &ep, const PortIm3DViewBasis &view, float *sx, float *sy, float *vz)
{
    float v[3];
    PortIm3DTransformToView(ep.pos, view, v);
    *sx = (v[0] / (v[2] * view.viewWindowX)) * PORT_IM3D_SCREEN_HALF_W;
    *sy = (v[1] / (v[2] * view.viewWindowY)) * PORT_IM3D_SCREEN_HALF_H;
    *vz = v[2];
}

void CheckCountsAndCap()
{
    CHECK(PortIm3DIsExpandedPrimitive(rwPRIMTYPELINELIST));
    CHECK(PortIm3DIsExpandedPrimitive(rwPRIMTYPEPOLYLINE));
    CHECK(PortIm3DIsExpandedPrimitive(rwPRIMTYPEPOINTLIST));
    CHECK(!PortIm3DIsExpandedPrimitive(rwPRIMTYPETRILIST));
    CHECK(!PortIm3DIsExpandedPrimitive(rwPRIMTYPETRISTRIP));
    CHECK(!PortIm3DIsExpandedPrimitive(rwPRIMTYPETRIFAN));

    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPELINELIST, 0) == 0);
    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPELINELIST, 1) == 0);
    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPELINELIST, 7) == 3);
    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPEPOLYLINE, 1) == 0);
    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPEPOLYLINE, 5) == 4);
    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPEPOINTLIST, 9) == 9);

    RwUInt32 capped = PortIm3DCappedPrimitiveCount(rwPRIMTYPEPOINTLIST, 50000);
    CHECK(capped == PORT_IM3D_MAX_EXPANDED_PRIMS);
    CHECK(capped * 4 <= 65536);
    CHECK(capped * 6 <= 65536);
    CHECK(PortIm3DExpandedTriangleCount(rwPRIMTYPELINELIST, 10) == 10);
    CHECK(PortIm3DExpandedTriangleCount(rwPRIMTYPEPOLYLINE, 5) == 8);
    CHECK(PortIm3DExpandedTriangleCount(rwPRIMTYPEPOINTLIST, 50000) == PORT_IM3D_MAX_EXPANDED_PRIMS * 2);
}

void CheckLineQuadExpansion()
{
    PortIm3DViewBasis view = IdentityView(1.0f, 0.6f, 0.5f);
    // Horizontal line at z = 10
    PortIm3DEndpoint a = MakeEndpoint(-2.0f, 0.0f, 10.0f, 210, 210, 230, 200, 0.1f, 0.2f);
    PortIm3DEndpoint b = MakeEndpoint(2.0f, 0.0f, 10.0f, 210, 210, 230, 100, 0.9f, 0.8f);
    PortIm3DEndpoint quad[4];
    CHECK(PortIm3DExpandSegment(a, b, view, quad));
    float sx[4], sy[4], vz[4];
    for (int i = 0; i < 4; i++) {
        ProjectPixel(quad[i], view, &sx[i], &sy[i], &vz[i]);
        CHECK(Finite(quad[i].pos[0]) && Finite(quad[i].pos[1]) && Finite(quad[i].pos[2]));
        CHECK(Near(vz[i], 10.0f));
    }
    CHECK(Near(fabsf(sy[1] - sy[0]), 1.5f));
    CHECK(Near(fabsf(sy[2] - sy[3]), 1.5f));
    CHECK(Near(sx[0], sx[1]));
    CHECK(Near(sx[2], sx[3]));
    CHECK(quad[0].color.alpha == 200 && quad[1].color.alpha == 200);
    CHECK(quad[2].color.alpha == 100 && quad[3].color.alpha == 100);
    CHECK(Near(quad[0].u, 0.1f) && Near(quad[2].u, 0.9f));

    // Perspective line spanning z = 2 to z = 20 keeps 1.5 px width at both ends
    PortIm3DEndpoint nearEnd = MakeEndpoint(-0.5f, -0.2f, 2.0f, 255, 255, 255, 255);
    PortIm3DEndpoint farEnd = MakeEndpoint(3.0f, 2.0f, 20.0f, 128, 128, 128, 128);
    CHECK(PortIm3DExpandSegment(nearEnd, farEnd, view, quad));
    for (int i = 0; i < 4; i++)
        ProjectPixel(quad[i], view, &sx[i], &sy[i], &vz[i]);
    float widthA = sqrtf((sx[1] - sx[0]) * (sx[1] - sx[0]) + (sy[1] - sy[0]) * (sy[1] - sy[0]));
    float widthB = sqrtf((sx[2] - sx[3]) * (sx[2] - sx[3]) + (sy[2] - sy[3]) * (sy[2] - sy[3]));
    CHECK(Near(widthA, 1.5f));
    CHECK(Near(widthB, 1.5f));

    // Rotated camera basis (90 deg around Z)
    PortIm3DViewBasis rot = IdentityView(1.0f, 0.6f, 0.5f);
    rot.rotation[0][0] = 0.0f;
    rot.rotation[0][1] = -1.0f;
    rot.rotation[1][0] = 1.0f;
    rot.rotation[1][1] = 0.0f;
    CHECK(PortIm3DExpandSegment(a, b, rot, quad));
    for (int i = 0; i < 4; i++)
        ProjectPixel(quad[i], rot, &sx[i], &sy[i], &vz[i]);
    float rotWidthA = sqrtf((sx[1] - sx[0]) * (sx[1] - sx[0]) + (sy[1] - sy[0]) * (sy[1] - sy[0]));
    float rotWidthB = sqrtf((sx[2] - sx[3]) * (sx[2] - sx[3]) + (sy[2] - sy[3]) * (sy[2] - sy[3]));
    CHECK(Near(rotWidthA, 1.5f));
    CHECK(Near(rotWidthB, 1.5f));
}

void CheckNearPlaneClipping()
{
    PortIm3DViewBasis view = IdentityView(1.0f, 0.6f, 1.0f);
    PortIm3DEndpoint quad[4];

    // Both behind near plane: dropped
    PortIm3DEndpoint b0 = MakeEndpoint(-1.0f, 0.0f, -2.0f, 255, 0, 0, 255);
    PortIm3DEndpoint b1 = MakeEndpoint(1.0f, 0.0f, 0.5f, 0, 255, 0, 255);
    CHECK(!PortIm3DExpandSegment(b0, b1, view, quad));

    // First behind near plane: clipped to z = 1.0, midpoint t = 0.5
    PortIm3DEndpoint behind = MakeEndpoint(0.0f, 0.0f, -1.0f, 0, 0, 0, 0, 0.0f, 0.0f);
    PortIm3DEndpoint front = MakeEndpoint(2.0f, 0.0f, 3.0f, 200, 100, 50, 250, 1.0f, 1.0f);
    CHECK(PortIm3DExpandSegment(behind, front, view, quad));
    float sx[4], sy[4], vz[4];
    for (int i = 0; i < 4; i++)
        ProjectPixel(quad[i], view, &sx[i], &sy[i], &vz[i]);
    CHECK(Near(vz[0], 1.0f) && Near(vz[1], 1.0f));
    CHECK(Near(vz[2], 3.0f) && Near(vz[3], 3.0f));
    CHECK(quad[0].color.red == 100 && quad[0].color.green == 50 && quad[0].color.blue == 25);
    CHECK(Near(quad[0].u, 0.5f));
    // Non-inverted quad: side vectors at both ends point same screen direction
    float nxA = sx[1] - sx[0], nyA = sy[1] - sy[0];
    float nxB = sx[2] - sx[3], nyB = sy[2] - sy[3];
    CHECK(nxA * nxB + nyA * nyB > 0.0f);

    // Second behind near plane: symmetric clip
    CHECK(PortIm3DExpandSegment(front, behind, view, quad));
    for (int i = 0; i < 4; i++)
        ProjectPixel(quad[i], view, &sx[i], &sy[i], &vz[i]);
    CHECK(Near(vz[0], 3.0f) && Near(vz[2], 1.0f));
    CHECK(quad[2].color.red == 100 && quad[3].color.red == 100);
}

void CheckPolylineChaining()
{
    PortIm3DViewBasis view = IdentityView(1.0f, 0.6f, 0.5f);
    PortIm3DEndpoint pts[3] = {
        MakeEndpoint(-2.0f, 0.0f, 10.0f, 255, 0, 0, 255),
        MakeEndpoint(0.0f, 1.0f, 10.0f, 0, 255, 0, 255),
        MakeEndpoint(2.0f, 0.0f, 10.0f, 0, 0, 255, 255),
    };
    RwImVertexIndex idx[3] = {0, 1, 2};
    CHECK(PortIm3DExpandedPrimitiveCount(rwPRIMTYPEPOLYLINE, 3) == 2);
    RwUInt32 s0 = 0, s1 = 0, t0 = 0, t1 = 0;
    CHECK(PortIm3DPrimitiveIndices(rwPRIMTYPEPOLYLINE, idx, 0, &s0, &s1));
    CHECK(PortIm3DPrimitiveIndices(rwPRIMTYPEPOLYLINE, idx, 1, &t0, &t1));
    CHECK(s0 == 0 && s1 == 1 && t0 == 1 && t1 == 2);

    PortIm3DEndpoint q0[4], q1[4];
    CHECK(PortIm3DExpandSegment(pts[s0], pts[s1], view, q0));
    CHECK(PortIm3DExpandSegment(pts[t0], pts[t1], view, q1));
    // Midpoint of end of segment 0 matches midpoint of start of segment 1
    for (int k = 0; k < 3; k++) {
        float mid0 = 0.5f * (q0[2].pos[k] + q0[3].pos[k]);
        float mid1 = 0.5f * (q1[0].pos[k] + q1[1].pos[k]);
        CHECK(Near(mid0, pts[1].pos[k]));
        CHECK(Near(mid1, pts[1].pos[k]));
    }
    CHECK(q0[2].color.green == 255 && q1[0].color.green == 255);
}

void CheckDegenerateSegments()
{
    PortIm3DViewBasis view = IdentityView(1.0f, 0.6f, 0.5f);
    PortIm3DEndpoint quad[4];

    // Identical 3D endpoints: cleanly dropped
    PortIm3DEndpoint same = MakeEndpoint(1.0f, 2.0f, 10.0f, 255, 255, 255, 255);
    CHECK(!PortIm3DExpandSegment(same, same, view, quad));

    // End-on segment straight along camera ray: finite 1.5 px billboard at nearer end
    PortIm3DEndpoint rayNear = MakeEndpoint(0.0f, 0.0f, 4.0f, 255, 128, 64, 255);
    PortIm3DEndpoint rayFar = MakeEndpoint(0.0f, 0.0f, 12.0f, 64, 128, 255, 255);
    CHECK(PortIm3DExpandSegment(rayNear, rayFar, view, quad));
    float sx[4], sy[4], vz[4];
    for (int i = 0; i < 4; i++) {
        CHECK(Finite(quad[i].pos[0]) && Finite(quad[i].pos[1]) && Finite(quad[i].pos[2]));
        ProjectPixel(quad[i], view, &sx[i], &sy[i], &vz[i]);
        CHECK(Near(vz[i], 4.0f));
    }
    CHECK(Near(fabsf(sx[1] - sx[0]), 1.5f));
    CHECK(Near(fabsf(sy[2] - sy[1]), 1.5f));
}

void CheckPointBillboards()
{
    PortIm3DViewBasis view = IdentityView(1.0f, 0.6f, 0.5f);
    PortIm3DEndpoint quad[4];

    PortIm3DEndpoint behind = MakeEndpoint(0.0f, 0.0f, 0.25f, 255, 255, 255, 255);
    CHECK(!PortIm3DExpandPoint(behind, view, quad));

    PortIm3DEndpoint pt = MakeEndpoint(1.5f, -0.5f, 8.0f, 12, 34, 56, 78, 0.25f, 0.75f);
    CHECK(PortIm3DExpandPoint(pt, view, quad));
    float sx[4], sy[4], vz[4];
    for (int i = 0; i < 4; i++) {
        ProjectPixel(quad[i], view, &sx[i], &sy[i], &vz[i]);
        CHECK(Near(vz[i], 8.0f));
        CHECK(quad[i].color.red == 12 && quad[i].color.green == 34 && quad[i].color.blue == 56 &&
              quad[i].color.alpha == 78);
        CHECK(Near(quad[i].u, 0.25f) && Near(quad[i].v, 0.75f));
    }
    CHECK(Near(sx[1] - sx[0], 1.5f));
    CHECK(Near(sx[2] - sx[3], 1.5f));
    CHECK(Near(sy[3] - sy[0], 1.5f));
    CHECK(Near(sy[2] - sy[1], 1.5f));
}

}  // namespace

int main()
{
    CheckCountsAndCap();
    CheckLineQuadExpansion();
    CheckNearPlaneClipping();
    CheckPolylineChaining();
    CheckDegenerateSegments();
    CheckPointBillboards();
    if (failures) {
        fprintf(stderr, "im3d_lines_3ds: %d failures\n", failures);
        return 1;
    }
    printf("im3d_lines_3ds: ok\n");
    return 0;
}
