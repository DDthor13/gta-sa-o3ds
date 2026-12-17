#include "gyro_3ds.h"

#include <math.h>
#include <stddef.h>

#ifdef __3DS__
#include <3ds.h>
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

PortGyroConfig g_config = {PORT_GYRO_OFF, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF};
PortGyroState g_state = {false, false, 0, 0.0f, 0.0f, 0.0f, 0.0f};
bool g_exiting = false;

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

void ClearPending()
{
    g_state.pendingYawRad = 0.0f;
    g_state.pendingPitchRad = 0.0f;
}

void EnableHardware()
{
    if (g_state.hardwareEnabled)
        return;

#ifdef __3DS__
    if (R_FAILED(HIDUSER_EnableGyroscope()))
        return;
    float coeff = PORT_GYRO_DEFAULT_COEFF;
    if (R_SUCCEEDED(HIDUSER_GetGyroscopeRawToDpsCoefficient(&coeff)))
        g_config.rawToDpsCoeff = PortGyroSanitizeCoeff(coeff);
    else
        g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
#else
    if (g_hostBackend) {
        g_hostBackend->enableCalls++;
        if (g_hostBackend->enableShouldFail)
            return;
        if (g_hostBackend->coeffShouldFail)
            g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
        else
            g_config.rawToDpsCoeff = PortGyroSanitizeCoeff(g_hostBackend->rawToDpsCoeff);
    } else {
        g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
    }
#endif

    g_state.hardwareEnabled = true;
    g_state.settleFrames = PORT_GYRO_SETTLE_FRAMES;
    g_state.biasY = 0.0f;
    g_state.biasZ = 0.0f;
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
    HIDUSER_DisableGyroscope();
#else
    if (g_hostBackend)
        g_hostBackend->disableCalls++;
#endif

    g_state.hardwareEnabled = false;
    g_state.settleFrames = 0;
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
    state->suspended = false;
    state->settleFrames = 0;
    state->biasY = 0.0f;
    state->biasZ = 0.0f;
    state->pendingYawRad = 0.0f;
    state->pendingPitchRad = 0.0f;
}

bool PortGyroStep(PortGyroState *state, const PortGyroConfig &cfg, int rawX, int rawY, int rawZ, float dtSec,
                  float *outYawRad, float *outPitchRad)
{
    (void)rawX;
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

    const float coeff = PortGyroSanitizeCoeff(cfg.rawToDpsCoeff);
    float yawDps = (float)rawZ / coeff;
    float pitchDps = (float)rawY / coeff;

    if (fabsf(yawDps) < kBiasTrackLimitDps)
        state->biasZ += kBiasEmaAlpha * (yawDps - state->biasZ);
    if (fabsf(pitchDps) < kBiasTrackLimitDps)
        state->biasY += kBiasEmaAlpha * (pitchDps - state->biasY);

    if (state->settleFrames > 0) {
        state->settleFrames--;
        return false;
    }

    yawDps -= state->biasZ;
    pitchDps -= state->biasY;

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

    int rawX = 0;
    int rawY = 0;
    int rawZ = 0;
#ifdef __3DS__
    angularRate rate;
    hidGyroRead(&rate);
    rawX = rate.x;
    rawY = rate.y;
    rawZ = rate.z;
#else
    if (g_hostBackend) {
        rawX = g_hostBackend->rawX;
        rawY = g_hostBackend->rawY;
        rawZ = g_hostBackend->rawZ;
    }
#endif

    // Overwrite pending deltas every frame so idle frames never stockpile motion.
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    PortGyroStep(&g_state, g_config, rawX, rawY, rawZ, dtSec, &yawRad, &pitchRad);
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
