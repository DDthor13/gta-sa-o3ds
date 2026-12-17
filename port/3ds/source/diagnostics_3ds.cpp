#include <3ds.h>

#include "platform/platform.h"
#include "audio_stats_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"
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
#ifdef GTASA_3DS_TEST_HARNESS
// Measurement log path for scripted runs that never rotates across intervals.
const char MEASURE_PATH[] = "sdmc:/3ds/gtasa/user/measure.log";
const size_t MEASURE_LIMIT = 2 * 1024 * 1024;
// Reserve trailing bytes for the line noting that the limit was reached.
const size_t MEASURE_RESERVE = 128;
const size_t MEASURE_BUFFER_BYTES = 8192;
#endif
const int LOG_FLAGS = O_WRONLY | O_CREAT | O_APPEND;
// Persistent worker stack and priority, placed below mixer, stream, reader, and skin threads.
const size_t LOG_STACK_BYTES = 16 * 1024;
const int LOG_PRIORITY = 0x32;
// Periodic reports batch into a single append once per interval.
const unsigned long long REPORT_INTERVAL_MS = 10000;
const size_t REPORT_BUFFER_BYTES = 16384;

#ifdef GTASA_3DS_TEST_HARNESS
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
#endif

// Acquired only by callers and never by the persistent background worker thread.
LightLock diagnosticLock;
char recentFailures[RECENT_FAILURE_COUNT][320];
unsigned int recentFailureNext;
unsigned int recentFailureSize;
unsigned int failureDetailCount;
// Main log descriptor stays open across writes and syncs on critical events.
int logFile = -1;
size_t logSize;
char reportBuffer[REPORT_BUFFER_BYTES];
size_t reportUsed;
unsigned long long reportWritten;
// Persistent worker synchronization and double-buffered handoff state:
// - workerBusy: worker owns job buffers and log descriptor until cleared
// - workerOwnsFd: worker holds logFile until the caller reclaims it
Thread workerThread;
#ifdef __3DS__
Handle workerHandle;
#endif
PortWorkerStackWatermark workerWatermark;
LightEvent workEvent;
LightEvent doneEvent;
volatile bool workerBusy;
volatile bool workerQuit;
volatile bool workerOwnsFd;
volatile int workerLogFile = -1;
volatile size_t workerLogSize;
#ifdef GTASA_3DS_TEST_HARNESS
int workerMeasureFile = -1;
#endif
volatile bool jobRotated;
volatile unsigned rotationUs;
char jobBuffer[REPORT_BUFFER_BYTES];
size_t jobUsed;
#ifdef GTASA_3DS_TEST_HARNESS
char jobMeasure[MEASURE_BUFFER_BYTES];
size_t jobMeasureUsed;
// Tracks scripted snap flushing and whether buffered lines await per-frame handoff.
bool scriptLines;
#endif
volatile bool pendingLines;
// Reentrancy depth tracking whether the current thread runs inside diagnostic logging.
__thread int diagnosticDepth;

void EnsureUserDirectory()
{
    mkdir("sdmc:/3ds", 0755);
    mkdir("sdmc:/3ds/gtasa", 0755);
    mkdir(PortGameUserDirectory(), 0755);
}

// Critical writes flush via fsync instead of opening the descriptor with O_SYNC.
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
void RunJob()
{
    u64 start = svcGetSystemTick();
    diagnosticDepth++;
#ifdef GTASA_3DS_TEST_HARNESS
    if (jobMeasureUsed && workerMeasureFile >= 0)
        WriteAll(workerMeasureFile, jobMeasure, jobMeasureUsed);
#endif
    int file = workerLogFile;
    size_t size = workerLogSize;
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
    workerLogSize = size;
    workerLogFile = file;
    jobRotated = rotate;
    rotationUs = (unsigned)((svcGetSystemTick() - start) / (SYSCLOCK_ARM11 / 1000000));
    diagnosticDepth--;
}

// Persistent worker loop that services handed-off flushes without touching diagnosticLock.
void WorkerMain(void *)
{
    for (;;) {
        LightEvent_Wait(&workEvent);
        __sync_synchronize();
        if (!workerBusy && workerQuit)
            break;
        if (!workerBusy)
            continue;
#ifdef __3DS__
        // Defer background log flushes briefly while radio stream reads hold SDMC.
        for (int waits = 0; waits < 20 && PortAudioStreamReading() && !workerQuit && !PortSuspendActive() &&
                            !PortSuspendExiting();
             waits++)
            svcSleepThread(2000000LL);
#endif
        RunJob();
        __sync_synchronize();
        workerBusy = false;
        __sync_synchronize();
        LightEvent_Signal(&doneEvent);
    }
    PortMemoryWorkerStackLeave(&workerWatermark);
}

// Lazily creates the persistent worker thread on core 2 with default-core fallback.
bool EnsureWorker()
{
    if (workerThread)
        return true;
    if (!PortMemoryWorkerStackAlloc(LOG_STACK_BYTES))
        return false;
    LightEvent_Init(&workEvent, RESET_ONESHOT);
    LightEvent_Init(&doneEvent, RESET_ONESHOT);
    workerQuit = false;
    // Place the worker alongside the reader on core 1 or core 2.
    int readerCore = PortThreadCore(PORT_THREAD_READER);
    int core = (readerCore == 1 || readerCore == 2) ? readerCore : -2;
    PortMemoryWorkerStackPrepare(&workerWatermark, LOG_STACK_BYTES);
    workerThread = threadCreate(WorkerMain, NULL, LOG_STACK_BYTES, LOG_PRIORITY, core, false);
    if (!workerThread && core == 1) {
        PortMemoryWorkerStackPrepare(&workerWatermark, LOG_STACK_BYTES);
        workerThread = threadCreate(WorkerMain, NULL, LOG_STACK_BYTES, LOG_PRIORITY, 2, false);
    }
    if (!workerThread && core != -2) {
        PortMemoryWorkerStackPrepare(&workerWatermark, LOG_STACK_BYTES);
        workerThread = threadCreate(WorkerMain, NULL, LOG_STACK_BYTES, LOG_PRIORITY, -2, false);
    }
    if (!workerThread) {
        PortMemoryWorkerStackCancel(&workerWatermark);
        PortMemoryWorkerStackFree(LOG_STACK_BYTES);
        return false;
    }
#ifdef __3DS__
    workerHandle = threadGetHandle(workerThread);
#endif
    return true;
}

size_t FormatLine(char *line, size_t size, const char *text);

// Reclaims the log descriptor after a completed job and records rotation timing.
void ReclaimWorker()
{
    if (!workerOwnsFd || workerBusy)
        return;
    __sync_synchronize();
    logFile = workerLogFile;
    logSize = workerLogSize;
    workerLogFile = -1;
    workerLogSize = 0;
    workerOwnsFd = false;
    bool rotated = jobRotated;
    jobRotated = false;
    if (!rotated)
        return;
    char text[64];
    snprintf(text, sizeof(text), "log rotated: worker=%uus", rotationUs);
    char line[96];
    size_t length = FormatLine(line, sizeof(line), text);
    if (length && reportUsed + length <= sizeof(reportBuffer)) {
        memcpy(reportBuffer + reportUsed, line, length);
        reportUsed += length;
        pendingLines = true;
    }
}

// Waits for an in-flight worker job via doneEvent and reclaims the descriptor.
void DrainWorker()
{
    while (workerBusy)
        LightEvent_Wait(&doneEvent);
    __sync_synchronize();
    ReclaimWorker();
}

// Hands prepared job buffers and descriptor ownership to the worker or runs inline.
void DispatchJob()
{
    workerLogFile = logFile;
    workerLogSize = logSize;
#ifdef GTASA_3DS_TEST_HARNESS
    workerMeasureFile = measureFile;
#endif
    logFile = -1;
    workerOwnsFd = true;
    jobRotated = false;
    if (EnsureWorker()) {
        __sync_synchronize();
        workerBusy = true;
        __sync_synchronize();
        LightEvent_Signal(&workEvent);
        return;
    }
    RunJob();
    ReclaimWorker();
}

// Starts a rotation-only worker job with no buffered lines attached.
void StartRotation()
{
    jobUsed = 0;
#ifdef GTASA_3DS_TEST_HARNESS
    jobMeasureUsed = 0;
#endif
    DispatchJob();
}

// Stops and joins the persistent worker thread cleanly during shutdown or exit.
void StopWorker()
{
    DrainWorker();
    if (!workerThread)
        return;
    workerQuit = true;
    __sync_synchronize();
    LightEvent_Signal(&workEvent);
#ifdef __3DS__
    if (PortThreadFreeEnded(workerThread, workerHandle)) {
        workerThread = NULL;
        workerHandle = 0;
        PortMemoryWorkerStackFree(LOG_STACK_BYTES);
    }
#else
    threadJoin(workerThread, U64_MAX);
    threadFree(workerThread);
    workerThread = NULL;
    PortMemoryWorkerStackFree(LOG_STACK_BYTES);
#endif
    workerQuit = false;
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

#ifdef GTASA_3DS_TEST_HARNESS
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
#endif

bool IsShutdownEvent(const char *event)
{
    return strcmp(event, "shutdown") == 0 || strcmp(event, "clean exit") == 0;
}

// Identifies lifecycle and failure events that flush and fsync synchronously on callers.
bool IsCriticalEvent(const char *event, const char *detail)
{
    if (IsShutdownEvent(event) || strcmp(event, "build") == 0 || strcmp(event, "memory grant") == 0 ||
        strcmp(event, "memory grant halt") == 0 || strcmp(event, "state") == 0 || strcmp(event, "startup") == 0 ||
        strcmp(event, "startup failed") == 0 || strcmp(event, "texcache unavailable") == 0)
        return true;
    return strcmp(event, "screen") == 0 && detail && strcmp(detail, "pages written") == 0;
}

void HandOff();

#ifdef GTASA_3DS_TEST_HARNESS
// Writes pending measurement bytes to storage and optionally syncs the descriptor.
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

void AddMeasurement(const char *line, size_t length)
{
    // Hand buffered measurement lines to an idle worker before flushing synchronously.
    if (measureUsed + length > sizeof(measureBuffer))
        HandOff();
    // Wait for an active worker before touching the shared measurement descriptor directly.
    if (measureUsed + length > sizeof(measureBuffer) && workerBusy)
        DrainWorker();
    if (measureUsed + length > sizeof(measureBuffer))
        FlushMeasurement();
    memcpy(measureBuffer + measureUsed, line, length);
    measureUsed += length;
}

// Appends matching lines to the measurement buffer and caches start-up header lines.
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
#endif

// Drains any active worker, then appends buffered reports and the current line synchronously.
// - sync: fsync descriptors on lifecycle checkpoints, failures, exits, or explicit dumps
// - allowRotate: start a background rotation job when the write crosses the size limit
void WriteLog(const char *line, size_t length, bool sync = false, bool allowRotate = true)
{
    unsigned long long start = PortCountersNow();
    DrainWorker();
#ifdef GTASA_3DS_TEST_HARNESS
    FlushMeasurement(sync);
#endif
    if (OpenLog()) {
        // Combine buffered reports and current line into one write when they fit.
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
    // Drop queued reports when the log descriptor cannot be opened for writing.
    reportUsed = 0;
    pendingLines = false;
    reportWritten = osGetTime();
    if (allowRotate && logFile >= 0 && logSize > LOG_SIZE_LIMIT)
        StartRotation();
    PortCountersLog(start);
}

// Hands pending report and measurement buffers to the persistent worker without blocking.
void QueueReports()
{
    unsigned long long start = PortCountersNow();
    if (workerBusy) {
        PortCountersLog(start);
        return;
    }
    ReclaimWorker();
#ifdef GTASA_3DS_TEST_HARNESS
    if (!reportUsed && !measureUsed) {
#else
    if (!reportUsed) {
#endif
        pendingLines = false;
        PortCountersLog(start);
        return;
    }
    if (!OpenLog()) {
        WriteLog(NULL, 0);
        return;
    }
    memcpy(jobBuffer, reportBuffer, reportUsed);
    jobUsed = reportUsed;
    reportUsed = 0;
    pendingLines = false;
#ifdef GTASA_3DS_TEST_HARNESS
    jobMeasureUsed = 0;
    if (measureFile >= 0 && measureUsed) {
        memcpy(jobMeasure, measureBuffer, measureUsed);
        jobMeasureUsed = measureUsed;
        measureSize += measureUsed;
        measureUsed = 0;
    }
#endif
    reportWritten = osGetTime();
    DispatchJob();
    PortCountersLog(start);
}

// Hands waiting buffered lines to the worker when idle, or defers until later.
void HandOff()
{
    if (workerBusy)
        return;
    QueueReports();
}

// Buffers a routine event line for per-frame handoff to the background worker.
void QueueEvent(const char *text)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
#ifdef GTASA_3DS_TEST_HARNESS
    QueueMeasurement(text, line, length);
#endif
    if (!length)
        return;
    if (reportUsed + length > sizeof(reportBuffer))
        HandOff();
    if (reportUsed + length > sizeof(reportBuffer))
        WriteLog(NULL, 0);
    memcpy(reportBuffer + reportUsed, line, length);
    reportUsed += length;
    pendingLines = true;
}

// Formats and writes an event line synchronously, optionally syncing and allowing rotation.
void WriteEvent(const char *text, bool sync = false, bool allowRotate = true)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
#ifdef GTASA_3DS_TEST_HARNESS
    QueueMeasurement(text, line, length);
#endif
    if (length)
        WriteLog(line, length, sync, allowRotate);
}

void LockDiagnostics()
{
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
            WriteEvent("failure detail limit reached; later unique failures suppressed", true);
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

    bool stop = IsShutdownEvent(event);
    bool critical = IsCriticalEvent(event, detail);
    if (strcmp(event, "state") == 0)
        PortDiagScreenState(detail);
    else if (strcmp(event, "startup") == 0 || strcmp(event, "shutdown") == 0)
        PortDiagScreenState(event);
    else if (strcmp(event, "startup failed") == 0)
        PortDiagScreenFailure(event, detail, 0);
    else if (strcmp(event, "clean exit") == 0)
        PortDiagScreenState(event);

    LockDiagnostics();
    // Critical lifecycle events drain and sync immediately; routine events queue off-thread.
    if (critical) {
        WriteEvent(text, true, !stop);
        if (stop)
            StopWorker();
    } else {
        QueueEvent(text);
    }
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
        WriteEvent(text, true);
    UnlockDiagnostics();
    errno = savedError;
}

// Writes and syncs an event line immediately, bypassing asynchronous worker buffering.
void PortDiagEventNow(const char *event, const char *detail)
{
    int savedError = errno;
    char text[360];
    if (detail)
        snprintf(text, sizeof(text), "%s: %s", event, detail);
    else
        snprintf(text, sizeof(text), "%s", event);
    LockDiagnostics();
    WriteEvent(text, true);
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
#ifdef GTASA_3DS_TEST_HARNESS
    QueueMeasurement(text, line, length);
#endif
    if (length) {
        // Flush full buffers through the worker first, waiting synchronously if still full.
        if (reportUsed + length > sizeof(reportBuffer))
            QueueReports();
        if (reportUsed + length > sizeof(reportBuffer))
            WriteLog(NULL, 0);
        memcpy(reportBuffer + reportUsed, line, length);
        reportUsed += length;
    }
#ifdef GTASA_3DS_TEST_HARNESS
    // Script snap reports flush at the next frame poll or periodic interval.
    pendingLines = pendingLines || (scriptLines && IsSnap(text));
#endif
    if (osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
        QueueReports();
    UnlockDiagnostics();
    errno = savedError;
}

#ifdef GTASA_3DS_TEST_HARNESS
// Opens and resets the scripted measurement log, prepending cached headers and families.
void PortDiagMeasureBegin(const char *families)
{
    int savedError = errno;
    LockDiagnostics();
    // Wait for any active worker that still holds the measurement descriptor.
    DrainWorker();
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

// Enables flushing scripted snap report lines on the next per-frame poll.
void PortDiagScriptLines(bool on)
{
    LockDiagnostics();
    scriptLines = on;
    UnlockDiagnostics();
}
#else
void PortDiagMeasureBegin(const char *) {}
void PortDiagScriptLines(bool) {}
#endif

// Hands waiting buffered lines to the persistent worker once it becomes idle.
void PortDiagPoll()
{
    if (!pendingLines)
        return;
    int savedError = errno;
    LockDiagnostics();
    if (pendingLines)
        HandOff();
    UnlockDiagnostics();
    errno = savedError;
}

void PortDiagSuspend()
{
    int savedError = errno;
    LockDiagnostics();
#ifdef __3DS__
    const u64 startedMs = osGetTime();
    while (workerBusy) {
        u64 elapsedMs = osGetTime() - startedMs;
        if (elapsedMs >= 500u)
            break;
        LightEvent_WaitTimeout(&doneEvent, (s64)((500u - elapsedMs) * 1000000ULL));
    }
    if (workerBusy) {
        UnlockDiagnostics();
        errno = savedError;
        return;
    }
    __sync_synchronize();
    ReclaimWorker();
#else
    DrainWorker();
#endif
    // Flush buffered logs to storage while keeping the worker parked during suspend.
#ifdef GTASA_3DS_TEST_HARNESS
    if (measureFile >= 0)
        FlushMeasurement(true);
#endif
    if (reportUsed) {
        if (OpenLog())
            Append(reportBuffer, reportUsed);
        reportUsed = 0;
        reportWritten = osGetTime();
    }
    pendingLines = false;
    if (logFile >= 0)
        fsync(logFile);
    UnlockDiagnostics();
    errno = savedError;
}

void PortDiagResume()
{
}
