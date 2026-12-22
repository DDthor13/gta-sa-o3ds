#ifndef GTASA_3DS_GYRO_H
#define GTASA_3DS_GYRO_H

// Gyroscope aiming driver and sensor power lifecycle for New 3DS.
// - the aim follows how far the top screen has turned from its pose when aiming began

enum {
    PORT_GYRO_OFF = 0,
    PORT_GYRO_AIMING = 1,
    PORT_GYRO_SENS_MIN = 1,
    PORT_GYRO_SENS_MAX = 10,
    PORT_GYRO_SENS_DEFAULT = 5,
    // Turn of the console that releases a weapon lock-on into free aim.
    PORT_GYRO_LOCK_BREAK_OFF = 0,
    PORT_GYRO_LOCK_BREAK_SMALL = 1,
    PORT_GYRO_LOCK_BREAK_MEDIUM = 2,
    PORT_GYRO_LOCK_BREAK_LARGE = 3,
    PORT_GYRO_LOCK_BREAK_DEFAULT = PORT_GYRO_LOCK_BREAK_MEDIUM,
    PORT_GYRO_SETTLE_FRAMES = 4,
    // Entries in the shared-memory ring, about 317 ms of motion.
    PORT_GYRO_RING_SIZE = 32
};

static const float PORT_GYRO_DEFAULT_COEFF = 14.375f;
// Sample period assumed until the ring has shown its own.
static const float PORT_GYRO_DEFAULT_PERIOD = 1.0f / 101.0f;

struct PortGyroConfig {
    int mode;
    int sensitivity;
    float rawToDpsCoeff;
};

// Raw rates the sensor wrote since the previous frame, oldest first.
struct PortGyroSamples {
    int count;
    float periodSec;
    short rate[PORT_GYRO_RING_SIZE][3];
};

// Ring position as the sensor service publishes it.
// - tick: when entry zero was last written; previousTick: one lap earlier
struct PortGyroRingHeader {
    unsigned long long tick;
    unsigned long long previousTick;
    int index;
};

// Place in the ring up to which the motion has been used.
struct PortGyroRingReader {
    bool valid;
    bool lapStarted;
    PortGyroRingHeader last;
    float periodSec;
    // Frames that found the ring overrun, and frames that left it for the next one.
    unsigned stalls;
    unsigned waits;
};

// Where the current bias estimate came from.
enum {
    PORT_GYRO_BIAS_NONE = 0,
    PORT_GYRO_BIAS_CONSOLE = 1,
    PORT_GYRO_BIAS_STORED = 2,
    PORT_GYRO_BIAS_LEARNED = 3
};

// Sums over the running half-second block and the still blocks that contradict the bias.
struct PortGyroStillness {
    float seconds;
    int samples;
    int first[3];
    int sum[3];
    int squares[3];
    int accelSamples;
    int accelSum[3];
    int runBlocks;
    float runMean[3];
    float runAccel[3];
    float spreadDps;
};

// Outcome of the last calibration the player asked for.
enum {
    PORT_GYRO_CALIBRATION_IDLE = 0,
    PORT_GYRO_CALIBRATION_RUNNING = 1,
    PORT_GYRO_CALIBRATION_DONE = 2,
    PORT_GYRO_CALIBRATION_MOVED = 3,
    PORT_GYRO_CALIBRATION_FAILED = 4
};

struct PortGyroCalibration {
    int result;
    int framesLeft;
    float waitSec;
    int blocks;
    float first[3];
    float firstAccel[3];
    float total[3];
};

// Who used the motion of a frame; a change of reader begins a new aim.
enum {
    PORT_GYRO_READER_NONE = 0,
    PORT_GYRO_READER_LOCK = 1,
    PORT_GYRO_READER_AIM = 2
};

// Turn of the console since the centre pose, which is the one aiming began at.
struct PortGyroAnchor {
    // Quaternion from the present axes of the console to those of the centre pose: x, y, z, w.
    float turn[4];
    // Where the top screen points, left and up from where it pointed at the centre pose.
    float yawRad;
    float pitchRad;
    float seconds;
    // Consecutive half-second blocks at rest.
    int restBlocks;
};

struct PortGyroState {
    bool hardwareEnabled;
    bool accelEnabled;
    bool suspended;
    // An aim camera or turret used the motion of the previous frame.
    bool consumed;
    // A weapon lock-on asked about the motion of the previous frame.
    bool lockHeld;
    int reader;
    int settleFrames;
    int biasSource;
    // Still blocks behind the bias; as many contrary ones are needed to replace it.
    int biasBlocks;
    float biasX;
    float biasY;
    float biasZ;
    PortGyroStillness still;
    PortGyroCalibration calibration;
    PortGyroAnchor anchor;
    float pendingYawRad;
    float pendingPitchRad;
    // Turn made during a lock-on, fading over half a second.
    float lockYawDeg;
    float lockPitchDeg;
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

// Clamp a lock-on release step into the supported range.
inline int PortGyroSanitizeLockBreak(int level)
{
    if (level < PORT_GYRO_LOCK_BREAK_OFF)
        return PORT_GYRO_LOCK_BREAK_OFF;
    if (level > PORT_GYRO_LOCK_BREAK_LARGE)
        return PORT_GYRO_LOCK_BREAK_LARGE;
    return level;
}

// Validate the raw-to-dps calibration coefficient and fall back when out of range.
float PortGyroSanitizeCoeff(float coeff);

// Reset gyroscope filter, centre pose, bias, pending deltas, and hardware tracking state.
void PortGyroStateReset(PortGyroState *state);

// Advance the reader to a ring position and return how many entries before it are new.
// - zero on the first call, and after a stall longer than the ring, whose motion is lost
// - measures the sample period over each full lap
int PortGyroRingAdvance(PortGyroRingReader *reader, const PortGyroRingHeader &header);

// Integrate one frame of 3DS hardware gyro samples into yaw and pitch radians.
// - the sums since aiming began are the screen's turn from the centre pose, along that pose's axes
bool PortGyroStep(PortGyroState *state, const PortGyroConfig &cfg, const PortGyroSamples &samples, int hwAccelX,
                  int hwAccelY, int hwAccelZ, float *outYawRad, float *outPitchRad);

// Compute the refcount-safe gyroscope hardware transition for the requested runtime state.
int PortGyroDesiredHardwareTransition(bool currentlyEnabled, int mode, bool inGameplay, bool suspended, bool exiting);

// Convert a bias between deg/s and the settings text, three hundredths separated by commas.
bool PortGyroParseBias(const char *text, float bias[3]);
void PortGyroFormatBias(const float bias[3], char *text, unsigned size);

void PortGyroSetMode(int mode);
int PortGyroGetMode();
void PortGyroSetSensitivity(int sensitivity);
int PortGyroGetSensitivity();
void PortGyroSetLockBreak(int level);
int PortGyroGetLockBreak();
void PortGyroSyncActive(bool inGameplay);
void PortGyroSample();
bool PortGyroConsumeAimDelta(float fovDeg, bool invertX, bool invertY, float *outBetaRad, float *outAlphaRad);
bool PortGyroConsumeTurretDelta(bool invertX, bool invertY, float *outYawRad, float *outPitchRad);
// Return true when the console has turned far enough to release the current weapon lock-on.
// - called once in every frame of the lock-on; a frame without a call starts the turn afresh
// - the size of the turn is physical, whatever the sensitivity and zoom are
bool PortGyroBreaksLock();
void PortGyroSuspend();
void PortGyroOnResumeFrame();
void PortGyroShutdown();

// Start from the bias of an earlier session, unless this session has already learned one.
void PortGyroSetStoredBias(const float bias[3]);
// Measure the bias over about two seconds of rest, after a second for the button press to settle.
// - powers the sensors for that time, in a menu and with gyro aiming off too
// - any motion ends it with PORT_GYRO_CALIBRATION_MOVED and keeps the old bias
void PortGyroCalibrateStart();
int PortGyroCalibrationResult();
// Give the bias once when it differs from the stored one and is due for storing.
// - at most one per five minutes of sampling, except right after a calibration
bool PortGyroTakeBiasToStore(float bias[3]);

#ifdef GTASA_3DS_TEST_HARNESS
enum {
    PORT_GYRO_CAPTURE_MAX_SECONDS = 150,
    PORT_GYRO_CAPTURE_MAX_LINES = 4500,
    PORT_GYRO_CAPTURE_LINE_MS = 25
};

// Log raw samples and filter output for a bounded time, whatever the aiming mode is.
// - powers both sensors afresh during gameplay and leaves the player's gyro setting unchanged
// - keeps the bias learned so far
// - starting again ends the running capture first
void PortGyroCaptureStart(int seconds);
// Write the capture summary and return the sensors to the state the setting asks for.
void PortGyroCaptureStop();
bool PortGyroCaptureActive();
// Add a rotation rate, in deg/s on the sensor axes, to every sample until it is set again.
void PortGyroInjectRate(int hwRateX, int hwRateY, int hwRateZ);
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
    PortGyroRingHeader ring;
    short ringEntries[PORT_GYRO_RING_SIZE][3];
    // Header reads that catch the service halfway through a tick write.
    int tornReads;
    int hwAccelX;
    int hwAccelY;
    int hwAccelZ;
    // Console calibration: zero point, positive unit, and negative unit for each axis.
    int calibration[9];
    bool calibrationShouldFail;
    int calibrationReads;
#ifdef GTASA_3DS_TEST_HARNESS
    unsigned nowMs;
    int captureStarts;
    int captureLines;
    int captureSummaries;
    char captureText[360];
#endif
};

// Reset runtime gyroscope state and attach an optional host test backend.
void PortGyroHostResetForTest(PortGyroHostBackend *backend);
#endif

#endif
