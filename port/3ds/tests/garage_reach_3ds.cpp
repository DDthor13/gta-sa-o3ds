#include "garage_reach_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

const int SPHERES = 6;

struct Sphere {
    float x, y, z, radius;
};

struct Garage {
    float baseX, baseY;
    float side1X, side1Y, length1;
    float side2X, side2Y, length2;
};

static float Random(float low, float high)
{
    return low + (high - low) * (float)(rand() / (double)RAND_MAX);
}

static Garage MakeGarage(float x, float y, float angle1, float length1, float angle2, float length2)
{
    Garage garage;
    garage.baseX = x;
    garage.baseY = y;
    const float point1X = x + cosf(angle1) * length1, point1Y = y + sinf(angle1) * length1;
    const float point2X = x + cosf(angle2) * length2, point2Y = y + sinf(angle2) * length2;
    garage.side1X = point1X - x;
    garage.side1Y = point1Y - y;
    garage.side2X = point2X - x;
    garage.side2Y = point2Y - y;
    garage.length1 = sqrtf(garage.side1X * garage.side1X + garage.side1Y * garage.side1Y);
    garage.side1X /= garage.length1;
    garage.side1Y /= garage.length1;
    garage.length2 = sqrtf(garage.side2X * garage.side2X + garage.side2Y * garage.side2Y);
    garage.side2X /= garage.length2;
    garage.side2Y /= garage.length2;
    return garage;
}

// The game's horizontal test of one point, with its comparisons as written there.
static bool PointInside(const Garage &garage, float x, float y, float margin)
{
    float along = (x - garage.baseX) * garage.side1X + (y - garage.baseY) * garage.side1Y;
    if (along < -margin)
        return false;
    if (along > garage.length1 + margin)
        return false;
    along = (x - garage.baseX) * garage.side2X + (y - garage.baseY) * garage.side2Y;
    if (along < -margin)
        return false;
    if (along > garage.length2 + margin)
        return false;
    return true;
}

static void Place(const float *rows, const Sphere &sphere, float *x, float *y)
{
    *x = rows[0] * sphere.x + rows[1] * sphere.y + rows[2] * sphere.z + rows[3];
    *y = rows[4] * sphere.x + rows[5] * sphere.y + rows[6] * sphere.z + rows[7];
}

static void Measure(PortGarageReach *reach, const float *rows, const Sphere *spheres, int count)
{
    PortGarageReachStart(reach, spheres, spheres, rows);
    for (int i = 0; i < count; i++) {
        float x, y;
        Place(rows, spheres[i], &x, &y);
        PortGarageReachAdd(reach, x, y, spheres[i].radius);
    }
}

static bool AnyInside(const Garage &garage, const float *rows, const Sphere *spheres, int count, float margin)
{
    for (int i = 0; i < count; i++) {
        float x, y;
        Place(rows, spheres[i], &x, &y);
        if (PointInside(garage, x, y, margin + spheres[i].radius))
            return true;
    }
    return false;
}

static bool Beyond(const PortGarageReach &reach, const Garage &garage, float margin)
{
    return PortGarageBeyondReach(reach, garage.baseX, garage.baseY, garage.side1X, garage.side1Y, garage.length1,
                                 garage.side2X, garage.side2Y, garage.length2, margin);
}

static void SetRows(float *rows, float heading, float pitch, float x, float y)
{
    rows[0] = cosf(heading);
    rows[1] = -sinf(heading) * cosf(pitch);
    rows[2] = sinf(heading) * sinf(pitch);
    rows[3] = x;
    rows[4] = sinf(heading);
    rows[5] = cosf(heading) * cosf(pitch);
    rows[6] = -cosf(heading) * sinf(pitch);
    rows[7] = y;
}

// An early answer must never contradict the full test, at any angle and close to the edges.
static void CheckRandomGarages()
{
    static const float margins[] = {0.0f, 0.25f, 2.0f};
    int early = 0, touching = 0, wrong = 0;
    srand(1);
    for (int i = 0; i < 400000; i++) {
        const float angle = Random(-3.2f, 3.2f);
        // Every fourth garage leans, with its sides away from a right angle.
        const float corner = i % 4 ? 1.5707964f : Random(0.4f, 2.7f);
        const Garage garage = MakeGarage(Random(-3000.0f, 3000.0f), Random(-3000.0f, 3000.0f), angle,
                                         Random(1.0f, 70.0f), angle + corner, Random(1.0f, 70.0f));
        Sphere spheres[SPHERES];
        for (int s = 0; s < SPHERES; s++) {
            spheres[s].x = Random(-2.0f, 2.0f);
            spheres[s].y = Random(-6.0f, 6.0f);
            spheres[s].z = Random(-1.0f, 2.0f);
            spheres[s].radius = Random(0.0f, 1.5f);
        }
        float rows[PORT_GARAGE_REACH_ROWS];
        SetRows(rows, Random(-3.2f, 3.2f), Random(-1.6f, 1.6f), garage.baseX + Random(-90.0f, 90.0f),
                garage.baseY + Random(-90.0f, 90.0f));
        PortGarageReach reach;
        Measure(&reach, rows, spheres, SPHERES);
        CHECK(reach.usable);
        const float margin = margins[i % 3];
        const bool beyond = Beyond(reach, garage, margin);
        const bool inside = AnyInside(garage, rows, spheres, SPHERES, margin);
        early += beyond;
        touching += inside;
        wrong += beyond && inside;
    }
    CHECK(wrong == 0);
    CHECK(early > 20000);
    CHECK(touching > 20000);
}

// A sphere that just touches a side is left to the full test, on all four sides.
static void CheckEdges()
{
    const Garage garage = MakeGarage(2000.0f, -1800.0f, 0.0f, 10.0f, 1.5707964f, 8.0f);
    const Sphere sphere = {0.0f, 3.0f, 0.0f, 1.0f};
    static const float places[4][3] = {
        // Heading towards the garage, and the place 4 metres from the side
        {0.0f, 2005.0f, -1804.0f}, {3.1415927f, 2005.0f, -1788.0f},
        {-1.5707964f, 1996.0f, -1796.0f}, {1.5707964f, 2014.0f, -1796.0f},
    };
    for (int i = 0; i < 4; i++) {
        for (int step = -40; step <= 40; step++) {
            const float away = step * 0.05f;
            float x = places[i][1], y = places[i][2];
            if (i == 0)
                y -= away;
            else if (i == 1)
                y += away;
            else if (i == 2)
                x -= away;
            else
                x += away;
            float rows[PORT_GARAGE_REACH_ROWS];
            SetRows(rows, places[i][0], 0.0f, x, y);
            PortGarageReach reach;
            Measure(&reach, rows, &sphere, 1);
            const bool beyond = Beyond(reach, garage, 0.0f);
            const bool inside = AnyInside(garage, rows, &sphere, 1, 0.0f);
            CHECK(!(beyond && inside));
            if (away < 0.2f)
                CHECK(!beyond);
            if (away > 0.35f)
                CHECK(beyond);
        }
    }
}

// Values the game could not compare fall back to the full test.
static void CheckUnusable()
{
    const Garage garage = MakeGarage(0.0f, 0.0f, 0.0f, 10.0f, 1.5707964f, 10.0f);
    const Sphere sphere = {0.0f, 0.0f, 0.0f, 1.0f};
    float rows[PORT_GARAGE_REACH_ROWS];
    PortGarageReach reach;

    SetRows(rows, 0.0f, 0.0f, 500.0f, 500.0f);
    Measure(&reach, rows, &sphere, 1);
    CHECK(Beyond(reach, garage, 2.0f));

    rows[1] = NAN;
    Measure(&reach, rows, &sphere, 1);
    CHECK(!reach.usable && !Beyond(reach, garage, 0.0f));
    // A later good sphere does not make it usable again.
    PortGarageReachAdd(&reach, 500.0f, 500.0f, 1.0f);
    CHECK(!reach.usable);

    SetRows(rows, 0.0f, 0.0f, NAN, 500.0f);
    Measure(&reach, rows, &sphere, 1);
    CHECK(!Beyond(reach, garage, 0.0f));
    SetRows(rows, 0.0f, 0.0f, 1.0e6f, 500.0f);
    Measure(&reach, rows, &sphere, 1);
    CHECK(!Beyond(reach, garage, 0.0f));

    const Sphere negative = {0.0f, 0.0f, 0.0f, -1.0f};
    SetRows(rows, 0.0f, 0.0f, 500.0f, 500.0f);
    Measure(&reach, rows, &negative, 1);
    CHECK(!Beyond(reach, garage, 0.0f));

    // A side without length has no direction, and the game's test then passes.
    Garage flat = garage;
    flat.side1X = flat.side1Y = flat.side2X = flat.side2Y = NAN;
    Measure(&reach, rows, &sphere, 1);
    CHECK(PointInside(flat, 500.0f, 500.0f, 1.0f));
    CHECK(!Beyond(reach, flat, 0.0f));
}

// The measured circle is kept only for the same entity, collision data and place.
static void CheckCurrent()
{
    const Sphere spheres[2] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}};
    float rows[PORT_GARAGE_REACH_ROWS];
    PortGarageReach reach;
    SetRows(rows, 0.3f, 0.1f, 100.0f, 200.0f);
    Measure(&reach, rows, spheres, 2);
    CHECK(PortGarageReachCurrent(reach, spheres, spheres, rows));
    CHECK(!PortGarageReachCurrent(reach, spheres + 1, spheres, rows));
    CHECK(!PortGarageReachCurrent(reach, spheres, spheres + 1, rows));
    for (int i = 0; i < PORT_GARAGE_REACH_ROWS; i++) {
        const float kept = rows[i];
        rows[i] = kept + 0.001f;
        CHECK(!PortGarageReachCurrent(reach, spheres, spheres, rows));
        rows[i] = kept;
    }
    PortGarageReachForget(&reach);
    CHECK(!PortGarageReachCurrent(reach, spheres, spheres, rows));
}

int main()
{
    CheckRandomGarages();
    CheckEdges();
    CheckUnusable();
    CheckCurrent();
    if (failures)
        return 1;
    puts("garage reach: ok");
    return 0;
}
