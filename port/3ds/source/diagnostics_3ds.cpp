#include <3ds.h>

#include "platform/platform.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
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
// task-8.39: superseded
// const unsigned int LOG_SIZE_LIMIT = 32 * 1024;
const unsigned int LOG_SIZE_LIMIT = GTASA_3DS_LOG_SIZE_LIMIT;
const unsigned int MAX_FAILURE_DETAILS = 48;
const unsigned int RECENT_FAILURE_COUNT = 16;
const char LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.log";
const char PREVIOUS_LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.prev.log";
// task-8.19: measurement lines of a scripted run
const char MEASURE_PATH[] = "sdmc:/3ds/gtasa/user/measure.log";
// task-8.21: superseded, a snap grew to nine lines
// const size_t MEASURE_LIMIT = 256 * 1024;
// const size_t MEASURE_LIMIT = 1024 * 1024;
const size_t MEASURE_LIMIT = 2 * 1024 * 1024;
// Room for the line that says the limit was reached
const size_t MEASURE_RESERVE = 128;
const size_t MEASURE_BUFFER_BYTES = 8192;
// task-50: superseded, O_SYNC stalled SDMMC every 10 s
// const int LOG_FLAGS = O_WRONLY | O_CREAT | O_APPEND | O_SYNC;
const int LOG_FLAGS = O_WRONLY | O_CREAT | O_APPEND;
// task-6.42: rotation worker, below the main thread
const size_t ROTATE_STACK_BYTES = 16 * 1024;
// task-50: superseded, competed with stream and skinning
// const int ROTATE_PRIORITY = 0x31;
const int ROTATE_PRIORITY = 0x32;
// task-6.29: periodic reports, one append per interval
const unsigned long long REPORT_INTERVAL_MS = 10000;
const size_t REPORT_BUFFER_BYTES = 8192;

// task-8.19: kept open, appended with the log's flush
// - no rotation: writers never close, rename or open
int measureFile = -1;
size_t measureSize;
bool measureFull;
char measureBuffer[MEASURE_BUFFER_BYTES];
size_t measureUsed;
// task-8.21: start-up lines the header repeats
// - kept whenever they are written
// task-8.21: superseded, no draw distance
// const char *const HEADER_PREFIXES[] = {"build: ", "memory grant: "};
// task-6.12: superseded, without the cache generation
// const char *const HEADER_PREFIXES[] = {"build: ", "memory grant: ", "draw distance: "};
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
// task-6.42: rotation on a worker thread
// - writers then never close, rename or open
// - lines meanwhile wait in the report buffer
// task-8.38: the worker also takes the periodic append
// - rotating: a worker holds the log's file
// - jobAppends: it writes the reports handed to it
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
// task-6.63: the worker, freed when its file is taken
Thread rotateThread;
// task-6.63: the creator holds it across threadCreate
LightLock rotateGate;
// task-8.58: a running script's lines go to the worker
// - scriptLines: events join the reports
// - scriptPending: lines not yet handed to it
bool scriptLines;
bool scriptPending;
// task-8.60: this thread inside the log's code
// - its opens fail under the lock; no line then
__thread int diagnosticDepth;

void EnsureUserDirectory()
{
    mkdir("sdmc:/3ds", 0755);
    mkdir("sdmc:/3ds/gtasa", 0755);
    mkdir(PortGameUserDirectory(), 0755);
}

// task-6.29: superseded per-line open, append, close
// - path operations dominated each line's cost
// void RotateLog(size_t incoming)
// {
//     struct stat info;
//     if (stat(LOG_PATH, &info) != 0 || info.st_size < 0 ||
//         (unsigned long long)info.st_size + incoming <= LOG_SIZE_LIMIT)
//         return;
//
//     remove(PREVIOUS_LOG_PATH);
//     if (rename(LOG_PATH, PREVIOUS_LOG_PATH) == 0)
//         return;
//
//     FILE *file = fopen(LOG_PATH, "wb");
//     if (file)
//         fclose(file);
// }
//
// void WriteEvent(const char *text)
// {
//     char line[384];
//     int result = snprintf(line, sizeof(line), "[%llu] %s\n", osGetTime(), text);
//     if (result <= 0)
//         return;
//     size_t length = (size_t)result;
//     if (length >= sizeof(line)) {
//         length = sizeof(line) - 1;
//         line[length - 1] = '\n';
//     }
//
//     EnsureUserDirectory();
//     RotateLog(length);
//     FILE *file = fopen(LOG_PATH, "ab");
//     if (!file)
//         return;
//     fwrite(line, 1, length, file);
//     fflush(file);
//     fclose(file);
// }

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

// task-6.42: superseded rotation on the writing thread
// - 80 to 89 ms in one game frame (Azahar)
// void RotateLog(size_t incoming)
// {
//     if (logFile < 0 || logSize + incoming <= LOG_SIZE_LIMIT)
//         return;
//     close(logFile);
//     logFile = -1;
//     remove(PREVIOUS_LOG_PATH);
//     if (rename(LOG_PATH, PREVIOUS_LOG_PATH) != 0)
//         remove(LOG_PATH);
//     OpenLog();
// }

// task-8.38: all of the bytes, or up to a failed write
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

// task-6.42: same rule: keep the previous generation
// worker: non-NULL on the rotation thread
// task-8.38: first the handed measurement lines and reports
// - then a rotation once the log is past its limit
void RotateMain(void *worker)
{
    u64 start = svcGetSystemTick();
    diagnosticDepth++;
    // task-8.38: superseded, rotation only
    // close(retiredFile);
    // remove(PREVIOUS_LOG_PATH);
    // if (rename(LOG_PATH, PREVIOUS_LOG_PATH) != 0)
    //     remove(LOG_PATH);
    // int file = open(LOG_PATH, LOG_FLAGS, 0644);
    // off_t size = file >= 0 ? lseek(file, 0, SEEK_END) : 0;
    // rotatedSize = size > 0 ? (size_t)size : 0;
    // rotatedFile = file;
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
    // task-6.63: listed before done, freed by the taker
    // - past the gate the handle is stored
    if (worker) {
        LightLock_Lock(&rotateGate);
        LightLock_Unlock(&rotateGate);
        PortThreadRetire(threadGetCurrent());
    }
    diagnosticDepth--;
    __sync_synchronize();
    rotationDone = true;
}

// Hands the full log to a worker
// task-8.38: with the job set by the caller
void StartWorker()
{
    retiredFile = logFile;
    retiredSize = logSize;
    logFile = -1;
    rotationDone = false;
    rotating = true;
    // Core 2 when the reader got it
    int core = PortThreadCore(PORT_THREAD_READER) == 2 ? 2 : -2;
    // task-6.63: superseded, a detached exit frees its running stack
    // if (threadCreate(RotateMain, NULL, ROTATE_STACK_BYTES, ROTATE_PRIORITY, core, true))
    //     return;
    // if (core != -2 && threadCreate(RotateMain, NULL, ROTATE_STACK_BYTES, ROTATE_PRIORITY, -2, true))
    //     return;
    // task-6.63: held until the handle is stored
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

// task-8.38: a worker job without lines: rotation only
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
    // task-6.63: free the worker once it has ended
    if (rotateThread)
        PortThreadReap(rotateThread);
    rotateThread = NULL;
    logFile = rotatedFile;
    logSize = rotatedSize;
    rotating = false;
    jobAppends = false;
    // task-8.38: an append job may end without rotating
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

// task-8.58: a "<tag> snap: " line; the tag ends at the first colon
bool IsSnap(const char *text)
{
    const char *colon = strchr(text, ':');
    return colon && colon - text > 5 && strncmp(colon - 5, " snap", 5) == 0;
}

// task-8.19: lines that belong in the measurement file
// - any "<tag> snap: " line, so a new family needs no change here
// - the other lines by prefix
bool IsMeasurement(const char *text)
{
    // task-8.21: superseded, a prefix per snap family
    // static const char *const prefixes[] = {
    //     "counters snap: ", "visibility snap: ", "test input: snap: ", "test input: script loaded",
    //     "test input: script error", "test switch: player control", "exit requested: ",
    //     "counters render snap: ", "counters update snap: ", "counters update counts snap: ", "counters vis snap: ",
    //     "build: ", "memory grant: ", "draw distance: ",
    // };
    // task-6.91: superseded, before the start-up table
    // static const char *const prefixes[] = {
    //     "test input: snap: ", "test input: script loaded", "test input: script error", "test switch: player control",
    //     "exit requested: ",   "build: ",                   "memory grant: ",          "draw distance: ",
    // };
    // task-6.12: and the cache generation lines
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
    // task-8.58: a script's lines: an idle worker first
    if (measureUsed + length > sizeof(measureBuffer) && scriptLines)
        HandOff();
    // task-8.38: an append job may hold the file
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
    // task-8.21: kept for the header of each run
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

// One append: pending reports, then the line
// - task-6.42: wait: write now even while rotating
// - task-50: sync: fsync on failure, exit or dump
// task-8.38: an append job is waited for, a rotation is not
// - lines stay synchronous and in order, as before
void WriteLog(const char *line, size_t length, bool wait = false, bool sync = false)
{
    unsigned long long start = PortCountersNow();
    // task-8.38: superseded, flushed before the job check
    // FlushMeasurement();
    // if (rotating && (rotationDone || wait))
    //     FinishRotation();
    if (rotating && (rotationDone || wait || sync || jobAppends))
        FinishRotation();
    // task-8.19: the measurement file goes out with each flush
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
    // task-6.42: superseded rotation before the append
    // if (OpenLog())
    //     RotateLog(reportUsed + length);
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
    // task-6.42: past the limit, a worker rotates
    if (logFile >= 0 && logSize > LOG_SIZE_LIMIT)
        StartRotation();
    PortCountersLog(start);
}

// task-8.38: the periodic append, handed to a worker
// - a busy worker: the reports wait for the next call
// - no worker: written here, as WriteLog did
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

// task-8.58: waiting lines to an idle worker
// - a busy one: they wait for the next poll
void HandOff()
{
    if (rotating && !rotationDone)
        return;
    QueueReports();
}

// task-8.58: a script's event line joins the reports
// - the frame's lines leave together at its poll
// - full buffer: as PortDiagReport, written rather than dropped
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

// task-6.42: wait: lines that must reach the file
void WriteEvent(const char *text, bool wait = false, bool sync = false)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
    QueueMeasurement(text, line, length);
    if (length)
        WriteLog(line, length, wait, sync);
}

// task-8.5: superseded by WriteLog's timing
// void TimedWriteEvent(const char *text)
// {
//     unsigned long long start = PortCountersNow();
//     WriteEvent(text);
//     PortCountersLog(start);
// }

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
    // task-8.6: superseded, too short for counters
    // char text[320];
    char text[360];
    if (detail)
        snprintf(text, sizeof(text), "%s: %s", event, detail);
    else
        snprintf(text, sizeof(text), "%s", event);

    // task-6.42: the last lines wait for a rotation
    bool last = strcmp(event, "shutdown") == 0 || strcmp(event, "clean exit") == 0 ||
                strcmp(event, "startup failed") == 0;
    // task-50: sync exits, failures and explicit log dumps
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
    // task-8.58: superseded, every event synchronous
    // WriteEvent(text, last);
    // - a script's lines to the worker, the last ones not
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
    // task-6.42: a failure may precede a crash
    if (!SuppressFailure(text))
        WriteEvent(text, true, true);
    UnlockDiagnostics();
    errno = savedError;
}

// task-8.60: written at once, as a failure is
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
    // task-6.31: superseded, the counters line grew
    // char text[360];
    // task-63: superseded, room for frame tail fields
    // char text[512];
    char text[640];
    snprintf(text, sizeof(text), "%s: %s", event, detail ? detail : "");
    // char line[384];
    // task-63: superseded, room for frame tail fields
    // char line[544];
    char line[672];
    size_t length = FormatLine(line, sizeof(line), text);

    LockDiagnostics();
    QueueMeasurement(text, line, length);
    // Full buffer: write it now rather than drop
    // task-8.38: to a worker; a busy one is waited for
    if (reportUsed + length > sizeof(reportBuffer))
        QueueReports();
    if (reportUsed + length > sizeof(reportBuffer))
        WriteLog(NULL, 0, true);
    memcpy(reportBuffer + reportUsed, line, length);
    reportUsed += length;
    // task-8.58: a script's snap reports leave at the next poll
    // - the periodic ones go with them or at the interval
    scriptPending = scriptPending || (scriptLines && IsSnap(text));
    // task-8.38: superseded, appended on this thread
    // if (osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
    //     WriteLog(NULL, 0);
    if (osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
        QueueReports();
    UnlockDiagnostics();
    errno = savedError;
}

// task-8.19: a scripted run starts its own file
// - called once at start-up, before the game loop
// task-8.21: families name the line families of the build
void PortDiagMeasureBegin(const char *families)
{
    int savedError = errno;
    LockDiagnostics();
    // task-8.38: an append job may hold the file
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
        // task-8.21: header, from the start-up lines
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

// task-8.58: a running script's lines off the caller
void PortDiagScriptLines(bool on)
{
    LockDiagnostics();
    scriptLines = on;
    UnlockDiagnostics();
}

// task-8.58: waiting lines to the worker once it is free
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
