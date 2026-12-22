#include "gyro_3ds.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;

const float kDegToRad = 3.14159265f / 180.0f;

// Upright handheld accelerometer reading (gravity along -Z in 3DS hardware frame).
const int kAccelUprightX = 0;
const int kAccelUprightY = 0;
const int kAccelUprightZ = -512;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

bool Near(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

float MakeNaN()
{
    volatile float zero = 0.0f;
    return zero / zero;
}

float MakeInf(float sign)
{
    volatile float zero = 0.0f;
    return sign / zero;
}

PortGyroConfig MakeConfig(int mode, int sensitivity, float coeff)
{
    PortGyroConfig cfg;
    cfg.mode = mode;
    cfg.sensitivity = sensitivity;
    cfg.rawToDpsCoeff = coeff;
    return cfg;
}

void DrainSettleFrames(PortGyroHostBackend *backend, float dtSec)
{
    backend->hwGyroX = 0;
    backend->hwGyroY = 0;
    backend->hwGyroZ = 0;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++)
        PortGyroSample(dtSec);
}

void TestOffModeAndInactiveGuards()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    CHECK(!state.hardwareEnabled);
    CHECK(!state.accelEnabled);
    CHECK(!state.suspended);
    CHECK(!state.upValid);
    CHECK(state.settleFrames == 0);
    CHECK(state.biasX == 0.0f);
    CHECK(state.biasY == 0.0f);
    CHECK(state.biasZ == 0.0f);
    CHECK(state.pendingYawRad == 0.0f);
    CHECK(state.pendingPitchRad == 0.0f);

    float yaw = 9.0f;
    float pitch = 9.0f;
    PortGyroConfig offCfg = MakeConfig(PORT_GYRO_OFF, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    state.hardwareEnabled = true;
    CHECK(!PortGyroStep(&state, offCfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                        &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Invalid mode values sanitize to OFF and emit zero delta.
    PortGyroConfig badModeCfg = MakeConfig(99, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    yaw = 5.0f;
    pitch = 5.0f;
    CHECK(!PortGyroStep(&state, badModeCfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                        &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Disabled hardware or suspended state blocks output even in aiming mode.
    PortGyroConfig aimCfg = MakeConfig(PORT_GYRO_AIMING, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    state.hardwareEnabled = false;
    yaw = 3.0f;
    pitch = 3.0f;
    CHECK(!PortGyroStep(&state, aimCfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                        &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    state.hardwareEnabled = true;
    state.suspended = true;
    yaw = 3.0f;
    pitch = 3.0f;
    CHECK(!PortGyroStep(&state, aimCfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                        &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Null output and state pointers must never crash the filter.
    CHECK(!PortGyroStep(NULL, aimCfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                        &pitch));
    state.suspended = false;
    CHECK(PortGyroStep(&state, aimCfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, NULL,
                       NULL));

    PortGyroHostResetForTest(NULL);
    CHECK(PortGyroGetMode() == PORT_GYRO_OFF);
    CHECK(PortGyroGetSensitivity() == PORT_GYRO_SENS_DEFAULT);
    PortGyroSetMode(-1);
    CHECK(PortGyroGetMode() == PORT_GYRO_OFF);
    PortGyroSetMode(PORT_GYRO_AIMING);
    CHECK(PortGyroGetMode() == PORT_GYRO_AIMING);
    PortGyroSetSensitivity(-5);
    CHECK(PortGyroGetSensitivity() == PORT_GYRO_SENS_MIN);
    PortGyroSetSensitivity(99);
    CHECK(PortGyroGetSensitivity() == PORT_GYRO_SENS_MAX);
}

void TestOrientationsAndRollRejection()
{
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);

    // 1. Upright orientation (screens vertical facing player): +Z is world up, -X pitches up, Y is roll.
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    float yaw = 0.0f;
    float pitch = 0.0f;

    // Pan left (+hwGyroZ) -> positive yaw (+Beta turns left), zero pitch.
    CHECK(PortGyroStep(&state, cfg, 0, 0, 515, 0, 0, -512, 0.02f, &yaw, &pitch));
    CHECK(Near(yaw, 50.0f * 0.02f * kDegToRad, 1e-6f));
    CHECK(pitch == 0.0f);

    // Pan right (-hwGyroZ) -> negative yaw (-Beta turns right), zero pitch.
    CHECK(PortGyroStep(&state, cfg, 0, 0, -515, 0, 0, -512, 0.02f, &yaw, &pitch));
    CHECK(Near(yaw, -50.0f * 0.02f * kDegToRad, 1e-6f));
    CHECK(pitch == 0.0f);

    // Tilt top backward toward player (-hwGyroX) -> positive pitch (+Alpha aims up), zero yaw.
    CHECK(PortGyroStep(&state, cfg, -415, 0, 0, 0, 0, -512, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f);
    CHECK(Near(pitch, 40.0f * 0.02f * kDegToRad, 1e-6f));

    // Tilt top forward away from player (+hwGyroX) -> negative pitch (-Alpha aims down), zero yaw.
    CHECK(PortGyroStep(&state, cfg, 415, 0, 0, 0, 0, -512, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f);
    CHECK(Near(pitch, -40.0f * 0.02f * kDegToRad, 1e-6f));

    // Rolling screen sideways (hwGyroY) must produce zero yaw and zero pitch when upright.
    CHECK(PortGyroStep(&state, cfg, 0, 800, 0, 0, 0, -512, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);
    CHECK(PortGyroStep(&state, cfg, 0, -800, 0, 0, 0, -512, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // 2. 45-degree handheld tilt: gravity along (0, -362, -362), world-up along (0, +0.7071, +0.7071).
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    // Pure world-vertical left turn splits equally across +hwGyroY and +hwGyroZ.
    const int comp = 364;  // sqrt(364^2 + 364^2) / 10 = 51.48 deg/s -> ~50 deg/s after deadband.
    CHECK(PortGyroStep(&state, cfg, 0, comp, comp, 0, -362, -362, 0.02f, &yaw, &pitch));
    float expectedYaw45 = (sqrtf((float)(comp * comp + comp * comp)) / 10.0f - 1.5f) * 0.02f * kDegToRad;
    CHECK(Near(yaw, expectedYaw45, 1e-5f));
    CHECK(pitch == 0.0f);

    // Pure screen roll around viewing axis (+hwGyroY, -hwGyroZ) cancels out completely.
    CHECK(PortGyroStep(&state, cfg, 0, 500, -500, 0, -362, -362, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Front/back pitch remains unaffected by the 45-degree holding tilt.
    CHECK(PortGyroStep(&state, cfg, -315, 0, 0, 0, -362, -362, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f);
    CHECK(Near(pitch, 30.0f * 0.02f * kDegToRad, 1e-6f));

    // 3. Flat on table: gravity along (0, -512, 0), world-up along (0, +1, 0).
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    CHECK(PortGyroStep(&state, cfg, 0, 515, 0, 0, -512, 0, 0.02f, &yaw, &pitch));
    CHECK(Near(yaw, 50.0f * 0.02f * kDegToRad, 1e-6f));
    CHECK(pitch == 0.0f);
    // Banking sideways (hwGyroZ) while flat rejects roll cleanly.
    CHECK(PortGyroStep(&state, cfg, 0, 0, 700, 0, -512, 0, 0.02f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // 4. Out-of-range accelerometer spikes (> 1.8 g) or zero samples leave gravity reference intact.
    const float prevUpX = state.upX;
    const float prevUpY = state.upY;
    const float prevUpZ = state.upZ;
    CHECK(PortGyroStep(&state, cfg, 0, 515, 0, 0, 0, -2000, 0.02f, &yaw, &pitch));
    CHECK(Near(state.upX, prevUpX, 1e-6f) && Near(state.upY, prevUpY, 1e-6f) && Near(state.upZ, prevUpZ, 1e-6f));
    CHECK(Near(yaw, 50.0f * 0.02f * kDegToRad, 1e-6f));
    CHECK(PortGyroStep(&state, cfg, 0, 515, 0, 0, 0, 0, 0.02f, &yaw, &pitch));
    CHECK(Near(state.upX, prevUpX, 1e-6f) && Near(state.upY, prevUpY, 1e-6f) && Near(state.upZ, prevUpZ, 1e-6f));
}

void TestCoeffDivisionAndFallback()
{
    CHECK(Near(PortGyroSanitizeCoeff(1.0f), 1.0f, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(14.375f), 14.375f, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(16.4f), 16.4f, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(100.0f), 100.0f, 1e-6f));

    CHECK(Near(PortGyroSanitizeCoeff(0.0f), PORT_GYRO_DEFAULT_COEFF, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(-14.375f), PORT_GYRO_DEFAULT_COEFF, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(0.999f), PORT_GYRO_DEFAULT_COEFF, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(100.001f), PORT_GYRO_DEFAULT_COEFF, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(MakeNaN()), PORT_GYRO_DEFAULT_COEFF, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(MakeInf(1.0f)), PORT_GYRO_DEFAULT_COEFF, 1e-6f));
    CHECK(Near(PortGyroSanitizeCoeff(MakeInf(-1.0f)), PORT_GYRO_DEFAULT_COEFF, 1e-6f));

    // Custom coefficient divides raw counts directly before deadband and radian conversion.
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 20.0f);
    float yaw = 0.0f;
    float pitch = 0.0f;
    CHECK(PortGyroStep(&state, cfg, 430, 999, 830, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.02f, &yaw,
                       &pitch));
    float expectedYaw = (830.0f / 20.0f - 1.5f) * 0.02f * kDegToRad;
    float expectedPitch = -((430.0f / 20.0f) - 1.5f) * 0.02f * kDegToRad;
    CHECK(Near(yaw, expectedYaw, 1e-6f));
    CHECK(Near(pitch, expectedPitch, 1e-6f));

    // Out-of-range and NaN coefficients fall back to the default 14.375 divisor.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig fallbackCfg = MakeConfig(PORT_GYRO_AIMING, 5, 0.0f);
    float yawZero = 0.0f;
    float pitchZero = 0.0f;
    CHECK(PortGyroStep(&state, fallbackCfg, -288, 0, 575, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.02f,
                       &yawZero, &pitchZero));

    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig nanCfg = MakeConfig(PORT_GYRO_AIMING, 5, MakeNaN());
    float yawNan = 0.0f;
    float pitchNan = 0.0f;
    CHECK(PortGyroStep(&state, nanCfg, -288, 0, 575, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.02f, &yawNan,
                       &pitchNan));

    float expectedFallbackYaw = (575.0f / PORT_GYRO_DEFAULT_COEFF - 1.5f) * 0.02f * kDegToRad;
    float expectedFallbackPitch = (288.0f / PORT_GYRO_DEFAULT_COEFF - 1.5f) * 0.02f * kDegToRad;
    CHECK(Near(yawZero, expectedFallbackYaw, 1e-6f));
    CHECK(Near(pitchZero, expectedFallbackPitch, 1e-6f));
    CHECK(Near(yawNan, expectedFallbackYaw, 1e-6f));
    CHECK(Near(pitchNan, expectedFallbackPitch, 1e-6f));
}

void TestSettleWindowAndBiasWarmup()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    state.settleFrames = PORT_GYRO_SETTLE_FRAMES;

    // Quiet settle frames emit zero delta while warming 3-axis bias and locking world-up.
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);
    float yaw = 1.0f;
    float pitch = 1.0f;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        CHECK(!PortGyroStep(&state, cfg, -20, 10, 20, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                            &pitch));
        CHECK(yaw == 0.0f && pitch == 0.0f);
        CHECK(state.settleFrames == PORT_GYRO_SETTLE_FRAMES - 1 - i);
    }
    CHECK(state.upValid);
    CHECK(Near(state.upZ, 1.0f, 1e-6f));
    CHECK(state.biasX < -0.1f && state.biasX > -0.2f);
    CHECK(state.biasY > 0.05f && state.biasY < 0.15f);
    CHECK(state.biasZ > 0.1f && state.biasZ < 0.2f);

    // Motion during settle frames suppresses output without poisoning bias.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    state.settleFrames = PORT_GYRO_SETTLE_FRAMES;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        CHECK(!PortGyroStep(&state, cfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                            &pitch));
        CHECK(yaw == 0.0f && pitch == 0.0f);
    }
    CHECK(state.biasX == 0.0f && state.biasY == 0.0f && state.biasZ == 0.0f);

    // First frame after settle emits live motion immediately.
    CHECK(PortGyroStep(&state, cfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                       &pitch));
    float expected = (50.0f - 1.5f) * 0.03f * kDegToRad;
    CHECK(Near(yaw, expected, 1e-6f));
    CHECK(Near(pitch, expected, 1e-6f));
}

void TestDeadbandAndBiasEmaConvergence()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);

    // Exact deadband boundary produces zero output on both signs.
    float yaw = 1.0f;
    float pitch = 1.0f;
    CHECK(PortGyroStep(&state, cfg, 15, 0, 15, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Soft deadband subtracts 1.5 deg/s continuously above the tremor threshold.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    CHECK(PortGyroStep(&state, cfg, 45, 0, 45, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.02f, &yaw, &pitch));
    float expected = (4.5f - 1.5f) * 0.02f * kDegToRad;
    CHECK(Near(yaw, expected, 1e-6f));
    CHECK(Near(pitch, -expected, 1e-6f));
    // Fast motion above 3 deg/s must not pull the bias tracker.
    CHECK(state.biasX == 0.0f && state.biasY == 0.0f && state.biasZ == 0.0f);

    // Constant resting drift below 3 deg/s converges 3-axis bias and silences output.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    for (int i = 0; i < 250; i++)
        CHECK(PortGyroStep(&state, cfg, -25, 15, 20, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.03f, &yaw,
                           &pitch));
    CHECK(Near(state.biasX, -2.5f, 0.02f));
    CHECK(Near(state.biasY, 1.5f, 0.02f));
    CHECK(Near(state.biasZ, 2.0f, 0.02f));
    CHECK(yaw == 0.0f && pitch == 0.0f);
}

void TestSpikeAndDtClamps()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);

    // Angular rate spikes clamp symmetrically to plus or minus 300 deg/s.
    float yaw = 0.0f;
    float pitch = 0.0f;
    CHECK(PortGyroStep(&state, cfg, 20000, 0, 20000, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.02f, &yaw,
                       &pitch));
    float maxAt20Ms = 300.0f * 0.02f * kDegToRad;
    CHECK(Near(yaw, maxAt20Ms, 1e-6f));
    CHECK(Near(pitch, -maxAt20Ms, 1e-6f));

    // Frame dt clamps to 0.05 seconds and rejects negative or NaN values.
    float yawLargeDt = 0.0f;
    float pitchLargeDt = 0.0f;
    CHECK(PortGyroStep(&state, cfg, 20000, 0, 20000, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.50f,
                       &yawLargeDt, &pitchLargeDt));
    float maxAt50Ms = 300.0f * 0.05f * kDegToRad;
    CHECK(Near(yawLargeDt, maxAt50Ms, 1e-6f));
    CHECK(Near(pitchLargeDt, -maxAt50Ms, 1e-6f));

    CHECK(PortGyroStep(&state, cfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, -0.05f, &yaw,
                       &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);
    CHECK(PortGyroStep(&state, cfg, -500, 0, 500, kAccelUprightX, kAccelUprightY, kAccelUprightZ, MakeNaN(), &yaw,
                       &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);
}

void TestSensitivityScaling()
{
    const int levels[5] = {0, 1, 5, 10, 20};
    const float expectedGain[5] = {0.2f, 0.2f, 1.0f, 2.0f, 2.0f};
    float outputs[5];

    for (int i = 0; i < 5; i++) {
        PortGyroState state;
        PortGyroStateReset(&state);
        state.hardwareEnabled = true;
        PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, levels[i], 10.0f);
        float yaw = 0.0f;
        float pitch = 0.0f;
        CHECK(PortGyroStep(&state, cfg, -515, 0, 515, kAccelUprightX, kAccelUprightY, kAccelUprightZ, 0.02f, &yaw,
                           &pitch));
        float expected = 50.0f * 0.02f * kDegToRad * expectedGain[i];
        CHECK(Near(yaw, expected, 1e-6f));
        CHECK(Near(pitch, expected, 1e-6f));
        outputs[i] = yaw;
    }

    CHECK(Near(outputs[0], outputs[1], 1e-6f));
    CHECK(Near(outputs[1] * 5.0f, outputs[2], 1e-6f));
    CHECK(Near(outputs[2] * 2.0f, outputs[3], 1e-6f));
    CHECK(Near(outputs[3], outputs[4], 1e-6f));
}

void TestRuntimeFovInvertOverwriteAndIdempotence()
{
    PortGyroHostBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 10.0f;
    backend.hwAccelX = kAccelUprightX;
    backend.hwAccelY = kAccelUprightY;
    backend.hwAccelZ = kAccelUprightZ;
    PortGyroHostResetForTest(&backend);

    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSetSensitivity(5);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.accelEnableCalls == 1 && backend.accelDisableCalls == 0);
    DrainSettleFrames(&backend, 0.02f);

    // Idle non-aiming frames overwrite pending motion rather than stockpiling deltas.
    backend.hwGyroX = -1000;
    backend.hwGyroZ = 1000;
    PortGyroSample(0.02f);
    PortGyroSample(0.02f);
    backend.hwGyroX = 0;
    backend.hwGyroZ = 0;
    PortGyroSample(0.02f);
    float beta = 1.0f;
    float alpha = 1.0f;
    CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);

    // Latest frame overwrites earlier unconsumed motion with a single frame delta.
    backend.hwGyroX = -1000;
    backend.hwGyroZ = 1000;
    PortGyroSample(0.02f);
    backend.hwGyroX = -315;
    backend.hwGyroZ = 515;
    PortGyroSample(0.02f);
    float refBeta = 50.0f * 0.02f * kDegToRad;
    float refAlpha = 30.0f * 0.02f * kDegToRad;
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(Near(beta, refBeta, 1e-6f));
    CHECK(Near(alpha, refAlpha, 1e-6f));

    // Repeated consumes within the same frame return false and zero delta.
    beta = 2.0f;
    alpha = 2.0f;
    CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);
    CHECK(!PortGyroConsumeTurretDelta(false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);

    // FOV scaling halves motion at 35 degrees and clamps extremes cleanly.
    const float testFovs[5] = {35.0f, 14.0f, 1.0f, 200.0f, MakeNaN()};
    const float expectedScales[5] = {35.0f / 70.0f, 14.0f / 70.0f, 5.0f / 70.0f, 120.0f / 70.0f, 1.0f};
    for (int i = 0; i < 5; i++) {
        backend.hwGyroX = -315;
        backend.hwGyroZ = 515;
        PortGyroSample(0.02f);
        CHECK(PortGyroConsumeAimDelta(testFovs[i], false, false, &beta, &alpha));
        CHECK(Near(beta, refBeta * expectedScales[i], 1e-6f));
        CHECK(Near(alpha, refAlpha * expectedScales[i], 1e-6f));
    }

    // Invert X and Y flags negate each aim axis independently.
    const bool invX[4] = {false, true, false, true};
    const bool invY[4] = {false, false, true, true};
    for (int i = 0; i < 4; i++) {
        backend.hwGyroX = -315;
        backend.hwGyroZ = 515;
        PortGyroSample(0.02f);
        CHECK(PortGyroConsumeAimDelta(70.0f, invX[i], invY[i], &beta, &alpha));
        CHECK(Near(beta, invX[i] ? -refBeta : refBeta, 1e-6f));
        CHECK(Near(alpha, invY[i] ? -refAlpha : refAlpha, 1e-6f));
    }

    // Turret consumption applies inversions directly without FOV zoom scaling and clears pending state.
    for (int i = 0; i < 4; i++) {
        backend.hwGyroX = -315;
        backend.hwGyroZ = 515;
        PortGyroSample(0.02f);
        float yaw = 0.0f;
        float pitch = 0.0f;
        CHECK(PortGyroConsumeTurretDelta(invX[i], invY[i], &yaw, &pitch));
        CHECK(Near(yaw, invX[i] ? -refBeta : refBeta, 1e-6f));
        CHECK(Near(pitch, invY[i] ? -refAlpha : refAlpha, 1e-6f));
        CHECK(!PortGyroConsumeTurretDelta(invX[i], invY[i], &yaw, &pitch));
        CHECK(yaw == 0.0f && pitch == 0.0f);
    }

    PortGyroShutdown();
    CHECK(backend.enableCalls == backend.disableCalls);
    CHECK(backend.accelEnableCalls == backend.accelDisableCalls);
}

void TestHardwareTransitionPairing()
{
    // Exhaustively check the pure refcount transition table across all boolean inputs.
    for (int cur = 0; cur <= 1; cur++) {
        for (int mode = 0; mode <= 1; mode++) {
            for (int play = 0; play <= 1; play++) {
                for (int susp = 0; susp <= 1; susp++) {
                    for (int exitFlag = 0; exitFlag <= 1; exitFlag++) {
                        bool want = (mode == PORT_GYRO_AIMING) && (play != 0) && (susp == 0) && (exitFlag == 0);
                        int expected = 0;
                        if (want && cur == 0)
                            expected = 1;
                        else if (!want && cur != 0)
                            expected = -1;
                        CHECK(PortGyroDesiredHardwareTransition(cur != 0, mode, play != 0, susp != 0, exitFlag != 0) ==
                              expected);
                    }
                }
            }
        }
    }

    // Exercise full gameplay, menu, suspend, resume, mode toggle, and exit transitions.
    PortGyroHostBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 14.375f;
    backend.hwAccelX = kAccelUprightX;
    backend.hwAccelY = kAccelUprightY;
    backend.hwAccelZ = kAccelUprightZ;
    PortGyroHostResetForTest(&backend);

    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 0 && backend.disableCalls == 0);
    CHECK(backend.accelEnableCalls == 0 && backend.accelDisableCalls == 0);

    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 0 && backend.disableCalls == 0);

    PortGyroSyncActive(true);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.accelEnableCalls == 1 && backend.accelDisableCalls == 0);

    PortGyroSyncActive(false);
    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 1);
    CHECK(backend.accelEnableCalls == 1 && backend.accelDisableCalls == 1);

    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 1);
    CHECK(backend.accelEnableCalls == 2 && backend.accelDisableCalls == 1);

    PortGyroSuspend();
    PortGyroSuspend();
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 2);
    CHECK(backend.accelEnableCalls == 2 && backend.accelDisableCalls == 2);

    // Syncing gameplay while suspended must not re-enable hardware early.
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 2);

    // Resume clears suspension and waits for gameplay sync before enabling hardware.
    PortGyroOnResumeFrame();
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 2);
    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 2);

    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 3 && backend.disableCalls == 2);
    CHECK(backend.accelEnableCalls == 3 && backend.accelDisableCalls == 2);

    // Re-enabling after resume enforces the four-frame settle window cleanly.
    backend.hwGyroX = -575;
    backend.hwGyroZ = 575;
    float beta = 0.0f;
    float alpha = 0.0f;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        PortGyroSample(0.02f);
        CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    }
    PortGyroSample(0.02f);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta > 0.0f && alpha > 0.0f);

    // Switching mode to OFF disables hardware immediately without waiting for sync.
    PortGyroSetMode(PORT_GYRO_OFF);
    CHECK(backend.enableCalls == 3 && backend.disableCalls == 3);
    CHECK(backend.accelEnableCalls == 3 && backend.accelDisableCalls == 3);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 3 && backend.disableCalls == 3);

    // Re-enabling and shutting down pairs every enable with an exact disable.
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 3);
    PortGyroShutdown();
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 4);
    CHECK(backend.accelEnableCalls == 4 && backend.accelDisableCalls == 4);

    // Post-shutdown calls must never re-enable or double-disable sensor hardware.
    PortGyroShutdown();
    PortGyroSuspend();
    PortGyroOnResumeFrame();
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 4);
    CHECK(backend.accelEnableCalls == 4 && backend.accelDisableCalls == 4);

    // Failed gyroscope enable never issues an unmatched disable or enables accelerometer.
    memset(&backend, 0, sizeof(backend));
    backend.enableShouldFail = true;
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.accelEnableCalls == 0 && backend.accelDisableCalls == 0);
    PortGyroSuspend();
    PortGyroShutdown();
    CHECK(backend.disableCalls == 0 && backend.accelDisableCalls == 0);

    // Failed accelerometer enable falls back to upright handheld default without unmatched accel disable.
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 10.0f;
    backend.accelEnableShouldFail = true;
    backend.hwAccelY = -512;  // Ignored because accel failed to enable.
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    DrainSettleFrames(&backend, 0.02f);
    backend.hwGyroX = -315;
    backend.hwGyroZ = 515;
    PortGyroSample(0.02f);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta > 0.0f && alpha > 0.0f);
    PortGyroShutdown();
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 1);
    CHECK(backend.accelEnableCalls == 1 && backend.accelDisableCalls == 0);

    // Failed coefficient lookup falls back to 14.375 deg/s per count.
    memset(&backend, 0, sizeof(backend));
    backend.coeffShouldFail = true;
    backend.rawToDpsCoeff = 50.0f;
    backend.hwAccelX = kAccelUprightX;
    backend.hwAccelY = kAccelUprightY;
    backend.hwAccelZ = kAccelUprightZ;
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    DrainSettleFrames(&backend, 0.02f);
    backend.hwGyroX = 0;
    backend.hwGyroZ = 575;
    PortGyroSample(0.02f);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(Near(beta, (575.0f / PORT_GYRO_DEFAULT_COEFF - 1.5f) * 0.02f * kDegToRad, 1e-6f));
    PortGyroShutdown();
    CHECK(backend.enableCalls == backend.disableCalls);
    CHECK(backend.accelEnableCalls == backend.accelDisableCalls);
}

// Run one frame as the platform loop does: advance time, sync power, then sample.
void CaptureFrames(PortGyroHostBackend *backend, int frames, unsigned frameMs)
{
    for (int i = 0; i < frames; i++) {
        backend->nowMs += frameMs;
        PortGyroSyncActive(true);
        PortGyroSample((float)frameMs * 0.001f);
    }
}

void TestCapture()
{
    PortGyroHostBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 14.375f;
    backend.hwGyroX = -24;
    backend.hwGyroY = -17;
    backend.hwGyroZ = 1024;
    backend.hwAccelX = kAccelUprightX;
    backend.hwAccelY = kAccelUprightY;
    backend.hwAccelZ = kAccelUprightZ;

    // With gyro aiming off, a capture powers both sensors but never moves the aim.
    PortGyroHostResetForTest(&backend);
    CaptureFrames(&backend, 5, 33);
    CHECK(backend.enableCalls == 0 && backend.captureLines == 0);
    PortGyroCaptureStart(2);
    CHECK(PortGyroCaptureActive());
    CaptureFrames(&backend, 30, 33);
    CHECK(backend.enableCalls == 1 && backend.accelEnableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.captureStarts == 1 && backend.captureLines == 30 && backend.captureSummaries == 0);
    CHECK(strstr(backend.captureText, "gyro cap: t=990 dt=33 n=1 g=-24,-17,1024 ") != NULL);
    CHECK(strstr(backend.captureText, " a=0,0,-512 dps=-1.67,-1.18,71.23 ") != NULL);
    CHECK(PortGyroGetMode() == PORT_GYRO_OFF);
    float beta = 1.0f;
    float alpha = 1.0f;
    CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);

    // The capture ends by itself, writes one summary, and powers both sensors down.
    CaptureFrames(&backend, 60, 33);
    CHECK(!PortGyroCaptureActive());
    CHECK(backend.captureSummaries == 1);
    CHECK(strstr(backend.captureText, "sensors=off") != NULL);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 1);
    CHECK(backend.accelEnableCalls == 1 && backend.accelDisableCalls == 1);
    const int linesAfterEnd = backend.captureLines;
    CaptureFrames(&backend, 10, 33);
    CHECK(backend.captureLines == linesAfterEnd && backend.enableCalls == 1);
    PortGyroCaptureStop();
    CHECK(backend.captureSummaries == 1);

    // With gyro aiming on, a capture restarts the filter and aim deltas still reach the camera.
    PortGyroSetMode(PORT_GYRO_AIMING);
    CaptureFrames(&backend, 10, 33);
    CHECK(backend.enableCalls == 2);
    PortGyroCaptureStart(1);
    CHECK(backend.disableCalls == 2 && backend.accelDisableCalls == 2);
    CaptureFrames(&backend, 5, 33);
    CHECK(backend.enableCalls == 3 && strstr(backend.captureText, " b=0.00,0.00,0.00 ") != NULL);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CaptureFrames(&backend, 40, 33);
    CHECK(!PortGyroCaptureActive() && backend.captureSummaries == 2);
    CHECK(strstr(backend.captureText, "sensors=kept") != NULL);
    CHECK(backend.enableCalls == 3 && backend.disableCalls == 2);

    // Suspending powers the sensors down during a capture, and resuming continues it.
    PortGyroSetMode(PORT_GYRO_OFF);
    PortGyroCaptureStart(10);
    CaptureFrames(&backend, 5, 33);
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 3);
    PortGyroSuspend();
    CHECK(backend.disableCalls == 4 && backend.accelDisableCalls == 4);
    PortGyroOnResumeFrame();
    CaptureFrames(&backend, 5, 33);
    CHECK(PortGyroCaptureActive() && backend.enableCalls == 5);

    // Starting again closes the running capture with its own summary.
    const int summaries = backend.captureSummaries;
    PortGyroCaptureStart(10);
    CHECK(PortGyroCaptureActive() && backend.captureSummaries == summaries + 1);
    PortGyroCaptureStop();
    CHECK(backend.disableCalls == 5 && backend.accelDisableCalls == 5);

    // Fast frames share lines, and the longest capture stays inside the line limit.
    backend.captureLines = 0;
    PortGyroCaptureStart(100000);
    CaptureFrames(&backend, 600, 10);
    CHECK(backend.captureLines <= 201 && backend.captureLines >= 199);
    CaptureFrames(&backend, 160 * 40, 25);
    CHECK(!PortGyroCaptureActive());
    CHECK(backend.captureLines == PORT_GYRO_CAPTURE_MAX_LINES);
    PortGyroCaptureStart(0);
    CHECK(!PortGyroCaptureActive());
    PortGyroShutdown();
    CHECK(backend.enableCalls == backend.disableCalls);
    CHECK(backend.accelEnableCalls == backend.accelDisableCalls);

    // Ring positions wrap at 32 entries; an unknown previous position yields one sample.
    CHECK(PortGyroRingNewSamples(-1, 7) == 1);
    CHECK(PortGyroRingNewSamples(7, 7) == 0);
    CHECK(PortGyroRingNewSamples(7, 10) == 3);
    CHECK(PortGyroRingNewSamples(30, 2) == 4);
}

}  // namespace

int main()
{
    TestOffModeAndInactiveGuards();
    TestOrientationsAndRollRejection();
    TestCoeffDivisionAndFallback();
    TestSettleWindowAndBiasWarmup();
    TestDeadbandAndBiasEmaConvergence();
    TestSpikeAndDtClamps();
    TestSensitivityScaling();
    TestRuntimeFovInvertOverwriteAndIdempotence();
    TestHardwareTransitionPairing();
    TestCapture();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("gyro_3ds: all checks passed\n");
    return 0;
}
