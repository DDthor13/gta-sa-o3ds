#ifndef GTASA_3DS_GYRO_H
#define GTASA_3DS_GYRO_H

// Gyroscope aiming driver, signal filtering, and sensor power lifecycle for New 3DS.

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
    bool suspended;
    int settleFrames;
    float biasY;
    float biasZ;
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

// Reset gyroscope filter, bias, pending deltas, and hardware tracking state.
void PortGyroStateReset(PortGyroState *state);

// Filter one gyroscope sample into incremental yaw and pitch angles in radians.
bool PortGyroStep(PortGyroState *state, const PortGyroConfig &cfg, int rawX, int rawY, int rawZ, float dtSec,
                  float *outYawRad, float *outPitchRad);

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

#ifndef __3DS__
struct PortGyroHostBackend {
    int enableCalls;
    int disableCalls;
    bool enableShouldFail;
    bool coeffShouldFail;
    float rawToDpsCoeff;
    int rawX;
    int rawY;
    int rawZ;
};

// Reset runtime gyroscope state and attach an optional host test backend.
void PortGyroHostResetForTest(PortGyroHostBackend *backend);
#endif

#endif
