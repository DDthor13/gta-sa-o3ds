#include "gyro_3ds.h"

#include <math.h>
#include <stddef.h>

#ifdef __3DS__
#include <3ds.h>
#include <stdio.h>
#include "diag_hooks_3ds.h"
#endif

namespace {

const float kMinValidCoeff = 1.0f;
const float kMaxValidCoeff = 100.0f;
const float kMaxDtSec = 0.05f;
const float kBiasTrackLimitDps = 3.0f;
const float kBiasEmaAlpha = 0.02f;
const float kDeadbandDps = 1.5f;
const float kMaxRateDps = 300.0f;
const float kDegToRad = 3.14159265f / 180.0f;
const float kMinFovDeg = 5.0f;
const float kMaxFovDeg = 120.0f;
const float kReferenceFovDeg = 70.0f;

// Accelerometer raw counts (~512 = 1 g) accepted for updating the world-up direction.
const float kAccelMinMag = 256.0f;
const float kAccelMaxMag = 922.0f;
const float kGravityEmaAlpha = 0.15f;

// Fallback world-up vector in 3DS hardware axes (~60 degrees upright handheld tilt).
const float kDefaultUpX = 0.0f;
const float kDefaultUpY = 0.5f;
const float kDefaultUpZ = 0.8660254f;

PortGyroConfig g_config = {PORT_GYRO_OFF, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF};
PortGyroState g_state = {false, false, false, false, 0, 0.0f, 0.0f, 0.0f, kDefaultUpX, kDefaultUpY, kDefaultUpZ, 0.0f,
                         0.0f};
bool g_exiting = false;
#ifdef __3DS__
bool g_loggedFirstSample = false;
#endif

#ifndef __3DS__
PortGyroHostBackend *g_hostBackend = NULL;
#endif

float ClampFloat(float value, float minVal, float maxVal)
{
    if (value < minVal)
        return minVal;
    if (value > maxVal)
        return maxVal;
    return value;
}

float ApplySoftDeadband(float value, float deadband)
{
    if (value > deadband)
        return value - deadband;
    if (value < -deadband)
        return value + deadband;
    return 0.0f;
}

float ClampFovDeg(float fovDeg)
{
    if (!(fovDeg >= kMinFovDeg))
        return (fovDeg < kMinFovDeg) ? kMinFovDeg : kReferenceFovDeg;
    if (fovDeg > kMaxFovDeg)
        return kMaxFovDeg;
    return fovDeg;
}

void ResetGravityReference(PortGyroState *state)
{
    state->upValid = false;
    state->upX = kDefaultUpX;
    state->upY = kDefaultUpY;
    state->upZ = kDefaultUpZ;
}

void UpdateGravityReference(PortGyroState *state, int hwAccelX, int hwAccelY, int hwAccelZ)
{
    const float ax = (float)hwAccelX;
    const float ay = (float)hwAccelY;
    const float az = (float)hwAccelZ;
    const float magSq = ax * ax + ay * ay + az * az;
    if (!(magSq >= kAccelMinMag * kAccelMinMag && magSq <= kAccelMaxMag * kAccelMaxMag))
        return;

    const float invMag = 1.0f / sqrtf(magSq);
    // 3DS accelerometer reports downward gravity, so negating yields world-up.
    const float sampleUpX = -ax * invMag;
    const float sampleUpY = -ay * invMag;
    const float sampleUpZ = -az * invMag;

    if (!state->upValid) {
        state->upX = sampleUpX;
        state->upY = sampleUpY;
        state->upZ = sampleUpZ;
        state->upValid = true;
        return;
    }

    const float blendX = state->upX + kGravityEmaAlpha * (sampleUpX - state->upX);
    const float blendY = state->upY + kGravityEmaAlpha * (sampleUpY - state->upY);
    const float blendZ = state->upZ + kGravityEmaAlpha * (sampleUpZ - state->upZ);
    const float normSq = blendX * blendX + blendY * blendY + blendZ * blendZ;
    if (normSq > 1e-6f) {
        const float invNorm = 1.0f / sqrtf(normSq);
        state->upX = blendX * invNorm;
        state->upY = blendY * invNorm;
        state->upZ = blendZ * invNorm;
    }
}

void ClearPending()
{
    g_state.pendingYawRad = 0.0f;
    g_state.pendingPitchRad = 0.0f;
}

void EnableHardware()
{
    if (g_state.hardwareEnabled)
        return;

    bool accelOk = false;
#ifdef __3DS__
    if (R_FAILED(HIDUSER_EnableGyroscope()))
        return;
    float coeff = PORT_GYRO_DEFAULT_COEFF;
    if (R_SUCCEEDED(HIDUSER_GetGyroscopeRawToDpsCoefficient(&coeff)))
        g_config.rawToDpsCoeff = PortGyroSanitizeCoeff(coeff);
    else
        g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
    accelOk = R_SUCCEEDED(HIDUSER_EnableAccelerometer());
#else
    if (g_hostBackend) {
        g_hostBackend->enableCalls++;
        if (g_hostBackend->enableShouldFail)
            return;
        if (g_hostBackend->coeffShouldFail)
            g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
        else
            g_config.rawToDpsCoeff = PortGyroSanitizeCoeff(g_hostBackend->rawToDpsCoeff);
        g_hostBackend->accelEnableCalls++;
        accelOk = !g_hostBackend->accelEnableShouldFail;
    } else {
        g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
    }
#endif

    g_state.hardwareEnabled = true;
    g_state.accelEnabled = accelOk;
    g_state.settleFrames = PORT_GYRO_SETTLE_FRAMES;
    g_state.biasX = 0.0f;
    g_state.biasY = 0.0f;
    g_state.biasZ = 0.0f;
    ResetGravityReference(&g_state);
    ClearPending();
}

void DisableHardware()
{
    if (!g_state.hardwareEnabled) {
        g_state.settleFrames = 0;
        ClearPending();
        return;
    }

#ifdef __3DS__
    if (g_state.accelEnabled)
        HIDUSER_DisableAccelerometer();
    HIDUSER_DisableGyroscope();
#else
    if (g_hostBackend) {
        if (g_state.accelEnabled)
            g_hostBackend->accelDisableCalls++;
        g_hostBackend->disableCalls++;
    }
#endif

    g_state.hardwareEnabled = false;
    g_state.accelEnabled = false;
    g_state.settleFrames = 0;
    ResetGravityReference(&g_state);
    ClearPending();
}

void SyncHardware(bool inGameplay)
{
    const int transition = PortGyroDesiredHardwareTransition(g_state.hardwareEnabled, g_config.mode, inGameplay,
                                                             g_state.suspended, g_exiting);
    if (transition > 0)
        EnableHardware();
    else if (transition < 0)
        DisableHardware();
}

}  // namespace

float PortGyroSanitizeCoeff(float coeff)
{
    if (!(coeff >= kMinValidCoeff && coeff <= kMaxValidCoeff))
        return PORT_GYRO_DEFAULT_COEFF;
    return coeff;
}

void PortGyroStateReset(PortGyroState *state)
{
    if (!state)
        return;
    state->hardwareEnabled = false;
    state->accelEnabled = false;
    state->suspended = false;
    state->settleFrames = 0;
    state->biasX = 0.0f;
    state->biasY = 0.0f;
    state->biasZ = 0.0f;
    ResetGravityReference(state);
    state->pendingYawRad = 0.0f;
    state->pendingPitchRad = 0.0f;
}

bool PortGyroStep(PortGyroState *state, const PortGyroConfig &cfg, int hwGyroX, int hwGyroY, int hwGyroZ, int hwAccelX,
                  int hwAccelY, int hwAccelZ, float dtSec, float *outYawRad, float *outPitchRad)
{
    if (outYawRad)
        *outYawRad = 0.0f;
    if (outPitchRad)
        *outPitchRad = 0.0f;
    if (!state)
        return false;
    if (PortGyroSanitizeMode(cfg.mode) == PORT_GYRO_OFF || !state->hardwareEnabled || state->suspended)
        return false;

    if (!(dtSec > 0.0f))
        dtSec = 0.0f;
    else if (dtSec > kMaxDtSec)
        dtSec = kMaxDtSec;

    UpdateGravityReference(state, hwAccelX, hwAccelY, hwAccelZ);

    const float coeff = PortGyroSanitizeCoeff(cfg.rawToDpsCoeff);
    const float gxDps = (float)hwGyroX / coeff;
    const float gyDps = (float)hwGyroY / coeff;
    const float gzDps = (float)hwGyroZ / coeff;

    if (fabsf(gxDps) < kBiasTrackLimitDps && fabsf(gyDps) < kBiasTrackLimitDps && fabsf(gzDps) < kBiasTrackLimitDps) {
        state->biasX += kBiasEmaAlpha * (gxDps - state->biasX);
        state->biasY += kBiasEmaAlpha * (gyDps - state->biasY);
        state->biasZ += kBiasEmaAlpha * (gzDps - state->biasZ);
    }

    if (state->settleFrames > 0) {
        state->settleFrames--;
        return false;
    }

    const float wx = gxDps - state->biasX;
    const float wy = gyDps - state->biasY;
    const float wz = gzDps - state->biasZ;

    // Project angular rate onto world-up for holding-angle-independent yaw; -hwGyroX pitches up.
    float yawDps = wx * state->upX + wy * state->upY + wz * state->upZ;
    float pitchDps = -wx;

    yawDps = ApplySoftDeadband(yawDps, kDeadbandDps);
    pitchDps = ApplySoftDeadband(pitchDps, kDeadbandDps);

    yawDps = ClampFloat(yawDps, -kMaxRateDps, kMaxRateDps);
    pitchDps = ClampFloat(pitchDps, -kMaxRateDps, kMaxRateDps);

    const float gain = 0.2f * (float)PortGyroSanitizeSensitivity(cfg.sensitivity);
    const float dYawRad = (yawDps * dtSec) * kDegToRad * gain;
    const float dPitchRad = (pitchDps * dtSec) * kDegToRad * gain;

    if (outYawRad)
        *outYawRad = dYawRad;
    if (outPitchRad)
        *outPitchRad = dPitchRad;
    return true;
}

int PortGyroDesiredHardwareTransition(bool currentlyEnabled, int mode, bool inGameplay, bool suspended, bool exiting)
{
    const bool shouldEnable = (PortGyroSanitizeMode(mode) != PORT_GYRO_OFF) && inGameplay && !suspended && !exiting;
    if (shouldEnable && !currentlyEnabled)
        return 1;
    if (!shouldEnable && currentlyEnabled)
        return -1;
    return 0;
}

void PortGyroSetMode(int mode)
{
    g_config.mode = PortGyroSanitizeMode(mode);
    if (g_config.mode == PORT_GYRO_OFF) {
        ClearPending();
        SyncHardware(false);
    }
}

int PortGyroGetMode()
{
    return g_config.mode;
}

void PortGyroSetSensitivity(int sensitivity)
{
    g_config.sensitivity = PortGyroSanitizeSensitivity(sensitivity);
}

int PortGyroGetSensitivity()
{
    return g_config.sensitivity;
}

void PortGyroSyncActive(bool inGameplay)
{
    SyncHardware(inGameplay);
}

void PortGyroSample(float dtSec)
{
    if (PortGyroSanitizeMode(g_config.mode) == PORT_GYRO_OFF || !g_state.hardwareEnabled || g_state.suspended) {
        ClearPending();
        return;
    }

    int hwGyroX = 0;
    int hwGyroY = 0;
    int hwGyroZ = 0;
    int hwAccelX = 0;
    int hwAccelY = 0;
    int hwAccelZ = 0;
#ifdef __3DS__
    angularRate rate;
    hidGyroRead(&rate);
    // libctru declares angularRate fields in x, z, y order over hardware x, y, z slots.
    hwGyroX = rate.x;
    hwGyroY = rate.z;
    hwGyroZ = rate.y;
    if (g_state.accelEnabled) {
        accelVector accel;
        hidAccelRead(&accel);
        hwAccelX = accel.x;
        hwAccelY = accel.y;
        hwAccelZ = accel.z;
    }
    if (!g_loggedFirstSample && (rate.x != 0 || rate.z != 0 || rate.y != 0)) {
        g_loggedFirstSample = true;
        char detail[112];
        snprintf(detail, sizeof(detail), "rate=(%d,%d,%d) accel=(%d,%d,%d) coeff=%.2f", (int)rate.x, (int)rate.z,
                 (int)rate.y, hwAccelX, hwAccelY, hwAccelZ, g_config.rawToDpsCoeff);
        PortDiagEvent("gyro sample", detail);
    }
#else
    if (g_hostBackend) {
        hwGyroX = g_hostBackend->hwGyroX;
        hwGyroY = g_hostBackend->hwGyroY;
        hwGyroZ = g_hostBackend->hwGyroZ;
        if (g_state.accelEnabled) {
            hwAccelX = g_hostBackend->hwAccelX;
            hwAccelY = g_hostBackend->hwAccelY;
            hwAccelZ = g_hostBackend->hwAccelZ;
        }
    }
#endif

    // Overwrite pending deltas every frame so idle frames never stockpile motion.
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    PortGyroStep(&g_state, g_config, hwGyroX, hwGyroY, hwGyroZ, hwAccelX, hwAccelY, hwAccelZ, dtSec, &yawRad,
                 &pitchRad);
    g_state.pendingYawRad = yawRad;
    g_state.pendingPitchRad = pitchRad;
}

bool PortGyroConsumeAimDelta(float fovDeg, bool invertX, bool invertY, float *outBetaRad, float *outAlphaRad)
{
    if (outBetaRad)
        *outBetaRad = 0.0f;
    if (outAlphaRad)
        *outAlphaRad = 0.0f;

    const float yawRad = g_state.pendingYawRad;
    const float pitchRad = g_state.pendingPitchRad;
    ClearPending();

    if (PortGyroSanitizeMode(g_config.mode) == PORT_GYRO_OFF || !g_state.hardwareEnabled || g_state.suspended)
        return false;
    if (yawRad == 0.0f && pitchRad == 0.0f)
        return false;

    const float fovScale = ClampFovDeg(fovDeg) / kReferenceFovDeg;
    float betaRad = yawRad * fovScale;
    float alphaRad = pitchRad * fovScale;
    if (invertX)
        betaRad = -betaRad;
    if (invertY)
        alphaRad = -alphaRad;

    if (outBetaRad)
        *outBetaRad = betaRad;
    if (outAlphaRad)
        *outAlphaRad = alphaRad;
    return true;
}

bool PortGyroConsumeTurretDelta(bool invertX, bool invertY, float *outYawRad, float *outPitchRad)
{
    if (outYawRad)
        *outYawRad = 0.0f;
    if (outPitchRad)
        *outPitchRad = 0.0f;

    const float yawRad = g_state.pendingYawRad;
    const float pitchRad = g_state.pendingPitchRad;
    ClearPending();

    if (PortGyroSanitizeMode(g_config.mode) == PORT_GYRO_OFF || !g_state.hardwareEnabled || g_state.suspended)
        return false;
    if (yawRad == 0.0f && pitchRad == 0.0f)
        return false;

    float outYaw = invertX ? -yawRad : yawRad;
    float outPitch = invertY ? -pitchRad : pitchRad;

    if (outYawRad)
        *outYawRad = outYaw;
    if (outPitchRad)
        *outPitchRad = outPitch;
    return true;
}

void PortGyroSuspend()
{
    g_state.suspended = true;
    DisableHardware();
}

void PortGyroOnResumeFrame()
{
    g_state.suspended = false;
    g_state.settleFrames = PORT_GYRO_SETTLE_FRAMES;
    ClearPending();
}

void PortGyroShutdown()
{
    g_exiting = true;
    DisableHardware();
}

#ifndef __3DS__
void PortGyroHostResetForTest(PortGyroHostBackend *backend)
{
    g_config.mode = PORT_GYRO_OFF;
    g_config.sensitivity = PORT_GYRO_SENS_DEFAULT;
    g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
    PortGyroStateReset(&g_state);
    g_exiting = false;
    g_hostBackend = backend;
}
#endif
