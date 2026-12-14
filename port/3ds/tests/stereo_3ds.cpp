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

    // Zero shift when slider is zero, eyeSign is zero, or maxNdcShift is non-positive
    float x = 1.0f, y = 1.0f;
    PortStereoEyeParams(0.0f, -1, PORT_STEREO_MAX_NDC_SHIFT, PORT_STEREO_CONVERGENCE_Z, &x, &y);
    CHECK(x == 0.0f && y == 0.0f);
    x = 1.0f;
    y = 1.0f;
    PortStereoEyeParams(1.0f, 0, PORT_STEREO_MAX_NDC_SHIFT, PORT_STEREO_CONVERGENCE_Z, &x, &y);
    CHECK(x == 0.0f && y == 0.0f);
    x = 1.0f;
    y = 1.0f;
    PortStereoEyeParams(1.0f, 1, 0.0f, PORT_STEREO_CONVERGENCE_Z, &x, &y);
    CHECK(x == 0.0f && y == 0.0f);

    // Exact convergence, symmetry, and signed disparity for left and right eyes
    float lx = 0.0f, ly = 0.0f, rx = 0.0f, ry = 0.0f;
    PortStereoEyeParams(1.0f, -1, PORT_STEREO_MAX_NDC_SHIFT, PORT_STEREO_CONVERGENCE_Z, &lx, &ly);
    PortStereoEyeParams(1.0f, 1, PORT_STEREO_MAX_NDC_SHIFT, PORT_STEREO_CONVERGENCE_Z, &rx, &ry);
    CHECK(lx > 0.0f && ly < 0.0f);
    CHECK(lx == -rx && ly == -ry);
    float convL = lx + ly / PORT_STEREO_CONVERGENCE_Z;
    float convR = rx + ry / PORT_STEREO_CONVERGENCE_Z;
    CHECK(convL > -1e-6f && convL < 1e-6f);
    CHECK(convR > -1e-6f && convR < 1e-6f);

    // Far plane (> convergenceZ) produces positive parallax: left shifts +NDC_y (left), right -NDC_y (right)
    float farZ = 50.0f;
    float farL = lx + ly / farZ;
    float farR = rx + ry / farZ;
    CHECK(farL > 0.0f && farR < 0.0f);

    // Near plane (< convergenceZ) produces negative parallax: left shifts -NDC_y (right), right +NDC_y (left)
    float nearZ = 2.0f;
    float nearL = lx + ly / nearZ;
    float nearR = rx + ry / nearZ;
    CHECK(nearL < 0.0f && nearR > 0.0f);

    // Slice recorder tracks active entries, ignores empty/inactive appends, and flags overflow
    PortStereoRecorder rec;
    uint32_t dummyBuf[4] = {0, 0, 0, 0};
    PortStereoRecorderReset(rec);
    CHECK(rec.count == 0 && !rec.active && !rec.overflow);
    CHECK(!PortStereoRecorderAdd(rec, dummyBuf, 4));
    rec.active = true;
    CHECK(!PortStereoRecorderAdd(rec, NULL, 4));
    CHECK(!PortStereoRecorderAdd(rec, dummyBuf, 0));
    CHECK(rec.count == 0 && !rec.overflow);
    for (unsigned i = 0; i < PortStereoRecorder::MAX_SLICES; i++) {
        CHECK(PortStereoRecorderAdd(rec, dummyBuf + (i % 4), i + 1));
        CHECK(rec.count == i + 1);
        CHECK(!rec.overflow);
    }
    CHECK(!PortStereoRecorderAdd(rec, dummyBuf, 8));
    CHECK(rec.overflow);
    CHECK(rec.count == PortStereoRecorder::MAX_SLICES);
    PortStereoRecorderReset(rec);
    CHECK(rec.count == 0 && !rec.active && !rec.overflow);

    printf("stereo_3ds: ok\n");
    return 0;
}
