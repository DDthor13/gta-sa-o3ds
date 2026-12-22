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
// Longest waits for the worker at a flush point, shorter while the system waits to suspend.
const unsigned WORKER_WAIT_MS = 2000;
const unsigned SUSPEND_WAIT_MS = 500;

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
// Main log descriptor stays open across writes and belongs to the worker while workerBusy.
int logFile = -1;
size_t logSize;
char reportBuffer[REPORT_BUFFER_BYTES];
size_t reportUsed;
unsigned long long reportWritten;
// Lines refused by a full buffer since the last note about them.
unsigned droppedLines;
// Persistent worker state; the worker owns the job buffers and descriptors while workerBusy.
Thread workerThread;
#ifdef __3DS__
Handle workerHandle;
#endif
PortWorkerStackWatermark workerWatermark;
LightEvent workEvent;
LightEvent doneEvent;
volatile bool workerBusy;
volatile bool workerQuit;
// Set when no worker could start, so the next attempt waits an interval.
bool workerRefused;
unsigned long long workerRefusedAt;
bool jobRotated;
unsigned rotationUs;
char jobBuffer[REPORT_BUFFER_BYTES];
size_t jobUsed;
bool jobSync;
#ifdef GTASA_3DS_TEST_HARNESS
char jobMeasure[MEASURE_BUFFER_BYTES];
size_t jobMeasureUsed;
// Tracks scripted snap flushing and whether buffered lines await per-frame handoff.
bool scriptLines;
#endif
volatile bool pendingLines;
// Set by lines the worker has to sync, such as failures.
bool pendingSync;
// Reentrancy depth tracking whether the current thread runs inside diagnostic logging.
__thread int diagnosticDepth;

void EnsureUserDirectory()
{
    mkdir("sdmc:/3ds", 0755);
    mkdir("sdmc:/3ds/gtasa", 0755);
    mkdir(PortGameUserDirectory(), 0755);
}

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

// Moves a log past the size limit aside and starts an empty one.
void RotateLog()
{
    if (logSize <= LOG_SIZE_LIMIT)
        return;
    u64 start = svcGetSystemTick();
    close(logFile);
    logFile = -1;
    remove(PREVIOUS_LOG_PATH);
    if (rename(LOG_PATH, PREVIOUS_LOG_PATH) != 0)
        remove(LOG_PATH);
    OpenLog();
    jobRotated = true;
    rotationUs = (unsigned)((svcGetSystemTick() - start) / (SYSCLOCK_ARM11 / 1000000));
}

// Writes the handed-off buffers on the worker, which alone touches the card during play.
void RunJob()
{
    diagnosticDepth++;
#ifdef GTASA_3DS_TEST_HARNESS
    if (jobMeasureUsed && measureFile >= 0)
        WriteAll(measureFile, jobMeasure, jobMeasureUsed);
#endif
    if (OpenLog()) {
        logSize += WriteAll(logFile, jobBuffer, jobUsed);
        if (jobSync)
            fsync(logFile);
        RotateLog();
    }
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

// Lazily creates the persistent worker thread, retrying a refused start once per interval.
bool EnsureWorker()
{
    if (workerThread)
        return true;
    if (workerRefused && osGetTime() - workerRefusedAt < REPORT_INTERVAL_MS)
        return false;
    workerRefused = true;
    workerRefusedAt = osGetTime();
    if (!PortMemoryWorkerStackAlloc(LOG_STACK_BYTES))
        return false;
    LightEvent_Init(&workEvent, RESET_ONESHOT);
    LightEvent_Init(&doneEvent, RESET_ONESHOT);
    workerQuit = false;
    // Join the reader on core 1, and use core 2 before the reader has a core.
    int core = PortThreadCore(PORT_THREAD_READER) == 1 ? 1 : 2;
    PortMemoryWorkerStackPrepare(&workerWatermark, LOG_STACK_BYTES);
    workerThread = threadCreate(WorkerMain, NULL, LOG_STACK_BYTES, LOG_PRIORITY, core, false);
    if (!workerThread && core == 1) {
        PortMemoryWorkerStackPrepare(&workerWatermark, LOG_STACK_BYTES);
        workerThread = threadCreate(WorkerMain, NULL, LOG_STACK_BYTES, LOG_PRIORITY, 2, false);
    }
    if (!workerThread) {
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
    workerRefused = false;
    return true;
}

// Waits a bounded time for the worker's job; true once the caller owns the descriptors.
bool DrainWorker(unsigned limitMs)
{
    const u64 startedMs = osGetTime();
    while (workerBusy) {
        u64 elapsedMs = osGetTime() - startedMs;
        if (elapsedMs >= limitMs)
            return false;
        LightEvent_WaitTimeout(&doneEvent, (s64)((limitMs - elapsedMs) * 1000000ULL));
    }
    __sync_synchronize();
    return true;
}

// Stops and joins an idle worker at exit; a stuck one ends with the process.
void StopWorker()
{
    if (!workerThread || workerBusy)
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

// Buffers one formatted line, or counts it as dropped when the buffer is full.
bool AddLine(const char *line, size_t length)
{
    if (reportUsed + length > sizeof(reportBuffer)) {
        droppedLines++;
        return false;
    }
    memcpy(reportBuffer + reportUsed, line, length);
    reportUsed += length;
    return true;
}

// Buffers a line about a finished rotation; the caller owns the worker's results.
void NoteRotation()
{
    if (!jobRotated)
        return;
    jobRotated = false;
    char text[64];
    snprintf(text, sizeof(text), "log rotated: worker=%uus", rotationUs);
    char line[96];
    AddLine(line, FormatLine(line, sizeof(line), text));
}

// Buffers the count of dropped lines once the buffer has been emptied.
bool NoteDropped()
{
    if (!droppedLines)
        return false;
    char text[64];
    snprintf(text, sizeof(text), "log lines dropped: %u", droppedLines);
    droppedLines = 0;
    char line[96];
    return AddLine(line, FormatLine(line, sizeof(line), text));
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

// Rare events outside play that write and sync on the caller:
// - start-up lines, because no worker or frame loop runs yet
// - exit lines, because the process ends right after them
bool IsLifecycleEvent(const char *event)
{
    return IsShutdownEvent(event) || strcmp(event, "build") == 0 || strcmp(event, "memory grant") == 0 ||
           strcmp(event, "memory grant halt") == 0 || strcmp(event, "startup") == 0 ||
           strcmp(event, "startup failed") == 0;
}

// Queued events the worker takes at once and syncs, instead of at the next frame.
bool IsUrgentEvent(const char *event, const char *detail)
{
    if (strcmp(event, "state") == 0 || strcmp(event, "texcache unavailable") == 0 || strcmp(event, "fs objects") == 0)
        return true;
    return strcmp(event, "screen") == 0 && detail && strcmp(detail, "pages written") == 0;
}

void HandOff();

#ifdef GTASA_3DS_TEST_HARNESS
// Writes pending measurement bytes on the caller, which owns the descriptor.
void FlushMeasurement()
{
    if (measureFile < 0 || !measureUsed)
        return;
    WriteAll(measureFile, measureBuffer, measureUsed);
    measureSize += measureUsed;
    measureUsed = 0;
}

void AddMeasurement(const char *line, size_t length)
{
    // Hand buffered measurement lines to an idle worker before flushing synchronously.
    if (measureUsed + length > sizeof(measureBuffer))
        HandOff();
    // A scripted run waits for the card here because a lost sample spoils it.
    if (measureUsed + length > sizeof(measureBuffer) && DrainWorker(WORKER_WAIT_MS))
        FlushMeasurement();
    if (measureUsed + length > sizeof(measureBuffer)) {
        droppedLines++;
        return;
    }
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

// Writes and syncs all buffered lines on the caller, outside play only.
// - a worker still busy after the limit keeps the card, and the lines stay buffered
void FlushLines(unsigned limitMs)
{
    unsigned long long start = PortCountersNow();
    if (DrainWorker(limitMs)) {
        NoteRotation();
#ifdef GTASA_3DS_TEST_HARNESS
        FlushMeasurement();
        if (measureFile >= 0)
            fsync(measureFile);
#endif
        // Drop the buffered lines when the log cannot be opened for writing.
        if (OpenLog()) {
            logSize += WriteAll(logFile, reportBuffer, reportUsed);
            reportUsed = 0;
            if (NoteDropped())
                logSize += WriteAll(logFile, reportBuffer, reportUsed);
            fsync(logFile);
        }
        reportUsed = 0;
        pendingLines = false;
        pendingSync = false;
        reportWritten = osGetTime();
    }
    PortCountersLog(start);
}

// Hands buffered lines to an idle worker; never waits and never touches the card.
void HandOff()
{
    if (workerBusy)
        return;
    unsigned long long start = PortCountersNow();
    __sync_synchronize();
    NoteRotation();
    size_t waiting = reportUsed;
#ifdef GTASA_3DS_TEST_HARNESS
    waiting += measureUsed;
#endif
    if (!waiting)
        pendingLines = false;
    if (!waiting || !EnsureWorker()) {
        PortCountersLog(start);
        return;
    }
    memcpy(jobBuffer, reportBuffer, reportUsed);
    jobUsed = reportUsed;
    jobSync = pendingSync;
#ifdef GTASA_3DS_TEST_HARNESS
    memcpy(jobMeasure, measureBuffer, measureUsed);
    jobMeasureUsed = measureUsed;
    measureSize += measureUsed;
    measureUsed = 0;
#endif
    reportUsed = 0;
    pendingSync = false;
    pendingLines = NoteDropped();
    reportWritten = osGetTime();
    __sync_synchronize();
    workerBusy = true;
    __sync_synchronize();
    LightEvent_Signal(&workEvent);
    PortCountersLog(start);
}

// Buffers an event line for the worker; urgent lines leave at once and are synced.
void QueueEvent(const char *text, bool urgent = false)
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
    AddLine(line, length);
    pendingLines = true;
    pendingSync = pendingSync || urgent;
    // Loading has no frame poll, so its lines leave once per interval.
    if (urgent || osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
        HandOff();
}

// Writes and syncs an event line on the caller, after the lines queued before it.
void WriteEvent(const char *text)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
#ifdef GTASA_3DS_TEST_HARNESS
    QueueMeasurement(text, line, length);
#endif
    if (!length)
        return;
    if (reportUsed + length > sizeof(reportBuffer))
        FlushLines(WORKER_WAIT_MS);
    AddLine(line, length);
    pendingLines = true;
    pendingSync = true;
    FlushLines(WORKER_WAIT_MS);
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
            QueueEvent("failure detail limit reached; later unique failures suppressed", true);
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

    if (strcmp(event, "state") == 0)
        PortDiagScreenState(detail);
    else if (strcmp(event, "startup") == 0 || strcmp(event, "shutdown") == 0)
        PortDiagScreenState(event);
    else if (strcmp(event, "startup failed") == 0)
        PortDiagScreenFailure(event, detail, 0);
    else if (strcmp(event, "clean exit") == 0)
        PortDiagScreenState(event);

    LockDiagnostics();
    if (IsLifecycleEvent(event)) {
        WriteEvent(text);
        if (IsShutdownEvent(event))
            StopWorker();
    } else {
        QueueEvent(text, IsUrgentEvent(event, detail));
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
    // Urgent because a logged failure may precede a crash.
    if (!SuppressFailure(text))
        QueueEvent(text, true);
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
    WriteEvent(text);
    UnlockDiagnostics();
    errno = savedError;
}

bool PortDiagHeldHere()
{
    return diagnosticDepth > 0;
}

#ifdef GTASA_3DS_RUN_REPORTS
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
        if (reportUsed + length > sizeof(reportBuffer))
            HandOff();
        AddLine(line, length);
    }
#ifdef GTASA_3DS_TEST_HARNESS
    // Script snap reports flush at the next frame poll or periodic interval.
    pendingLines = pendingLines || (scriptLines && IsSnap(text));
#endif
    if (osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
        HandOff();
    UnlockDiagnostics();
    errno = savedError;
}
#endif

#ifdef GTASA_3DS_TEST_HARNESS
// Opens and resets the scripted measurement log, prepending cached headers and families.
void PortDiagMeasureBegin(const char *families)
{
    int savedError = errno;
    LockDiagnostics();
    // Keep the running measurement log when the worker does not release it in time.
    if (!DrainWorker(WORKER_WAIT_MS)) {
        QueueEvent("measure log busy", true);
        UnlockDiagnostics();
        errno = savedError;
        return;
    }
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
        QueueEvent(text);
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
    FlushLines(SUSPEND_WAIT_MS);
    UnlockDiagnostics();
    errno = savedError;
}

void PortDiagResume()
{
}

void PortDiagFlush()
{
    int savedError = errno;
    LockDiagnostics();
    FlushLines(WORKER_WAIT_MS);
    UnlockDiagnostics();
    errno = savedError;
}
