// Host unit tests for vehicle low-detail scale file and script setting
#include "vehicle_lod_3ds.h"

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

static bool Near(float a, float b)
{
    float d = a - b;
    return d < 0.00001f && d > -0.00001f;
}

static bool Describes(const char *expected)
{
    char text[32];
    PortVehicleLodDescribe(text, sizeof(text));
    if (strcmp(text, expected) == 0)
        return true;
    fprintf(stderr, "described \"%s\", expected \"%s\"\n", text, expected);
    return false;
}

int main()
{
    // 240 of 448 rows without a file
    CHECK(Near(PortVehicleLodScale(), 240.0f / 448.0f));
    CHECK(PortVehicleLodLoad(NULL) == PORT_DRAW_DISTANCE_DEFAULT);
    CHECK(Describes("0.536 default"));
    CHECK(PortVehicleLodLoad("1.0\n") == PORT_DRAW_DISTANCE_FILE && Near(PortVehicleLodScale(), 1.0f));
    CHECK(Describes("1.000 file"));
    CHECK(PortVehicleLodLoad(" 0.75 ") == PORT_DRAW_DISTANCE_FILE && Near(PortVehicleLodScale(), 0.75f));
    CHECK(PortVehicleLodLoad("0.1") == PORT_DRAW_DISTANCE_CLAMPED && Near(PortVehicleLodScale(), 0.3f));
    CHECK(PortVehicleLodLoad("2") == PORT_DRAW_DISTANCE_CLAMPED && Near(PortVehicleLodScale(), 1.0f));
    // Not a number: the default
    CHECK(PortVehicleLodLoad("near") == PORT_DRAW_DISTANCE_MALFORMED && Near(PortVehicleLodScale(), 240.0f / 448.0f));
    CHECK(Describes("0.536 malformed"));
    // A script step overrides, limited
    PortVehicleLodSet(0.8f);
    CHECK(Near(PortVehicleLodScale(), 0.8f) && Describes("0.800 script"));
    PortVehicleLodSet(1.5f);
    CHECK(Near(PortVehicleLodScale(), 1.0f));
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
