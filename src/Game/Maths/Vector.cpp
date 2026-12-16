#include "Vector.h"
#include "matrix.h"

CVector CrossProduct(const CVector &v1, const CVector &v2)
{
#ifdef PLATFORM_3DS
    const float x1 = v1.x, y1 = v1.y, z1 = v1.z;
    const float x2 = v2.x, y2 = v2.y, z2 = v2.z;
    CVector vec;
    vec.x = y1 * z2 - z1 * y2;
    vec.y = z1 * x2 - x1 * z2;
    vec.z = x1 * y2 - y1 * x2;
    return vec;
#else
    CVector vec;
    vec.x = v1.y * v2.z - v1.z * v2.y;
    vec.y = v1.z * v2.x - v1.x * v2.z;
    vec.z = v1.x * v2.y - v1.y * v2.x;
    return vec;
#endif
}

CVector Multiply3x3(const CMatrix &m, const CVector &v)
{
#ifdef PLATFORM_3DS
    const float vx = v.x, vy = v.y, vz = v.z;
    const float rx = m.xx * vx + m.xy * vy + m.xz * vz;
    const float ry = m.yx * vx + m.yy * vy + m.yz * vz;
    const float rz = m.zx * vx + m.zy * vy + m.zz * vz;
    CVector vec;
    vec.x = rx;
    vec.y = ry;
    vec.z = rz;
    return vec;
#else
    CVector vec;
    vec.x = m.xx * v.x + m.xy * v.y + m.xz * v.z;
    vec.y = m.yx * v.x + m.yy * v.y + m.yz * v.z;
    vec.z = m.zx * v.x + m.zy * v.y + m.zz * v.z;
    return vec;
#endif
}

CVector Multiply3x3(const CVector &v, const CMatrix &m)
{
#ifdef PLATFORM_3DS
    const float vx = v.x, vy = v.y, vz = v.z;
    const float rx = m.xx * vx + m.yx * vy + m.zx * vz;
    const float ry = m.xy * vx + m.yy * vy + m.zy * vz;
    const float rz = m.xz * vx + m.yz * vy + m.zz * vz;
    CVector vec;
    vec.x = rx;
    vec.y = ry;
    vec.z = rz;
    return vec;
#else
    CVector vec;
    vec.x = m.xx * v.x + m.yx * v.y + m.zx * v.z;
    vec.y = m.xy * v.x + m.yy * v.y + m.zy * v.z;
    vec.z = m.xz * v.x + m.yz * v.y + m.zz * v.z;
    return vec;
#endif
}

void CVector::FromMultiply(const CMatrix &m, const CVector &v)
{
#ifdef PLATFORM_3DS
    const float vx = v.x, vy = v.y, vz = v.z;
    const float rx = m.tx + m.xx * vx + m.xy * vy + m.xz * vz;
    const float ry = m.ty + m.yx * vx + m.yy * vy + m.yz * vz;
    const float rz = m.tz + m.zx * vx + m.zy * vy + m.zz * vz;
    x = rx;
    y = ry;
    z = rz;
#else
    x = m.tx + m.xx * v.x + m.xy * v.y + m.xz * v.z;
    y = m.ty + m.yx * v.x + m.yy * v.y + m.yz * v.z;
    z = m.tz + m.zx * v.x + m.zy * v.y + m.zz * v.z;
#endif
}

void CVector::FromMultiply3X3(const CMatrix &m, const CVector &v)
{
#ifdef PLATFORM_3DS
    const float vx = v.x, vy = v.y, vz = v.z;
    const float rx = m.xx * vx + m.xy * vy + m.xz * vz;
    const float ry = m.yx * vx + m.yy * vy + m.yz * vz;
    const float rz = m.zx * vx + m.zy * vy + m.zz * vz;
    x = rx;
    y = ry;
    z = rz;
#else
    x = m.xx * v.x + m.xy * v.y + m.xz * v.z;
    y = m.yx * v.x + m.yy * v.y + m.yz * v.z;
    z = m.zx * v.x + m.zy * v.y + m.zz * v.z;
#endif
}

CVector operator*(const CMatrix &m, const CVector &v)
{
#ifdef PLATFORM_3DS
    const float vx = v.x, vy = v.y, vz = v.z;
    const float rx = m.xx * vx + m.xy * vy + m.xz * vz + m.tx;
    const float ry = m.yx * vx + m.yy * vy + m.yz * vz + m.ty;
    const float rz = m.zx * vx + m.zy * vy + m.zz * vz + m.tz;
    CVector vec;
    vec.x = rx;
    vec.y = ry;
    vec.z = rz;
    return vec;
#else
    CVector vec;
    vec.x = m.xx * v.x + m.xy * v.y + m.xz * v.z + m.tx;
    vec.y = m.yx * v.x + m.yy * v.y + m.yz * v.z + m.ty;
    vec.z = m.zx * v.x + m.zy * v.y + m.zz * v.z + m.tz;
    return vec;
#endif
}

void CVector::Normalise()
{
    float MagSqr;

    MagSqr = MagnitudeSqr();
    if (MagSqr <= 0.0f)
        x = 1.0f;
    else
        *this *= CMaths::RecipSqrt(MagSqr);
}

float CVector::NormaliseAndMag()
{
    float MagSqr;

    MagSqr = MagnitudeSqr();
    if (MagSqr <= 0.0f)
    {
        x = 1.0f;
        return 1.0f;
    }
#ifdef PLATFORM_3DS
    float mag = CMaths::Sqrt(MagSqr);
    float rsqr = 1.0f / mag;
    x *= rsqr;
    y *= rsqr;
    z *= rsqr;
    return mag;
#else
    float rsqr = CMaths::RecipSqrt(MagSqr);
    *this *= rsqr;
    return 1.0f / rsqr;
#endif
}
