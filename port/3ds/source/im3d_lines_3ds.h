#ifndef GTASA_IM3D_LINES_3DS_H
#define GTASA_IM3D_LINES_3DS_H

#include <math.h>
#include <stddef.h>

#include "rwplcore.h"

// Four vertices and six indices per primitive fit 16-bit indices.
const RwUInt32 PORT_IM3D_MAX_EXPANDED_PRIMS = 10922;
const float PORT_IM3D_SCREEN_HALF_W = 200.0f;
const float PORT_IM3D_SCREEN_HALF_H = 120.0f;
const float PORT_IM3D_LINE_HALF_PX = 0.75f;

// Camera view basis for view-space line and point expansion
struct PortIm3DViewBasis {
    // World-to-view rotation rows, x flipped as D3D9
    float rotation[3][3];
    float viewWindowX;
    float viewWindowY;
    float nearPlane;
};

// One Im3D vertex in camera-relative world coordinates
struct PortIm3DEndpoint {
    float pos[3];
    float u;
    float v;
    RwRGBA color;
};

inline bool PortIm3DIsExpandedPrimitive(RwPrimitiveType type)
{
    return type == rwPRIMTYPELINELIST || type == rwPRIMTYPEPOLYLINE || type == rwPRIMTYPEPOINTLIST;
}

inline RwUInt32 PortIm3DExpandedPrimitiveCount(RwPrimitiveType type, RwUInt32 numIndices)
{
    switch (type) {
    case rwPRIMTYPELINELIST:
        return numIndices / 2;
    case rwPRIMTYPEPOLYLINE:
        return numIndices > 1 ? numIndices - 1 : 0;
    case rwPRIMTYPEPOINTLIST:
        return numIndices;
    default:
        return 0;
    }
}

inline RwUInt32 PortIm3DCappedPrimitiveCount(RwPrimitiveType type, RwUInt32 numIndices)
{
    RwUInt32 prims = PortIm3DExpandedPrimitiveCount(type, numIndices);
    return prims > PORT_IM3D_MAX_EXPANDED_PRIMS ? PORT_IM3D_MAX_EXPANDED_PRIMS : prims;
}

inline RwUInt32 PortIm3DExpandedTriangleCount(RwPrimitiveType type, RwUInt32 numIndices)
{
    return PortIm3DCappedPrimitiveCount(type, numIndices) * 2;
}

inline bool PortIm3DPrimitiveIndices(RwPrimitiveType type, const RwImVertexIndex *indices, RwUInt32 primIndex,
                                     RwUInt32 *s0, RwUInt32 *s1)
{
    if (type == rwPRIMTYPELINELIST) {
        RwUInt32 i0 = primIndex * 2;
        RwUInt32 i1 = i0 + 1;
        *s0 = indices ? (RwUInt32)indices[i0] : i0;
        *s1 = indices ? (RwUInt32)indices[i1] : i1;
        return true;
    }
    if (type == rwPRIMTYPEPOLYLINE) {
        RwUInt32 i0 = primIndex;
        RwUInt32 i1 = primIndex + 1;
        *s0 = indices ? (RwUInt32)indices[i0] : i0;
        *s1 = indices ? (RwUInt32)indices[i1] : i1;
        return true;
    }
    if (type == rwPRIMTYPEPOINTLIST) {
        RwUInt32 idx = indices ? (RwUInt32)indices[primIndex] : primIndex;
        *s0 = idx;
        *s1 = idx;
        return true;
    }
    return false;
}

inline void PortIm3DTransformToView(const float rel[3], const PortIm3DViewBasis &view, float out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = view.rotation[i][0] * rel[0] + view.rotation[i][1] * rel[1] + view.rotation[i][2] * rel[2];
}

inline RwUInt8 PortIm3DLerpByte(RwUInt8 a, RwUInt8 b, float t)
{
    float value = (float)a + ((float)b - (float)a) * t;
    if (value < 0.0f)
        return 0;
    if (value > 255.0f)
        return 255;
    return (RwUInt8)(value + 0.5f);
}

inline PortIm3DEndpoint PortIm3DLerpEndpoint(const PortIm3DEndpoint &a, const PortIm3DEndpoint &b, float t)
{
    PortIm3DEndpoint out;
    for (int k = 0; k < 3; k++)
        out.pos[k] = a.pos[k] + (b.pos[k] - a.pos[k]) * t;
    out.u = a.u + (b.u - a.u) * t;
    out.v = a.v + (b.v - a.v) * t;
    out.color.red = PortIm3DLerpByte(a.color.red, b.color.red, t);
    out.color.green = PortIm3DLerpByte(a.color.green, b.color.green, t);
    out.color.blue = PortIm3DLerpByte(a.color.blue, b.color.blue, t);
    out.color.alpha = PortIm3DLerpByte(a.color.alpha, b.color.alpha, t);
    return out;
}

// Expand one camera-relative point into a 1.5 px billboard quad
inline bool PortIm3DExpandPoint(const PortIm3DEndpoint &pt, const PortIm3DViewBasis &view, PortIm3DEndpoint out[4])
{
    float zMin = view.nearPlane > 1e-4f ? view.nearPlane : 1e-4f;
    float v[3];
    PortIm3DTransformToView(pt.pos, view, v);
    if (v[2] <= zMin)
        return false;
    float vwX = view.viewWindowX > 1e-6f ? view.viewWindowX : 1.0f;
    float vwY = view.viewWindowY > 1e-6f ? view.viewWindowY : 0.6f;
    float hx = v[2] * (PORT_IM3D_LINE_HALF_PX / PORT_IM3D_SCREEN_HALF_W) * vwX;
    float hy = v[2] * (PORT_IM3D_LINE_HALF_PX / PORT_IM3D_SCREEN_HALF_H) * vwY;
    for (int i = 0; i < 4; i++)
        out[i] = pt;
    for (int k = 0; k < 3; k++) {
        float rx = hx * view.rotation[0][k];
        float ry = hy * view.rotation[1][k];
        out[0].pos[k] = pt.pos[k] - rx - ry;
        out[1].pos[k] = pt.pos[k] + rx - ry;
        out[2].pos[k] = pt.pos[k] + rx + ry;
        out[3].pos[k] = pt.pos[k] - rx + ry;
    }
    return true;
}

// Clip segment to near plane and expand into view-space thin quad
inline bool PortIm3DExpandSegment(const PortIm3DEndpoint &inA, const PortIm3DEndpoint &inB,
                                  const PortIm3DViewBasis &view, PortIm3DEndpoint out[4])
{
    float zMin = view.nearPlane > 1e-4f ? view.nearPlane : 1e-4f;
    float va[3], vb[3];
    PortIm3DTransformToView(inA.pos, view, va);
    PortIm3DTransformToView(inB.pos, view, vb);
    if (va[2] <= zMin && vb[2] <= zMin)
        return false;
    PortIm3DEndpoint a = inA;
    PortIm3DEndpoint b = inB;
    if (va[2] <= zMin) {
        float t = (zMin - va[2]) / (vb[2] - va[2]);
        a = PortIm3DLerpEndpoint(inA, inB, t);
        va[0] = va[0] + (vb[0] - va[0]) * t;
        va[1] = va[1] + (vb[1] - va[1]) * t;
        va[2] = zMin;
    } else if (vb[2] <= zMin) {
        float t = (zMin - vb[2]) / (va[2] - vb[2]);
        b = PortIm3DLerpEndpoint(inB, inA, t);
        vb[0] = vb[0] + (va[0] - vb[0]) * t;
        vb[1] = vb[1] + (va[1] - vb[1]) * t;
        vb[2] = zMin;
    }
    float d3x = b.pos[0] - a.pos[0];
    float d3y = b.pos[1] - a.pos[1];
    float d3z = b.pos[2] - a.pos[2];
    if (d3x * d3x + d3y * d3y + d3z * d3z < 1e-10f)
        return false;

    float vwX = view.viewWindowX > 1e-6f ? view.viewWindowX : 1.0f;
    float vwY = view.viewWindowY > 1e-6f ? view.viewWindowY : 0.6f;
    float ax = (va[0] / (va[2] * vwX)) * PORT_IM3D_SCREEN_HALF_W;
    float ay = (va[1] / (va[2] * vwY)) * PORT_IM3D_SCREEN_HALF_H;
    float bx = (vb[0] / (vb[2] * vwX)) * PORT_IM3D_SCREEN_HALF_W;
    float by = (vb[1] / (vb[2] * vwY)) * PORT_IM3D_SCREEN_HALF_H;
    float dx = bx - ax;
    float dy = by - ay;
    float lenSq = dx * dx + dy * dy;
    if (lenSq < 1e-8f)
        return PortIm3DExpandPoint(va[2] <= vb[2] ? a : b, view, out);

    float invLen = 1.0f / sqrtf(lenSq);
    float nx = -dy * invLen;
    float ny = dx * invLen;
    float scaleX = (PORT_IM3D_LINE_HALF_PX / PORT_IM3D_SCREEN_HALF_W) * vwX;
    float scaleY = (PORT_IM3D_LINE_HALF_PX / PORT_IM3D_SCREEN_HALF_H) * vwY;
    float oxA = nx * va[2] * scaleX;
    float oyA = ny * va[2] * scaleY;
    float oxB = nx * vb[2] * scaleX;
    float oyB = ny * vb[2] * scaleY;

    out[0] = a;
    out[1] = a;
    out[2] = b;
    out[3] = b;
    for (int k = 0; k < 3; k++) {
        float wOffA = oxA * view.rotation[0][k] + oyA * view.rotation[1][k];
        float wOffB = oxB * view.rotation[0][k] + oyB * view.rotation[1][k];
        out[0].pos[k] = a.pos[k] - wOffA;
        out[1].pos[k] = a.pos[k] + wOffA;
        out[2].pos[k] = b.pos[k] + wOffB;
        out[3].pos[k] = b.pos[k] - wOffB;
    }
    return true;
}

#endif
