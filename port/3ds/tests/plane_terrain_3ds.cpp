// Host unit tests for AI plane terrain heading search and clearance helpers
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

static bool Near(float a, float b)
{
    float d = a - b;
    return d < 0.0001f && d > -0.0001f;
}

struct ProbeRecord {
    int count;
    float orientations[32];
    float (*fn)(float orientation, const ProbeRecord *rec);
    float clearHeight;
    float blockThresholdDeg;
};

static float RecordAndQuery(float orientation, void *ctx)
{
    ProbeRecord *rec = (ProbeRecord *)ctx;
    if (rec->count < 32)
        rec->orientations[rec->count] = orientation;
    rec->count++;
    return rec->fn(orientation, rec);
}

static float AlwaysClear(float /*orientation*/, const ProbeRecord *rec)
{
    return rec->clearHeight;
}

static float AlwaysBlocked(float /*orientation*/, const ProbeRecord * /*rec*/)
{
    return 100000.0f;
}

static float StraightBlocked(float orientation, const ProbeRecord *rec)
{
    float absAngle = (float)fabs((double)orientation);
    float threshold = rec->blockThresholdDeg * PORT_3DS_PLANE_PI / 180.0f;
    return absAngle < threshold ? 100000.0f : rec->clearHeight;
}

int main()
{
    // Verify clearance limit and fallback climb floor across low and high altitudes.
    CHECK(Near(Port3dsPlaneClearanceLimit(-40.0f), 150.0f));
    CHECK(Near(Port3dsPlaneClearanceLimit(0.0f), 150.0f));
    CHECK(Near(Port3dsPlaneClearanceLimit(450.0f), 600.0f));
    CHECK(Near(Port3dsPlaneFallbackHeight(100.0f, 20.0f), 500.0f));
    CHECK(Near(Port3dsPlaneFallbackHeight(600.0f, 20.0f), 620.0f));

    // Low-altitude straight clear heading succeeds on first Pass 1 probe.
    {
        ProbeRecord rec = {};
        rec.fn = AlwaysClear;
        rec.clearHeight = 10.0f;
        float dir = 0.0f;
        float height = 0.0f;
        int probes = 0;
        bool ok = Port3dsSearchPlaneHeading(0.0f, 0.0f, 20.0f, 20.0f, 45.0f, 20, PORT_3DS_PLANE_TERRAIN_MAX_TRIES,
                                            RecordAndQuery, &rec, &dir, &height, &probes);
        CHECK(ok);
        CHECK(probes == 1);
        CHECK(rec.count == 1);
        CHECK(Near(dir, 0.0f));
        CHECK(Near(height, 45.0f));
    }

    // Low-altitude straight +6 deg blocked selects -15 deg on second probe.
    {
        ProbeRecord rec = {};
        rec.fn = StraightBlocked;
        rec.clearHeight = 30.0f;
        rec.blockThresholdDeg = 5.0f;
        float dir = 0.0f;
        float height = 0.0f;
        int probes = 0;
        bool ok = Port3dsSearchPlaneHeading(0.0f, 0.0f, 20.0f, 20.0f, 15.0f, 20, PORT_3DS_PLANE_TERRAIN_MAX_TRIES,
                                            RecordAndQuery, &rec, &dir, &height, &probes);
        CHECK(ok);
        CHECK(probes == 2);
        CHECK(Near(rec.orientations[0], 0.0f));
        CHECK(Near(rec.orientations[1], -PORT_3DS_PLANE_PI / 12.0f));
        CHECK(Near(dir, (-PORT_3DS_PLANE_PI / 12.0f) * 1.1f));
        CHECK(Near(height, 50.0f));
    }

    // Pass 0 probes headings toward current orientation before Pass 1 straight ahead.
    {
        ProbeRecord rec = {};
        rec.fn = AlwaysClear;
        rec.clearHeight = 25.0f;
        float dir = 0.0f;
        float height = 0.0f;
        int probes = 0;
        float planeOri = PORT_3DS_PLANE_PI / 3.0f;
        bool ok = Port3dsSearchPlaneHeading(planeOri, 0.0f, 20.0f, 20.0f, 15.0f, 20, PORT_3DS_PLANE_TERRAIN_MAX_TRIES,
                                            RecordAndQuery, &rec, &dir, &height, &probes);
        CHECK(ok);
        CHECK(probes == 1);
        CHECK(Near(rec.orientations[0], PORT_3DS_PLANE_PI / 12.0f));
        CHECK(Near(dir, (PORT_3DS_PLANE_PI / 12.0f) * 1.1f));
        CHECK(Near(height, 45.0f));
    }

    // Wrapped angle difference across -PI and +PI still prioritizes +15 deg in Pass 0.
    {
        ProbeRecord rec = {};
        rec.fn = AlwaysClear;
        rec.clearHeight = 25.0f;
        float dir = 0.0f;
        float height = 0.0f;
        int probes = 0;
        bool ok = Port3dsSearchPlaneHeading(-2.5f, 2.5f, 20.0f, 20.0f, 15.0f, 20, PORT_3DS_PLANE_TERRAIN_MAX_TRIES,
                                            RecordAndQuery, &rec, &dir, &height, &probes);
        CHECK(ok);
        CHECK(probes == 1);
        CHECK(Near(rec.orientations[0], 2.5f + PORT_3DS_PLANE_PI / 12.0f));
        CHECK(Near(dir, 2.5f + (PORT_3DS_PLANE_PI / 12.0f) * 1.1f));
    }

    // Mount Chiliad high-altitude slope (380 m at originZ 450 m) clears in 1 probe.
    {
        ProbeRecord rec = {};
        rec.fn = AlwaysClear;
        rec.clearHeight = 380.0f;
        float dir = 0.0f;
        float height = 0.0f;
        int probes = 0;
        bool ok = Port3dsSearchPlaneHeading(0.0f, 0.0f, 450.0f, 20.0f, 15.0f, 20, PORT_3DS_PLANE_TERRAIN_MAX_TRIES,
                                            RecordAndQuery, &rec, &dir, &height, &probes);
        CHECK(ok);
        CHECK(probes == 1);
        CHECK(Near(dir, 0.0f));
        CHECK(Near(height, 400.0f));
    }

    // Mount Chiliad with blocked straight heading clears -15 deg slope on second probe.
    {
        ProbeRecord rec = {};
        rec.fn = StraightBlocked;
        rec.clearHeight = 380.0f;
        rec.blockThresholdDeg = 5.0f;
        float dir = 0.0f;
        float height = 0.0f;
        int probes = 0;
        bool ok = Port3dsSearchPlaneHeading(0.0f, 0.0f, 450.0f, 25.0f, 15.0f, 20, PORT_3DS_PLANE_TERRAIN_MAX_TRIES,
                                            RecordAndQuery, &rec, &dir, &height, &probes);
        CHECK(ok);
        CHECK(probes == 2);
        CHECK(Near(dir, (-PORT_3DS_PLANE_PI / 12.0f) * 1.1f));
        CHECK(Near(height, 405.0f));
    }

    // All-blocked canyon caps probes at PORT_3DS_PLANE_TERRAIN_MAX_TRIES across both passes.
    {
        ProbeRecord rec = {};
        rec.fn = AlwaysBlocked;
        float dir = 0.0f;
        float height = 0.0f;
        float offset = 0.0f;
        int probes = 0;
        bool ok = Port3dsSearchPlaneHeading(PORT_3DS_PLANE_PI / 2.0f, 0.5f, 520.0f, 30.0f, 15.0f, 20,
                                            PORT_3DS_PLANE_TERRAIN_MAX_TRIES, RecordAndQuery, &rec, &dir, &height,
                                            &probes, &offset);
        CHECK(!ok);
        CHECK(probes <= PORT_3DS_PLANE_TERRAIN_MAX_TRIES);
        CHECK(probes == PORT_3DS_PLANE_TERRAIN_MAX_TRIES);
        CHECK(rec.count == PORT_3DS_PLANE_TERRAIN_MAX_TRIES);
        CHECK(Near(dir, 0.5f + PORT_3DS_PLANE_PI));
        CHECK(Near(offset, PORT_3DS_PLANE_PI));
        CHECK(height >= 520.0f + 30.0f);
        CHECK(Near(height, 550.0f));
    }

    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
