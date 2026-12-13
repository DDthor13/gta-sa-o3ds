#include "ColTriangle.h"
#include "../Maths/Maths.h"

#ifdef PLATFORM_3DS
// Verify m_nPortFits fits inside existing alignment padding without growing CColTrianglePlane.
typedef char PortTrianglePlaneSize[sizeof(CColTrianglePlane) == 10 ? 1 : -1];

// Verify triangle plane tolerances assumed by the far-triangle bounding pre-test:
// - Stored normal lies within 5e-4 of perpendicular to both triangle edges.
// - Normal length stays near unity with plane offset error under 0.0085 metres.
// - Cross-product area reaches span squared over 100 to reject needle triangles.
// - Match the reach tolerances used in CCollision::TestSphereTriangle.
static bool PlaneFitsTriangle(const CVector &vec1, const CVector &vec2, const CVector &vec3, const CVector &normal,
                              float fOffset)
{
    float fSpan = CMaths::Max(vec1.x, CMaths::Max(vec2.x, vec3.x)) - CMaths::Min(vec1.x, CMaths::Min(vec2.x, vec3.x));
    fSpan += CMaths::Max(vec1.y, CMaths::Max(vec2.y, vec3.y)) - CMaths::Min(vec1.y, CMaths::Min(vec2.y, vec3.y));
    fSpan += CMaths::Max(vec1.z, CMaths::Max(vec2.z, vec3.z)) - CMaths::Min(vec1.z, CMaths::Min(vec2.z, vec3.z));
    CVector edge2 = vec2 - vec1;
    CVector edge3 = vec3 - vec1;
    float fSpanSqr = fSpan * fSpan;
    float fAcross2 = DotProduct(edge2, normal);
    float fAcross3 = DotProduct(edge3, normal);
    float fOffsetError = DotProduct(vec1, normal) - fOffset;
    return CrossProduct(edge2, edge3).MagnitudeSqr() >= 1.0e-4f * fSpanSqr * fSpanSqr &&
           normal.MagnitudeSqr() >= 0.999f && fAcross2 * fAcross2 <= 2.5e-7f * edge2.MagnitudeSqr() &&
           fAcross3 * fAcross3 <= 2.5e-7f * edge3.MagnitudeSqr() && CMaths::Abs(fOffsetError) <= 0.0085f;
}
#endif

void CColTrianglePlane::Set(const CollisionVector *aVectors, CColTriangle &tri)
{
    CVector normal;
    float normalOffset;

    CVector vec1, vec2, vec3;
    DecompressTranslationVector(vec1, aVectors[tri.m_nIndex1]);
    DecompressTranslationVector(vec2, aVectors[tri.m_nIndex2]);
    DecompressTranslationVector(vec3, aVectors[tri.m_nIndex3]);

    normal = CrossProduct(vec3 - vec1, vec2 - vec1);
    normal.Normalise();

    // compressed, and the plane's offset worked out from the compressed normal, not from normal itself
    m_compressedNormal.x = CompressNormalFloat(normal.x);
    m_compressedNormal.y = CompressNormalFloat(normal.y);
    m_compressedNormal.z = CompressNormalFloat(normal.z);
    GetNormal(normal);
    normalOffset = DotProduct(vec1, normal);
    m_compressedNormalOffset = CompressTranslationFloat(normalOffset);
#ifdef PLATFORM_3DS
    m_nPortFits = PlaneFitsTriangle(vec1, vec2, vec3, normal, GetNormalOffset());
#endif

    if (ABS(normal.x) > ABS(normal.y) && ABS(normal.x) > ABS(normal.z))
    {
        if (normal.x > 0.0f)
            m_nPrincipalAxis = COLTRIANGLE_AXIS_POSX;
        else
            m_nPrincipalAxis = COLTRIANGLE_AXIS_NEGX;
    }
    else if (ABS(normal.y) > ABS(normal.z))
    {
        if (normal.y > 0.0f)
            m_nPrincipalAxis = COLTRIANGLE_AXIS_POSY;
        else
            m_nPrincipalAxis = COLTRIANGLE_AXIS_NEGY;
    }
    else
    {
        if (normal.z > 0.0f)
            m_nPrincipalAxis = COLTRIANGLE_AXIS_POSZ;
        else
            m_nPrincipalAxis = COLTRIANGLE_AXIS_NEGZ;
    }
}
