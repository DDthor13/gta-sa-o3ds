// Compare the game's sphere against triangle functions with a copy of the original algorithm
#include "Collision/ColPoint.h"
#include "Collision/ColSphere.h"
#include "Collision/ColTriangle.h"
#include "Maths/Maths.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// The two functions under test, declared as the game's class has them
class CCollision
{
public:
    static bool TestSphereTriangle(const CColSphere &sphere, const CollisionVector *aVectors,
                                   const CColTriangle &triangle, const CColTrianglePlane &plane);
    static bool ProcessSphereTriangle(const CColSphere &sphere, const CollisionVector *aVectors,
                                      const CColTriangle &triangle, const CColTrianglePlane &plane,
                                      CColPoint &colPoint, float &fDistanceSqr);
};

#define PORT_COLL_TALLY(tally)
#include "sphere_triangle_source.inc"

// Which part of the triangle the original measured, and how
enum Region { FACE, EDGE, EDGE_END, CORNER, OFF_PLANE, NUM_REGIONS };
static const char *const regionNames[NUM_REGIONS] = {"face", "edge", "edge end", "corner", "off plane"};
static Region region;

// The original's distance and nearest point, the same in both of its functions
static float OriginalDistance(const CColSphere &sphere, const CVector &normal, float fDistanceToPlane,
                              const CVector &vec1, const CVector &vec2, const CVector &vec3, CVector &vecFinalPoint)
{
    CVector vecAxisA = vec2 - vec1;
    float fMagnitude = vecAxisA.Magnitude();
    vecAxisA /= fMagnitude;

    CVector vecAxisB = CrossProduct(vecAxisA, normal);

    float fCoorVec1A = fMagnitude;
    float fCoorVec1B = 0.0f;

    CVector vec = vec3 - vec1;
    float fCoorVec2A = DotProduct(vecAxisA, vec);
    float fCoorVec2B = DotProduct(vecAxisB, vec);

    vec = sphere.m_vecCentre - vec1;
    float fCoorPointA = DotProduct(vecAxisA, vec);
    float fCoorPointB = DotProduct(vecAxisB, vec);

    int32 nNoOfEdgesWithin = 0;
    bool bWithin1 = false;
    bool bWithin2 = false;

    if ((fCoorVec1A * fCoorPointB - fCoorVec1B * fCoorPointA) >= 0.0f)
    {
        nNoOfEdgesWithin++;
        bWithin1 = true;
    }
    if ((fCoorVec2B * fCoorPointA - fCoorVec2A * fCoorPointB) >= 0.0f)
    {
        nNoOfEdgesWithin++;
        bWithin2 = true;
    }
    if (((fCoorVec2A - fCoorVec1A) * (fCoorPointB - fCoorVec1B) -
         (fCoorVec2B - fCoorVec1B) * (fCoorPointA - fCoorVec1A)) >= 0.0f)
        nNoOfEdgesWithin++;

    if (nNoOfEdgesWithin == 3)
    {
        region = FACE;
        vecFinalPoint = sphere.m_vecCentre - normal * fDistanceToPlane;
        return CMaths::Abs(fDistanceToPlane);
    }
    if (nNoOfEdgesWithin == 1)
    {
        region = CORNER;
        vecFinalPoint = bWithin1 ? vec3 : bWithin2 ? vec2 : vec1;
        return (sphere.m_vecCentre - vecFinalPoint).Magnitude();
    }
    // No triangle with an area leaves a centre outside all three edges
    CHECK(nNoOfEdgesWithin == 2);

    // The one edge the centre is outside of, with its ends in the coordinates above
    const CVector &vecStart = !bWithin1 || !bWithin2 ? vec1 : vec2;
    const CVector &vecEnd = !bWithin1 ? vec2 : vec3;
    float fEdgeA = !bWithin1 ? fCoorVec1A : !bWithin2 ? fCoorVec2A : fCoorVec2A - fCoorVec1A;
    float fEdgeB = !bWithin1 ? fCoorVec1B : !bWithin2 ? fCoorVec2B : fCoorVec2B - fCoorVec1B;
    float fFromStartA = !bWithin1 || !bWithin2 ? fCoorPointA : fCoorPointA - fCoorVec1A;
    float fFromStartB = !bWithin1 || !bWithin2 ? fCoorPointB : fCoorPointB - fCoorVec1B;

    float fLengthSqr = fEdgeA * fEdgeA + fEdgeB * fEdgeB;
    float fOnAxis = (fEdgeA * fFromStartA + fEdgeB * fFromStartB) / fLengthSqr;
    if (fOnAxis <= 0.0f || fOnAxis >= 1.0f)
    {
        region = EDGE_END;
        vecFinalPoint = fOnAxis <= 0.0f ? vecStart : vecEnd;
        return (sphere.m_vecCentre - vecFinalPoint).Magnitude();
    }
    region = EDGE;
    float fToLineDist = (fEdgeA * fFromStartB - fFromStartA * fEdgeB) / CMaths::Sqrt(fLengthSqr);
    vecFinalPoint = vecStart + (vecEnd - vecStart) * fOnAxis;
    return CMaths::Sqrt(fToLineDist * fToLineDist + CMaths::Sqr(fDistanceToPlane));
}

struct Contact
{
    bool hit;
    float distance;
    float distanceSqr;
    CColPoint point;
};

// The original of both functions: ProcessSphereTriangle with a distance to beat, TestSphereTriangle without one
static Contact OriginalContact(const CColSphere &sphere, const CollisionVector *aVectors, const CColTriangle &triangle,
                               const CColTrianglePlane &plane, bool process, float fDistanceSqr)
{
    Contact contact;
    memset((void *)&contact, 0, sizeof(contact));
    contact.distanceSqr = fDistanceSqr;
    region = OFF_PLANE;

    CVector normal;
    plane.GetNormal(normal);
    float fDistanceToPlane = DotProduct(sphere.m_vecCentre, normal) - plane.GetNormalOffset();
    if (CMaths::Abs(fDistanceToPlane) > sphere.m_fRadius)
        return contact;
    if (process && CMaths::Sqr(fDistanceToPlane) > fDistanceSqr)
        return contact;

    CVector vec1, vec2, vec3, vecFinalPoint;
    DecompressTranslationVector(vec1, aVectors[triangle.m_nIndex1]);
    DecompressTranslationVector(vec2, aVectors[triangle.m_nIndex2]);
    DecompressTranslationVector(vec3, aVectors[triangle.m_nIndex3]);
    float fFinalDistance = OriginalDistance(sphere, normal, fDistanceToPlane, vec1, vec2, vec3, vecFinalPoint);
    float fFinalDistanceSqr = CMaths::Sqr(fFinalDistance);
    contact.distance = fFinalDistance;
    if (!(fFinalDistance < sphere.m_fRadius) || (process && !(fFinalDistanceSqr < fDistanceSqr)))
        return contact;

    contact.hit = true;
    if (process)
    {
        CVector vecNormal = sphere.m_vecCentre - vecFinalPoint;
        vecNormal.Normalise();
        contact.point.SetPosition(vecFinalPoint);
        contact.point.SetNormal(vecNormal);
        contact.point.SetDataA(sphere.m_data);
        contact.point.SetSurfaceTypeB(triangle.m_nSurfaceType);
        contact.point.SetPieceTypeB(COLPOINT_PIECETYPE_DEFAULT);
        contact.point.SetDepth(sphere.m_fRadius - fFinalDistance);
        contact.distanceSqr = fFinalDistanceSqr;
    }
    return contact;
}

struct Tally
{
    int tests, hits, extraHits, lostHits, otherContacts;
    float mostDepth, mostPosition, mostNormal;
};
static Tally tallies[NUM_REGIONS];

static float Apart(const CVector &a, const CVector &b)
{
    return (a - b).Magnitude();
}

// Results must match to the last bit, with and without the port's bounding tests
static void Compare(const CColSphere &sphere, const CollisionVector *aVectors, const CColTriangle &triangle,
                    const CColTrianglePlane &plane, bool process, float fDistanceSqr)
{
    Contact original = OriginalContact(sphere, aVectors, triangle, plane, process, fDistanceSqr);
    Tally &tally = tallies[region];
    tally.tests++;
    tally.hits += original.hit;

    SphereGridBounds grid;
    grid.Set(sphere);
    for (int useGrid = 0; useGrid < 2; useGrid++)
    {
        pPortGrid = useGrid ? &grid : NULL;
        Contact port;
        memset((void *)&port, 0, sizeof(port));
        port.distanceSqr = fDistanceSqr;
        if (process)
            port.hit = CCollision::ProcessSphereTriangle(sphere, aVectors, triangle, plane, port.point,
                                                         port.distanceSqr);
        else
            port.hit = CCollision::TestSphereTriangle(sphere, aVectors, triangle, plane);
        pPortGrid = NULL;

        if (port.hit != original.hit)
        {
            port.hit ? tally.extraHits++ : tally.lostHits++;
            continue;
        }
        if (memcmp(&port.point, &original.point, sizeof(CColPoint)) == 0 && port.distanceSqr == original.distanceSqr)
            continue;
        tally.otherContacts++;
        tally.mostDepth = MAX(tally.mostDepth, CMaths::Abs(port.point.GetDepth() - original.point.GetDepth()));
        tally.mostPosition = MAX(tally.mostPosition, Apart(port.point.GetPosition(), original.point.GetPosition()));
        tally.mostNormal = MAX(tally.mostNormal, Apart(port.point.GetNormal(), original.point.GetNormal()));
    }
}

static void Report(const char *name)
{
    int differences = 0;
    printf("%s\n", name);
    for (int i = 0; i < NUM_REGIONS; i++)
    {
        const Tally &tally = tallies[i];
        differences += tally.extraHits + tally.lostHits + tally.otherContacts;
        printf("  %-9s %8d tests %7d hits; port: %d extra, %d lost, %d other contacts (depth %g m, point %g m, "
               "normal %g)\n",
               regionNames[i], tally.tests, tally.hits, tally.extraHits, tally.lostHits, tally.otherContacts,
               tally.mostDepth, tally.mostPosition, tally.mostNormal);
    }
    CHECK(differences == 0);
    memset(tallies, 0, sizeof(tallies));
}

static unsigned int randomState;

static float Random(float low, float high)
{
    randomState = randomState * 1664525u + 1013904223u;
    return low + (high - low) * ((randomState >> 8) / 16777216.0f);
}

static CVector RandomVector(float size)
{
    float x = Random(-size, size);
    float y = Random(-size, size);
    return CVector(x, y, Random(-size, size));
}

static bool SetTriangle(CollisionVector *aVectors, CColTriangle &triangle, CColTrianglePlane &plane, const CVector &a,
                        const CVector &b, const CVector &c)
{
    CompressTranslationVector(aVectors[0], a);
    CompressTranslationVector(aVectors[1], b);
    CompressTranslationVector(aVectors[2], c);
    triangle.Set(0, 1, 2, 37, 0x48);
    memset((void *)&plane, 0, sizeof(plane));
    plane.Set(aVectors, triangle);
    // Vertices in one line have no plane, and the original no answer
    CVector vec1, vec2, vec3;
    DecompressTranslationVector(vec1, aVectors[0]);
    DecompressTranslationVector(vec2, aVectors[1]);
    DecompressTranslationVector(vec3, aVectors[2]);
    return CrossProduct(vec3 - vec1, vec2 - vec1).MagnitudeSqr() > 0.0f;
}

static CColSphere MakeSphere(const CVector &centre, float radius)
{
    CColSphere sphere;
    memset((void *)&sphere, 0, sizeof(sphere));
    sphere.m_vecCentre = centre;
    sphere.m_fRadius = radius;
    sphere.m_data.m_nSurfaceType = 63;
    sphere.m_data.m_nPieceType = COLPOINT_PIECETYPE_FRONTLEFTWHEEL;
    sphere.m_data.m_lighting = 0x21;
    return sphere;
}

static void CompareAll(const CVector &centre, float radius, const CollisionVector *aVectors,
                       const CColTriangle &triangle, const CColTrianglePlane &plane)
{
    CColSphere sphere = MakeSphere(centre, radius);
    Compare(sphere, aVectors, triangle, plane, false, 0.0f);
    Compare(sphere, aVectors, triangle, plane, true, 1.0e24f);
    Compare(sphere, aVectors, triangle, plane, true, CMaths::Sqr(Random(0.0f, radius)));
}

// Triangles of one size range, with spheres near their corners, edges and faces
static void TestRandom(float smallest, float largest, float bend, int numTriangles, const char *name)
{
    for (int i = 0; i < numTriangles; i++)
    {
        float size = Random(smallest, largest);
        CVector a = RandomVector(MAX(255.0f - size, 0.0f) * Random(0.0f, 1.0f));
        CVector b = a + RandomVector(size);
        CVector c = a + RandomVector(size);
        // Bend the corner at the first vertex to nearly a straight line
        if (bend > 0.0f)
            c = a - (b - a) * Random(0.2f, 1.0f) + RandomVector(size * bend);
        CollisionVector aVectors[3];
        CColTriangle triangle;
        CColTrianglePlane plane;
        const CVector corners[] = {a, b, c, a, b};
        const CVector *first = &corners[i % 3];
        if (!SetTriangle(aVectors, triangle, plane, first[0], first[1], first[2]))
            continue;

        CVector vec[3], normal;
        for (int j = 0; j < 3; j++)
            DecompressTranslationVector(vec[j], aVectors[j]);
        plane.GetNormal(normal);
        for (int j = 0; j < 12; j++)
        {
            float radius = Random(0.0f, 1.0f) < 0.8f ? Random(0.05f, 1.5f) : Random(1.5f, 12.0f);
            // A point of the plane near a corner, or anywhere about the triangle
            CVector centre = vec[j % 3];
            if (j < 6)
                centre += (vec[(j + 1) % 3] - centre) * Random(-0.2f, 1.2f) * Random(0.0f, 1.0f);
            else
                centre += (vec[(j + 1) % 3] - centre) * Random(-0.5f, 1.0f) +
                          (vec[(j + 2) % 3] - centre) * Random(-0.5f, 1.0f);
            CVector away = CrossProduct(normal, RandomVector(1.0f));
            away.Normalise();
            centre += away * (radius * Random(0.0f, 1.2f)) + normal * (radius * Random(-1.0f, 1.0f));
            CompareAll(centre, radius, aVectors, triangle, plane);

            // The same place with radii close to the original's distance
            Contact contact = OriginalContact(MakeSphere(centre, radius), aVectors, triangle, plane, false, 0.0f);
            if (region == OFF_PLANE)
                continue;
            static const float shares[] = {1.0f, 1.0f - 1.0e-6f, 1.0f + 1.0e-6f, 0.999f, 1.001f, 0.98f, 1.02f};
            for (int k = 0; k < 7; k++)
                CompareAll(centre, contact.distance * shares[k], aVectors, triangle, plane);
        }
    }
    Report(name);
}

// Centres in rings about each corner, level with the triangle, above and below
static void TestAround(const CVector &a, const CVector &b, const CVector &c)
{
    CollisionVector aVectors[3];
    CColTriangle triangle;
    CColTrianglePlane plane;
    CHECK(SetTriangle(aVectors, triangle, plane, a, b, c));
    CVector vec[3], normal;
    for (int i = 0; i < 3; i++)
        DecompressTranslationVector(vec[i], aVectors[i]);
    plane.GetNormal(normal);
    for (int i = 0; i < 3; i++)
    {
        CVector along = vec[(i + 1) % 3] - vec[i];
        along.Normalise();
        CVector across = CrossProduct(along, normal);
        for (int turn = 0; turn < 72; turn++)
            for (int step = 0; step <= 8; step++)
                for (int level = -2; level <= 2; level++)
                {
                    float angle = turn * PI / 36.0f;
                    CVector centre = vec[i] + (along * CMaths::Cos(angle) + across * CMaths::Sin(angle)) * step * 0.1f +
                                     normal * (level * 0.1f);
                    CompareAll(centre, 0.35f, aVectors, triangle, plane);
                    CompareAll(centre, 0.36f, aVectors, triangle, plane);
                }
    }
}

static void TestHandPicked()
{
    // Right, equal-sided, obtuse, thin and level triangles
    TestAround(CVector(0.0f, 0.0f, 0.0f), CVector(4.0f, 0.0f, 0.0f), CVector(0.0f, 4.0f, 0.0f));
    TestAround(CVector(0.0f, 0.0f, 0.0f), CVector(2.0f, 0.0f, 0.0f), CVector(1.0f, 1.732f, 0.0f));
    TestAround(CVector(0.0f, 0.0f, 0.0f), CVector(4.0f, 0.0f, 0.0f), CVector(-2.0f, 3.46f, 0.0f));
    TestAround(CVector(100.0f, -60.0f, 12.0f), CVector(130.0f, -61.0f, 14.0f), CVector(71.0f, -58.0f, 11.0f));
    TestAround(CVector(0.0f, 0.0f, 0.0f), CVector(0.0f, 0.25f, 0.0f), CVector(0.0f, -0.125f, 0.25f));
    TestAround(CVector(-200.0f, 0.0f, 0.0f), CVector(200.0f, 10.0f, 0.0f), CVector(200.0f, -10.0f, 0.0f));

    // Outside both edges of an obtuse corner: the corner counts, not the nearer edge
    CollisionVector aVectors[3];
    CColTriangle triangle;
    CColTrianglePlane plane;
    SetTriangle(aVectors, triangle, plane, CVector(0.0f, 0.0f, 0.0f), CVector(4.0f, 0.0f, 0.0f),
                CVector(-2.0f, 3.46f, 0.0f));
    CVector centre(0.0932f, -0.3477f, 0.0f);
    CHECK(!CCollision::TestSphereTriangle(MakeSphere(centre, 0.35f), aVectors, triangle, plane));
    CHECK(CCollision::TestSphereTriangle(MakeSphere(centre, 0.37f), aVectors, triangle, plane));
    CColPoint point;
    float distanceSqr = 1.0e24f;
    CHECK(CCollision::ProcessSphereTriangle(MakeSphere(centre, 0.37f), aVectors, triangle, plane, point, distanceSqr));
    CHECK(point.GetPosition() == CVector(0.0f, 0.0f, 0.0f));
    CHECK(CMaths::Abs(point.GetDepth() - 0.01f) < 0.0001f);
    Report("hand-picked");
}

int main()
{
    randomState = 20040610u;
    TestHandPicked();
    TestRandom(0.1f, 2.0f, 0.0f, 1500, "small triangles");
    TestRandom(1.0f, 20.0f, 0.0f, 1500, "middle-sized triangles");
    TestRandom(20.0f, 255.0f, 0.0f, 1500, "large triangles");
    TestRandom(0.2f, 20.0f, 0.5f, 1500, "obtuse triangles");
    TestRandom(1.0f, 255.0f, 0.03f, 1500, "thin obtuse triangles");

    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
