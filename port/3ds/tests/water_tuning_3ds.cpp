#include "water_tuning_3ds.h"

#include <stdio.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckDetailedWaterDist()
{
    // Verify detailed water radius is 24m and an even multiple of 2m stride.
    CHECK(PORT_3DS_DETAILED_WATER_DIST == 24);
    CHECK((PORT_3DS_DETAILED_WATER_DIST % 2) == 0);
    CHECK(((PORT_3DS_DETAILED_WATER_DIST / 2) % 2) == 0);
}

static void CheckSingleLayerAlphaMatchesTwoPass()
{
    const double tolerance = 2.0 / 255.0;
    for (int a = 0; a <= 255; a++) {
        int alphaSecond = (int)(a * 0.5f);
        int rawAlpha = (alphaSecond << 8) / (256 - alphaSecond);
        int alphaMain = rawAlpha <= 255 ? rawAlpha : 255;

        double twoPassOpacity = 1.0 - (1.0 - alphaMain / 255.0) * (1.0 - alphaSecond / 255.0);
        int singleAlpha = Port3dsWaterSingleLayerAlpha((float)a);
        double singleOpacity = singleAlpha / 255.0;
        double diff = singleOpacity - twoPassOpacity;
        if (diff < 0.0)
            diff = -diff;

        CHECK(singleAlpha >= 0 && singleAlpha <= 255);
        CHECK(diff <= tolerance);
    }
}

static void CheckSingleLayerAlphaClamping()
{
    CHECK(Port3dsWaterSingleLayerAlpha(-100.0f) == 0);
    CHECK(Port3dsWaterSingleLayerAlpha(-0.1f) == 0);
    CHECK(Port3dsWaterSingleLayerAlpha(0.0f) == 0);
    CHECK(Port3dsWaterSingleLayerAlpha(0.4f) == 0);
    CHECK(Port3dsWaterSingleLayerAlpha(0.6f) == 1);
    CHECK(Port3dsWaterSingleLayerAlpha(127.5f) == 128);
    CHECK(Port3dsWaterSingleLayerAlpha(255.0f) == 255);
    CHECK(Port3dsWaterSingleLayerAlpha(255.4f) == 255);
    CHECK(Port3dsWaterSingleLayerAlpha(300.0f) == 255);
    CHECK(Port3dsWaterSingleLayerAlpha(1e9f) == 255);
    CHECK(Port3dsWaterSingleLayerAlpha(-1e9f) == 0);
}

static void CheckExteriorOceanGuard()
{
    const int areaMainMap = 0;
    CHECK(Port3dsWaterDrawsExteriorOcean(areaMainMap, areaMainMap) == true);
    CHECK(Port3dsWaterDrawsExteriorOcean(3, 3) == true);
    CHECK(Port3dsWaterDrawsExteriorOcean(5, areaMainMap) == false);
    CHECK(Port3dsWaterDrawsExteriorOcean(1, areaMainMap) == false);
}

int main()
{
    CheckDetailedWaterDist();
    CheckSingleLayerAlphaMatchesTwoPass();
    CheckSingleLayerAlphaClamping();
    CheckExteriorOceanGuard();
    if (failures)
        return 1;
    printf("water tuning 3ds ok\n");
    return 0;
}
