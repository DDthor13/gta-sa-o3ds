#include "gyro_3ds.h"

#include <math.h>
#include <stddef.h>
#ifdef GTASA_3DS_TEST_HARNESS
#include <stdio.h>
#include <string.h>
#endif

#ifdef __3DS__
#include <3ds.h>
#include <stdio.h>
#include "diag_hooks_3ds.h"
#endif

#if defined(__3DS__) && defined(GTASA_3DS_TEST_HARNESS)
// The libctru HID session, exported by the library without a header declaration.
extern "C" Handle hidHandle;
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

#ifdef GTASA_3DS_TEST_HARNESS
struct GyroCapture {
    bool active;
    bool headerWritten;
    int previousIndex;
    unsigned durationMs;
    unsigned long long startMs;
    unsigned long long frameMs;
    unsigned long long lineMs;
    // Totals over the capture, for the summary line.
    unsigned frames;
    unsigned lines;
    unsigned samples;
    unsigned maxFrameMs;
    long long sum[3];
    int low[3];
    int high[3];
    // Values gathered since the last written line.
    int lineSamples;
    long lineSum[3];
    float lineYawRad;
    float linePitchRad;
};

GyroCapture g_capture;

unsigned long long CaptureNowMs()
{
#ifdef __3DS__
    return osGetTime();
#else
    return g_hostBackend ? g_hostBackend->nowMs : 0;
#endif
}

void CaptureLog(const char *event, const char *detail)
{
#ifdef __3DS__
    PortDiagEvent(event, detail);
#else
    if (!g_hostBackend)
        return;
    if (strcmp(event, "gyro cap start") == 0)
        g_hostBackend->captureStarts++;
    else if (strcmp(event, "gyro cap done") == 0)
        g_hostBackend->captureSummaries++;
    else
        g_hostBackend->captureLines++;
    snprintf(g_hostBackend->captureText, sizeof(g_hostBackend->captureText), "%s: %s", event, detail);
#endif
}

void CaptureAddSample(int x, int y, int z)
{
    const int value[3] = {x, y, z};
    for (int i = 0; i < 3; i++) {
        if (g_capture.samples == 0 || value[i] < g_capture.low[i])
            g_capture.low[i] = value[i];
        if (g_capture.samples == 0 || value[i] > g_capture.high[i])
            g_capture.high[i] = value[i];
        g_capture.sum[i] += value[i];
        g_capture.lineSum[i] += value[i];
    }
    g_capture.samples++;
    g_capture.lineSamples++;
}

// Adds every ring entry written since the last frame and returns the ring position.
int CaptureReadRing(int hwGyroX, int hwGyroY, int hwGyroZ)
{
#ifdef __3DS__
    // Shared memory words: 90 ring position, 94 onwards 32 entries of three halfwords.
    const int index = (int)(hidSharedMem[90] % PORT_GYRO_RING_SIZE);
    const vs16 *entries = (const vs16 *)&hidSharedMem[94];
    const int count = PortGyroRingNewSamples(g_capture.previousIndex, index);
    for (int i = count - 1; i >= 0; i--) {
        const vs16 *entry = entries + 3 * ((index - i + PORT_GYRO_RING_SIZE) % PORT_GYRO_RING_SIZE);
        CaptureAddSample(entry[0], entry[1], entry[2]);
    }
    return index;
#else
    CaptureAddSample(hwGyroX, hwGyroY, hwGyroZ);
    return (g_capture.previousIndex + 1) % PORT_GYRO_RING_SIZE;
#endif
}

// Writes the settings, the console calibration, and the filter bias at the start.
void CaptureWriteHeader()
{
    int calibration[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
    unsigned result = 0;
#ifdef __3DS__
    // HID command 0x16 returns zero point, positive unit, and negative unit for each axis.
    u32 *command = getThreadCommandBuffer();
    command[0] = IPC_MakeHeader(0x16, 0, 0);
    Result status = svcSendSyncRequest(hidHandle);
    if (R_SUCCEEDED(status))
        status = (Result)command[1];
    result = (unsigned)status;
    if (R_SUCCEEDED(status)) {
        const s16 *reply = (const s16 *)&command[2];
        for (int i = 0; i < 9; i++)
            calibration[i] = reply[i];
    }
#endif
    char detail[280];
    snprintf(detail, sizeof(detail),
             "ms=%u mode=%d sens=%d coeff=%.3f accel=%d cal=0x%08x zero=%d,%d,%d pos=%d,%d,%d neg=%d,%d,%d "
             "bias=%.2f,%.2f,%.2f",
             g_capture.durationMs, PortGyroSanitizeMode(g_config.mode), g_config.sensitivity, g_config.rawToDpsCoeff,
             g_state.accelEnabled ? 1 : 0, result, calibration[0], calibration[3], calibration[6], calibration[1],
             calibration[4], calibration[7], calibration[2], calibration[5], calibration[8], g_state.biasX,
             g_state.biasY, g_state.biasZ);
    CaptureLog("gyro cap start", detail);
}

// Writes the raw sample of each sensor beside its newest ring entry.
void CaptureWriteRing()
{
#ifdef __3DS__
    // Shared memory words: accelerometer 70 position, 72 raw, 74 ring; gyroscope 90, 92, 94.
    const vs16 *accelRaw = (const vs16 *)&hidSharedMem[72];
    const vs16 *accelRing = (const vs16 *)&hidSharedMem[74] + 3 * (hidSharedMem[70] % 8);
    const vs16 *gyroRaw = (const vs16 *)&hidSharedMem[92];
    const vs16 *gyroRing = (const vs16 *)&hidSharedMem[94] + 3 * (hidSharedMem[90] % PORT_GYRO_RING_SIZE);
    char detail[160];
    snprintf(detail, sizeof(detail), "gyro raw=%d,%d,%d entry=%d,%d,%d accel raw=%d,%d,%d entry=%d,%d,%d", gyroRaw[0],
             gyroRaw[1], gyroRaw[2], gyroRing[0], gyroRing[1], gyroRing[2], accelRaw[0], accelRaw[1], accelRaw[2],
             accelRing[0], accelRing[1], accelRing[2]);
    CaptureLog("gyro cap ring", detail);
#endif
}

void CaptureFrame(int hwGyroX, int hwGyroY, int hwGyroZ, int hwAccelX, int hwAccelY, int hwAccelZ, float yawRad,
                  float pitchRad)
{
    const unsigned long long now = CaptureNowMs();
    if (!g_capture.headerWritten) {
        g_capture.headerWritten = true;
        g_capture.frameMs = now;
        g_capture.lineMs = now;
        CaptureWriteHeader();
    }
    const unsigned frameMs = (unsigned)(now - g_capture.frameMs);
    g_capture.frameMs = now;
    if (frameMs > g_capture.maxFrameMs)
        g_capture.maxFrameMs = frameMs;
    g_capture.frames++;
    // The first samples after power-up are stale, so compare the layouts a little later.
    if (g_capture.frames == 10)
        CaptureWriteRing();
    g_capture.previousIndex = CaptureReadRing(hwGyroX, hwGyroY, hwGyroZ);
    g_capture.lineYawRad += yawRad;
    g_capture.linePitchRad += pitchRad;

    const unsigned sinceLine = (unsigned)(now - g_capture.lineMs);
    if (g_capture.lines >= PORT_GYRO_CAPTURE_MAX_LINES ||
        (g_capture.lines > 0 && sinceLine < PORT_GYRO_CAPTURE_LINE_MS))
        return;
    const float coeff = PortGyroSanitizeCoeff(g_config.rawToDpsCoeff);
    const float scale = g_capture.lineSamples > 0 ? 1.0f / (float)g_capture.lineSamples : 0.0f;
    char detail[280];
    snprintf(detail, sizeof(detail),
             "t=%u dt=%u n=%d g=%d,%d,%d m=%.1f,%.1f,%.1f a=%d,%d,%d dps=%.2f,%.2f,%.2f up=%.2f,%.2f,%.2f "
             "b=%.2f,%.2f,%.2f out=%.3f,%.3f",
             (unsigned)(now - g_capture.startMs), sinceLine, g_capture.lineSamples, hwGyroX, hwGyroY, hwGyroZ,
             (float)g_capture.lineSum[0] * scale, (float)g_capture.lineSum[1] * scale,
             (float)g_capture.lineSum[2] * scale, hwAccelX, hwAccelY, hwAccelZ, (float)hwGyroX / coeff,
             (float)hwGyroY / coeff, (float)hwGyroZ / coeff,
             g_state.upX, g_state.upY, g_state.upZ, g_state.biasX, g_state.biasY, g_state.biasZ,
             g_capture.lineYawRad / kDegToRad, g_capture.linePitchRad / kDegToRad);
    CaptureLog("gyro cap", detail);
    g_capture.lines++;
    g_capture.lineMs = now;
    g_capture.lineSamples = 0;
    memset(g_capture.lineSum, 0, sizeof(g_capture.lineSum));
    g_capture.lineYawRad = 0.0f;
    g_capture.linePitchRad = 0.0f;
}
#endif

// Mode the sensors and filter run in; a capture raises it to aiming.
int ActiveMode()
{
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_capture.active)
        return PORT_GYRO_AIMING;
#endif
    return g_config.mode;
}

void SyncHardware(bool inGameplay)
{
    const int transition = PortGyroDesiredHardwareTransition(g_state.hardwareEnabled, ActiveMode(), inGameplay,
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
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_capture.active && CaptureNowMs() - g_capture.startMs >= g_capture.durationMs)
        PortGyroCaptureStop();
#endif
    if (PortGyroSanitizeMode(ActiveMode()) == PORT_GYRO_OFF || !g_state.hardwareEnabled || g_state.suspended) {
#ifdef GTASA_3DS_TEST_HARNESS
        g_capture.previousIndex = -1;
#endif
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
#ifdef GTASA_3DS_TEST_HARNESS
    PortGyroConfig config = g_config;
    config.mode = ActiveMode();
#else
    const PortGyroConfig &config = g_config;
#endif
    PortGyroStep(&g_state, config, hwGyroX, hwGyroY, hwGyroZ, hwAccelX, hwAccelY, hwAccelZ, dtSec, &yawRad, &pitchRad);
    g_state.pendingYawRad = yawRad;
    g_state.pendingPitchRad = pitchRad;
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_capture.active)
        CaptureFrame(hwGyroX, hwGyroY, hwGyroZ, hwAccelX, hwAccelY, hwAccelZ, yawRad, pitchRad);
#endif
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

#ifdef GTASA_3DS_TEST_HARNESS
void PortGyroCaptureStart(int seconds)
{
    PortGyroCaptureStop();
    if (seconds < 1)
        return;
    if (seconds > PORT_GYRO_CAPTURE_MAX_SECONDS)
        seconds = PORT_GYRO_CAPTURE_MAX_SECONDS;
    memset(&g_capture, 0, sizeof(g_capture));
    g_capture.previousIndex = -1;
    g_capture.durationMs = (unsigned)seconds * 1000u;
    g_capture.startMs = CaptureNowMs();
    g_capture.active = true;
    // Power the sensors afresh, so the log shows the filter warming up from zero bias.
    DisableHardware();
}

void PortGyroCaptureStop()
{
    if (!g_capture.active)
        return;
    g_capture.active = false;
    unsigned lapMs = 0;
#ifdef __3DS__
    // Two tick stamps mark the last two passes of ring entry zero.
    const u64 newest = ((u64)hidSharedMem[87] << 32) | hidSharedMem[86];
    const u64 previous = ((u64)hidSharedMem[89] << 32) | hidSharedMem[88];
    if (newest > previous)
        lapMs = (unsigned)((newest - previous) * 1000 / SYSCLOCK_ARM11);
#endif
    const float scale = g_capture.samples > 0 ? 1.0f / (float)g_capture.samples : 0.0f;
    char detail[240];
    snprintf(detail, sizeof(detail),
             "ms=%u frames=%u lines=%u samples=%u lapms=%u maxdt=%u low=%d,%d,%d high=%d,%d,%d mean=%.2f,%.2f,%.2f "
             "sensors=%s",
             (unsigned)(CaptureNowMs() - g_capture.startMs), g_capture.frames, g_capture.lines, g_capture.samples,
             lapMs, g_capture.maxFrameMs, g_capture.low[0], g_capture.low[1], g_capture.low[2], g_capture.high[0],
             g_capture.high[1], g_capture.high[2], (float)g_capture.sum[0] * scale, (float)g_capture.sum[1] * scale,
             (float)g_capture.sum[2] * scale, g_config.mode == PORT_GYRO_OFF ? "off" : "kept");
    CaptureLog("gyro cap done", detail);
    if (g_config.mode == PORT_GYRO_OFF)
        DisableHardware();
}

bool PortGyroCaptureActive()
{
    return g_capture.active;
}

int PortGyroRingNewSamples(int previousIndex, int index)
{
    if (previousIndex < 0)
        return 1;
    return (index - previousIndex + PORT_GYRO_RING_SIZE) % PORT_GYRO_RING_SIZE;
}
#endif

#ifndef __3DS__
void PortGyroHostResetForTest(PortGyroHostBackend *backend)
{
    g_config.mode = PORT_GYRO_OFF;
    g_config.sensitivity = PORT_GYRO_SENS_DEFAULT;
    g_config.rawToDpsCoeff = PORT_GYRO_DEFAULT_COEFF;
    PortGyroStateReset(&g_state);
    g_exiting = false;
#ifdef GTASA_3DS_TEST_HARNESS
    memset(&g_capture, 0, sizeof(g_capture));
#endif
    g_hostBackend = backend;
}
#endif
