#include "gyro_3ds.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

int failures;

const float kDegToRad = 3.14159265f / 180.0f;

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
    backend->rawX = 0;
    backend->rawY = 0;
    backend->rawZ = 0;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++)
        PortGyroSample(dtSec);
}

void TestOffModeAndInactiveGuards()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    CHECK(!state.hardwareEnabled);
    CHECK(!state.suspended);
    CHECK(state.settleFrames == 0);
    CHECK(state.biasY == 0.0f);
    CHECK(state.biasZ == 0.0f);
    CHECK(state.pendingYawRad == 0.0f);
    CHECK(state.pendingPitchRad == 0.0f);

    float yaw = 9.0f;
    float pitch = 9.0f;
    PortGyroConfig offCfg = MakeConfig(PORT_GYRO_OFF, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    state.hardwareEnabled = true;
    CHECK(!PortGyroStep(&state, offCfg, 100, 500, 500, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Invalid mode values sanitize to OFF and emit zero delta.
    PortGyroConfig badModeCfg = MakeConfig(99, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    yaw = 5.0f;
    pitch = 5.0f;
    CHECK(!PortGyroStep(&state, badModeCfg, 0, 500, 500, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Disabled hardware or suspended state blocks output even in aiming mode.
    PortGyroConfig aimCfg = MakeConfig(PORT_GYRO_AIMING, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    state.hardwareEnabled = false;
    yaw = 3.0f;
    pitch = 3.0f;
    CHECK(!PortGyroStep(&state, aimCfg, 0, 500, 500, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    state.hardwareEnabled = true;
    state.suspended = true;
    yaw = 3.0f;
    pitch = 3.0f;
    CHECK(!PortGyroStep(&state, aimCfg, 0, 500, 500, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Null output and state pointers must never crash the filter.
    CHECK(!PortGyroStep(NULL, aimCfg, 0, 500, 500, 0.03f, &yaw, &pitch));
    state.suspended = false;
    CHECK(PortGyroStep(&state, aimCfg, 0, 500, 500, 0.03f, NULL, NULL));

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
    CHECK(PortGyroStep(&state, cfg, 999, -430, 830, 0.02f, &yaw, &pitch));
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
    CHECK(PortGyroStep(&state, fallbackCfg, 0, 288, 575, 0.02f, &yawZero, &pitchZero));

    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig nanCfg = MakeConfig(PORT_GYRO_AIMING, 5, MakeNaN());
    float yawNan = 0.0f;
    float pitchNan = 0.0f;
    CHECK(PortGyroStep(&state, nanCfg, 0, 288, 575, 0.02f, &yawNan, &pitchNan));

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

    // Quiet settle frames emit zero delta while warming the zero-bias estimate.
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);
    float yaw = 1.0f;
    float pitch = 1.0f;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        CHECK(!PortGyroStep(&state, cfg, 0, -20, 20, 0.03f, &yaw, &pitch));
        CHECK(yaw == 0.0f && pitch == 0.0f);
        CHECK(state.settleFrames == PORT_GYRO_SETTLE_FRAMES - 1 - i);
    }
    CHECK(state.biasZ > 0.1f && state.biasZ < 0.2f);
    CHECK(state.biasY < -0.1f && state.biasY > -0.2f);

    // Motion during settle frames still suppresses output without poisoning bias.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    state.settleFrames = PORT_GYRO_SETTLE_FRAMES;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        CHECK(!PortGyroStep(&state, cfg, 0, 500, 500, 0.03f, &yaw, &pitch));
        CHECK(yaw == 0.0f && pitch == 0.0f);
    }
    CHECK(state.biasY == 0.0f);
    CHECK(state.biasZ == 0.0f);

    // First frame after settle emits live motion immediately.
    CHECK(PortGyroStep(&state, cfg, 0, 500, 500, 0.03f, &yaw, &pitch));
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
    CHECK(PortGyroStep(&state, cfg, 0, -15, 15, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Soft deadband subtracts 1.5 deg/s continuously above the tremor threshold.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    CHECK(PortGyroStep(&state, cfg, 0, -45, 45, 0.02f, &yaw, &pitch));
    float expected = (4.5f - 1.5f) * 0.02f * kDegToRad;
    CHECK(Near(yaw, expected, 1e-6f));
    CHECK(Near(pitch, -expected, 1e-6f));
    // Fast motion above 3 deg/s must not pull the bias tracker.
    CHECK(state.biasY == 0.0f && state.biasZ == 0.0f);

    // Constant resting drift below 3 deg/s converges bias and silences output.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    for (int i = 0; i < 250; i++)
        CHECK(PortGyroStep(&state, cfg, 0, -25, 20, 0.03f, &yaw, &pitch));
    CHECK(Near(state.biasZ, 2.0f, 0.02f));
    CHECK(Near(state.biasY, -2.5f, 0.02f));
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
    CHECK(PortGyroStep(&state, cfg, 0, -20000, 20000, 0.02f, &yaw, &pitch));
    float maxAt20Ms = 300.0f * 0.02f * kDegToRad;
    CHECK(Near(yaw, maxAt20Ms, 1e-6f));
    CHECK(Near(pitch, -maxAt20Ms, 1e-6f));

    // Frame dt clamps to 0.05 seconds and rejects negative or NaN values.
    float yawLargeDt = 0.0f;
    float pitchLargeDt = 0.0f;
    CHECK(PortGyroStep(&state, cfg, 0, -20000, 20000, 0.50f, &yawLargeDt, &pitchLargeDt));
    float maxAt50Ms = 300.0f * 0.05f * kDegToRad;
    CHECK(Near(yawLargeDt, maxAt50Ms, 1e-6f));
    CHECK(Near(pitchLargeDt, -maxAt50Ms, 1e-6f));

    CHECK(PortGyroStep(&state, cfg, 0, 500, 500, -0.05f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);
    CHECK(PortGyroStep(&state, cfg, 0, 500, 500, MakeNaN(), &yaw, &pitch));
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
        CHECK(PortGyroStep(&state, cfg, 0, 515, 515, 0.02f, &yaw, &pitch));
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
    PortGyroHostResetForTest(&backend);

    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSetSensitivity(5);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    DrainSettleFrames(&backend, 0.02f);

    // Idle non-aiming frames overwrite pending motion rather than stockpiling deltas.
    backend.rawZ = 1000;
    backend.rawY = 1000;
    PortGyroSample(0.02f);
    PortGyroSample(0.02f);
    backend.rawZ = 0;
    backend.rawY = 0;
    PortGyroSample(0.02f);
    float beta = 1.0f;
    float alpha = 1.0f;
    CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);

    // Latest frame overwrites earlier unconsumed motion with a single frame delta.
    backend.rawZ = 1000;
    backend.rawY = 1000;
    PortGyroSample(0.02f);
    backend.rawZ = 515;
    backend.rawY = 315;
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
        backend.rawZ = 515;
        backend.rawY = 315;
        PortGyroSample(0.02f);
        CHECK(PortGyroConsumeAimDelta(testFovs[i], false, false, &beta, &alpha));
        CHECK(Near(beta, refBeta * expectedScales[i], 1e-6f));
        CHECK(Near(alpha, refAlpha * expectedScales[i], 1e-6f));
    }

    // Invert X and Y flags negate each aim axis independently.
    const bool invX[4] = {false, true, false, true};
    const bool invY[4] = {false, false, true, true};
    for (int i = 0; i < 4; i++) {
        backend.rawZ = 515;
        backend.rawY = 315;
        PortGyroSample(0.02f);
        CHECK(PortGyroConsumeAimDelta(70.0f, invX[i], invY[i], &beta, &alpha));
        CHECK(Near(beta, invX[i] ? -refBeta : refBeta, 1e-6f));
        CHECK(Near(alpha, invY[i] ? -refAlpha : refAlpha, 1e-6f));
    }

    // Turret consumption applies inversions directly without FOV zoom scaling and clears pending state.
    for (int i = 0; i < 4; i++) {
        backend.rawZ = 515;
        backend.rawY = 315;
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
    PortGyroHostResetForTest(&backend);

    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 0 && backend.disableCalls == 0);

    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 0 && backend.disableCalls == 0);

    PortGyroSyncActive(true);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);

    PortGyroSyncActive(false);
    PortGyroSyncActive(false);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 1);

    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 1);

    PortGyroSuspend();
    PortGyroSuspend();
    CHECK(backend.enableCalls == 2 && backend.disableCalls == 2);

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

    // Re-enabling after resume enforces the four-frame settle window cleanly.
    backend.rawZ = 575;
    backend.rawY = 575;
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
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 3 && backend.disableCalls == 3);

    // Re-enabling and shutting down pairs every enable with an exact disable.
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 3);
    PortGyroShutdown();
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 4);

    // Post-shutdown calls must never re-enable or double-disable sensor hardware.
    PortGyroShutdown();
    PortGyroSuspend();
    PortGyroOnResumeFrame();
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 4 && backend.disableCalls == 4);

    // Failed hardware enable never issues an unmatched disable on suspend or shutdown.
    memset(&backend, 0, sizeof(backend));
    backend.enableShouldFail = true;
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    PortGyroSuspend();
    PortGyroShutdown();
    CHECK(backend.disableCalls == 0);

    // Failed coefficient lookup falls back to 14.375 deg/s per count.
    memset(&backend, 0, sizeof(backend));
    backend.coeffShouldFail = true;
    backend.rawToDpsCoeff = 50.0f;
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    DrainSettleFrames(&backend, 0.02f);
    backend.rawZ = 575;
    backend.rawY = 0;
    PortGyroSample(0.02f);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(Near(beta, (575.0f / PORT_GYRO_DEFAULT_COEFF - 1.5f) * 0.02f * kDegToRad, 1e-6f));
    PortGyroShutdown();
    CHECK(backend.enableCalls == backend.disableCalls);
}

}  // namespace

int main()
{
    TestOffModeAndInactiveGuards();
    TestCoeffDivisionAndFallback();
    TestSettleWindowAndBiasWarmup();
    TestDeadbandAndBiasEmaConvergence();
    TestSpikeAndDtClamps();
    TestSensitivityScaling();
    TestRuntimeFovInvertOverwriteAndIdempotence();
    TestHardwareTransitionPairing();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("gyro_3ds: all checks passed\n");
    return 0;
}
