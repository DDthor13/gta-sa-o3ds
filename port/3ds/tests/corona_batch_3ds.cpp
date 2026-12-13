// Host unit tests for corona sprite batch state transitions and near-camera fade
#include "corona_batch_3ds.h"

#include <stdio.h>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckBatchTransitions()
{
    const int texAObj = 1;
    const int texBObj = 2;
    const int texFlareObj = 3;
    const void *texA = &texAObj;
    const void *texB = &texBObj;
    const void *texFlare = &texFlareObj;

    PortCoronaBatchState state;
    PortCoronaBatchInit(state);
    CHECK(state.raster == NULL && state.is3D && state.zTestEnabled);

    // Initial 3D draw binds raster without flushing or changing ZTest
    PortCoronaBatchActions a = PortCoronaBatchTransition(state, texA, true);
    CHECK(!a.flush && a.setRaster && !a.setZTest && a.zTestValue);
    CHECK(state.raster == texA && state.is3D && state.zTestEnabled);

    // Consecutive same-raster 3D draw batches without flushing or state writes
    a = PortCoronaBatchTransition(state, texA, true);
    CHECK(!a.flush && !a.setRaster && !a.setZTest && a.zTestValue);
    CHECK(state.raster == texA && state.is3D && state.zTestEnabled);

    // Raster swap in 3D flushes prior batch and binds new raster
    a = PortCoronaBatchTransition(state, texB, true);
    CHECK(a.flush && a.setRaster && !a.setZTest && a.zTestValue);
    CHECK(state.raster == texB && state.is3D && state.zTestEnabled);

    // Transition from 3D to 2D flare flushes, binds flare raster, and disables ZTest
    a = PortCoronaBatchTransition(state, texFlare, false);
    CHECK(a.flush && a.setRaster && a.setZTest && !a.zTestValue);
    CHECK(state.raster == texFlare && !state.is3D && !state.zTestEnabled);

    // Consecutive 2D flares with same raster batch together cleanly
    a = PortCoronaBatchTransition(state, texFlare, false);
    CHECK(!a.flush && !a.setRaster && !a.setZTest && !a.zTestValue);
    CHECK(state.raster == texFlare && !state.is3D && !state.zTestEnabled);

    // 2D->3D transition flushes 2D batch (which restores ZTest=true) and skips redundant ZTest set
    a = PortCoronaBatchTransition(state, texA, true);
    CHECK(a.flush && a.setRaster && !a.setZTest && a.zTestValue);
    CHECK(state.raster == texA && state.is3D && state.zTestEnabled);

    // 3D->2D transition with identical raster flushes and disables ZTest without rebinding raster
    a = PortCoronaBatchTransition(state, texA, false);
    CHECK(a.flush && !a.setRaster && a.setZTest && !a.zTestValue);
    CHECK(state.raster == texA && !state.is3D && !state.zTestEnabled);

    // 2D->2D raster swap flushes (restoring ZTest=true) and re-disables ZTest for next 2D batch
    a = PortCoronaBatchTransition(state, texFlare, false);
    CHECK(a.flush && a.setRaster && a.setZTest && !a.zTestValue);
    CHECK(state.raster == texFlare && !state.is3D && !state.zTestEnabled);

    // 2D->3D transition with identical raster flushes without rebinding raster or setting ZTest
    a = PortCoronaBatchTransition(state, texFlare, true);
    CHECK(a.flush && !a.setRaster && !a.setZTest && a.zTestValue);
    CHECK(state.raster == texFlare && state.is3D && state.zTestEnabled);

    // Initial 2D flare draw binds raster and disables ZTest without flushing
    PortCoronaBatchInit(state);
    a = PortCoronaBatchTransition(state, texFlare, false);
    CHECK(!a.flush && a.setRaster && a.setZTest && !a.zTestValue);
    CHECK(state.raster == texFlare && !state.is3D && !state.zTestEnabled);
}

static void CheckNearFade()
{
    unsigned char r = 200;
    unsigned char g = 100;
    unsigned char b = 50;
    short intensity16 = 255;

    // Below 1.3f is culled without modifying caller variables
    CHECK(!PortCoronaApplyNearFade(1.29f, r, g, b, intensity16));
    CHECK(r == 200 && g == 100 && b == 50 && intensity16 == 255);
    CHECK(!PortCoronaApplyNearFade(0.0f, r, g, b, intensity16));
    CHECK(!PortCoronaApplyNearFade(-2.0f, r, g, b, intensity16));

    // At 1.8f scale = (int)(0.5f * 255.0f) = 127
    CHECK(PortCoronaApplyNearFade(1.8f, r, g, b, intensity16));
    CHECK(r == ((200 * 127) >> 8));
    CHECK(g == ((100 * 127) >> 8));
    CHECK(b == ((50 * 127) >> 8));
    CHECK(intensity16 == ((255 * 127) >> 8));

    // Exact lower fade boundary 1.3f yields zeroed color and intensity
    r = 200;
    g = 100;
    b = 50;
    intensity16 = 255;
    CHECK(PortCoronaApplyNearFade(1.3f, r, g, b, intensity16));
    CHECK(r == 0 && g == 0 && b == 0 && intensity16 == 0);

    // At or above 2.3f leaves color and intensity unchanged
    r = 200;
    g = 100;
    b = 50;
    intensity16 = 255;
    CHECK(PortCoronaApplyNearFade(2.3f, r, g, b, intensity16));
    CHECK(r == 200 && g == 100 && b == 50 && intensity16 == 255);
    CHECK(PortCoronaApplyNearFade(12.5f, r, g, b, intensity16));
    CHECK(r == 200 && g == 100 && b == 50 && intensity16 == 255);
}

int main()
{
    CheckBatchTransitions();
    CheckNearFade();
    return failures != 0 ? 1 : 0;
}
