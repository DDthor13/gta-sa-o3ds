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

static bool ApproxEqual(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

// Simulate linear off-axis clip-space shift from the 3D vertex shaders.
static float SimShader3DClipShift(float w, const float stereoParams[4], bool stereoInfinity)
{
    float sx = stereoParams[0];
    float sy = stereoInfinity ? 0.0f : stereoParams[1];
    return w * sx + sy;
}

static float SimShader3DNdcShift(float w, const float stereoParams[4], bool stereoInfinity)
{
    return SimShader3DClipShift(w, stereoParams, stereoInfinity) / w;
}

// Simulate depth recovery, optical infinity override, and stereo gate in the Im2D vertex shader.
static float SimShaderIm2DNdcShift(float zBufferVal, float nearPlane, float farPlane, float zGate,
                                   const float stereoParams[4], bool stereoInfinity)
{
    if (zGate >= zBufferVal)
        return 0.0f;
    float invNear = 1.0f / nearPlane;
    float invFar = 1.0f / farPlane;
    float scale = -(invNear - invFar);
    float invZ = zBufferVal * scale + invNear;
    if (invFar > invZ)
        invZ = invFar;
    if (stereoInfinity)
        invZ = 0.0f;
    return invZ * stereoParams[1] + stereoParams[0];
}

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

    // Verify interior and close-aim camera context convergence plane selection
    CHECK(ApproxEqual(PortStereoConvergenceForContext(false, false), 2.8f, 1e-6f));
    CHECK(ApproxEqual(PortStereoConvergenceForContext(true, false), 2.0f, 1e-6f));
    CHECK(ApproxEqual(PortStereoConvergenceForContext(false, true), 2.0f, 1e-6f));
    CHECK(ApproxEqual(PortStereoConvergenceForContext(true, true), 2.0f, 1e-6f));

    // Uniform packing across Left/Right/Mono and linear off-axis stereo shift
    float packL[4], packR[4], packM[4];
    PortStereoPackUniform(lx, ly, packL);
    PortStereoPackUniform(rx, ry, packR);
    PortStereoPackUniform(0.0f, 0.0f, packM);
    CHECK(ApproxEqual(packL[0], PORT_STEREO_MAX_NDC_SHIFT, 1e-6f));
    CHECK(ApproxEqual(packL[1], -PORT_STEREO_MAX_NDC_SHIFT * 2.8f, 1e-6f));
    CHECK(packL[2] == 0.0f && packL[3] == 0.0f);
    CHECK(ApproxEqual(packR[0], -PORT_STEREO_MAX_NDC_SHIFT, 1e-6f));
    CHECK(ApproxEqual(packR[1], PORT_STEREO_MAX_NDC_SHIFT * 2.8f, 1e-6f));
    CHECK(packR[2] == 0.0f && packR[3] == 0.0f);
    CHECK(packM[0] == 0.0f && packM[1] == 0.0f && packM[2] == 0.0f && packM[3] == 0.0f);

    // Close foreground w = 1.0m follows exact linear off-axis formula without clamping distortion
    const float expectedNear1m = PORT_STEREO_MAX_NDC_SHIFT * (1.0f - 2.8f / 1.0f);
    CHECK(ApproxEqual(SimShader3DNdcShift(1.0f, packL, false), expectedNear1m, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(1.0f, packR, false), -expectedNear1m, 1e-6f));
    CHECK(SimShader3DNdcShift(1.0f, packM, false) == 0.0f);

    // Interior/close-aim convergence 2.0m zeros shift at 2.0m and preserves linear foreground shift
    float closeLx = 0.0f, closeLy = 0.0f, closeRx = 0.0f, closeRy = 0.0f;
    float closeConvZ = PortStereoConvergenceForContext(true, false);
    PortStereoEyeParams(1.0f, -1, PORT_STEREO_MAX_NDC_SHIFT, closeConvZ, &closeLx, &closeLy);
    PortStereoEyeParams(1.0f, 1, PORT_STEREO_MAX_NDC_SHIFT, closeConvZ, &closeRx, &closeRy);
    float packCloseL[4], packCloseR[4];
    PortStereoPackUniform(closeLx, closeLy, packCloseL);
    PortStereoPackUniform(closeRx, closeRy, packCloseR);
    const float expectedClose1m = PORT_STEREO_MAX_NDC_SHIFT * (1.0f - 2.0f / 1.0f);
    CHECK(ApproxEqual(SimShader3DNdcShift(1.0f, packCloseL, false), expectedClose1m, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(1.0f, packCloseR, false), -expectedClose1m, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(closeConvZ, packCloseL, false), 0.0f, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(closeConvZ, packCloseR, false), 0.0f, 1e-6f));

    // Verify zero stereo shift at exact 2.8m outdoor convergence plane distance
    CHECK(ApproxEqual(SimShader3DNdcShift(2.8f, packL, false), 0.0f, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(2.8f, packR, false), 0.0f, 1e-6f));
    CHECK(SimShader3DNdcShift(2.8f, packM, false) == 0.0f);

    // Verify symmetric positive parallax on far geometry at 100.0m distance
    const float expectedFar = PORT_STEREO_MAX_NDC_SHIFT * (1.0f - 2.8f / 100.0f);
    CHECK(ApproxEqual(SimShader3DNdcShift(100.0f, packL, false), expectedFar, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(100.0f, packR, false), -expectedFar, 1e-6f));
    CHECK(SimShader3DNdcShift(100.0f, packM, false) == 0.0f);

    // Skybox infinity flag at 30m geometry receives full infinity disparity
    CHECK(ApproxEqual(SimShader3DNdcShift(30.0f, packL, true), PORT_STEREO_MAX_NDC_SHIFT, 1e-6f));
    CHECK(ApproxEqual(SimShader3DNdcShift(30.0f, packR, true), -PORT_STEREO_MAX_NDC_SHIFT, 1e-6f));
    CHECK(SimShader3DNdcShift(30.0f, packM, true) == 0.0f);

    // Linear clip-space shift is strictly continuous across w = +0.01, 0, -0.01 (no w <= 0 jump)
    float crossPosL = SimShader3DClipShift(0.01f, packL, false);
    float crossZeroL = SimShader3DClipShift(0.0f, packL, false);
    float crossNegL = SimShader3DClipShift(-0.01f, packL, false);
    CHECK(ApproxEqual(crossPosL - crossZeroL, 0.01f * packL[0], 1e-6f));
    CHECK(ApproxEqual(crossZeroL - crossNegL, 0.01f * packL[0], 1e-6f));
    CHECK(ApproxEqual(crossZeroL, packL[1], 1e-6f));
    float crossPosR = SimShader3DClipShift(0.01f, packR, false);
    float crossZeroR = SimShader3DClipShift(0.0f, packR, false);
    float crossNegR = SimShader3DClipShift(-0.01f, packR, false);
    CHECK(ApproxEqual(crossPosR - crossZeroR, 0.01f * packR[0], 1e-6f));
    CHECK(ApproxEqual(crossZeroR - crossNegR, 0.01f * packR[0], 1e-6f));
    CHECK(ApproxEqual(crossZeroR, packR[1], 1e-6f));

    // Behind-camera vertices (w <= 0) follow exact linear clip-space projection
    float behindW[3] = {0.0f, -0.5f, -2.0f};
    for (int i = 0; i < 3; i++) {
        float w = behindW[i];
        float expectedL = w * packL[0] + packL[1];
        float expectedR = w * packR[0] + packR[1];
        float actualL = SimShader3DClipShift(w, packL, false);
        float actualR = SimShader3DClipShift(w, packR, false);
        CHECK(actualL < 0.0f && actualR > 0.0f);
        CHECK(ApproxEqual(actualL, expectedL, 1e-6f));
        CHECK(ApproxEqual(actualR, expectedR, 1e-6f));
        CHECK(SimShader3DClipShift(w, packM, false) == 0.0f);
    }
    // Edge spanning foreground (w = 1m) to behind camera (w = -2m) matches exact linear clip at near plane
    float wFront = 1.0f;
    float wBack = -2.0f;
    float wNear = 0.9f;
    float clipT = (wFront - wNear) / (wFront - wBack);
    float nearDeltaL = (1.0f - clipT) * SimShader3DClipShift(wFront, packL, false) +
                       clipT * SimShader3DClipShift(wBack, packL, false);
    float nearDeltaR = (1.0f - clipT) * SimShader3DClipShift(wFront, packR, false) +
                       clipT * SimShader3DClipShift(wBack, packR, false);
    CHECK(ApproxEqual(nearDeltaL, SimShader3DClipShift(wNear, packL, false), 1e-6f));
    CHECK(ApproxEqual(nearDeltaR, SimShader3DClipShift(wNear, packR, false), 1e-6f));
    CHECK(nearDeltaL / wNear < 0.0f && nearDeltaR / wNear > 0.0f);
    // Skybox infinity behind camera preserves linear infinity disparity without sign inversion
    CHECK(ApproxEqual(SimShader3DClipShift(-2.0f, packL, true), -2.0f * packL[0], 1e-6f));
    CHECK(ApproxEqual(SimShader3DClipShift(-2.0f, packR, true), -2.0f * packR[0], 1e-6f));
    CHECK(SimShader3DClipShift(-2.0f, packM, true) == 0.0f);

    // Im2D screen-depth recovery, stereoInfinity override, and zGate protection for HUD/offscreen
    const float nearClip = 0.9f;
    const float farClip = 1500.0f;
    const float zGate = 0.005f;
    CHECK(SimShaderIm2DNdcShift(0.0f, nearClip, farClip, zGate, packL, false) == 0.0f);
    CHECK(SimShaderIm2DNdcShift(0.0f, nearClip, farClip, zGate, packL, true) == 0.0f);
    CHECK(SimShaderIm2DNdcShift(0.005f, nearClip, farClip, zGate, packL, false) == 0.0f);
    CHECK(SimShaderIm2DNdcShift(0.5f, nearClip, farClip, 2.0f, packL, true) == 0.0f);
    float depths[5] = {1.0f, 2.8f, 5.0f, 100.0f, 1485.0f};
    for (int i = 0; i < 5; i++) {
        float d = depths[i];
        float zBuf = (d - nearClip) * farClip / ((farClip - nearClip) * d);
        CHECK(ApproxEqual(SimShaderIm2DNdcShift(zBuf, nearClip, farClip, zGate, packL, false),
                          SimShader3DNdcShift(d, packL, false), 1e-5f));
        CHECK(ApproxEqual(SimShaderIm2DNdcShift(zBuf, nearClip, farClip, zGate, packR, false),
                          SimShader3DNdcShift(d, packR, false), 1e-5f));
        CHECK(SimShaderIm2DNdcShift(zBuf, nearClip, farClip, zGate, packM, false) == 0.0f);
    }
    // Celestial Im2D sprites with stereoInfinity receive exact infinity disparity matching 3D skybox
    CHECK(ApproxEqual(SimShaderIm2DNdcShift(0.99f, nearClip, farClip, zGate, packL, true),
                      SimShader3DNdcShift(30.0f, packL, true), 1e-6f));
    CHECK(ApproxEqual(SimShaderIm2DNdcShift(0.99f, nearClip, farClip, zGate, packR, true),
                      SimShader3DNdcShift(30.0f, packR, true), 1e-6f));
    CHECK(SimShaderIm2DNdcShift(0.99f, nearClip, farClip, zGate, packM, true) == 0.0f);

    // Slice recorder capacity bumped to 128, tracks active entries, and flags overflow
    CHECK(PortStereoRecorder::MAX_SLICES == 128);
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

    // Multi-pass Core 2 command slices (roads then buildings/far LODs) record disjointly for right-eye replay.
    uint32_t farPool[64];
    rec.active = true;
    CHECK(PortStereoRecorderAdd(rec, dummyBuf, 4));
    CHECK(PortStereoRecorderAdd(rec, farPool + 0, 12));
    CHECK(PortStereoRecorderAdd(rec, dummyBuf + 1, 6));
    CHECK(PortStereoRecorderAdd(rec, farPool + 16, 20));
    CHECK(rec.count == 4 && !rec.overflow);
    CHECK(rec.slices[1].cmdPtr == farPool + 0 && rec.slices[1].words == 12);
    CHECK(rec.slices[3].cmdPtr == farPool + 16 && rec.slices[3].words == 20);
    PortStereoRecorderReset(rec);

    // Verify CPU-premultiplied MVP matches two-stage projection * (modelview * pos), fog depth, and stereo shift.
    {
        const float nearP = 0.9f;
        const float farP = 1200.0f;
        const float range = farP - nearP;
        const float recipVwX = 1.15f;
        const float recipVwY = 1.7320508f;
        const float viewOffX = 0.02f;
        const float viewOffY = -0.01f;
        const float zBias = -0.00025f;
        const float d3dX[4] = {recipVwX, 0.0f, viewOffX * recipVwX, -(viewOffX * recipVwX)};
        const float d3dY[4] = {0.0f, recipVwY, viewOffY * recipVwY, -(viewOffY * recipVwY)};
        const float d3dZ[4] = {0.0f, 0.0f, farP / range, -(farP / range) * nearP};
        const float d3dW[4] = {0.0f, 0.0f, 1.0f, 0.0f};
        float proj[4][4] = {
            {d3dY[0], d3dY[1], d3dY[2], d3dY[3]},
            {-d3dX[0], -d3dX[1], -d3dX[2], -d3dX[3]},
            {d3dZ[0] - d3dW[0], d3dZ[1] - d3dW[1], d3dZ[2] - d3dW[2] - zBias, d3dZ[3] - d3dW[3]},
            {d3dW[0], d3dW[1], d3dW[2], d3dW[3]},
        };
        const float mv[3][4] = {
            {0.8660254f, -0.25f, 0.4330127f, -12.5f},
            {0.5f, 0.4330127f, -0.75f, 4.25f},
            {0.0f, 0.8660254f, 0.5f, 22.0f},
        };
        float mvp[4][4];
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 4; j++) {
                mvp[i][j] = proj[i][0] * mv[0][j] + proj[i][1] * mv[1][j] + proj[i][2] * mv[2][j] +
                            (j == 3 ? proj[i][3] : 0.0f);
            }
        }
        for (int j = 0; j < 4; j++)
            mvp[3][j] = mv[2][j];

        const float fogStart = 120.0f;
        const float fogScale = 1.0f / (farP - fogStart);
        const float fogOffset = -fogStart * fogScale;
        const float testPts[5][3] = {
            {0.0f, -24.0f, -2.0f},
            {2.5f, -19.6299f, 0.0f},
            {15.0f, 100.0f, 20.0f},
            {-40.0f, 800.0f, 400.0f},
            {3.0f, -35.0f, -10.0f},
        };
        for (int p = 0; p < 5; p++) {
            const float v[4] = {testPts[p][0], testPts[p][1], testPts[p][2], 1.0f};
            float view[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            for (int i = 0; i < 3; i++)
                view[i] = mv[i][0] * v[0] + mv[i][1] * v[1] + mv[i][2] * v[2] + mv[i][3];
            float clipTwoStage[4];
            float clipMvp[4];
            for (int i = 0; i < 4; i++) {
                clipTwoStage[i] =
                    proj[i][0] * view[0] + proj[i][1] * view[1] + proj[i][2] * view[2] + proj[i][3] * view[3];
                clipMvp[i] = mvp[i][0] * v[0] + mvp[i][1] * v[1] + mvp[i][2] * v[2] + mvp[i][3] * v[3];
                CHECK(ApproxEqual(clipMvp[i], clipTwoStage[i], 1e-3f));
            }
            // Perspective clip w matches positive forward view z exactly for fog and stereoscopic shift.
            CHECK(ApproxEqual(clipMvp[3], view[2], 1e-5f));
            float fogView = view[2] * fogScale + fogOffset;
            float fogClipW = clipMvp[3] * fogScale + fogOffset;
            CHECK(ApproxEqual(fogClipW, fogView, 1e-6f));
            CHECK(ApproxEqual(SimShader3DClipShift(clipMvp[3], packL, false),
                              SimShader3DClipShift(clipTwoStage[3], packL, false), 1e-5f));
            CHECK(ApproxEqual(SimShader3DClipShift(clipMvp[3], packR, false),
                              SimShader3DClipShift(clipTwoStage[3], packR, false), 1e-5f));
            CHECK(ApproxEqual(SimShader3DClipShift(clipMvp[3], packL, true),
                              SimShader3DClipShift(clipTwoStage[3], packL, true), 1e-5f));
        }
    }

    printf("stereo_3ds: ok\n");
    return 0;
}
