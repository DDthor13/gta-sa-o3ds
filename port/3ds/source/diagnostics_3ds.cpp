#include <3ds.h>

#include "platform/platform.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "suspend_3ds.h"
#include "threads_3ds.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#undef fopen
#undef mkdir

namespace {

#ifndef GTASA_3DS_LOG_SIZE_LIMIT
#define GTASA_3DS_LOG_SIZE_LIMIT (2 * 1024 * 1024)
#endif
const unsigned int LOG_SIZE_LIMIT = GTASA_3DS_LOG_SIZE_LIMIT;
const unsigned int MAX_FAILURE_DETAILS = 48;
const unsigned int RECENT_FAILURE_COUNT = 16;
const char LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.log";
const char PREVIOUS_LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.prev.log";
// Measurement log path for scripted test runs.
const char MEASURE_PATH[] = "sdmc:/3ds/gtasa/user/measure.log";
const size_t MEASURE_LIMIT = 2 * 1024 * 1024;
// Room for the line that says the limit was reached
const size_t MEASURE_RESERVE = 128;
const size_t MEASURE_BUFFER_BYTES = 8192;
const int LOG_FLAGS = O_WRONLY | O_CREAT | O_APPEND;
// Rotation worker stack and priority, placed below stream and skinning threads.
const size_t ROTATE_STACK_BYTES = 16 * 1024;
const int ROTATE_PRIORITY = 0x32;
// Periodic reports flush in a single append per interval.
const unsigned long long REPORT_INTERVAL_MS = 10000;
const size_t REPORT_BUFFER_BYTES = 8192;

// Kept open across writes and flushed alongside the main log without rotation.
int measureFile = -1;
size_t measureSize;
bool measureFull;
char measureBuffer[MEASURE_BUFFER_BYTES];
size_t measureUsed;
// Start-up header lines cached and replayed at the top of each measurement run.
const char *const HEADER_PREFIXES[] = {"build: ", "memory grant: ", "draw distance: ", "texcache rate: ",
                                       "texcache stages: "};
const size_t HEADER_LINES = sizeof(HEADER_PREFIXES) / sizeof(HEADER_PREFIXES[0]);
char headerLine[HEADER_LINES][384];
size_t headerLength[HEADER_LINES];

LightLock diagnosticLock;
bool diagnosticReady;
char recentFailures[RECENT_FAILURE_COUNT][320];
unsigned int recentFailureNext;
unsigned int recentFailureSize;
unsigned int failureDetailCount;
// Log kept open; critical writes call fsync
int logFile = -1;
size_t logSize;
char reportBuffer[REPORT_BUFFER_BYTES];
size_t reportUsed;
unsigned long long reportWritten;
// Background worker state for log rotation and periodic buffered appends.
// - rotating: worker holds the log file descriptor while lines buffer
// - jobAppends: worker flushes handed-off report and measurement buffers
bool rotating;
int retiredFile = -1;
size_t retiredSize;
volatile int rotatedFile = -1;
volatile size_t rotatedSize;
volatile unsigned rotationUs;
volatile bool rotationDone;
volatile bool jobRotated;
bool jobAppends;
char jobBuffer[REPORT_BUFFER_BYTES];
size_t jobUsed;
char jobMeasure[MEASURE_BUFFER_BYTES];
size_t jobMeasureUsed;
// Worker thread reaped after taking its file descriptor; gate guards threadCreate.
Thread rotateThread;
LightLock rotateGate;
// Buffers scripted run event lines into the worker queue until handed off.
bool scriptLines;
bool scriptPending;
// Reentrancy depth tracking whether the current thread runs inside diagnostic logging.
__thread int diagnosticDepth;

void EnsureUserDirectory()
{
    mkdir("sdmc:/3ds", 0755);
    mkdir("sdmc:/3ds/gtasa", 0755);
    mkdir(PortGameUserDirectory(), 0755);
}

// Critical writes flush via fsync, not O_SYNC
bool OpenLog()
{
    if (logFile >= 0)
        return true;
    logFile = open(LOG_PATH, LOG_FLAGS, 0644);
    if (logFile < 0) {
        EnsureUserDirectory();
        logFile = open(LOG_PATH, LOG_FLAGS, 0644);
    }
    if (logFile < 0)
        return false;
    off_t size = lseek(logFile, 0, SEEK_END);
    logSize = size > 0 ? (size_t)size : 0;
    return true;
}

// Writes all bytes to the descriptor, stopping only on a write failure.
size_t WriteAll(int file, const char *data, size_t length)
{
    size_t done = 0;
    while (done < length) {
        ssize_t written = write(file, data + done, length - done);
        if (written <= 0)
            break;
        done += (size_t)written;
    }
    return done;
}

// Flushes handed-off measurement and report buffers, then rotates the log if over limit.
// - worker: non-NULL when running on the background worker thread
void RotateMain(void *worker)
{
    u64 start = svcGetSystemTick();
    diagnosticDepth++;
    if (jobMeasureUsed)
        WriteAll(measureFile, jobMeasure, jobMeasureUsed);
    int file = retiredFile;
    size_t size = retiredSize;
    if (jobUsed && file >= 0)
        size += WriteAll(file, jobBuffer, jobUsed);
    bool rotate = file >= 0 && size > LOG_SIZE_LIMIT;
    if (rotate) {
        start = svcGetSystemTick();
        close(file);
        remove(PREVIOUS_LOG_PATH);
        if (rename(LOG_PATH, PREVIOUS_LOG_PATH) != 0)
            remove(LOG_PATH);
        file = open(LOG_PATH, LOG_FLAGS, 0644);
        off_t opened = file >= 0 ? lseek(file, 0, SEEK_END) : 0;
        size = opened > 0 ? (size_t)opened : 0;
    }
    rotatedSize = size;
    rotatedFile = file;
    jobRotated = rotate;
    rotationUs = (unsigned)((svcGetSystemTick() - start) / (SYSCLOCK_ARM11 / 1000000));
    // Wait for the creator to finish storing rotateThread before retiring for reaping.
    if (worker) {
        LightLock_Lock(&rotateGate);
        LightLock_Unlock(&rotateGate);
        PortThreadRetire(threadGetCurrent());
    }
    diagnosticDepth--;
    __sync_synchronize();
    rotationDone = true;
}

// Hands the active log descriptor and prepared job state to a background worker.
void StartWorker()
{
    retiredFile = logFile;
    retiredSize = logSize;
    logFile = -1;
    rotationDone = false;
    rotating = true;
    // Core 2 when the reader got it
    int core = PortThreadCore(PORT_THREAD_READER) == 2 ? 2 : -2;
    // Gate stays locked until rotateThread holds the created thread handle.
    LightLock_Lock(&rotateGate);
    rotateThread = threadCreate(RotateMain, &rotateThread, ROTATE_STACK_BYTES, ROTATE_PRIORITY, core, false);
    if (!rotateThread && core != -2)
        rotateThread = threadCreate(RotateMain, &rotateThread, ROTATE_STACK_BYTES, ROTATE_PRIORITY, -2, false);
    LightLock_Unlock(&rotateGate);
    if (rotateThread)
        return;
    // No thread: rotate here, as before
    RotateMain(NULL);
}

// Starts a rotation-only worker job with no buffered lines attached.
void StartRotation()
{
    jobAppends = false;
    jobUsed = 0;
    jobMeasureUsed = 0;
    StartWorker();
}

size_t FormatLine(char *line, size_t size, const char *text);

// Takes the worker's file, waiting if needed
void FinishRotation()
{
    while (!rotationDone)
        svcSleepThread(1000000);
    __sync_synchronize();
    // Reap the worker thread handle after it finishes and signals completion.
    if (rotateThread)
        PortThreadReap(rotateThread);
    rotateThread = NULL;
    logFile = rotatedFile;
    logSize = rotatedSize;
    rotating = false;
    jobAppends = false;
    // Append-only worker jobs skip log rotation when still under the size limit.
    if (!jobRotated)
        return;
    char text[64];
    snprintf(text, sizeof(text), "log rotated: worker=%uus", rotationUs);
    char line[96];
    size_t length = FormatLine(line, sizeof(line), text);
    if (length && reportUsed + length <= sizeof(reportBuffer)) {
        memcpy(reportBuffer + reportUsed, line, length);
        reportUsed += length;
    }
}

void Append(const char *data, size_t length)
{
    while (length) {
        ssize_t written = write(logFile, data, length);
        if (written <= 0)
            return;
        data += written;
        length -= (size_t)written;
        logSize += (size_t)written;
    }
}

size_t FormatLine(char *line, size_t size, const char *text)
{
    int result = snprintf(line, size, "[%llu] %s\n", osGetTime(), text);
    if (result <= 0)
        return 0;
    size_t length = (size_t)result;
    if (length >= size) {
        length = size - 1;
        line[length - 1] = '\n';
    }
    return length;
}

// Matches "<tag> snap: " lines by checking the suffix before the first colon.
bool IsSnap(const char *text)
{
    const char *colon = strchr(text, ':');
    return colon && colon - text > 5 && strncmp(colon - 5, " snap", 5) == 0;
}

// Selects lines written to the scripted measurement log by prefix or snap suffix.
bool IsMeasurement(const char *text)
{
    static const char *const prefixes[] = {
        "test input: snap: ", "test input: script loaded", "test input: script error", "test switch: player control",
        "exit requested: ",   "build: ",                   "memory grant: ",          "draw distance: ",
        "startup stage: ",    "startup total: ",           "startup frame: ",         "startup command: ",
        "texcache rate: ",    "texcache stages: ",
    };
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++)
        if (strncmp(text, prefixes[i], strlen(prefixes[i])) == 0)
            return true;
    return IsSnap(text);
}

// Pending bytes out; sync on critical writes
void FlushMeasurement(bool sync = false)
{
    if (measureFile < 0)
        return;
    if (measureUsed) {
        size_t done = 0;
        while (done < measureUsed) {
            ssize_t written = write(measureFile, measureBuffer + done, measureUsed - done);
            if (written <= 0)
                break;
            done += (size_t)written;
        }
        measureSize += measureUsed;
        measureUsed = 0;
    }
    if (sync)
        fsync(measureFile);
}

void HandOff();

void AddMeasurement(const char *line, size_t length)
{
    // Hand buffered script lines to an idle worker before flushing synchronously.
    if (measureUsed + length > sizeof(measureBuffer) && scriptLines)
        HandOff();
    // Wait if an append worker currently owns the measurement and log descriptors.
    if (measureUsed + length > sizeof(measureBuffer) && rotating && jobAppends)
        FinishRotation();
    if (measureUsed + length > sizeof(measureBuffer))
        FlushMeasurement();
    memcpy(measureBuffer + measureUsed, line, length);
    measureUsed += length;
}

// A measurement line joins the file
void QueueMeasurement(const char *text, const char *line, size_t length)
{
    // Cache start-up header lines so each measurement run replays them first.
    for (size_t i = 0; i < HEADER_LINES && length && length <= sizeof(headerLine[i]); i++)
        if (strncmp(text, HEADER_PREFIXES[i], strlen(HEADER_PREFIXES[i])) == 0) {
            memcpy(headerLine[i], line, length);
            headerLength[i] = length;
        }
    if (measureFile < 0)
        return;
    if (measureFull || !length || !IsMeasurement(text))
        return;
    size_t total = measureSize + measureUsed;
    if (total + length + MEASURE_RESERVE > MEASURE_LIMIT) {
        char note[96];
        snprintf(note, sizeof(note), "measurement log full at %u bytes; later lines dropped", (unsigned)total);
        char full[MEASURE_RESERVE];
        size_t fullLength = FormatLine(full, sizeof(full), note);
        measureFull = true;
        if (fullLength)
            AddMeasurement(full, fullLength);
        return;
    }
    AddMeasurement(line, length);
}

// Appends pending reports and the current line to the main log file.
// - wait: finish any active rotation immediately instead of buffering
// - sync: fsync descriptors on failures, exits, or explicit dumps
// - active append jobs are always waited for so line ordering stays intact
void WriteLog(const char *line, size_t length, bool wait = false, bool sync = false)
{
    unsigned long long start = PortCountersNow();
    if (rotating && (rotationDone || wait || sync || jobAppends))
        FinishRotation();
    // Flush buffered measurement lines alongside every main log flush.
    FlushMeasurement(sync);
    // Rotating: the line joins the waiting reports
    if (rotating && reportUsed + length <= sizeof(reportBuffer)) {
        if (length)
            memcpy(reportBuffer + reportUsed, line, length);
        reportUsed += length;
        PortCountersLog(start);
        return;
    }
    if (rotating)
        FinishRotation();
    if (OpenLog()) {
        // One write call keeps it one append
        if (reportUsed && length && reportUsed + length <= sizeof(reportBuffer)) {
            memcpy(reportBuffer + reportUsed, line, length);
            reportUsed += length;
            length = 0;
        }
        Append(reportBuffer, reportUsed);
        Append(line, length);
        if (sync)
            fsync(logFile);
    }
    // An unwritable log drops the reports
    reportUsed = 0;
    scriptPending = false;
    reportWritten = osGetTime();
    // Start a background worker to rotate once the log exceeds its limit.
    if (logFile >= 0 && logSize > LOG_SIZE_LIMIT)
        StartRotation();
    PortCountersLog(start);
}

// Hands pending periodic reports and measurement buffers to a background worker.
// - if a worker is already busy, reports wait for the next poll
void QueueReports()
{
    unsigned long long start = PortCountersNow();
    if (rotating && rotationDone)
        FinishRotation();
    if (rotating) {
        PortCountersLog(start);
        return;
    }
    if (!OpenLog()) {
        WriteLog(NULL, 0);
        return;
    }
    jobAppends = true;
    memcpy(jobBuffer, reportBuffer, reportUsed);
    jobUsed = reportUsed;
    reportUsed = 0;
    scriptPending = false;
    jobMeasureUsed = 0;
    if (measureFile >= 0) {
        memcpy(jobMeasure, measureBuffer, measureUsed);
        jobMeasureUsed = measureUsed;
        measureSize += measureUsed;
        measureUsed = 0;
    }
    reportWritten = osGetTime();
    StartWorker();
    PortCountersLog(start);
}

// Hands waiting buffered lines to an idle worker, or defers until the next poll.
void HandOff()
{
    if (rotating && !rotationDone)
        return;
    QueueReports();
}

// Appends a scripted event line to the report buffer for per-frame worker handoff.
// - full buffer flushes synchronously rather than dropping lines
void QueueEvent(const char *text)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
    QueueMeasurement(text, line, length);
    if (!length)
        return;
    if (reportUsed + length > sizeof(reportBuffer))
        HandOff();
    if (reportUsed + length > sizeof(reportBuffer))
        WriteLog(NULL, 0, true);
    memcpy(reportBuffer + reportUsed, line, length);
    reportUsed += length;
    scriptPending = true;
}

// Formats and writes an event line, optionally waiting for rotation and syncing.
void WriteEvent(const char *text, bool wait = false, bool sync = false)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
    QueueMeasurement(text, line, length);
    if (length)
        WriteLog(line, length, wait, sync);
}

void LockDiagnostics()
{
    if (!diagnosticReady) {
        LightLock_Init(&diagnosticLock);
        LightLock_Init(&rotateGate);
        diagnosticReady = true;
    }
    LightLock_Lock(&diagnosticLock);
    diagnosticDepth++;
}

void UnlockDiagnostics()
{
    diagnosticDepth--;
    LightLock_Unlock(&diagnosticLock);
}

bool SuppressFailure(const char *text)
{
    for (unsigned int i = 0; i < recentFailureSize; i++)
        if (strcmp(recentFailures[i], text) == 0)
            return true;

    if (failureDetailCount >= MAX_FAILURE_DETAILS) {
        if (failureDetailCount == MAX_FAILURE_DETAILS) {
            failureDetailCount++;
            WriteEvent("failure detail limit reached; later unique failures suppressed");
        }
        return true;
    }

    snprintf(recentFailures[recentFailureNext], sizeof(recentFailures[recentFailureNext]), "%s", text);
    recentFailureNext = (recentFailureNext + 1) % RECENT_FAILURE_COUNT;
    if (recentFailureSize < RECENT_FAILURE_COUNT)
        recentFailureSize++;
    failureDetailCount++;
    return false;
}

}  // namespace

void PortDiagEvent(const char *event, const char *detail)
{
    int savedError = errno;
    char text[360];
    if (detail)
        snprintf(text, sizeof(text), "%s: %s", event, detail);
    else
        snprintf(text, sizeof(text), "%s", event);

    // Shutdown and failure exits must wait for any running rotation before returning.
    bool last = strcmp(event, "shutdown") == 0 || strcmp(event, "clean exit") == 0 ||
                strcmp(event, "startup failed") == 0;
    // Sync exits, startup failures, and explicit screen page dumps to storage.
    bool sync = last || (strcmp(event, "screen") == 0 && detail && strcmp(detail, "pages written") == 0);
    if (strcmp(event, "state") == 0)
        PortDiagScreenState(detail);
    else if (strcmp(event, "startup") == 0 || strcmp(event, "shutdown") == 0)
        PortDiagScreenState(event);
    else if (strcmp(event, "startup failed") == 0)
        PortDiagScreenFailure(event, detail, 0);
    else if (strcmp(event, "clean exit") == 0)
        PortDiagScreenState(event);

    LockDiagnostics();
    // Scripted run lines buffer to the worker unless immediate flushing or sync is required.
    if (scriptLines && !last && !sync)
        QueueEvent(text);
    else
        WriteEvent(text, last || sync, sync);
    UnlockDiagnostics();
    errno = savedError;
}

void PortDiagFailure(const char *operation, const char *path, int error)
{
    int savedError = errno;
    char text[320];
    snprintf(text, sizeof(text), "%s failed errno=%d path=%s", operation, error, path ? path : "<null>");

    PortDiagScreenFailure(operation, path, error);
    LockDiagnostics();
    // Wait and sync immediately because a logged failure may precede a crash.
    if (!SuppressFailure(text))
        WriteEvent(text, true, true);
    UnlockDiagnostics();
    errno = savedError;
}

// Writes and syncs an event line immediately, bypassing script buffering.
void PortDiagEventNow(const char *event, const char *detail)
{
    int savedError = errno;
    char text[360];
    snprintf(text, sizeof(text), "%s: %s", event, detail);
    LockDiagnostics();
    WriteEvent(text, true, true);
    UnlockDiagnostics();
    errno = savedError;
}

bool PortDiagHeldHere()
{
    return diagnosticDepth > 0;
}

void PortDiagReport(const char *event, const char *detail)
{
    int savedError = errno;
    char text[640];
    snprintf(text, sizeof(text), "%s: %s", event, detail ? detail : "");
    char line[672];
    size_t length = FormatLine(line, sizeof(line), text);

    LockDiagnostics();
    QueueMeasurement(text, line, length);
    // Flush full buffers through the worker first, waiting synchronously if still full.
    if (reportUsed + length > sizeof(reportBuffer))
        QueueReports();
    if (reportUsed + length > sizeof(reportBuffer))
        WriteLog(NULL, 0, true);
    memcpy(reportBuffer + reportUsed, line, length);
    reportUsed += length;
    // Script snap reports flush at the next frame poll or periodic interval.
    scriptPending = scriptPending || (scriptLines && IsSnap(text));
    if (osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
        QueueReports();
    UnlockDiagnostics();
    errno = savedError;
}

// Opens and resets the scripted measurement log, prepending cached headers and families.
void PortDiagMeasureBegin(const char *families)
{
    int savedError = errno;
    LockDiagnostics();
    // Wait for any active append worker that still holds the measurement descriptor.
    if (rotating && jobAppends)
        FinishRotation();
    if (measureFile >= 0)
        close(measureFile);
    measureFile = -1;
    measureSize = 0;
    measureUsed = 0;
    measureFull = false;
    EnsureUserDirectory();
    remove(MEASURE_PATH);
    measureFile = open(MEASURE_PATH, LOG_FLAGS, 0644);
    if (measureFile < 0) {
        char text[64];
        snprintf(text, sizeof(text), "measure log failed errno=%d", errno);
        WriteEvent(text);
    } else {
        // Replay cached start-up header lines before the families line.
        for (size_t i = 0; i < HEADER_LINES; i++)
            if (headerLength[i])
                AddMeasurement(headerLine[i], headerLength[i]);
        char text[96];
        char line[128];
        snprintf(text, sizeof(text), "measure: %s", families ? families : "");
        size_t length = FormatLine(line, sizeof(line), text);
        if (length)
            AddMeasurement(line, length);
    }
    UnlockDiagnostics();
    errno = savedError;
}

// Enables buffering scripted event lines off the caller thread onto the worker.
void PortDiagScriptLines(bool on)
{
    LockDiagnostics();
    scriptLines = on;
    UnlockDiagnostics();
}

// Hands waiting buffered lines to the worker once it becomes idle.
void PortDiagPoll()
{
    if (!scriptPending)
        return;
    int savedError = errno;
    LockDiagnostics();
    if (scriptPending)
        HandOff();
    UnlockDiagnostics();
    errno = savedError;
}

void PortDiagSuspend()
{
    int savedError = errno;
    LockDiagnostics();
    if (rotating)
        FinishRotation();
    // Flush buffered logs to SDMC without spawning a rotation worker during suspend.
    if (measureFile >= 0)
        FlushMeasurement(true);
    if (reportUsed) {
        if (OpenLog())
            Append(reportBuffer, reportUsed);
        reportUsed = 0;
        scriptPending = false;
        reportWritten = osGetTime();
    }
    if (logFile >= 0)
        fsync(logFile);
    UnlockDiagnostics();
    errno = savedError;
}

void PortDiagResume()
{
}
