#include "gyro_3ds.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef __3DS__
#include <3ds.h>
#include "diag_hooks_3ds.h"

// The libctru HID session, exported by the library without a header declaration.
extern "C" Handle hidHandle;
#endif

namespace {

const float kMinValidCoeff = 1.0f;
const float kMaxValidCoeff = 100.0f;
const float kTicksPerSec = 268111856.0f;
const float kMinPeriodSec = 0.002f;
const float kMaxPeriodSec = 0.05f;
const float kMaxRateDps = 300.0f;
// Slower motion than this shrinks in proportion to its rate; faster motion passes whole.
const float kTightenDps = 2.5f;
const float kPi = 3.14159265f;
const float kDegToRad = kPi / 180.0f;
const float kMinFovDeg = 5.0f;
const float kMaxFovDeg = 120.0f;
const float kReferenceFovDeg = 70.0f;

// A lock-on is released by a turn that adds up faster than it fades.
// - a knock that swings back, tremor, and slow sway cancel out or fade away
// - a steady turn must exceed twice the step's angle each second
const float kLockFadeSec = 0.5f;
const float kLockBreakDeg[PORT_GYRO_LOCK_BREAK_LARGE + 1] = {0.0f, 4.0f, 8.0f, 15.0f};

// The console counts as still while a half-second block of samples varies little.
// - the spread limit lets ordinary hand tremor pass
// - the mean plays no part, so any constant offset can be learned
const float kStillBlockSec = 0.5f;
const float kStillSpreadDps = 4.0f;
const int kStillMaxStep = 1000;

// A still block near the bias adjusts it; blocks further away must agree first.
// - a slow steady turn looks still, but no hand holds one for fifteen seconds
// - gravity moving two degrees, or half a degree per second, also ends a contrary run
const float kBiasTrackDps = 0.5f;
const float kBiasTrackGain = 0.1f;
const float kBiasRunDps = 1.0f;
const float kBiasRunAccel = 18.0f;
const float kBiasRunAccelStep = 2.0f;
const int kBiasRunBlocks = 4;
const int kBiasStoredBlocks = 16;
const int kBiasMaxBlocks = 30;
const float kBiasMaxDps = 20.0f;
const float kBiasSeedMaxDps = 10.0f;

// A calibration asks for real rest: a table, or a hand far steadier than play needs.
const float kRestWaitSec = 1.0f;
const int kRestBlocks = 4;
const float kRestSpreadDps = 0.5f;
const float kRestDriftDps = 0.3f;
const float kRestAccel = 8.0f;
const int kRestMaxFrames = 600;

// Storing the bias: least change, least evidence, and least playing time between writes.
const float kBiasStoreDps = 0.3f;
const int kBiasStoreBlocks = 8;
const float kBiasStoreWaitSec = 300.0f;

// The top screen in the axes of the base, with the hinge open 150 degrees.
// - x points to the player's left, y out of the bottom screen, z towards the hinge
// - facing is where the player looks through the screen; upright is its vertical edge
// - no sensor reads the hinge
const float kScreenUpright[3] = {0.0f, 0.5f, 0.8660254f};
const float kScreenFacing[3] = {0.0f, -0.8660254f, 0.5f};

// The centre pose moves without moving the aim, since only changes from it are passed on.
// - past 60 degrees up or down, where a sideways turn would count more than double
// - in an aim longer than ten seconds, once the console has rested for a second
const float kAnchorMaxPitchRad = 60.0f * kDegToRad;
const float kAnchorHoldSec = 10.0f;
const int kAnchorRestBlocks = 2;
const float kAnchorRestDps = 2.0f;

PortGyroConfig g_config = {PORT_GYRO_OFF, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF};
PortGyroState g_state;
int g_lockBreak = PORT_GYRO_LOCK_BREAK_DEFAULT;
bool g_exiting = false;
float g_storedBias[3];
bool g_haveStoredBias = false;
float g_storeWaitSec = 0.0f;
bool g_storeNow = false;
PortGyroRingReader g_ring;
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

float ClampFovDeg(float fovDeg)
{
    if (!(fovDeg >= kMinFovDeg))
        return (fovDeg < kMinFovDeg) ? kMinFovDeg : kReferenceFovDeg;
    if (fovDeg > kMaxFovDeg)
        return kMaxFovDeg;
    return fovDeg;
}

// Makes the present pose the centre one.
void SetAnchor(PortGyroAnchor *anchor)
{
    memset(anchor, 0, sizeof(*anchor));
    anchor->turn[3] = 1.0f;
}

// Turns the console about its own axes by the given angles, then finds where the screen points.
void TurnFromAnchor(PortGyroAnchor *anchor, float x, float y, float z)
{
    const float angle = sqrtf(x * x + y * y + z * z);
    if (angle == 0.0f)
        return;
    const float scale = sinf(0.5f * angle) / angle;
    const float w = cosf(0.5f * angle);
    x *= scale;
    y *= scale;
    z *= scale;
    float *q = anchor->turn;
    const float turned[4] = {
        q[3] * x + q[0] * w + q[1] * z - q[2] * y,
        q[3] * y - q[0] * z + q[1] * w + q[2] * x,
        q[3] * z + q[0] * y - q[1] * x + q[2] * w,
        q[3] * w - q[0] * x - q[1] * y - q[2] * z,
    };
    const float inverse =
        1.0f / sqrtf(turned[0] * turned[0] + turned[1] * turned[1] + turned[2] * turned[2] + turned[3] * turned[3]);
    for (int i = 0; i < 4; i++)
        q[i] = turned[i] * inverse;

    const float *f = kScreenFacing;
    const float tx = 2.0f * (q[1] * f[2] - q[2] * f[1]);
    const float ty = 2.0f * (q[2] * f[0] - q[0] * f[2]);
    const float tz = 2.0f * (q[0] * f[1] - q[1] * f[0]);
    const float left = f[0] + q[3] * tx + q[1] * tz - q[2] * ty;
    const float py = f[1] + q[3] * ty + q[2] * tx - q[0] * tz;
    const float pz = f[2] + q[3] * tz + q[0] * ty - q[1] * tx;
    const float ahead = py * f[1] + pz * f[2];
    const float lift = py * kScreenUpright[1] + pz * kScreenUpright[2];
    anchor->yawRad = atan2f(left, ahead);
    anchor->pitchRad = asinf(ClampFloat(lift, -1.0f, 1.0f));
}

void ClearPending()
{
    g_state.pendingYawRad = 0.0f;
    g_state.pendingPitchRad = 0.0f;
}

void ClearLockTurn(PortGyroState *state)
{
    state->lockHeld = false;
    state->lockYawDeg = 0.0f;
    state->lockPitchDeg = 0.0f;
}

void ResetStillBlock(PortGyroStillness *still)
{
    still->seconds = 0.0f;
    still->samples = 0;
    still->accelSamples = 0;
    memset(still->sum, 0, sizeof(still->sum));
    memset(still->squares, 0, sizeof(still->squares));
    memset(still->accelSum, 0, sizeof(still->accelSum));
}

// Drops the running block and every contrary block before it.
void ResetStillness(PortGyroStillness *still)
{
    ResetStillBlock(still);
    still->runBlocks = 0;
}

float LargestDifference(const float a[3], const float b[3])
{
    float largest = 0.0f;
    for (int i = 0; i < 3; i++) {
        const float difference = fabsf(a[i] - b[i]);
        if (difference > largest)
            largest = difference;
    }
    return largest;
}

void SetBias(PortGyroState *state, const float bias[3], int source, int blocks)
{
    state->biasX = bias[0];
    state->biasY = bias[1];
    state->biasZ = bias[2];
    state->biasSource = source;
    state->biasBlocks = blocks;
}

// Averages the calibration blocks, all of which must agree with the first one.
void CalibrateFromBlock(PortGyroState *state, const float mean[3], const float accel[3])
{
    PortGyroCalibration *calibration = &state->calibration;
    if (calibration->blocks == 0) {
        memcpy(calibration->first, mean, sizeof(calibration->first));
        memcpy(calibration->firstAccel, accel, sizeof(calibration->firstAccel));
        memset(calibration->total, 0, sizeof(calibration->total));
    }
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    if (state->still.spreadDps > kRestSpreadDps || LargestDifference(mean, zero) > kBiasMaxDps ||
        LargestDifference(mean, calibration->first) > kRestDriftDps ||
        LargestDifference(accel, calibration->firstAccel) > kRestAccel) {
        calibration->result = PORT_GYRO_CALIBRATION_MOVED;
        return;
    }
    calibration->blocks++;
    for (int i = 0; i < 3; i++)
        calibration->total[i] += mean[i];
    if (calibration->blocks < kRestBlocks)
        return;
    float bias[3];
    for (int i = 0; i < 3; i++)
        bias[i] = calibration->total[i] / (float)kRestBlocks;
    SetBias(state, bias, PORT_GYRO_BIAS_LEARNED, kBiasMaxBlocks);
    calibration->result = PORT_GYRO_CALIBRATION_DONE;
}

// Judges a finished block by its spread, then adjusts the bias or counts it as contrary.
// - while the motion steers an aim, the block only tells whether the console rests
void FinishStillBlock(PortGyroState *state, float coeff, bool learning)
{
    PortGyroStillness *still = &state->still;
    const float invSamples = 1.0f / (float)still->samples;
    float mean[3];
    float accel[3];
    float variance = 0.0f;
    for (int i = 0; i < 3; i++) {
        const float offset = (float)still->sum[i] * invSamples;
        const float axisVariance = (float)still->squares[i] * invSamples - offset * offset;
        if (axisVariance > variance)
            variance = axisVariance;
        mean[i] = ((float)still->first[i] + offset) / coeff;
        accel[i] = still->accelSamples > 0 ? (float)still->accelSum[i] / (float)still->accelSamples : 0.0f;
    }
    still->spreadDps = sqrtf(variance) / coeff;
    ResetStillBlock(still);

    if (state->calibration.result == PORT_GYRO_CALIBRATION_RUNNING) {
        CalibrateFromBlock(state, mean, accel);
        return;
    }

    const float bias[3] = {state->biasX, state->biasY, state->biasZ};
    const bool resting = still->spreadDps <= kStillSpreadDps && LargestDifference(mean, bias) <= kAnchorRestDps;
    state->anchor.restBlocks = resting ? state->anchor.restBlocks + 1 : 0;
    if (!learning)
        return;

    const float zero[3] = {0.0f, 0.0f, 0.0f};
    if (still->spreadDps > kStillSpreadDps || LargestDifference(mean, zero) > kBiasMaxDps) {
        still->runBlocks = 0;
        return;
    }

    if (state->biasBlocks > 0 && LargestDifference(mean, bias) <= kBiasTrackDps) {
        // Average the first blocks evenly, then follow slow temperature drift.
        float gain = 1.0f / (float)(state->biasBlocks + 1);
        if (gain < kBiasTrackGain)
            gain = kBiasTrackGain;
        float adjusted[3];
        for (int i = 0; i < 3; i++)
            adjusted[i] = bias[i] + gain * (mean[i] - bias[i]);
        SetBias(state, adjusted, PORT_GYRO_BIAS_LEARNED,
                state->biasBlocks < kBiasMaxBlocks ? state->biasBlocks + 1 : kBiasMaxBlocks);
        still->runBlocks = 0;
        return;
    }

    // A trembling hand scatters the means and slowly changes its grip over a long run.
    const float runLimit = kBiasRunDps + 0.5f * still->spreadDps;
    const float accelLimit = kBiasRunAccel + kBiasRunAccelStep * (float)still->runBlocks;
    if (still->runBlocks > 0 && (LargestDifference(mean, still->runMean) > runLimit ||
                                 LargestDifference(accel, still->runAccel) > accelLimit))
        still->runBlocks = 0;
    if (still->runBlocks == 0)
        memcpy(still->runAccel, accel, sizeof(accel));
    still->runBlocks++;
    for (int i = 0; i < 3; i++) {
        if (still->runBlocks == 1)
            still->runMean[i] = mean[i];
        else
            still->runMean[i] += (mean[i] - still->runMean[i]) / (float)still->runBlocks;
    }
    const int needed = state->biasBlocks > kBiasRunBlocks ? state->biasBlocks : kBiasRunBlocks;
    if (still->runBlocks >= needed) {
        SetBias(state, still->runMean, PORT_GYRO_BIAS_LEARNED, still->runBlocks);
        still->runBlocks = 0;
    }
}

// Adds one raw rate sample to the running block and finishes the block when it is full.
void AddStillSample(PortGyroState *state, const short rate[3], float periodSec, float coeff, bool learning)
{
    PortGyroStillness *still = &state->still;
    PortGyroCalibration *calibration = &state->calibration;
    const bool calibrating = calibration->result == PORT_GYRO_CALIBRATION_RUNNING;
    if (calibrating && calibration->waitSec > 0.0f) {
        calibration->waitSec -= periodSec;
        ResetStillness(still);
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (still->samples == 0)
            still->first[i] = rate[i];
        const int step = rate[i] - still->first[i];
        if (step > kStillMaxStep || step < -kStillMaxStep) {
            if (calibrating)
                calibration->result = PORT_GYRO_CALIBRATION_MOVED;
            ResetStillness(still);
            return;
        }
        still->sum[i] += step;
        still->squares[i] += step * step;
    }
    still->samples++;
    still->seconds += periodSec;
    if (still->seconds >= kStillBlockSec)
        FinishStillBlock(state, coeff, learning);
}

void LoadRingHeader(PortGyroRingHeader *header)
{
#ifdef __3DS__
    // Shared memory words: 86 and 88 tick stamps, 90 index of the newest entry.
    header->tick = ((u64)hidSharedMem[87] << 32) | hidSharedMem[86];
    header->previousTick = ((u64)hidSharedMem[89] << 32) | hidSharedMem[88];
    header->index = (int)hidSharedMem[90];
#else
    *header = g_hostBackend->ring;
    if (g_hostBackend->tornReads > 0) {
        header->tick ^= (unsigned long long)g_hostBackend->tornReads << 32;
        g_hostBackend->tornReads--;
    }
#endif
}

// Reads the header until two passes agree, since the service writes it at any moment.
bool ReadRingHeader(PortGyroRingHeader *header)
{
    LoadRingHeader(header);
    for (int i = 0; i < 3; i++) {
        PortGyroRingHeader again;
        LoadRingHeader(&again);
        if (again.tick == header->tick && again.previousTick == header->previousTick && again.index == header->index)
            return header->index >= 0 && header->index < PORT_GYRO_RING_SIZE;
        *header = again;
    }
    return false;
}

// Copies the entries written since the last frame; an unreadable header leaves them for the next.
void ReadRing(PortGyroSamples *samples)
{
    samples->count = 0;
#ifndef __3DS__
    if (!g_hostBackend)
        return;
#endif
    PortGyroRingHeader header;
    if (ReadRingHeader(&header))
        samples->count = PortGyroRingAdvance(&g_ring, header);
    else
        g_ring.waits++;
    samples->periodSec = g_ring.periodSec > 0.0f ? g_ring.periodSec : PORT_GYRO_DEFAULT_PERIOD;
#ifdef __3DS__
    // Words 94 onwards hold the entries, three halfwords each.
    const vs16(*entries)[3] = (const vs16(*)[3])&hidSharedMem[94];
#else
    const short(*entries)[3] = g_hostBackend->ringEntries;
#endif
    for (int i = 0; i < samples->count; i++) {
        const int entry = (header.index - samples->count + 1 + i + PORT_GYRO_RING_SIZE) % PORT_GYRO_RING_SIZE;
        for (int axis = 0; axis < 3; axis++)
            samples->rate[i][axis] = entries[entry][axis];
    }
}

// Reads the zero point, positive unit, and negative unit the console keeps for each axis.
unsigned ReadCalibration(int calibration[9])
{
    memset(calibration, 0, 9 * sizeof(int));
#ifdef __3DS__
    // HID command 0x16, which libctru has no function for.
    u32 *command = getThreadCommandBuffer();
    command[0] = IPC_MakeHeader(0x16, 0, 0);
    Result status = svcSendSyncRequest(hidHandle);
    if (R_SUCCEEDED(status))
        status = (Result)command[1];
    if (R_SUCCEEDED(status)) {
        const s16 *reply = (const s16 *)&command[2];
        for (int i = 0; i < 9; i++)
            calibration[i] = reply[i];
    }
    return (unsigned)status;
#else
    if (!g_hostBackend)
        return 0;
    g_hostBackend->calibrationReads++;
    if (g_hostBackend->calibrationShouldFail)
        return 0xffffffffu;
    memcpy(calibration, g_hostBackend->calibration, 9 * sizeof(int));
    return 0;
#endif
}

// Starts from the console's own zero point until still blocks give a better value.
void SeedBias()
{
    int calibration[9];
    if (ReadCalibration(calibration) != 0)
        return;
    float seed[3];
    for (int i = 0; i < 3; i++) {
        seed[i] = (float)calibration[3 * i] / g_config.rawToDpsCoeff;
        if (fabsf(seed[i]) > kBiasSeedMaxDps)
            return;
    }
    SetBias(&g_state, seed, PORT_GYRO_BIAS_CONSOLE, 0);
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
    g_state.consumed = false;
    // Entries and tick stamps from before the sensor was off describe no motion.
    g_ring.valid = false;
    ResetStillness(&g_state.still);
    if (g_state.biasSource == PORT_GYRO_BIAS_NONE)
        SeedBias();
    ClearPending();
}

void DisableHardware()
{
    if (g_state.calibration.result == PORT_GYRO_CALIBRATION_RUNNING)
        g_state.calibration.result = PORT_GYRO_CALIBRATION_IDLE;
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
    ClearPending();
    ClearLockTurn(&g_state);
}

#ifdef GTASA_3DS_TEST_HARNESS
struct GyroCapture {
    bool active;
    bool headerWritten;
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
    int newest[3];
    int lineSamples;
    long lineSum[3];
    float lineYawRad;
    float linePitchRad;
    bool lineFrozen;
};

GyroCapture g_capture;
int g_injectedDps[3];

const char *const kBiasSourceNames[] = {"none", "console", "stored", "learned"};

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

void CaptureAddSample(const short value[3])
{
    for (int i = 0; i < 3; i++) {
        if (g_capture.samples == 0 || value[i] < g_capture.low[i])
            g_capture.low[i] = value[i];
        if (g_capture.samples == 0 || value[i] > g_capture.high[i])
            g_capture.high[i] = value[i];
        g_capture.sum[i] += value[i];
        g_capture.lineSum[i] += value[i];
        g_capture.newest[i] = value[i];
    }
    g_capture.samples++;
    g_capture.lineSamples++;
}

// Adds the scripted rotation to the samples, as if the sensor had measured it.
void InjectRate(PortGyroSamples *samples)
{
    for (int i = 0; i < samples->count; i++) {
        for (int axis = 0; axis < 3; axis++) {
            const float counts = (float)samples->rate[i][axis] + (float)g_injectedDps[axis] * g_config.rawToDpsCoeff;
            samples->rate[i][axis] = (short)ClampFloat(counts, -32768.0f, 32767.0f);
        }
    }
}

// Writes the settings, the console calibration, and the filter bias at the start.
void CaptureWriteHeader()
{
    int calibration[9];
    const unsigned result = ReadCalibration(calibration);
    char detail[300];
    snprintf(detail, sizeof(detail),
             "ms=%u mode=%d sens=%d coeff=%.3f accel=%d cal=0x%08x zero=%d,%d,%d pos=%d,%d,%d neg=%d,%d,%d "
             "bias=%.2f,%.2f,%.2f src=%s blocks=%d",
             g_capture.durationMs, PortGyroSanitizeMode(g_config.mode), g_config.sensitivity, g_config.rawToDpsCoeff,
             g_state.accelEnabled ? 1 : 0, result, calibration[0], calibration[3], calibration[6], calibration[1],
             calibration[4], calibration[7], calibration[2], calibration[5], calibration[8], g_state.biasX,
             g_state.biasY, g_state.biasZ, kBiasSourceNames[g_state.biasSource], g_state.biasBlocks);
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

void CaptureFrame(const PortGyroSamples &samples, int hwAccelX, int hwAccelY, int hwAccelZ, bool frozen, float yawRad,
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
    for (int i = 0; i < samples.count; i++)
        CaptureAddSample(samples.rate[i]);
    g_capture.lineYawRad += yawRad;
    g_capture.linePitchRad += pitchRad;
    g_capture.lineFrozen = g_capture.lineFrozen || frozen;

    const unsigned sinceLine = (unsigned)(now - g_capture.lineMs);
    if (g_capture.lines >= PORT_GYRO_CAPTURE_MAX_LINES ||
        (g_capture.lines > 0 && sinceLine < PORT_GYRO_CAPTURE_LINE_MS))
        return;
    const float coeff = PortGyroSanitizeCoeff(g_config.rawToDpsCoeff);
    const float scale = g_capture.lineSamples > 0 ? 1.0f / (float)g_capture.lineSamples : 0.0f;
    const int *newest = g_capture.newest;
    char detail[340];
    snprintf(detail, sizeof(detail),
             "t=%u dt=%u n=%d p=%.0f g=%d,%d,%d m=%.1f,%.1f,%.1f a=%d,%d,%d dps=%.2f,%.2f,%.2f at=%.2f,%.2f "
             "b=%.2f,%.2f,%.2f src=%s blocks=%d run=%d std=%.2f frozen=%d out=%.3f,%.3f",
             (unsigned)(now - g_capture.startMs), sinceLine, g_capture.lineSamples, samples.periodSec * 1000000.0f,
             newest[0], newest[1], newest[2], (float)g_capture.lineSum[0] * scale,
             (float)g_capture.lineSum[1] * scale, (float)g_capture.lineSum[2] * scale, hwAccelX, hwAccelY, hwAccelZ,
             (float)newest[0] / coeff, (float)newest[1] / coeff, (float)newest[2] / coeff,
             g_state.anchor.yawRad / kDegToRad, g_state.anchor.pitchRad / kDegToRad, g_state.biasX, g_state.biasY,
             g_state.biasZ, kBiasSourceNames[g_state.biasSource], g_state.biasBlocks, g_state.still.runBlocks,
             g_state.still.spreadDps, g_capture.lineFrozen ? 1 : 0, g_capture.lineYawRad / kDegToRad,
             g_capture.linePitchRad / kDegToRad);
    CaptureLog("gyro cap", detail);
    g_capture.lines++;
    g_capture.lineMs = now;
    g_capture.lineSamples = 0;
    memset(g_capture.lineSum, 0, sizeof(g_capture.lineSum));
    g_capture.lineYawRad = 0.0f;
    g_capture.linePitchRad = 0.0f;
    g_capture.lineFrozen = false;
}
#endif

bool Calibrating()
{
    return g_state.calibration.result == PORT_GYRO_CALIBRATION_RUNNING;
}

// Mode the sensors and filter run in; a calibration or a capture raises it to aiming.
int ActiveMode()
{
    if (Calibrating())
        return PORT_GYRO_AIMING;
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_capture.active)
        return PORT_GYRO_AIMING;
#endif
    return g_config.mode;
}

void SyncHardware(bool inGameplay)
{
    const int transition = PortGyroDesiredHardwareTransition(g_state.hardwareEnabled, ActiveMode(),
                                                             inGameplay || Calibrating(), g_state.suspended, g_exiting);
    if (transition > 0)
        EnableHardware();
    else if (transition < 0)
        DisableHardware();
}

// Offers a good measurement for storing at once and reports either outcome in the log.
void FinishCalibration()
{
    const PortGyroCalibration &calibration = g_state.calibration;
    if (calibration.result == PORT_GYRO_CALIBRATION_DONE)
        g_storeNow = true;
#ifdef __3DS__
    char detail[96];
    snprintf(detail, sizeof(detail), "result=%d blocks=%d std=%.2f bias=%.2f,%.2f,%.2f", calibration.result,
             calibration.blocks, g_state.still.spreadDps, g_state.biasX, g_state.biasY, g_state.biasZ);
    PortDiagEvent("gyro calibration", detail);
#endif
}

// A learned bias is worth storing when it is well founded, has moved, and the last write is old.
bool LearnedBiasDue()
{
    if (g_state.biasSource != PORT_GYRO_BIAS_LEARNED || g_state.biasBlocks < kBiasStoreBlocks || g_storeWaitSec > 0.0f)
        return false;
    const float learned[3] = {g_state.biasX, g_state.biasY, g_state.biasZ};
    return !g_haveStoredBias || LargestDifference(learned, g_storedBias) >= kBiasStoreDps;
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
    state->consumed = false;
    state->reader = PORT_GYRO_READER_NONE;
    state->settleFrames = 0;
    state->biasSource = PORT_GYRO_BIAS_NONE;
    state->biasBlocks = 0;
    state->biasX = 0.0f;
    state->biasY = 0.0f;
    state->biasZ = 0.0f;
    memset(&state->still, 0, sizeof(state->still));
    memset(&state->calibration, 0, sizeof(state->calibration));
    SetAnchor(&state->anchor);
    state->pendingYawRad = 0.0f;
    state->pendingPitchRad = 0.0f;
    ClearLockTurn(state);
}

int PortGyroRingAdvance(PortGyroRingReader *reader, const PortGyroRingHeader &header)
{
    if (!reader->valid) {
        // A ring the service has never filled carries no tick stamp to count from.
        reader->valid = (long long)header.tick > 0;
        reader->lapStarted = false;
        reader->last = header;
        return 0;
    }

    int count = header.index - reader->last.index;
    bool stalled = false;
    if (header.tick != reader->last.tick) {
        // Entry zero was written again; an unknown older stamp means more than one lap passed.
        count += PORT_GYRO_RING_SIZE;
        stalled = header.previousTick != reader->last.tick;
        if (!stalled && reader->lapStarted) {
            const float periodSec =
                (float)(header.tick - header.previousTick) / (kTicksPerSec * (float)PORT_GYRO_RING_SIZE);
            if (periodSec >= kMinPeriodSec && periodSec <= kMaxPeriodSec)
                reader->periodSec = periodSec;
        }
        reader->lapStarted = true;
    } else if (count < 0) {
        // The index has wrapped, but its tick stamp is still to come.
        reader->waits++;
        return 0;
    }

    reader->last = header;
    if (stalled || count >= PORT_GYRO_RING_SIZE) {
        reader->stalls++;
        return 0;
    }
    return count;
}

bool PortGyroStep(PortGyroState *state, const PortGyroConfig &cfg, const PortGyroSamples &samples, int hwAccelX,
                  int hwAccelY, int hwAccelZ, float *outYawRad, float *outPitchRad)
{
    if (outYawRad)
        *outYawRad = 0.0f;
    if (outPitchRad)
        *outPitchRad = 0.0f;
    if (!state)
        return false;
    if (PortGyroSanitizeMode(cfg.mode) == PORT_GYRO_OFF || !state->hardwareEnabled || state->suspended)
        return false;

    if (state->settleFrames > 0) {
        state->settleFrames--;
        state->reader = PORT_GYRO_READER_NONE;
        SetAnchor(&state->anchor);
        return false;
    }

    // Learning stops while the motion steers an aim, which a steady pan would spoil.
    const bool learning = !state->consumed;
    state->consumed = false;
    if (learning == (state->reader == PORT_GYRO_READER_AIM))
        ResetStillness(&state->still);
    if (learning) {
        state->still.accelSum[0] += hwAccelX;
        state->still.accelSum[1] += hwAccelY;
        state->still.accelSum[2] += hwAccelZ;
        state->still.accelSamples++;
    }

    // Motion from before the lock-on must not count towards its release.
    const bool locked = state->lockHeld;
    const int reader = !learning ? PORT_GYRO_READER_AIM : locked ? PORT_GYRO_READER_LOCK : PORT_GYRO_READER_NONE;
    // Aiming begins with the first frame whose motion is used; until then the centre moves along.
    if (reader == PORT_GYRO_READER_NONE || (state->reader != PORT_GYRO_READER_NONE && reader != state->reader))
        SetAnchor(&state->anchor);
    state->reader = reader;
    if (!locked)
        ClearLockTurn(state);
    state->lockHeld = false;
    const float lockKeep = 1.0f - samples.periodSec / kLockFadeSec;

    const float coeff = PortGyroSanitizeCoeff(cfg.rawToDpsCoeff);
    const float dpsPerCount = 1.0f / coeff;
    const float sampleRad = samples.periodSec * kDegToRad;
    PortGyroAnchor *anchor = &state->anchor;
    float yawSum = 0.0f;
    float pitchSum = 0.0f;
    for (int i = 0; i < samples.count; i++) {
        const short *rate = samples.rate[i];
        AddStillSample(state, rate, samples.periodSec, coeff, learning);
        anchor->seconds += samples.periodSec;
        if (anchor->seconds >= kAnchorHoldSec && anchor->restBlocks >= kAnchorRestBlocks)
            SetAnchor(anchor);

        const float wx = (float)rate[0] * dpsPerCount - state->biasX;
        const float wy = (float)rate[1] * dpsPerCount - state->biasY;
        const float wz = (float)rate[2] * dpsPerCount - state->biasZ;

        const float lastYawRad = anchor->yawRad;
        const float lastPitchRad = anchor->pitchRad;
        TurnFromAnchor(anchor, wx * sampleRad, wy * sampleRad, wz * sampleRad);
        float yawRad = anchor->yawRad - lastYawRad;
        if (yawRad > kPi)
            yawRad -= 2.0f * kPi;
        else if (yawRad < -kPi)
            yawRad += 2.0f * kPi;
        float yawDps = yawRad / sampleRad;
        float pitchDps = (anchor->pitchRad - lastPitchRad) / sampleRad;
        if (fabsf(anchor->pitchRad) > kAnchorMaxPitchRad)
            SetAnchor(anchor);

        // Both axes shrink together, so a slow diagonal keeps its direction.
        const float lengthSq = yawDps * yawDps + pitchDps * pitchDps;
        if (lengthSq < kTightenDps * kTightenDps) {
            const float share = sqrtf(lengthSq) * (1.0f / kTightenDps);
            yawDps *= share;
            pitchDps *= share;
        }

        yawDps = ClampFloat(yawDps, -kMaxRateDps, kMaxRateDps);
        pitchDps = ClampFloat(pitchDps, -kMaxRateDps, kMaxRateDps);
        yawSum += yawDps;
        pitchSum += pitchDps;
        if (locked) {
            state->lockYawDeg = state->lockYawDeg * lockKeep + yawDps * samples.periodSec;
            state->lockPitchDeg = state->lockPitchDeg * lockKeep + pitchDps * samples.periodSec;
        }
    }

    const float gain = 0.2f * (float)PortGyroSanitizeSensitivity(cfg.sensitivity);
    const float scale = samples.periodSec * kDegToRad * gain;
    if (outYawRad)
        *outYawRad = yawSum * scale;
    if (outPitchRad)
        *outPitchRad = pitchSum * scale;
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

void PortGyroSetLockBreak(int level)
{
    g_lockBreak = PortGyroSanitizeLockBreak(level);
}

int PortGyroGetLockBreak()
{
    return g_lockBreak;
}

void PortGyroSyncActive(bool inGameplay)
{
    // Leaving the menu ends a calibration and clears its result.
    if (inGameplay)
        g_state.calibration.result = PORT_GYRO_CALIBRATION_IDLE;
    SyncHardware(inGameplay);
}

void PortGyroSample()
{
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_capture.active && CaptureNowMs() - g_capture.startMs >= g_capture.durationMs)
        PortGyroCaptureStop();
#endif
    if (PortGyroSanitizeMode(ActiveMode()) == PORT_GYRO_OFF || !g_state.hardwareEnabled || g_state.suspended) {
        ClearPending();
        return;
    }

    PortGyroSamples samples;
    ReadRing(&samples);
#ifdef GTASA_3DS_TEST_HARNESS
    InjectRate(&samples);
#endif

    int hwAccelX = 0;
    int hwAccelY = 0;
    int hwAccelZ = 0;
#ifdef __3DS__
    if (g_state.accelEnabled) {
        accelVector accel;
        hidAccelRead(&accel);
        hwAccelX = accel.x;
        hwAccelY = accel.y;
        hwAccelZ = accel.z;
    }
    if (!g_loggedFirstSample && samples.count > 0) {
        const short *rate = samples.rate[samples.count - 1];
        if (rate[0] != 0 || rate[1] != 0 || rate[2] != 0) {
            g_loggedFirstSample = true;
            char detail[112];
            snprintf(detail, sizeof(detail), "rate=(%d,%d,%d) accel=(%d,%d,%d) coeff=%.2f", rate[0], rate[1], rate[2],
                     hwAccelX, hwAccelY, hwAccelZ, g_config.rawToDpsCoeff);
            PortDiagEvent("gyro sample", detail);
        }
    }
#else
    if (g_hostBackend && g_state.accelEnabled) {
        hwAccelX = g_hostBackend->hwAccelX;
        hwAccelY = g_hostBackend->hwAccelY;
        hwAccelZ = g_hostBackend->hwAccelZ;
    }
#endif

    // Overwrite pending deltas every frame so idle frames never stockpile motion.
    float yawRad = 0.0f;
    float pitchRad = 0.0f;
    PortGyroConfig config = g_config;
    config.mode = ActiveMode();
#ifdef GTASA_3DS_TEST_HARNESS
    const bool frozen = g_state.consumed;
#endif
    const bool calibrating = Calibrating();
    if (calibrating && --g_state.calibration.framesLeft <= 0)
        g_state.calibration.result = PORT_GYRO_CALIBRATION_FAILED;
    PortGyroStep(&g_state, config, samples, hwAccelX, hwAccelY, hwAccelZ, &yawRad, &pitchRad);
    g_state.pendingYawRad = yawRad;
    g_state.pendingPitchRad = pitchRad;
    if (calibrating && !Calibrating())
        FinishCalibration();
    if (g_storeWaitSec > 0.0f)
        g_storeWaitSec -= (float)samples.count * samples.periodSec;
#ifdef GTASA_3DS_TEST_HARNESS
    if (g_capture.active)
        CaptureFrame(samples, hwAccelX, hwAccelY, hwAccelZ, frozen, yawRad, pitchRad);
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
    g_state.consumed = true;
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
    g_state.consumed = true;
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

bool PortGyroBreaksLock()
{
    if (g_lockBreak == PORT_GYRO_LOCK_BREAK_OFF || PortGyroSanitizeMode(g_config.mode) == PORT_GYRO_OFF ||
        !g_state.hardwareEnabled || g_state.suspended)
        return false;
    g_state.lockHeld = true;
    const float limit = kLockBreakDeg[g_lockBreak];
    if (g_state.lockYawDeg * g_state.lockYawDeg + g_state.lockPitchDeg * g_state.lockPitchDeg < limit * limit)
        return false;
#if defined(__3DS__) && defined(GTASA_3DS_TEST_HARNESS)
    char detail[64];
    snprintf(detail, sizeof(detail), "level=%d turn=%.1f,%.1f", g_lockBreak, g_state.lockYawDeg,
             g_state.lockPitchDeg);
    PortDiagEvent("gyro lock break", detail);
#endif
    ClearLockTurn(&g_state);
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

bool PortGyroParseBias(const char *text, float bias[3])
{
    int hundredths[3];
    if (!text || sscanf(text, "%d,%d,%d", &hundredths[0], &hundredths[1], &hundredths[2]) != 3)
        return false;
    const int limit = (int)(kBiasMaxDps * 100.0f);
    for (int i = 0; i < 3; i++) {
        if (hundredths[i] > limit || hundredths[i] < -limit)
            return false;
    }
    for (int i = 0; i < 3; i++)
        bias[i] = (float)hundredths[i] * 0.01f;
    return true;
}

void PortGyroFormatBias(const float bias[3], char *text, unsigned size)
{
    int hundredths[3];
    for (int i = 0; i < 3; i++)
        hundredths[i] = (int)floorf(bias[i] * 100.0f + 0.5f);
    snprintf(text, size, "%d,%d,%d", hundredths[0], hundredths[1], hundredths[2]);
}

void PortGyroSetStoredBias(const float bias[3])
{
    memcpy(g_storedBias, bias, sizeof(g_storedBias));
    g_haveStoredBias = true;
    if (g_state.biasBlocks == 0)
        SetBias(&g_state, bias, PORT_GYRO_BIAS_STORED, kBiasStoredBlocks);
}

void PortGyroCalibrateStart()
{
    PortGyroCalibration *calibration = &g_state.calibration;
    calibration->result = PORT_GYRO_CALIBRATION_RUNNING;
    calibration->framesLeft = kRestMaxFrames;
    calibration->waitSec = kRestWaitSec;
    calibration->blocks = 0;
    ResetStillness(&g_state.still);
    SyncHardware(false);
    if (!g_state.hardwareEnabled)
        calibration->result = PORT_GYRO_CALIBRATION_FAILED;
}

int PortGyroCalibrationResult()
{
    return g_state.calibration.result;
}

bool PortGyroTakeBiasToStore(float bias[3])
{
    if (!g_storeNow && !LearnedBiasDue())
        return false;
    g_storeNow = false;
    bias[0] = g_state.biasX;
    bias[1] = g_state.biasY;
    bias[2] = g_state.biasZ;
    memcpy(g_storedBias, bias, sizeof(g_storedBias));
    g_haveStoredBias = true;
    g_storeWaitSec = kBiasStoreWaitSec;
    return true;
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
    g_capture.durationMs = (unsigned)seconds * 1000u;
    g_capture.startMs = CaptureNowMs();
    g_capture.active = true;
    g_ring.stalls = 0;
    g_ring.waits = 0;
    // Power the sensors afresh, so the log shows the filter warming up.
    DisableHardware();
}

void PortGyroCaptureStop()
{
    if (!g_capture.active)
        return;
    g_capture.active = false;
    const float scale = g_capture.samples > 0 ? 1.0f / (float)g_capture.samples : 0.0f;
    char detail[280];
    snprintf(detail, sizeof(detail),
             "ms=%u frames=%u lines=%u samples=%u period=%.0f stalls=%u waits=%u maxdt=%u low=%d,%d,%d high=%d,%d,%d "
             "mean=%.2f,%.2f,%.2f sensors=%s",
             (unsigned)(CaptureNowMs() - g_capture.startMs), g_capture.frames, g_capture.lines, g_capture.samples,
             g_ring.periodSec * 1000000.0f, g_ring.stalls, g_ring.waits, g_capture.maxFrameMs, g_capture.low[0],
             g_capture.low[1], g_capture.low[2], g_capture.high[0], g_capture.high[1], g_capture.high[2],
             (float)g_capture.sum[0] * scale, (float)g_capture.sum[1] * scale, (float)g_capture.sum[2] * scale,
             g_config.mode == PORT_GYRO_OFF ? "off" : "kept");
    CaptureLog("gyro cap done", detail);
    if (g_config.mode == PORT_GYRO_OFF)
        DisableHardware();
}

bool PortGyroCaptureActive()
{
    return g_capture.active;
}

void PortGyroInjectRate(int hwRateX, int hwRateY, int hwRateZ)
{
    g_injectedDps[0] = hwRateX;
    g_injectedDps[1] = hwRateY;
    g_injectedDps[2] = hwRateZ;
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
    g_lockBreak = PORT_GYRO_LOCK_BREAK_DEFAULT;
    g_haveStoredBias = false;
    g_storeWaitSec = 0.0f;
    g_storeNow = false;
    memset(&g_ring, 0, sizeof(g_ring));
#ifdef GTASA_3DS_TEST_HARNESS
    memset(&g_capture, 0, sizeof(g_capture));
    PortGyroInjectRate(0, 0, 0);
#endif
    g_hostBackend = backend;
}
#endif
