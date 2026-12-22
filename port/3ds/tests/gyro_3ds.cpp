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

int Counts(float value)
{
    return (int)floorf(value + 0.5f);
}

PortGyroConfig MakeConfig(int mode, int sensitivity, float coeff)
{
    PortGyroConfig cfg;
    cfg.mode = mode;
    cfg.sensitivity = sensitivity;
    cfg.rawToDpsCoeff = coeff;
    return cfg;
}

// Sensor counts of a sideways turn, positive to the left, about the upright of the top screen.
int UprightY(float turn)
{
    return Counts(0.5f * turn);
}

int UprightZ(float turn)
{
    return Counts(0.8660254f * turn);
}

// Filter one sample that lasts the given time.
bool Step(PortGyroState *state, const PortGyroConfig &cfg, int hwGyroX, int hwGyroY, int hwGyroZ, int hwAccelX,
          int hwAccelY, int hwAccelZ, float periodSec, float *outYawRad, float *outPitchRad)
{
    PortGyroSamples samples;
    samples.count = 1;
    samples.periodSec = periodSec;
    samples.rate[0][0] = (short)hwGyroX;
    samples.rate[0][1] = (short)hwGyroY;
    samples.rate[0][2] = (short)hwGyroZ;
    return PortGyroStep(state, cfg, samples, hwAccelX, hwAccelY, hwAccelZ, outYawRad, outPitchRad);
}

// Filter one sample of tilting and turning sideways, both in sensor counts, with the base upright.
bool TurnStep(PortGyroState *state, const PortGyroConfig &cfg, int hwGyroX, float turn, float periodSec,
              float *outYawRad, float *outPitchRad)
{
    return Step(state, cfg, hwGyroX, UprightY(turn), UprightZ(turn), kAccelUprightX, kAccelUprightY, kAccelUprightZ,
                periodSec, outYawRad, outPitchRad);
}

// The sensor service: it writes one ring entry each period, whatever the frame rate is.
struct Sensor {
    double nowSec;
    double nextSec;
    double periodSec;
};

Sensor sensor;

const double kTicksPerSec = 268111856.0;

void ResetSensor(PortGyroHostBackend *backend)
{
    memset(&backend->ring, 0, sizeof(backend->ring));
    sensor.nowSec = 100.0;
    backend->ring.tick = (unsigned long long)(sensor.nowSec * kTicksPerSec);
    sensor.periodSec = PORT_GYRO_DEFAULT_PERIOD;
    sensor.nextSec = sensor.nowSec + sensor.periodSec;
}

void WriteEntry(PortGyroHostBackend *backend, int hwGyroX, int hwGyroY, int hwGyroZ)
{
    PortGyroRingHeader *ring = &backend->ring;
    ring->index = (ring->index + 1) % PORT_GYRO_RING_SIZE;
    if (ring->index == 0) {
        ring->previousTick = ring->tick;
        ring->tick = (unsigned long long)(sensor.nextSec * kTicksPerSec);
    }
    short *entry = backend->ringEntries[ring->index];
    entry[0] = (short)hwGyroX;
    entry[1] = (short)hwGyroY;
    entry[2] = (short)hwGyroZ;
    sensor.nextSec += sensor.periodSec;
}

// Run one game frame of tilting and turning sideways, both in sensor counts.
void SampleFrame(PortGyroHostBackend *backend, int hwGyroX, int turn, int entries)
{
    for (int i = 0; i < entries; i++)
        WriteEntry(backend, hwGyroX, UprightY((float)turn), UprightZ((float)turn));
    PortGyroSample();
}

void DrainSettleFrames(PortGyroHostBackend *backend)
{
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++)
        SampleFrame(backend, 0, 0, 2);
}

void TestOffModeAndInactiveGuards()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    CHECK(!state.hardwareEnabled);
    CHECK(!state.accelEnabled);
    CHECK(!state.suspended);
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
    CHECK(!TurnStep(&state, offCfg, -500, 500.0f, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Invalid mode values sanitize to OFF and emit zero delta.
    PortGyroConfig badModeCfg = MakeConfig(99, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    yaw = 5.0f;
    pitch = 5.0f;
    CHECK(!TurnStep(&state, badModeCfg, -500, 500.0f, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Disabled hardware or suspended state blocks output even in aiming mode.
    PortGyroConfig aimCfg = MakeConfig(PORT_GYRO_AIMING, PORT_GYRO_SENS_DEFAULT, PORT_GYRO_DEFAULT_COEFF);
    state.hardwareEnabled = false;
    yaw = 3.0f;
    pitch = 3.0f;
    CHECK(!TurnStep(&state, aimCfg, -500, 500.0f, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    state.hardwareEnabled = true;
    state.suspended = true;
    yaw = 3.0f;
    pitch = 3.0f;
    CHECK(!TurnStep(&state, aimCfg, -500, 500.0f, 0.03f, &yaw, &pitch));
    CHECK(yaw == 0.0f && pitch == 0.0f);

    // Null output and state pointers must never crash the filter.
    CHECK(!TurnStep(NULL, aimCfg, -500, 500.0f, 0.03f, &yaw, &pitch));
    state.suspended = false;
    CHECK(TurnStep(&state, aimCfg, -500, 500.0f, 0.03f, NULL, NULL));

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

// A console turned in small steps about its own axes while the aim uses every frame.
struct Aim {
    PortGyroState state;
    int accel[3];
    float yawDeg;
    float pitchDeg;
    float largestStepDeg;
};

const float kStepSec = 0.01f;

void StartAim(Aim *aim, const float up[3])
{
    memset(aim, 0, sizeof(*aim));
    PortGyroStateReset(&aim->state);
    aim->state.hardwareEnabled = true;
    for (int i = 0; i < 3; i++)
        aim->accel[i] = Counts(-512.0f * up[i]);
}

void TurnAim(Aim *aim, const float axis[3], float degrees, float rateDps)
{
    const float length = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    const PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 100.0f);
    const int steps = Counts(fabsf(degrees) / (rateDps * kStepSec));
    // A whole number of steps covers the angle, at nearly the rate asked for.
    const float counts = degrees / ((float)steps * kStepSec) * cfg.rawToDpsCoeff / length;
    for (int i = 0; i < steps; i++) {
        float yaw = 0.0f;
        float pitch = 0.0f;
        CHECK(Step(&aim->state, cfg, Counts(axis[0] * counts), Counts(axis[1] * counts), Counts(axis[2] * counts),
                   aim->accel[0], aim->accel[1], aim->accel[2], kStepSec, &yaw, &pitch));
        aim->state.consumed = true;
        aim->yawDeg += yaw / kDegToRad;
        aim->pitchDeg += pitch / kDegToRad;
        const float step = sqrtf(yaw * yaw + pitch * pitch) / kDegToRad;
        if (step > aim->largestStepDeg)
            aim->largestStepDeg = step;
    }
}

const float kUpright[3] = {0.0f, 0.5f, 0.8660254f};
const float kNormal[3] = {0.0f, 0.8660254f, -0.5f};
const float kTopTowardsPlayer[3] = {-1.0f, 0.0f, 0.0f};
const float kStill[3] = {0.0f, 0.0f, 0.0f};
const float kSeated[3] = {-0.03f, 0.91f, 0.41f};

// Prints and returns what a 30 degree turn about one axis does to the aim.
Aim PoseRow(const char *motion, const char *pose, const float up[3], const float axis[3])
{
    Aim aim;
    StartAim(&aim, up);
    TurnAim(&aim, axis, 30.0f, 30.0f);
    printf("  %-22s %-20s (%5.2f,%5.2f,%5.2f) %7.1f%% %8.2f\n", motion, pose, up[0], up[1], up[2],
           aim.yawDeg / 30.0f * 100.0f, aim.pitchDeg);
    return aim;
}

void TestPoseTable()
{
    printf("aim after turning the console 30 degrees: share of the turn, and creep up or down\n");
    printf("  %-22s %-20s %-19s %8s %8s\n", "motion", "pose", "up", "sideways", "up, deg");
    const float tilts[9] = {0.0f, 24.0f, 30.0f, 45.0f, 60.0f, 75.0f, 90.0f, 109.0f, 168.0f};
    const float base[3] = {0.0f, 0.0f, 1.0f};
    char pose[32];
    for (int pan = 0; pan < 2; pan++) {
        for (int i = 0; i < 9; i++) {
            const float tilt = tilts[i] * kDegToRad;
            const float up[3] = {0.0f, cosf(tilt), sinf(tilt)};
            snprintf(pose, sizeof(pose), i == 8 ? "tilt %.0f, face down" : "tilt %.0f", tilts[i]);
            const Aim aim = PoseRow(pan == 0 ? "pan, screen upright" : "pan, base upright", pose, up,
                                    pan == 0 ? kUpright : base);
            CHECK(aim.yawDeg > (pan == 0 ? 0.99f : 0.85f) * 30.0f && aim.yawDeg < 1.01f * 30.0f);
            CHECK(pan == 1 || fabsf(aim.pitchDeg) < 0.05f);
        }
    }

    // The hinge is not measured: the same pan with the screen opened less or more.
    const float hinges[5] = {120.0f, 135.0f, 150.0f, 165.0f, 180.0f};
    for (int i = 0; i < 5; i++) {
        const float lean = (180.0f - hinges[i]) * kDegToRad;
        const float axis[3] = {0.0f, sinf(lean), cosf(lean)};
        snprintf(pose, sizeof(pose), "hinge %.0f, seated", hinges[i]);
        CHECK(PoseRow("pan, screen upright", pose, kSeated, axis).yawDeg > 0.85f * 30.0f);
    }

    // Poses and motion axes measured on a New 3DS XL.
    const float reclined[2][3] = {{0.0f, -0.32f, 0.95f}, {-0.03f, -0.08f, 1.0f}};
    const float reclinedPan[3] = {0.0f, 0.53f, 0.85f};
    const float wheel[3] = {0.0f, 0.87f, -0.49f};
    CHECK(PoseRow("pan, gravity", "seated, measured", kSeated, kSeated).yawDeg > 0.75f * 30.0f);
    for (int i = 0; i < 2; i++)
        CHECK(PoseRow("pan, measured axis", "reclined, measured", reclined[i], reclinedPan).yawDeg > 0.95f * 30.0f);
    Aim roll = PoseRow("roll, screen normal", "seated, measured", kSeated, kNormal);
    CHECK(fabsf(roll.yawDeg) < 0.9f && fabsf(roll.pitchDeg) < 0.9f);
    roll = PoseRow("roll, measured axis", "seated, measured", kSeated, wheel);
    CHECK(fabsf(roll.yawDeg) < 0.9f && fabsf(roll.pitchDeg) < 0.9f);
    const Aim tilt = PoseRow("top towards player", "seated, measured", kSeated, kTopTowardsPlayer);
    CHECK(fabsf(tilt.yawDeg) < 0.01f && Near(tilt.pitchDeg, 30.0f, 0.1f));
}

void ReturnRow(const char *motion, const Aim &aim)
{
    printf("  %-44s %6.2f %6.2f\n", motion, aim.yawDeg, aim.pitchDeg);
}

void TestReturnToStart()
{
    Aim aim;
    printf("aim left over after the console returns to its start, in degrees: sideways, up\n");
    StartAim(&aim, kSeated);
    TurnAim(&aim, kUpright, 30.0f, 30.0f);
    TurnAim(&aim, kUpright, -30.0f, 30.0f);
    ReturnRow("screen upright 30 out, 30 back", aim);
    CHECK(fabsf(aim.yawDeg) < 0.05f && fabsf(aim.pitchDeg) < 0.05f);
    StartAim(&aim, kSeated);
    TurnAim(&aim, kSeated, 30.0f, 30.0f);
    TurnAim(&aim, kSeated, -30.0f, 30.0f);
    ReturnRow("gravity 30 out, 30 back", aim);
    CHECK(fabsf(aim.yawDeg) < 0.05f && fabsf(aim.pitchDeg) < 0.05f);

    // Out sideways and then up, back by the one turn that undoes both.
    StartAim(&aim, kSeated);
    TurnAim(&aim, kUpright, 30.0f, 30.0f);
    TurnAim(&aim, kTopTowardsPlayer, 30.0f, 30.0f);
    const float *q = aim.state.anchor.turn;
    const float home[3] = {-q[0], -q[1], -q[2]};
    TurnAim(&aim, home, 2.0f * acosf(q[3]) / kDegToRad, 30.0f);
    ReturnRow("left 30, up 30, straight back", aim);
    CHECK(fabsf(aim.yawDeg) < 0.05f && fabsf(aim.pitchDeg) < 0.05f);

    // Only motion below 2.5 deg/s is shrunk, so a slower way back falls short.
    const float backs[3] = {5.0f, 2.5f, 2.0f};
    for (int i = 0; i < 3; i++) {
        char text[48];
        StartAim(&aim, kSeated);
        TurnAim(&aim, kUpright, 10.0f, 30.0f);
        TurnAim(&aim, kUpright, -10.0f, backs[i]);
        snprintf(text, sizeof(text), "10 out at 30 deg/s, back at %.1f deg/s", backs[i]);
        ReturnRow(text, aim);
        CHECK(fabsf(aim.yawDeg) < (i == 2 ? 2.2f : 0.05f));
    }
}

void TestAnchorStart()
{
    // A frame nobody uses ends the aim, and the next one is centred on its own first pose.
    Aim aim;
    StartAim(&aim, kSeated);
    TurnAim(&aim, kTopTowardsPlayer, 45.0f, 30.0f);
    Aim gap = aim;
    aim.yawDeg = 0.0f;
    TurnAim(&aim, kUpright, 10.0f, 30.0f);
    CHECK(aim.yawDeg > 13.5f);
    gap.yawDeg = gap.pitchDeg = 0.0f;
    gap.state.consumed = false;
    TurnAim(&gap, kUpright, 10.0f, 30.0f);
    CHECK(Near(gap.yawDeg, 10.0f, 0.1f) && fabsf(gap.pitchDeg) < 0.05f);

    // A lock-on is an aim of its own; its release begins the free aim that follows.
    StartAim(&aim, kSeated);
    for (int i = 0; i < 200; i++) {
        aim.state.lockHeld = true;
        TurnAim(&aim, kTopTowardsPlayer, 0.2f, 20.0f);
        aim.state.consumed = false;
    }
    CHECK(aim.state.reader == PORT_GYRO_READER_LOCK);
    CHECK(Near(aim.state.anchor.pitchRad / kDegToRad, 39.8f, 0.5f));
    aim.state.consumed = true;
    aim.yawDeg = 0.0f;
    TurnAim(&aim, kUpright, 10.0f, 30.0f);
    CHECK(aim.state.reader == PORT_GYRO_READER_AIM && Near(aim.yawDeg, 10.0f, 0.1f));

    // The frames after power-up emit nothing and leave the centre at the latest pose.
    aim.state.settleFrames = 1;
    PortGyroStep(&aim.state, MakeConfig(PORT_GYRO_AIMING, 5, 100.0f), PortGyroSamples(), 0, 0, 0, NULL, NULL);
    CHECK(aim.state.anchor.yawRad == 0.0f && aim.state.reader == PORT_GYRO_READER_NONE);
}

void TestAnchorRules()
{
    // Tilting past 60 degrees moves the centre, so the aim neither jumps nor turns wildly.
    Aim aim;
    StartAim(&aim, kSeated);
    TurnAim(&aim, kTopTowardsPlayer, 150.0f, 30.0f);
    CHECK(Near(aim.pitchDeg, 150.0f, 0.5f) && fabsf(aim.yawDeg) < 0.05f);
    CHECK(aim.largestStepDeg < 0.31f);
    StartAim(&aim, kSeated);
    TurnAim(&aim, kTopTowardsPlayer, 59.0f, 30.0f);
    aim.yawDeg = aim.largestStepDeg = 0.0f;
    TurnAim(&aim, kUpright, 5.0f, 30.0f);
    printf("sideways at 59 degrees up from the centre: %.2f of the turn\n", aim.yawDeg / 5.0f);
    CHECK(aim.yawDeg < 2.0f * 5.0f && aim.largestStepDeg < 0.62f);

    // A sideways turn has no such limit.
    StartAim(&aim, kSeated);
    TurnAim(&aim, kUpright, 400.0f, 30.0f);
    CHECK(Near(aim.yawDeg, 400.0f, 1.0f) && aim.largestStepDeg < 0.31f);

    // An aim that never stops takes a new centre at the first rest after ten seconds, without moving.
    StartAim(&aim, kSeated);
    TurnAim(&aim, kTopTowardsPlayer, 40.0f, 20.0f);
    TurnAim(&aim, kStill, 7.9f, 1.0f);
    CHECK(Near(aim.state.anchor.pitchRad / kDegToRad, 40.0f, 0.1f));
    aim.largestStepDeg = 0.0f;
    TurnAim(&aim, kStill, 1.0f, 1.0f);
    CHECK(aim.state.anchor.pitchRad == 0.0f && aim.largestStepDeg == 0.0f);
    aim.yawDeg = 0.0f;
    TurnAim(&aim, kUpright, 10.0f, 30.0f);
    CHECK(Near(aim.yawDeg, 10.0f, 0.1f));

    // Without a rest the old centre stays.
    StartAim(&aim, kSeated);
    for (int i = 0; i < 20; i++)
        TurnAim(&aim, kTopTowardsPlayer, i % 2 == 0 ? 20.0f : -20.0f, 20.0f);
    CHECK(aim.state.anchor.seconds > 19.0f);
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

    // Custom coefficient divides raw counts directly before the radian conversion.
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 20.0f);
    float yaw = 0.0f;
    float pitch = 0.0f;
    CHECK(TurnStep(&state, cfg, 430, 830.0f, 0.02f, &yaw, &pitch));
    float expectedYaw = 830.0f / 20.0f * 0.02f * kDegToRad;
    float expectedPitch = -(430.0f / 20.0f) * 0.02f * kDegToRad;
    CHECK(Near(yaw, expectedYaw, 3e-5f));
    CHECK(Near(pitch, expectedPitch, 3e-5f));

    // Out-of-range and NaN coefficients fall back to the default 14.375 divisor.
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig fallbackCfg = MakeConfig(PORT_GYRO_AIMING, 5, 0.0f);
    float yawZero = 0.0f;
    float pitchZero = 0.0f;
    CHECK(TurnStep(&state, fallbackCfg, -288, 575.0f, 0.02f, &yawZero, &pitchZero));

    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig nanCfg = MakeConfig(PORT_GYRO_AIMING, 5, MakeNaN());
    float yawNan = 0.0f;
    float pitchNan = 0.0f;
    CHECK(TurnStep(&state, nanCfg, -288, 575.0f, 0.02f, &yawNan, &pitchNan));

    float expectedFallbackYaw = 575.0f / PORT_GYRO_DEFAULT_COEFF * 0.02f * kDegToRad;
    float expectedFallbackPitch = 288.0f / PORT_GYRO_DEFAULT_COEFF * 0.02f * kDegToRad;
    CHECK(Near(yawZero, expectedFallbackYaw, 3e-5f));
    CHECK(Near(pitchZero, expectedFallbackPitch, 3e-5f));
    CHECK(Near(yawNan, expectedFallbackYaw, 3e-5f));
    CHECK(Near(pitchNan, expectedFallbackPitch, 3e-5f));
}

void TestSettleWindow()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    state.settleFrames = PORT_GYRO_SETTLE_FRAMES;

    // Settle frames emit nothing and teach nothing, but keep the centre at the present pose.
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);
    float yaw = 1.0f;
    float pitch = 1.0f;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        CHECK(!TurnStep(&state, cfg, -500, 500.0f, 0.03f, &yaw, &pitch));
        CHECK(yaw == 0.0f && pitch == 0.0f);
        CHECK(state.settleFrames == PORT_GYRO_SETTLE_FRAMES - 1 - i);
        CHECK(state.still.samples == 0);
    }
    CHECK(state.biasX == 0.0f && state.biasY == 0.0f && state.biasZ == 0.0f);

    // First frame after settle emits live motion immediately.
    CHECK(TurnStep(&state, cfg, -500, 500.0f, 0.03f, &yaw, &pitch));
    float expected = 50.0f * 0.03f * kDegToRad;
    CHECK(Near(yaw, expected, 3e-5f));
    CHECK(Near(pitch, expected, 3e-5f));
}

// Share of a steady rate that reaches the aim on each axis, from one sample.
void TightenedShare(float yawDps, float pitchDps, float *yawShare, float *pitchShare)
{
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 100.0f);
    float yaw = 0.0f;
    float pitch = 0.0f;
    CHECK(TurnStep(&state, cfg, Counts(-pitchDps * 100.0f), yawDps * 100.0f, 0.01f, &yaw, &pitch));
    *yawShare = yawDps != 0.0f ? yaw / (yawDps * 0.01f * kDegToRad) : 0.0f;
    *pitchShare = pitchDps != 0.0f ? pitch / (pitchDps * 0.01f * kDegToRad) : 0.0f;
}

void TestTightening()
{
    // The share grows with the rate up to 2.5 deg/s, without a dead zone or a step.
    const float rates[8] = {0.25f, 0.5f, 1.0f, 2.0f, 2.5f, 3.0f, 10.0f, 90.0f};
    const float shares[8] = {0.1f, 0.2f, 0.4f, 0.8f, 1.0f, 1.0f, 1.0f, 1.0f};
    for (int i = 0; i < 8; i++) {
        float yawShare = 0.0f;
        float pitchShare = 0.0f;
        TightenedShare(rates[i], 0.0f, &yawShare, &pitchShare);
        CHECK(Near(yawShare, shares[i], 0.01f) && pitchShare == 0.0f);
        TightenedShare(0.0f, -rates[i], &yawShare, &pitchShare);
        CHECK(Near(pitchShare, shares[i], 0.01f) && yawShare == 0.0f);

        // A diagonal shrinks by its whole length and keeps its direction.
        TightenedShare(0.6f * rates[i], -0.8f * rates[i], &yawShare, &pitchShare);
        CHECK(Near(yawShare, shares[i], 0.02f) && Near(pitchShare, yawShare, 0.02f));
    }

    // A slow axis beside a fast one passes whole.
    float yawShare = 0.0f;
    float pitchShare = 0.0f;
    TightenedShare(30.0f, 0.5f, &yawShare, &pitchShare);
    CHECK(Near(yawShare, 1.0f, 0.01f) && Near(pitchShare, 1.0f, 0.02f));
}

// A console with a constant sensor offset, held at 45 degrees by a trembling hand.
struct Hand {
    PortGyroHostBackend backend;
    int offset[3];
    float tremorDps;
    float resonance[3][2];
    unsigned seed;
    float frameSec;
    // Totals of the last movement, in degrees.
    float yawDeg;
    float pitchDeg;
};

const float kCounts = 14.375f;
const float kSampleHz = 101.0f;

void StartHand(Hand *hand, int offsetX, int offsetY, int offsetZ, float tremorDps)
{
    memset(hand, 0, sizeof(*hand));
    hand->backend.rawToDpsCoeff = kCounts;
    hand->backend.hwAccelY = -362;
    hand->backend.hwAccelZ = -362;
    hand->offset[0] = offsetX;
    hand->offset[1] = offsetY;
    hand->offset[2] = offsetZ;
    hand->tremorDps = tremorDps;
    hand->seed = 1;
    hand->frameSec = 1.0f / 30.0f;
    ResetSensor(&hand->backend);
    PortGyroHostResetForTest(&hand->backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
}

// Hand tremor near 9 Hz with the given spread on one axis, the same in every run.
float Tremor(Hand *hand, int axis)
{
    const float radius = 0.9f;
    const float turn = 2.0f * 3.14159265f * 9.0f / kSampleHz;
    float noise = -6.0f;
    for (int i = 0; i < 12; i++) {
        hand->seed = hand->seed * 1103515245u + 12345u;
        noise += (float)((hand->seed >> 16) & 0x7fff) / 32767.0f;
    }
    const float square = radius * radius;
    float *last = hand->resonance[axis];
    const float value = 2.0f * radius * cosf(turn) * last[0] - square * last[1] + noise;
    last[1] = last[0];
    last[0] = value;
    const float variance =
        (1.0f + square) / ((1.0f - square) * (1.0f + square * square - 2.0f * square * cosf(2.0f * turn)));
    return value / sqrtf(variance) * hand->tremorDps;
}

// What the hand does: a steady turn, a slow sway, and one knock out and back at the start.
struct Motion {
    float yawDps;
    float pitchDps;
    float swayDeg;
    float swayHz;
    float knockDeg;
    float knockSec;
};

Motion SteadyTurn(float yawDps, float pitchDps)
{
    const Motion motion = {yawDps, pitchDps, 0.0f, 0.0f, 0.0f, 0.0f};
    return motion;
}

// Plays one frame of gameplay that starts the given time after the motion did.
void HandFrame(Hand *hand, const Motion &motion, float startSec)
{
    const float circle = 2.0f * 3.14159265f;
    const double frameStart = sensor.nowSec;
    sensor.nowSec += hand->frameSec;
    while (sensor.nextSec <= sensor.nowSec) {
        const float time = startSec + (float)(sensor.nextSec - frameStart);
        // The two axes sway at rates that never repeat together.
        const float swayDps = motion.swayDeg * circle * motion.swayHz;
        float yawDps = motion.yawDps + swayDps * cosf(circle * motion.swayHz * time);
        const float pitchDps = motion.pitchDps + 0.6f * swayDps * cosf(0.83f * circle * motion.swayHz * time + 1.0f);
        if (time < motion.knockSec)
            yawDps += 0.5f * motion.knockDeg * circle / motion.knockSec * sinf(circle * time / motion.knockSec);
        const float x = Tremor(hand, 0) - pitchDps;
        const float y = Tremor(hand, 1) + yawDps * 0.5f;
        const float z = Tremor(hand, 2) + yawDps * 0.8660254f;
        WriteEntry(&hand->backend, hand->offset[0] + Counts(x * kCounts), hand->offset[1] + Counts(y * kCounts),
                   hand->offset[2] + Counts(z * kCounts));
    }
    PortGyroSyncActive(true);
    PortGyroSample();
}

// Turns at a steady yaw and pitch rate in gameplay, steering an aim camera or not.
void Turn(Hand *hand, float seconds, float yawDps, float pitchDps, bool aiming)
{
    const int frames = (int)(seconds / hand->frameSec + 0.5f);
    hand->yawDeg = 0.0f;
    hand->pitchDeg = 0.0f;
    for (int i = 0; i < frames; i++) {
        HandFrame(hand, SteadyTurn(yawDps, pitchDps), 0.0f);
        float yaw = 0.0f;
        float pitch = 0.0f;
        if (aiming)
            PortGyroConsumeAimDelta(70.0f, false, false, &yaw, &pitch);
        hand->yawDeg += yaw / kDegToRad;
        hand->pitchDeg += pitch / kDegToRad;
    }
}

void PowerCycle()
{
    PortGyroSyncActive(false);
    PortGyroSyncActive(true);
}

bool BiasNear(const Hand &hand, const float bias[3], float limit)
{
    return Near(bias[0], hand.offset[0] / kCounts, limit) && Near(bias[1], hand.offset[1] / kCounts, limit) &&
           Near(bias[2], hand.offset[2] / kCounts, limit);
}

void TestBiasLearning()
{
    Hand hand;
    float bias[3];

    // An offset of 4 deg/s is learned from rest, however far it is from zero.
    StartHand(&hand, 58, -58, 58, 0.1f);
    Turn(&hand, 10.0f, 0.0f, 0.0f, false);
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.1f));
    Turn(&hand, 10.0f, 0.0f, 0.0f, true);
    CHECK(fabsf(hand.yawDeg) < 0.1f && fabsf(hand.pitchDeg) < 0.1f);

    // Hand tremor of 2 deg/s slows nothing down.
    StartHand(&hand, 58, -58, 58, 2.0f);
    Turn(&hand, 15.0f, 0.0f, 0.0f, false);
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.4f));

    // Two seconds of stillness are enough for a first estimate.
    StartHand(&hand, -24, -17, -34, 0.3f);
    Turn(&hand, 2.5f, 0.0f, 0.0f, false);
    Turn(&hand, 1.0f, 10.0f, 0.0f, true);
    const float left = hand.yawDeg;
    Turn(&hand, 1.0f, -10.0f, 0.0f, true);
    CHECK(left > 0.0f && Near(-hand.yawDeg / left, 1.0f, 0.05f));

    // The estimate survives the sensors being powered down between aims.
    for (int rate = 10; rate <= 60; rate += 50) {
        StartHand(&hand, -24, -17, -34, 0.3f);
        Turn(&hand, 15.0f, 0.0f, 0.0f, false);
        PowerCycle();
        Turn(&hand, 0.2f, 0.0f, 0.0f, true);
        Turn(&hand, 1.0f, (float)rate, 0.0f, true);
        const float cycledLeft = hand.yawDeg;
        PowerCycle();
        Turn(&hand, 0.2f, 0.0f, 0.0f, true);
        Turn(&hand, 1.0f, (float)-rate, 0.0f, true);
        CHECK(cycledLeft > 0.0f && Near(-hand.yawDeg / cycledLeft, 1.0f, 0.05f));
        CHECK(hand.backend.enableCalls == 3 && hand.backend.calibrationReads == 1);
    }
}

// The bias a second session would start from after storing the current one.
void Learn(Hand *hand, float bias[3])
{
    StartHand(hand, -24, -17, -34, 0.3f);
    Turn(hand, 20.0f, 0.0f, 0.0f, false);
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(*hand, bias, 0.1f));
}

void TestBiasRejectsMotion()
{
    Hand hand;
    float bias[3];
    float before[3];

    // A slow steady pan or tilt is not taken for an offset, though its rate is constant.
    const float pans[4][2] = {{3.0f, 0.0f}, {-3.0f, 0.0f}, {0.0f, 3.0f}, {1.5f, 0.0f}};
    for (int i = 0; i < 4; i++) {
        Learn(&hand, before);
        Turn(&hand, 8.0f, pans[i][0], pans[i][1], false);
        Turn(&hand, 1.0f, 0.0f, 0.0f, true);
        CHECK(fabsf(hand.yawDeg) < 0.1f && fabsf(hand.pitchDeg) < 0.1f);
    }

    // While the motion steers an aim, nothing is learned however long the pan lasts.
    Learn(&hand, before);
    Turn(&hand, 60.0f, 1.0f, 0.0f, true);
    CHECK(!PortGyroTakeBiasToStore(bias));
    Turn(&hand, 1.0f, 10.0f, 0.0f, true);
    const float left = hand.yawDeg;
    Turn(&hand, 1.0f, -10.0f, 0.0f, true);
    CHECK(Near(-hand.yawDeg / left, 1.0f, 0.05f));

    // Shaking has a wide spread, so its blocks are dropped even with a zero mean.
    StartHand(&hand, -24, -17, -34, 8.0f);
    Turn(&hand, 30.0f, 0.0f, 0.0f, false);
    CHECK(!PortGyroTakeBiasToStore(bias));
}

void TestRatesAfterLearning()
{
    // Slow pans keep most of their size in the hand, both ways and in both axes.
    const float rates[4] = {2.0f, 3.0f, 5.0f, 10.0f};
    const float least[4] = {0.7f, 0.8f, 0.95f, 0.95f};
    const float tremors[2] = {0.1f, 0.5f};
    for (int tremor = 0; tremor < 2; tremor++) {
        for (int i = 0; i < 4; i++) {
            Hand hand;
            float bias[3];
            Learn(&hand, bias);
            hand.tremorDps = tremors[tremor];
            // Each movement is an aim of its own, centred on the pose it starts from.
            for (int turn = -1; turn <= 1; turn += 2) {
                Turn(&hand, 0.1f, 0.0f, 0.0f, false);
                Turn(&hand, 3.0f, turn * rates[i], 0.0f, true);
                const float yawShare = hand.yawDeg / (3.0f * turn * rates[i]);
                CHECK(yawShare > least[i] && yawShare < 1.05f);
                Turn(&hand, 0.1f, 0.0f, 0.0f, false);
                Turn(&hand, 3.0f, 0.0f, turn * rates[i], true);
                const float pitchShare = hand.pitchDeg / (3.0f * turn * rates[i]);
                CHECK(pitchShare > least[i] && pitchShare < 1.05f);
            }
        }

        // At rest the aim drifts by less than 0.2 deg/s, and still less without a hand.
        Hand hand;
        float bias[3];
        Learn(&hand, bias);
        hand.tremorDps = tremors[tremor];
        Turn(&hand, 20.0f, 0.0f, 0.0f, true);
        const float limit = tremor == 0 ? 0.02f : 0.2f;
        CHECK(fabsf(hand.yawDeg) / 20.0f < limit && fabsf(hand.pitchDeg) / 20.0f < limit);
    }
}

void TestModeOff()
{
    // With gyro aiming off, play powers nothing up, moves nothing, learns nothing, and stores nothing.
    Hand hand;
    float bias[3];
    StartHand(&hand, -24, -17, -34, 0.3f);
    PortGyroSetMode(PORT_GYRO_OFF);
    Turn(&hand, 20.0f, 0.0f, 0.0f, false);
    Turn(&hand, 5.0f, 60.0f, 30.0f, true);
    CHECK(hand.yawDeg == 0.0f && hand.pitchDeg == 0.0f);
    CHECK(hand.backend.enableCalls == 0 && hand.backend.accelEnableCalls == 0);
    CHECK(hand.backend.calibrationReads == 0);
    CHECK(!PortGyroTakeBiasToStore(bias));
}

void TestBiasSeedAndStorage()
{
    Hand hand;
    float bias[3] = {0.0f, 0.0f, 0.0f};

    // The console's own zero point is a first guess that two still seconds replace.
    StartHand(&hand, -24, -17, -34, 0.1f);
    const int zero[9] = {-24, 466, -466, -17, 466, -466, -34, 466, -466};
    memcpy(hand.backend.calibration, zero, sizeof(zero));
    Turn(&hand, 0.2f, 0.0f, 0.0f, true);
    Turn(&hand, 1.0f, 0.0f, 0.0f, true);
    CHECK(hand.backend.calibrationReads == 1);
    CHECK(fabsf(hand.yawDeg) < 0.05f && fabsf(hand.pitchDeg) < 0.05f);
    CHECK(!PortGyroTakeBiasToStore(bias));

    // A zero point far outside a plausible offset is ignored, as is a failed read.
    for (int i = 0; i < 2; i++) {
        StartHand(&hand, 0, 0, 0, 0.0f);
        hand.backend.calibration[6] = 2048;
        hand.backend.calibrationShouldFail = i == 1;
        Turn(&hand, 1.0f, 0.0f, 0.0f, true);
        CHECK(hand.yawDeg == 0.0f && hand.pitchDeg == 0.0f);
    }

    // A stored bias works from the first frame and leaves the console calibration unread.
    StartHand(&hand, -24, -17, -34, 0.1f);
    CHECK(PortGyroParseBias("-167,-118,-237", bias));
    PortGyroSetStoredBias(bias);
    Turn(&hand, 1.2f, 0.0f, 0.0f, true);
    CHECK(hand.backend.calibrationReads == 0);
    CHECK(fabsf(hand.yawDeg) < 0.05f && fabsf(hand.pitchDeg) < 0.05f);

    // An unchanged bias is never written again; a changed one is, but not before five minutes.
    Turn(&hand, 20.0f, 0.0f, 0.0f, false);
    CHECK(!PortGyroTakeBiasToStore(bias));
    hand.offset[2] = -40;
    Turn(&hand, 40.0f, 0.0f, 0.0f, false);
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.1f));
    CHECK(!PortGyroTakeBiasToStore(bias));
    hand.offset[2] = -20;
    Turn(&hand, 280.0f, 0.0f, 0.0f, false);
    CHECK(!PortGyroTakeBiasToStore(bias));
    Turn(&hand, 25.0f, 0.0f, 0.0f, false);
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.1f));

    // A stored value that no longer fits is replaced after as much contrary rest.
    StartHand(&hand, 58, -58, 58, 0.3f);
    CHECK(PortGyroParseBias("-167,-118,-237", bias));
    PortGyroSetStoredBias(bias);
    Turn(&hand, 6.0f, 0.0f, 0.0f, false);
    CHECK(!PortGyroTakeBiasToStore(bias));
    Turn(&hand, 6.0f, 0.0f, 0.0f, false);
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.1f));

    // The settings text keeps hundredths and rejects anything incomplete or implausible.
    char text[48];
    const float written[3] = {-1.674f, 0.0f, 12.346f};
    PortGyroFormatBias(written, text, sizeof(text));
    CHECK(strcmp(text, "-167,0,1235") == 0);
    CHECK(PortGyroParseBias(text, bias) && Near(bias[0], -1.67f, 1e-4f) && Near(bias[2], 12.35f, 1e-4f));
    CHECK(!PortGyroParseBias("", bias));
    CHECK(!PortGyroParseBias(NULL, bias));
    CHECK(!PortGyroParseBias("1,2", bias));
    CHECK(!PortGyroParseBias("0,0,2001", bias));
    CHECK(!PortGyroParseBias("off", bias));
}

void TestSpikeClamp()
{
    PortGyroState state;
    PortGyroStateReset(&state);
    state.hardwareEnabled = true;
    PortGyroConfig cfg = MakeConfig(PORT_GYRO_AIMING, 5, 10.0f);

    // Angular rate spikes clamp symmetrically to plus or minus 300 deg/s.
    float yaw = 0.0f;
    float pitch = 0.0f;
    CHECK(TurnStep(&state, cfg, 20000, 20000.0f, 0.02f, &yaw, &pitch));
    float maxAt20Ms = 300.0f * 0.02f * kDegToRad;
    CHECK(Near(yaw, maxAt20Ms, 3e-5f));
    CHECK(Near(pitch, -maxAt20Ms, 3e-5f));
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
        CHECK(TurnStep(&state, cfg, -500, 500.0f, 0.02f, &yaw, &pitch));
        float expected = 50.0f * 0.02f * kDegToRad * expectedGain[i];
        CHECK(Near(yaw, expected, 3e-5f));
        CHECK(Near(pitch, expected, 3e-5f));
        outputs[i] = yaw;
    }

    CHECK(Near(outputs[0], outputs[1], 3e-5f));
    CHECK(Near(outputs[1] * 5.0f, outputs[2], 3e-5f));
    CHECK(Near(outputs[2] * 2.0f, outputs[3], 3e-5f));
    CHECK(Near(outputs[3], outputs[4], 3e-5f));
}

void TestRuntimeFovInvertOverwriteAndIdempotence()
{
    PortGyroHostBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 10.0f;
    backend.hwAccelX = kAccelUprightX;
    backend.hwAccelY = kAccelUprightY;
    backend.hwAccelZ = kAccelUprightZ;
    ResetSensor(&backend);
    PortGyroHostResetForTest(&backend);

    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSetSensitivity(5);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.accelEnableCalls == 1 && backend.accelDisableCalls == 0);
    DrainSettleFrames(&backend);

    // Idle non-aiming frames overwrite pending motion rather than stockpiling deltas.
    SampleFrame(&backend, -1000, 1000, 2);
    SampleFrame(&backend, -1000, 1000, 2);
    SampleFrame(&backend, 0, 0, 2);
    float beta = 1.0f;
    float alpha = 1.0f;
    CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);

    // Latest frame overwrites earlier unconsumed motion with a single frame delta.
    SampleFrame(&backend, -1000, 1000, 2);
    SampleFrame(&backend, -300, 500, 2);
    float refBeta = 50.0f * 2.0f * PORT_GYRO_DEFAULT_PERIOD * kDegToRad;
    float refAlpha = 30.0f * 2.0f * PORT_GYRO_DEFAULT_PERIOD * kDegToRad;
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(Near(beta, refBeta, 3e-5f));
    CHECK(Near(alpha, refAlpha, 3e-5f));

    // Repeated consumes within the same frame return false and zero delta.
    beta = 2.0f;
    alpha = 2.0f;
    CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);
    CHECK(!PortGyroConsumeTurretDelta(false, false, &beta, &alpha));
    CHECK(beta == 0.0f && alpha == 0.0f);

    // An unused frame before each of the following ones makes it a new aim.
    // FOV scaling halves motion at 35 degrees and clamps extremes cleanly.
    const float testFovs[5] = {35.0f, 14.0f, 1.0f, 200.0f, MakeNaN()};
    const float expectedScales[5] = {35.0f / 70.0f, 14.0f / 70.0f, 5.0f / 70.0f, 120.0f / 70.0f, 1.0f};
    for (int i = 0; i < 5; i++) {
        SampleFrame(&backend, 0, 0, 2);
        SampleFrame(&backend, -300, 500, 2);
        CHECK(PortGyroConsumeAimDelta(testFovs[i], false, false, &beta, &alpha));
        CHECK(Near(beta, refBeta * expectedScales[i], 3e-5f));
        CHECK(Near(alpha, refAlpha * expectedScales[i], 3e-5f));
    }

    // Invert X and Y flags negate each aim axis independently.
    const bool invX[4] = {false, true, false, true};
    const bool invY[4] = {false, false, true, true};
    for (int i = 0; i < 4; i++) {
        SampleFrame(&backend, 0, 0, 2);
        SampleFrame(&backend, -300, 500, 2);
        CHECK(PortGyroConsumeAimDelta(70.0f, invX[i], invY[i], &beta, &alpha));
        CHECK(Near(beta, invX[i] ? -refBeta : refBeta, 3e-5f));
        CHECK(Near(alpha, invY[i] ? -refAlpha : refAlpha, 3e-5f));
    }

    // Turret consumption applies inversions directly without FOV zoom scaling and clears pending state.
    for (int i = 0; i < 4; i++) {
        SampleFrame(&backend, 0, 0, 2);
        SampleFrame(&backend, -300, 500, 2);
        float yaw = 0.0f;
        float pitch = 0.0f;
        CHECK(PortGyroConsumeTurretDelta(invX[i], invY[i], &yaw, &pitch));
        CHECK(Near(yaw, invX[i] ? -refBeta : refBeta, 3e-5f));
        CHECK(Near(pitch, invY[i] ? -refAlpha : refAlpha, 3e-5f));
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
    ResetSensor(&backend);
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
    float beta = 0.0f;
    float alpha = 0.0f;
    for (int i = 0; i < PORT_GYRO_SETTLE_FRAMES; i++) {
        SampleFrame(&backend, -575, 575, 2);
        CHECK(!PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    }
    SampleFrame(&backend, -575, 575, 2);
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
    ResetSensor(&backend);
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    CHECK(backend.enableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.accelEnableCalls == 0 && backend.accelDisableCalls == 0);
    PortGyroSuspend();
    PortGyroShutdown();
    CHECK(backend.disableCalls == 0 && backend.accelDisableCalls == 0);

    // Failed accelerometer enable leaves the aim working and no unmatched accel disable.
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 10.0f;
    backend.accelEnableShouldFail = true;
    backend.hwAccelY = -512;  // Ignored because accel failed to enable.
    ResetSensor(&backend);
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    DrainSettleFrames(&backend);
    SampleFrame(&backend, -300, 500, 2);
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
    ResetSensor(&backend);
    PortGyroHostResetForTest(&backend);
    PortGyroSetMode(PORT_GYRO_AIMING);
    PortGyroSyncActive(true);
    DrainSettleFrames(&backend);
    SampleFrame(&backend, 0, 575, 2);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &beta, &alpha));
    CHECK(Near(beta, 575.0f / PORT_GYRO_DEFAULT_COEFF * 2.0f * PORT_GYRO_DEFAULT_PERIOD * kDegToRad, 3e-5f));
    PortGyroShutdown();
    CHECK(backend.enableCalls == backend.disableCalls);
    CHECK(backend.accelEnableCalls == backend.accelDisableCalls);
}

// Run the menu for a while with the console lying at rest or being turned.
void MenuFrames(Hand *hand, float seconds, float yawDps)
{
    const float share = 0.70710678f;
    const int frames = (int)(seconds * 30.0f + 0.5f);
    for (int i = 0; i < frames; i++) {
        for (sensor.nowSec += 1.0 / 30.0; sensor.nextSec <= sensor.nowSec;) {
            const float y = Tremor(hand, 1) + yawDps * share;
            const float z = Tremor(hand, 2) + yawDps * share;
            WriteEntry(&hand->backend, hand->offset[0] + Counts(Tremor(hand, 0) * kCounts),
                       hand->offset[1] + Counts(y * kCounts), hand->offset[2] + Counts(z * kCounts));
        }
        PortGyroSyncActive(false);
        PortGyroSample();
    }
}

void TestCalibration()
{
    Hand hand;
    float bias[3];

    // At rest in a menu the sensors run for about three seconds, then the value is stored at once.
    for (int mode = PORT_GYRO_OFF; mode <= PORT_GYRO_AIMING; mode++) {
        StartHand(&hand, 58, -58, 58, 0.1f);
        PortGyroSetMode(mode);
        MenuFrames(&hand, 1.0f, 0.0f);
        CHECK(hand.backend.enableCalls == 0 && PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_IDLE);
        PortGyroCalibrateStart();
        CHECK(hand.backend.enableCalls == 1 && hand.backend.accelEnableCalls == 1);
        MenuFrames(&hand, 2.5f, 0.0f);
        CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_RUNNING);
        CHECK(!PortGyroTakeBiasToStore(bias));
        MenuFrames(&hand, 1.0f, 0.0f);
        CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_DONE);
        CHECK(hand.backend.disableCalls == 1 && hand.backend.accelDisableCalls == 1);
        CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.05f));
        CHECK(!PortGyroTakeBiasToStore(bias));
        CHECK(PortGyroGetMode() == mode);

        // The result stays on the menu until play resumes.
        MenuFrames(&hand, 5.0f, 0.0f);
        CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_DONE && hand.backend.enableCalls == 1);
        PortGyroSyncActive(true);
        CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_IDLE);
    }

    // The new value holds in the very next aim.
    Turn(&hand, 0.2f, 0.0f, 0.0f, true);
    Turn(&hand, 5.0f, 0.0f, 0.0f, true);
    CHECK(fabsf(hand.yawDeg) < 0.05f && fabsf(hand.pitchDeg) < 0.05f);

    // A turn, a knock, an unsteady hand, or a tilt is rejected and leaves the old bias in place.
    for (int motion = 0; motion < 4; motion++) {
        Learn(&hand, bias);
        PortGyroCalibrateStart();
        MenuFrames(&hand, 1.8f, 0.0f);
        if (motion == 0)
            MenuFrames(&hand, 0.5f, 3.0f);
        else if (motion == 1)
            WriteEntry(&hand.backend, 0, 0, 2000);
        else if (motion == 2)
            hand.tremorDps = 1.0f;
        else
            hand.backend.hwAccelY += 40;
        MenuFrames(&hand, 3.0f, 0.0f);
        CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_MOVED);
        CHECK(hand.backend.enableCalls == hand.backend.disableCalls);
        CHECK(!PortGyroTakeBiasToStore(bias));
        hand.tremorDps = 0.1f;
        Turn(&hand, 5.0f, 0.0f, 0.0f, true);
        CHECK(fabsf(hand.yawDeg) < 0.1f && fabsf(hand.pitchDeg) < 0.1f);
    }

    // The press that starts it shakes the console, which the first second forgives.
    StartHand(&hand, 58, -58, 58, 0.1f);
    PortGyroCalibrateStart();
    MenuFrames(&hand, 0.5f, 20.0f);
    MenuFrames(&hand, 3.0f, 0.0f);
    CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_DONE);

    // It fails without a sensor or without samples, and leaving the menu or suspending ends it.
    StartHand(&hand, 0, 0, 0, 0.0f);
    hand.backend.enableShouldFail = true;
    PortGyroCalibrateStart();
    CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_FAILED);
    hand.backend.enableShouldFail = false;
    hand.backend.enableCalls = 0;
    PortGyroCalibrateStart();
    for (int i = 0; i < 600; i++) {
        PortGyroSyncActive(false);
        PortGyroSample();
    }
    CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_FAILED);
    PortGyroCalibrateStart();
    PortGyroSyncActive(true);
    CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_IDLE);
    PortGyroSyncActive(false);
    PortGyroCalibrateStart();
    PortGyroSuspend();
    CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_IDLE);
    PortGyroCalibrateStart();
    CHECK(PortGyroCalibrationResult() == PORT_GYRO_CALIBRATION_FAILED);
    PortGyroShutdown();
    CHECK(hand.backend.enableCalls == hand.backend.disableCalls);
}

// Yaw reaching the aim, in degrees, from one frame at the current ring position.
float FrameYawDeg()
{
    PortGyroSyncActive(true);
    PortGyroSample();
    float yaw = 0.0f;
    float pitch = 0.0f;
    PortGyroConsumeAimDelta(70.0f, false, false, &yaw, &pitch);
    return yaw / kDegToRad;
}

void StartRing(Hand *hand)
{
    StartHand(hand, 0, 0, 0, 0.0f);
    hand->backend.hwAccelY = 0;
    hand->backend.hwAccelZ = -512;
    Turn(hand, 1.0f, 0.0f, 0.0f, true);
}

void TestRingIntegration()
{
    Hand hand;

    // A jolt of 40 deg/s at 25 Hz rises and dies away with no net turn, so the aim must return.
    for (int phase = 0; phase < 8; phase++) {
        StartRing(&hand);
        float yaw = 0.0f;
        double time = 0.0;
        for (int i = 0; i < 30; i++) {
            sensor.nowSec += 1.0 / 30.0;
            for (; sensor.nextSec <= sensor.nowSec; time += sensor.periodSec) {
                const double strength = time < 0.6 ? sin(3.14159265 * time / 0.6) : 0.0;
                const double rate = 40.0 * strength * strength * sin(2.0 * 3.14159265 * 25.0 * time + phase * 0.785);
                WriteEntry(&hand.backend, 0, UprightY((float)rate * kCounts), UprightZ((float)rate * kCounts));
            }
            yaw += FrameYawDeg();
        }
        CHECK(fabsf(yaw) < 0.1f);
    }

    // A turn keeps its size at any frame time up to nearly a full ring.
    const int frameMs[6] = {8, 17, 33, 50, 100, 300};
    for (int i = 0; i < 6; i++) {
        StartRing(&hand);
        hand.frameSec = frameMs[i] * 0.001f;
        float yaw = 0.0f;
        const int frames = 3000 / frameMs[i];
        for (int frame = 0; frame < frames; frame++) {
            for (sensor.nowSec += hand.frameSec; sensor.nextSec <= sensor.nowSec;)
                WriteEntry(&hand.backend, 0, UprightY(60.0f * kCounts), UprightZ(60.0f * kCounts));
            yaw += FrameYawDeg();
        }
        const float expected = 60.0f * frames * hand.frameSec;
        CHECK(yaw > 0.95f * expected && yaw < 1.01f * expected);
    }
}

void TestRingGuards()
{
    Hand hand;

    // Motion during a stall longer than the ring is dropped, and the next frame is normal.
    const int stallEntries[5] = {31, 32, 40, 63, 200};
    for (int i = 0; i < 5; i++) {
        StartRing(&hand);
        SampleFrame(&hand.backend, 0, 863, stallEntries[i]);
        float yaw = 0.0f;
        float pitch = 0.0f;
        const bool moved = PortGyroConsumeAimDelta(70.0f, false, false, &yaw, &pitch);
        CHECK(moved == (stallEntries[i] < PORT_GYRO_RING_SIZE));
        for (int entry = 0; entry < 3; entry++)
            WriteEntry(&hand.backend, 0, UprightY(863.0f), UprightZ(863.0f));
        CHECK(Near(FrameYawDeg(), 3.0f * 60.03f * PORT_GYRO_DEFAULT_PERIOD, 0.02f));
    }

    // One torn header read is repeated; a header that never settles leaves the motion for later.
    StartRing(&hand);
    const float oneFrame = 3.0f * 60.03f * PORT_GYRO_DEFAULT_PERIOD;
    hand.backend.tornReads = 1;
    for (int entry = 0; entry < 3; entry++)
        WriteEntry(&hand.backend, 0, UprightY(863.0f), UprightZ(863.0f));
    CHECK(Near(FrameYawDeg(), oneFrame, 0.02f));
    hand.backend.tornReads = 4;
    for (int entry = 0; entry < 3; entry++)
        WriteEntry(&hand.backend, 0, UprightY(863.0f), UprightZ(863.0f));
    CHECK(FrameYawDeg() == 0.0f && hand.backend.tornReads == 0);
    for (int entry = 0; entry < 3; entry++)
        WriteEntry(&hand.backend, 0, UprightY(863.0f), UprightZ(863.0f));
    CHECK(Near(FrameYawDeg(), 2.0f * oneFrame, 0.02f));

    // Entries written while the sensor was powered down never reach the aim.
    PortGyroSyncActive(false);
    for (int entry = 0; entry < 10; entry++)
        WriteEntry(&hand.backend, 0, UprightY(8630.0f), UprightZ(8630.0f));
    for (int i = 0; i <= PORT_GYRO_SETTLE_FRAMES; i++)
        CHECK(FrameYawDeg() == 0.0f);

    // The region starts out filled with ones, which is no ring position.
    StartRing(&hand);
    hand.backend.ring.index = -1;
    CHECK(FrameYawDeg() == 0.0f);

    // A ring never filled before starts at its first entry, which is no stall.
    PortGyroRingReader first;
    memset(&first, 0, sizeof(first));
    PortGyroRingHeader unfilled = {0, 0, 0};
    CHECK(PortGyroRingAdvance(&first, unfilled) == 0 && !first.valid);
    unfilled.tick = ~0ull;
    CHECK(PortGyroRingAdvance(&first, unfilled) == 0 && !first.valid);
    unfilled.tick = 1000;
    CHECK(PortGyroRingAdvance(&first, unfilled) == 0 && first.valid);
    unfilled.index = 3;
    CHECK(PortGyroRingAdvance(&first, unfilled) == 3 && first.stalls == 0);

    // The reader counts across the wrap and waits for a tick stamp that is still to come.
    PortGyroRingReader reader;
    memset(&reader, 0, sizeof(reader));
    PortGyroRingHeader header = {1000, 500, 29};
    CHECK(PortGyroRingAdvance(&reader, header) == 0);
    header.index = 31;
    CHECK(PortGyroRingAdvance(&reader, header) == 2);
    CHECK(PortGyroRingAdvance(&reader, header) == 0);
    header.index = 1;
    CHECK(PortGyroRingAdvance(&reader, header) == 0 && reader.waits == 1);
    header.previousTick = header.tick;
    header.tick += 80000000;
    header.index = 2;
    CHECK(PortGyroRingAdvance(&reader, header) == 3);

    // The first lap may include time with the sensor off; the second one gives the period.
    CHECK(reader.periodSec == 0.0f);
    header.previousTick = header.tick;
    header.tick += 85795794;
    header.index = 0;
    CHECK(PortGyroRingAdvance(&reader, header) == 30);
    CHECK(Near(reader.periodSec, 0.01f, 1e-6f) && reader.stalls == 0);

    // Two laps since the last frame leave an older stamp the reader has never seen.
    header.previousTick = header.tick + 85795794;
    header.tick += 2 * 85795794;
    header.index = 3;
    CHECK(PortGyroRingAdvance(&reader, header) == 0 && reader.stalls == 1);
    header.index = 5;
    CHECK(PortGyroRingAdvance(&reader, header) == 2);
}

void TestRingPeriod()
{
    // A sensor running at another rate is integrated by its own measured period.
    Hand hand;
    StartRing(&hand);
    sensor.periodSec = 1.0 / 190.0;
    Turn(&hand, 1.0f, 0.0f, 0.0f, true);
    float yaw = 0.0f;
    for (int i = 0; i < 90; i++) {
        for (sensor.nowSec += 1.0 / 30.0; sensor.nextSec <= sensor.nowSec;)
            WriteEntry(&hand.backend, 0, UprightY(60.0f * kCounts), UprightZ(60.0f * kCounts));
        yaw += FrameYawDeg();
    }
    CHECK(Near(yaw, 180.0f, 1.0f));

    // The period outlives a power cycle, whose pause must not stretch it.
    PortGyroSyncActive(false);
    sensor.nowSec += 0.1;
    sensor.nextSec += 0.1;
    yaw = 0.0f;
    for (int i = 0; i < 30 + PORT_GYRO_SETTLE_FRAMES; i++) {
        for (sensor.nowSec += 1.0 / 30.0; sensor.nextSec <= sensor.nowSec;)
            WriteEntry(&hand.backend, 0, UprightY(60.0f * kCounts), UprightZ(60.0f * kCounts));
        yaw += FrameYawDeg();
    }
    CHECK(Near(yaw, 60.0f, 0.5f));
}

// Holds a lock-on for a time; returns the seconds until its release, or -1 when it lasts.
float HoldLock(Hand *hand, float seconds, const Motion &motion)
{
    float time = 0.0f;
    PortGyroBreaksLock();
    while (time < seconds) {
        HandFrame(hand, motion, time);
        time += hand->frameSec;
        if (PortGyroBreaksLock())
            return time;
    }
    return -1.0f;
}

void StartLock(Hand *hand, int level, float tremorDps)
{
    StartHand(hand, -24, -17, -34, tremorDps);
    PortGyroSetLockBreak(level);
    Turn(hand, 5.0f, 0.0f, 0.0f, false);
}

void TestLockBreak()
{
    Hand hand;
    const Motion still = SteadyTurn(0.0f, 0.0f);
    CHECK(PortGyroSanitizeLockBreak(-1) == PORT_GYRO_LOCK_BREAK_OFF);
    CHECK(PortGyroSanitizeLockBreak(9) == PORT_GYRO_LOCK_BREAK_LARGE);
    CHECK(PortGyroSanitizeLockBreak(PORT_GYRO_LOCK_BREAK_SMALL) == PORT_GYRO_LOCK_BREAK_SMALL);

    // Ten minutes of tremor and sway release nothing at any step.
    const Motion sways[3] = {
        {0.0f, 0.0f, 2.0f, 0.5f, 0.0f, 0.0f},
        {0.0f, 0.0f, 5.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 9.0f, 1.0f, 0.0f, 0.0f},
    };
    for (int level = PORT_GYRO_LOCK_BREAK_SMALL; level <= PORT_GYRO_LOCK_BREAK_LARGE; level++) {
        StartLock(&hand, level, 3.0f);
        CHECK(HoldLock(&hand, 600.0f, still) < 0.0f);
        StartLock(&hand, level, 1.0f);
        CHECK(HoldLock(&hand, 600.0f, sways[level - 1]) < 0.0f);
    }

    // A sensor offset nothing has learned yet releases nothing either.
    StartHand(&hand, 0, 0, 58, 1.0f);
    PortGyroSetLockBreak(PORT_GYRO_LOCK_BREAK_SMALL);
    CHECK(HoldLock(&hand, 60.0f, still) < 0.0f);

    // A deliberate turn releases in any direction, and faster turns or smaller steps do so sooner.
    const float turns[4][2] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {-0.6f, -0.8f}};
    const float rates[3] = {30.0f, 60.0f, 120.0f};
    const float limits[3][3] = {{0.25f, 0.15f, 0.1f}, {0.45f, 0.2f, 0.15f}, {10.0f, 0.4f, 0.2f}};
    for (int level = PORT_GYRO_LOCK_BREAK_SMALL; level <= PORT_GYRO_LOCK_BREAK_LARGE; level++) {
        for (int rate = level == PORT_GYRO_LOCK_BREAK_LARGE ? 1 : 0; rate < 3; rate++) {
            for (int way = 0; way < 4; way++) {
                StartLock(&hand, level, 0.5f);
                const Motion turn = SteadyTurn(turns[way][0] * rates[rate], turns[way][1] * rates[rate]);
                const float released = HoldLock(&hand, 3.0f, turn);
                CHECK(released > 0.0f && released <= limits[level - 1][rate] + 0.5f * hand.frameSec);
            }
        }
    }

    // A steady turn below twice the step's angle each second never adds up to it.
    const float slow[3] = {7.0f, 15.0f, 28.0f};
    for (int level = PORT_GYRO_LOCK_BREAK_SMALL; level <= PORT_GYRO_LOCK_BREAK_LARGE; level++) {
        StartLock(&hand, level, 0.5f);
        CHECK(HoldLock(&hand, 3.0f, SteadyTurn(slow[level - 1], 0.0f)) < 0.0f);
    }

    // A knock that swings back releases nothing, whatever part of it a frame catches.
    const float knocks[3] = {3.0f, 6.0f, 12.0f};
    const float frameSecs[4] = {1.0f / 60.0f, 1.0f / 30.0f, 1.0f / 20.0f, 0.1f};
    for (int level = PORT_GYRO_LOCK_BREAK_SMALL; level <= PORT_GYRO_LOCK_BREAK_LARGE; level++) {
        for (int i = 0; i < 4; i++) {
            StartLock(&hand, level, 0.5f);
            hand.frameSec = frameSecs[i];
            const Motion knock = {0.0f, 0.0f, 0.0f, 0.0f, knocks[level - 1], 0.12f};
            CHECK(HoldLock(&hand, 2.0f, knock) < 0.0f);
        }
    }

    // The release time follows neither the frame time nor the sensitivity.
    for (int i = 0; i < 4; i++) {
        StartLock(&hand, PORT_GYRO_LOCK_BREAK_MEDIUM, 0.0f);
        PortGyroSetSensitivity(i % 2 == 0 ? PORT_GYRO_SENS_MIN : PORT_GYRO_SENS_MAX);
        hand.frameSec = frameSecs[i];
        const float released = HoldLock(&hand, 2.0f, SteadyTurn(45.0f, 0.0f));
        CHECK(released >= 0.2f && released <= 0.24f + hand.frameSec);
    }
}

void TestLockBreakHandover()
{
    Hand hand;
    float yaw = 0.0f;
    float pitch = 0.0f;
    Motion turn = SteadyTurn(60.0f, 0.0f);
    const Motion still = SteadyTurn(0.0f, 0.0f);

    // The release frame hands over its own motion only, so the camera does not jump.
    StartLock(&hand, PORT_GYRO_LOCK_BREAK_MEDIUM, 0.0f);
    CHECK(HoldLock(&hand, 2.0f, turn) > 0.0f);
    CHECK(PortGyroConsumeAimDelta(70.0f, false, false, &yaw, &pitch));
    CHECK(yaw / kDegToRad > 1.0f && yaw / kDegToRad < 2.5f);
    // Free aim then follows the whole turn.
    Turn(&hand, 1.0f, 60.0f, 0.0f, true);
    CHECK(Near(hand.yawDeg, 60.0f, 1.0f));

    // The turn made before the lock-on, or for the previous one, does not count.
    CHECK(!PortGyroBreaksLock());
    HandFrame(&hand, still, 0.0f);
    CHECK(!PortGyroBreaksLock());
    CHECK(HoldLock(&hand, 2.0f, turn) > 0.15f);
    HandFrame(&hand, turn, 0.0f);
    CHECK(!PortGyroBreaksLock());

    // A pause ends the count too.
    for (int i = 0; i < 4; i++) {
        HandFrame(&hand, SteadyTurn(45.0f, 0.0f), 0.0f);
        CHECK(!PortGyroBreaksLock());
    }
    PowerCycle();
    Turn(&hand, 0.2f, 0.0f, 0.0f, false);
    CHECK(!PortGyroBreaksLock());

    // The step off, gyro aiming off, and a suspended game all keep the lock.
    turn.yawDps = 120.0f;
    StartLock(&hand, PORT_GYRO_LOCK_BREAK_OFF, 0.0f);
    CHECK(HoldLock(&hand, 2.0f, turn) < 0.0f);
    StartLock(&hand, PORT_GYRO_LOCK_BREAK_SMALL, 0.0f);
    PortGyroSetMode(PORT_GYRO_OFF);
    CHECK(HoldLock(&hand, 2.0f, turn) < 0.0f);
    StartLock(&hand, PORT_GYRO_LOCK_BREAK_SMALL, 0.0f);
    PortGyroSuspend();
    CHECK(!PortGyroBreaksLock());

    // Asking about the lock leaves the learning of the bias alone.
    StartHand(&hand, -24, -17, -34, 0.3f);
    CHECK(HoldLock(&hand, 6.0f, still) < 0.0f);
    float bias[3];
    CHECK(PortGyroTakeBiasToStore(bias) && BiasNear(hand, bias, 0.2f));
}

// Every reader follows the same turn, and a steering-wheel roll moves none of them.
void TestReadersAgree()
{
    const int rates[2][3] = {{0, 52, -30}, {0, 30, 52}};
    for (int motion = 0; motion < 2; motion++) {
        Hand hand;
        float turns[2] = {0.0f, 0.0f};
        for (int turret = 0; turret < 2; turret++) {
            StartHand(&hand, 0, 0, 0, 0.0f);
            Turn(&hand, 1.0f, 0.0f, 0.0f, false);
            PortGyroInjectRate(rates[motion][0], rates[motion][1], rates[motion][2]);
            for (int i = 0; i < 30; i++) {
                float yaw = 0.0f;
                float pitch = 0.0f;
                HandFrame(&hand, SteadyTurn(0.0f, 0.0f), 0.0f);
                if (turret)
                    PortGyroConsumeTurretDelta(false, false, &yaw, &pitch);
                else
                    PortGyroConsumeAimDelta(70.0f, false, false, &yaw, &pitch);
                turns[turret] += yaw / kDegToRad;
                CHECK(fabsf(pitch) / kDegToRad < 0.05f);
            }
        }
        CHECK(Near(turns[0], turns[1], 0.01f) && Near(turns[0], motion == 0 ? 0.0f : 60.0f, 0.7f));
        StartHand(&hand, 0, 0, 0, 0.0f);
        Turn(&hand, 1.0f, 0.0f, 0.0f, false);
        PortGyroInjectRate(rates[motion][0], rates[motion][1], rates[motion][2]);
        CHECK((HoldLock(&hand, 2.0f, SteadyTurn(0.0f, 0.0f)) > 0.0f) == (motion == 1));
        PortGyroInjectRate(0, 0, 0);
    }
}

void TestInjectedRate()
{
    // A scripted rate reaches the filter as if the sensor had measured it, whatever the pose is.
    Hand hand;
    StartHand(&hand, 0, 0, 0, 0.0f);
    hand.backend.hwAccelY = 0;
    hand.backend.hwAccelZ = -512;
    Turn(&hand, 1.0f, 0.0f, 0.0f, true);
    PortGyroInjectRate(0, 20, 35);
    Turn(&hand, 1.0f, 0.0f, 0.0f, true);
    CHECK(Near(hand.yawDeg, 40.3f, 0.5f) && Near(hand.pitchDeg, 0.0f, 0.5f));
    PortGyroInjectRate(-20, 0, 0);
    Turn(&hand, 1.0f, 0.0f, 0.0f, true);
    CHECK(Near(hand.yawDeg, 0.0f, 0.5f) && Near(hand.pitchDeg, 20.0f, 0.5f));
    PortGyroInjectRate(0, 0, 0);
    Turn(&hand, 1.0f, 0.0f, 0.0f, true);
    CHECK(hand.yawDeg == 0.0f && hand.pitchDeg == 0.0f);
}

// Run one frame as the platform loop does: advance time, sync power, then sample.
void CaptureFrames(PortGyroHostBackend *backend, int frames, unsigned frameMs)
{
    for (int i = 0; i < frames; i++) {
        backend->nowMs += frameMs;
        sensor.nowSec += frameMs * 0.001;
        while (sensor.nextSec <= sensor.nowSec)
            WriteEntry(backend, -24, -17, 1024);
        PortGyroSyncActive(true);
        PortGyroSample();
    }
}

void TestCapture()
{
    PortGyroHostBackend backend;
    memset(&backend, 0, sizeof(backend));
    backend.rawToDpsCoeff = 14.375f;
    backend.hwAccelX = kAccelUprightX;
    backend.hwAccelY = kAccelUprightY;
    backend.hwAccelZ = kAccelUprightZ;

    // With gyro aiming off, a capture powers both sensors but never moves the aim.
    ResetSensor(&backend);
    PortGyroHostResetForTest(&backend);
    CaptureFrames(&backend, 5, 33);
    CHECK(backend.enableCalls == 0 && backend.captureLines == 0);
    PortGyroCaptureStart(2);
    CHECK(PortGyroCaptureActive());
    CaptureFrames(&backend, 30, 33);
    CHECK(backend.enableCalls == 1 && backend.accelEnableCalls == 1 && backend.disableCalls == 0);
    CHECK(backend.captureStarts == 1 && backend.captureLines == 30 && backend.captureSummaries == 0);
    CHECK(strstr(backend.captureText, "gyro cap: t=990 dt=33 n=3 p=9901 g=-24,-17,1024 ") != NULL);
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

    // With gyro aiming on, a capture power-cycles the sensors and aim deltas still reach the camera.
    PortGyroSetMode(PORT_GYRO_AIMING);
    CaptureFrames(&backend, 10, 33);
    CHECK(backend.enableCalls == 2);
    PortGyroCaptureStart(1);
    CHECK(backend.disableCalls == 2 && backend.accelDisableCalls == 2);
    CaptureFrames(&backend, 5, 33);
    CHECK(backend.enableCalls == 3);
    CHECK(strstr(backend.captureText, " b=0.00,0.00,0.00 src=console blocks=0 run=0 ") != NULL);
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
}

}  // namespace

int main()
{
    TestOffModeAndInactiveGuards();
    TestPoseTable();
    TestReturnToStart();
    TestAnchorStart();
    TestAnchorRules();
    TestCoeffDivisionAndFallback();
    TestSettleWindow();
    TestTightening();
    TestBiasLearning();
    TestBiasRejectsMotion();
    TestRatesAfterLearning();
    TestModeOff();
    TestBiasSeedAndStorage();
    TestSpikeClamp();
    TestSensitivityScaling();
    TestRuntimeFovInvertOverwriteAndIdempotence();
    TestHardwareTransitionPairing();
    TestCalibration();
    TestRingIntegration();
    TestRingGuards();
    TestRingPeriod();
    TestLockBreak();
    TestLockBreakHandover();
    TestReadersAgree();
    TestInjectedRate();
    TestCapture();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("gyro_3ds: all checks passed\n");
    return 0;
}
