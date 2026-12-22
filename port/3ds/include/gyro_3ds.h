#ifndef GTASA_3DS_GYRO_H
#define GTASA_3DS_GYRO_H

// Gyroscope aiming driver, gravity-projected yaw filtering, and sensor power lifecycle for New 3DS.

enum {
    PORT_GYRO_OFF = 0,
    PORT_GYRO_AIMING = 1,
    PORT_GYRO_SENS_MIN = 1,
    PORT_GYRO_SENS_MAX = 10,
    PORT_GYRO_SENS_DEFAULT = 5,
    PORT_GYRO_SETTLE_FRAMES = 4
};

static const float PORT_GYRO_DEFAULT_COEFF = 14.375f;

struct PortGyroConfig {
    int mode;
    int sensitivity;
    float rawToDpsCoeff;
};

struct PortGyroState {
    bool hardwareEnabled;
    bool accelEnabled;
    bool suspended;
    bool upValid;
    int settleFrames;
    float biasX;
    float biasY;
    float biasZ;
    float upX;
    float upY;
    float upZ;
    float pendingYawRad;
    float pendingPitchRad;
};

// Clamp persisted or external gyroscope mode values to supported options.
inline int PortGyroSanitizeMode(int mode)
{
    return mode == PORT_GYRO_AIMING ? PORT_GYRO_AIMING : PORT_GYRO_OFF;
}

// Clamp gyroscope sensitivity into the supported one-to-ten scale.
inline int PortGyroSanitizeSensitivity(int sensitivity)
{
    if (sensitivity < PORT_GYRO_SENS_MIN)
        return PORT_GYRO_SENS_MIN;
    if (sensitivity > PORT_GYRO_SENS_MAX)
        return PORT_GYRO_SENS_MAX;
    return sensitivity;
}

// Validate the raw-to-dps calibration coefficient and fall back when out of range.
float PortGyroSanitizeCoeff(float coeff);

// Reset gyroscope filter, gravity reference, bias, pending deltas, and hardware tracking state.
void PortGyroStateReset(PortGyroState *state);

// Filter one 3DS hardware gyro and accelerometer sample into world-yaw and pitch radians.
bool PortGyroStep(PortGyroState *state, const PortGyroConfig &cfg, int hwGyroX, int hwGyroY, int hwGyroZ, int hwAccelX,
                  int hwAccelY, int hwAccelZ, float dtSec, float *outYawRad, float *outPitchRad);

// Compute the refcount-safe gyroscope hardware transition for the requested runtime state.
int PortGyroDesiredHardwareTransition(bool currentlyEnabled, int mode, bool inGameplay, bool suspended, bool exiting);

void PortGyroSetMode(int mode);
int PortGyroGetMode();
void PortGyroSetSensitivity(int sensitivity);
int PortGyroGetSensitivity();
void PortGyroSyncActive(bool inGameplay);
void PortGyroSample(float dtSec);
bool PortGyroConsumeAimDelta(float fovDeg, bool invertX, bool invertY, float *outBetaRad, float *outAlphaRad);
bool PortGyroConsumeTurretDelta(bool invertX, bool invertY, float *outYawRad, float *outPitchRad);
void PortGyroSuspend();
void PortGyroOnResumeFrame();
void PortGyroShutdown();

#ifdef GTASA_3DS_TEST_HARNESS
enum {
    PORT_GYRO_CAPTURE_MAX_SECONDS = 150,
    PORT_GYRO_CAPTURE_MAX_LINES = 4500,
    PORT_GYRO_CAPTURE_LINE_MS = 25,
    PORT_GYRO_RING_SIZE = 32
};

// Log raw samples and filter output for a bounded time, whatever the aiming mode is.
// - powers both sensors afresh during gameplay and leaves the player's gyro setting unchanged
// - starting again ends the running capture first
void PortGyroCaptureStart(int seconds);
// Write the capture summary and return the sensors to the state the setting asks for.
void PortGyroCaptureStop();
bool PortGyroCaptureActive();
// Count ring entries written since the previous position; a negative position means none known.
int PortGyroRingNewSamples(int previousIndex, int index);
#endif

#ifndef __3DS__
struct PortGyroHostBackend {
    int enableCalls;
    int disableCalls;
    int accelEnableCalls;
    int accelDisableCalls;
    bool enableShouldFail;
    bool accelEnableShouldFail;
    bool coeffShouldFail;
    float rawToDpsCoeff;
    int hwGyroX;
    int hwGyroY;
    int hwGyroZ;
    int hwAccelX;
    int hwAccelY;
    int hwAccelZ;
#ifdef GTASA_3DS_TEST_HARNESS
    unsigned nowMs;
    int captureStarts;
    int captureLines;
    int captureSummaries;
    char captureText[320];
#endif
};

// Reset runtime gyroscope state and attach an optional host test backend.
void PortGyroHostResetForTest(PortGyroHostBackend *backend);
#endif

#endif
