// Compare the AI plane heading search with a copy of the game's own two-pass search
#include "plane_terrain_3ds.h"

#include <math.h>
#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

#define PI 3.1415927f
#define TWOPI (PI * 2.0f)
#define ABS(a) (((a) < 0) ? (-(a)) : (a))
#define MAX(a, b) (((a) > (b)) ? (a) : (b))

const int NUM_ANGLES = 6;
const int NUM_TRIES = 20;
const int NUM_HILLS = 12;

static unsigned int randomState;

static float Random(float low, float high)
{
    randomState = randomState * 1664525u + 1013904223u;
    return low + (high - low) * ((randomState >> 8) / 16777216.0f);
}

struct Hill {
    float x, y, height, slope;
};

// One plane above one piece of ground
struct Scene {
    float planeOrientation;
    float desiredOrientation;
    float minHeightAboveTerrain;
    float lowestFlightHeight;
    // Rays are drawn from a table of random hits, or cast at hills
    bool table;
    unsigned int tableSeed;
    float hitShare;
    float tableLow, tableHigh;
    float x, y, z;
    float ground;
    Hill hills[NUM_HILLS];
    int rays;
    int headings;
};

struct Result {
    float headingOffset;
    float desiredHeight;
};

static float GroundHeight(const Scene &scene, float x, float y)
{
    float height = scene.ground;
    for (int i = 0; i < NUM_HILLS; i++) {
        const Hill &hill = scene.hills[i];
        float dx = x - hill.x;
        float dy = y - hill.y;
        height = MAX(height, hill.height - hill.slope * sqrtf(dx * dx + dy * dy));
    }
    return height;
}

static bool CastRay(Scene &scene, int angle, float orientation, float *result)
{
    static const float angles[NUM_ANGLES] = {6.0f * PI / 180.0f,   3.0f * PI / 180.0f,   0.0f,
                                             -20.0f * PI / 180.0f, -40.0f * PI / 180.0f, -60.0f * PI / 180.0f};
    scene.rays++;
    if (scene.table) {
        union {
            float f;
            unsigned int u;
        } bits;
        bits.f = orientation;
        unsigned int hash = (bits.u ^ scene.tableSeed) * 2654435761u + angle * 40503u;
        hash = (hash ^ (hash >> 15)) * 2246822519u;
        hash ^= hash >> 13;
        if ((hash & 0xffff) / 65536.0f >= scene.hitShare)
            return false;
        // Whole metres, so that heights of exactly 150 come up
        *result = floorf(scene.tableLow + (scene.tableHigh - scene.tableLow) * ((hash >> 16) / 65536.0f));
        return true;
    }
    for (float distance = 2.0f; distance <= 200.0f; distance += 2.0f) {
        float along = distance * cosf(angles[angle]);
        float z = scene.z + distance * sinf(angles[angle]);
        if (z <= GroundHeight(scene, scene.x + along * cosf(orientation), scene.y + along * sinf(orientation))) {
            *result = z;
            return true;
        }
    }
    return false;
}

// The game's FindFlightHeight, with the rays of a scene
static float OriginalFlightHeight(Scene &scene, float orientation)
{
    float highestHeight = 0.0f;
    float result;

    scene.headings++;
    for (int c = 0; c < NUM_ANGLES; c++) {
        if (CastRay(scene, c, orientation, &result)) {
            if (c == 0)
                return 100000.0f;
            highestHeight = MAX(highestHeight, result);
        }
    }
    return highestHeight;
}

// The search loop of the game's FlyAIPlaneInCertainDirection
static Result OriginalSearch(Scene &scene)
{
    Result found;
    found.desiredHeight = 500.0f;
    found.headingOffset = PI;

    float angleDiff = scene.planeOrientation - scene.desiredOrientation;
    while (angleDiff > PI)
        angleDiff -= TWOPI;
    while (angleDiff < -PI)
        angleDiff += TWOPI;

    if (ABS(angleDiff) < PI / 6.0f)
        angleDiff = 0.0f;
    else
        angleDiff *= 1.5f;

    for (int pass = 0; pass < 2; pass++) {
        for (int c = 1; c < NUM_TRIES; c++) {
            float orientationOffset;
            if (c & 1)
                orientationOffset = (PI / 12.0f) * (c / 2);
            else
                orientationOffset = -(PI / 12.0f) * (c / 2);

            float orientationToTry = scene.desiredOrientation + orientationOffset;
            bool withinAngles = (orientationOffset < 0.0f && orientationOffset > angleDiff) ||
                                (orientationOffset > 0.0f && orientationOffset < angleDiff);

            if ((pass == 0 && withinAngles) || (pass == 1 && !withinAngles)) {
                float flightHeightFound = OriginalFlightHeight(scene, orientationToTry);
                if (flightHeightFound < 150.0f) {
                    found.headingOffset = orientationOffset * 1.1f;
                    found.desiredHeight =
                        MAX(flightHeightFound + scene.minHeightAboveTerrain, scene.lowestFlightHeight);
                    break;
                }
            }
        }
    }
    return found;
}

static float PortFlightHeight(float orientation, void *ctx)
{
    Scene &scene = *(Scene *)ctx;
    float highestHeight = 0.0f;
    float result;

    scene.headings++;
    for (int cast = 0; cast < NUM_ANGLES; cast++) {
        int c = Port3dsPlaneRay(cast, NUM_ANGLES);
        if (CastRay(scene, c, orientation, &result)) {
            if (c == 0)
                return 100000.0f;
            highestHeight = MAX(highestHeight, result);
            if (highestHeight >= PORT_3DS_PLANE_BLOCKED_HEIGHT)
                break;
        }
    }
    return highestHeight;
}

static Result PortSearch(Scene &scene)
{
    Result found;
    Port3dsSearchPlaneHeading(scene.planeOrientation, scene.desiredOrientation, scene.minHeightAboveTerrain,
                              scene.lowestFlightHeight, NUM_TRIES, PortFlightHeight, &scene, &found.headingOffset,
                              &found.desiredHeight);
    return found;
}

struct Cost {
    const char *name;
    int searches;
    int differences;
    int originalHeadings, originalRays, mostOriginalRays;
    int portHeadings, portRays, mostPortHeadings, mostPortRays;
};

static void Compare(Scene &scene, Cost &cost)
{
    scene.rays = scene.headings = 0;
    Result original = OriginalSearch(scene);
    int originalHeadings = scene.headings;
    int originalRays = scene.rays;

    scene.rays = scene.headings = 0;
    Result port = PortSearch(scene);

    cost.searches++;
    if (original.headingOffset != port.headingOffset || original.desiredHeight != port.desiredHeight) {
        if (cost.differences++ == 0)
            fprintf(stderr, "%s: plane %g wants %g at %g m: offset %g height %g, the game has offset %g height %g\n",
                    cost.name, scene.planeOrientation, scene.desiredOrientation, scene.z, port.headingOffset,
                    port.desiredHeight, original.headingOffset, original.desiredHeight);
    }
    CHECK(scene.headings <= originalHeadings);
    CHECK(scene.headings < NUM_TRIES);

    cost.originalHeadings += originalHeadings;
    cost.originalRays += originalRays;
    cost.mostOriginalRays = MAX(cost.mostOriginalRays, originalRays);
    cost.portHeadings += scene.headings;
    cost.portRays += scene.rays;
    cost.mostPortHeadings = MAX(cost.mostPortHeadings, scene.headings);
    cost.mostPortRays = MAX(cost.mostPortRays, scene.rays);
}

static void Report(const Cost &cost)
{
    float searches = (float)cost.searches;
    printf("%s: %d searches, %d differ; headings %.2f, was %.2f in the game; rays %.2f (most %d), was %.2f (most %d)\n",
           cost.name, cost.searches, cost.differences, cost.portHeadings / searches, cost.originalHeadings / searches,
           cost.portRays / searches, cost.mostPortRays, cost.originalRays / searches, cost.mostOriginalRays);
    CHECK(cost.differences == 0);
}

static void RandomFlight(Scene &scene)
{
    scene.planeOrientation = Random(-PI, PI);
    // The sharp turns add two radians, so the wanted heading can leave one full turn
    scene.desiredOrientation = Random(-PI - 2.0f, PI + 2.0f);
    scene.minHeightAboveTerrain = Random(5.0f, 60.0f);
    scene.lowestFlightHeight = Random(0.0f, 200.0f);
}

static void TestTable(float low, float high, const char *name)
{
    Cost cost = {name};
    for (int i = 0; i < 20000; i++) {
        Scene scene = {};
        RandomFlight(scene);
        scene.table = true;
        scene.tableSeed = (unsigned int)i * 7919u;
        scene.hitShare = Random(0.0f, 1.2f);
        scene.tableLow = low;
        scene.tableHigh = high;
        Compare(scene, cost);
    }
    Report(cost);
}

static void TestHills(float lowestGround, float highestGround, float highestHill, float highestPlane, const char *name)
{
    Cost cost = {name};
    for (int i = 0; i < 500; i++) {
        Scene scene = {};
        RandomFlight(scene);
        scene.ground = Random(lowestGround, highestGround);
        for (int j = 0; j < NUM_HILLS; j++) {
            scene.hills[j].x = Random(-300.0f, 300.0f);
            scene.hills[j].y = Random(-300.0f, 300.0f);
            scene.hills[j].height = Random(scene.ground, highestHill);
            scene.hills[j].slope = Random(0.3f, 3.0f);
        }
        // The rays start where the plane will be a second later
        scene.x = Random(-1.5f, 1.5f) * 50.0f;
        scene.y = Random(-1.5f, 1.5f) * 50.0f;
        scene.z = GroundHeight(scene, scene.x, scene.y) + Random(2.0f, highestPlane) + Random(-0.2f, 0.2f) * 50.0f;
        Compare(scene, cost);
    }
    Report(cost);
}

static Scene FlatScene(float planeOrientation, float desiredOrientation, float height)
{
    Scene scene = {};
    scene.planeOrientation = planeOrientation;
    scene.desiredOrientation = desiredOrientation;
    scene.minHeightAboveTerrain = 20.0f;
    scene.lowestFlightHeight = 15.0f;
    scene.table = true;
    scene.hitShare = 2.0f;
    scene.tableLow = scene.tableHigh = height;
    return scene;
}

static void TestHandPicked()
{
    Cost cost = {"hand-picked"};

    // Orientations on both sides of the half turn, of the thirty-degree limit and of whole steps
    static const float orientations[] = {0.0f,       PI / 12.0f, PI / 6.0f, PI / 6.0f - 0.0001f, PI / 6.0f + 0.0001f,
                                         PI / 4.0f,  PI / 3.0f,  PI / 2.0f, 2.5f,                PI,
                                         PI - 0.01f, -PI,        -2.5f,     -PI / 6.0f,          -PI / 6.0f - 0.0001f,
                                         -PI / 3.0f, 7.0f,       -7.0f};
    static const float heights[] = {0.0f, 149.0f, 149.99f, 150.0f, 151.0f, 440.0f};
    const int numOrientations = sizeof(orientations) / sizeof(orientations[0]);
    for (int i = 0; i < numOrientations; i++)
        for (int j = 0; j < numOrientations; j++)
            for (int k = 0; k < 6; k++) {
                Scene scene = FlatScene(orientations[i], orientations[j], heights[k]);
                Compare(scene, cost);
                // The climbing ray hits nothing above open ground
                scene.table = false;
                scene.ground = heights[k];
                scene.z = heights[k] + 60.0f;
                Compare(scene, cost);
            }
    Report(cost);

    // Clear air: a plane far off its target steers straight at it
    Scene clear = FlatScene(PI / 3.0f, 0.0f, 0.0f);
    clear.hitShare = 0.0f;
    Result found = PortSearch(clear);
    CHECK(found.headingOffset == 0.0f);
    CHECK(found.desiredHeight == 20.0f);
    CHECK(clear.headings == 1);

    // Ground of 380 m blocks a plane at 450 m, which then turns round towards 500 m
    Scene high = FlatScene(0.0f, 0.0f, 0.0f);
    high.table = false;
    high.ground = 380.0f;
    high.z = 450.0f;
    found = PortSearch(high);
    CHECK(found.headingOffset == PI);
    CHECK(found.desiredHeight == 500.0f);
    CHECK(high.headings == NUM_TRIES - 1);
    // The climbing ray and the steepest one settle each heading
    CHECK(high.rays == 2 * (NUM_TRIES - 1));
}

int main()
{
    randomState = 20040610u;
    TestHandPicked();
    TestTable(0.0f, 200.0f, "random hits");
    TestTable(140.0f, 160.0f, "random hits near the limit");
    TestHills(0.0f, 60.0f, 140.0f, 150.0f, "low hills");
    TestHills(0.0f, 100.0f, 450.0f, 200.0f, "mountains");
    TestHills(150.0f, 300.0f, 450.0f, 200.0f, "high ground");

    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
