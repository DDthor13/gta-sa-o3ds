#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "stereo_state_3ds.h"

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                             \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

int main()
{
    PortStereoState state = {false, 0.0f, false};

    // Disabled menu toggle stays inactive regardless of slider
    CHECK(!PortStereoUpdate(state, 1.0f));
    CHECK(state.slider == 1.0f);
    CHECK(!state.active);

    // Enabling with slider above enter threshold activates immediately
    PortStereoSetEnabled(state, true);
    CHECK(state.active);

    // Disabling immediately clears active
    PortStereoSetEnabled(state, false);
    CHECK(!state.active);

    // Start from zero and test enter/exit detent hysteresis
    CHECK(!PortStereoUpdate(state, 0.0f));
    PortStereoSetEnabled(state, true);
    CHECK(!state.active);

    // Boundary at 0.01 stays inactive
    CHECK(!PortStereoUpdate(state, 0.01f));
    CHECK(!state.active);

    // Above 0.01 activates
    CHECK(PortStereoUpdate(state, 0.011f));
    CHECK(state.active);

    // Inside hysteresis deadband stays active
    CHECK(PortStereoUpdate(state, 0.008f));
    CHECK(state.active);
    CHECK(PortStereoUpdate(state, 0.005f));
    CHECK(state.active);

    // Below 0.005 deactivates
    CHECK(!PortStereoUpdate(state, 0.0049f));
    CHECK(!state.active);

    // Rising back into deadband stays inactive until > 0.01
    CHECK(!PortStereoUpdate(state, 0.008f));
    CHECK(!state.active);
    CHECK(PortStereoUpdate(state, 0.5f));
    CHECK(state.active);

    // Slider clamping for negative, >1, and NaN
    CHECK(!PortStereoUpdate(state, -0.5f));
    CHECK(state.slider == 0.0f);
    CHECK(PortStereoUpdate(state, 2.5f));
    CHECK(state.slider == 1.0f);
    float nanVal = 0.0f / 0.0f;
    CHECK(!PortStereoUpdate(state, nanVal));
    CHECK(state.slider == 0.0f);

    printf("stereo_3ds: ok\n");
    return 0;
}
