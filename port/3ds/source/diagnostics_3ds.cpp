#include <3ds.h>

#include "platform/platform.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#undef fopen
#undef mkdir

namespace {

const unsigned int LOG_SIZE_LIMIT = 32 * 1024;
const unsigned int MAX_FAILURE_DETAILS = 48;
const unsigned int RECENT_FAILURE_COUNT = 16;
const char LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.log";
const char PREVIOUS_LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.prev.log";
// task-6.29: periodic reports, one append per interval
const unsigned long long REPORT_INTERVAL_MS = 10000;
const size_t REPORT_BUFFER_BYTES = 8192;

LightLock diagnosticLock;
bool diagnosticReady;
char recentFailures[RECENT_FAILURE_COUNT][320];
unsigned int recentFailureNext;
unsigned int recentFailureSize;
unsigned int failureDetailCount;
// Log kept open; every append is synced
int logFile = -1;
size_t logSize;
char reportBuffer[REPORT_BUFFER_BYTES];
size_t reportUsed;
unsigned long long reportWritten;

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

// O_SYNC: each write flushed (FS_WRITE_FLUSH)
bool OpenLog()
{
    if (logFile >= 0)
        return true;
    logFile = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND | O_SYNC, 0644);
    if (logFile < 0) {
        EnsureUserDirectory();
        logFile = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND | O_SYNC, 0644);
    }
    if (logFile < 0)
        return false;
    off_t size = lseek(logFile, 0, SEEK_END);
    logSize = size > 0 ? (size_t)size : 0;
    return true;
}

// Same rule as before: keep the previous generation
void RotateLog(size_t incoming)
{
    if (logFile < 0 || logSize + incoming <= LOG_SIZE_LIMIT)
        return;
    close(logFile);
    logFile = -1;
    remove(PREVIOUS_LOG_PATH);
    if (rename(LOG_PATH, PREVIOUS_LOG_PATH) != 0)
        remove(LOG_PATH);
    OpenLog();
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

// One synced append: pending reports, then the line
void WriteLog(const char *line, size_t length)
{
    unsigned long long start = PortCountersNow();
    if (OpenLog())
        RotateLog(reportUsed + length);
    if (logFile >= 0) {
        // One write call keeps it one append
        if (reportUsed && length && reportUsed + length <= sizeof(reportBuffer)) {
            memcpy(reportBuffer + reportUsed, line, length);
            reportUsed += length;
            length = 0;
        }
        Append(reportBuffer, reportUsed);
        Append(line, length);
    }
    // An unwritable log drops the reports
    reportUsed = 0;
    reportWritten = osGetTime();
    PortCountersLog(start);
}

void WriteEvent(const char *text)
{
    char line[384];
    size_t length = FormatLine(line, sizeof(line), text);
    if (length)
        WriteLog(line, length);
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
        diagnosticReady = true;
    }
    LightLock_Lock(&diagnosticLock);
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

    if (strcmp(event, "state") == 0)
        PortDiagScreenState(detail);
    else if (strcmp(event, "startup") == 0 || strcmp(event, "shutdown") == 0)
        PortDiagScreenState(event);
    else if (strcmp(event, "startup failed") == 0)
        PortDiagScreenFailure(event, detail, 0);
    else if (strcmp(event, "clean exit") == 0)
        PortDiagScreenState(event);

    LockDiagnostics();
    WriteEvent(text);
    LightLock_Unlock(&diagnosticLock);
    errno = savedError;
}

void PortDiagFailure(const char *operation, const char *path, int error)
{
    int savedError = errno;
    char text[320];
    snprintf(text, sizeof(text), "%s failed errno=%d path=%s", operation, error, path ? path : "<null>");

    PortDiagScreenFailure(operation, path, error);
    LockDiagnostics();
    if (!SuppressFailure(text))
        WriteEvent(text);
    LightLock_Unlock(&diagnosticLock);
    errno = savedError;
}

void PortDiagReport(const char *event, const char *detail)
{
    int savedError = errno;
    // task-6.31: superseded, the counters line grew
    // char text[360];
    char text[512];
    snprintf(text, sizeof(text), "%s: %s", event, detail ? detail : "");
    // char line[384];
    char line[544];
    size_t length = FormatLine(line, sizeof(line), text);

    LockDiagnostics();
    // Full buffer: write it now rather than drop
    if (reportUsed + length > sizeof(reportBuffer))
        WriteLog(NULL, 0);
    memcpy(reportBuffer + reportUsed, line, length);
    reportUsed += length;
    if (osGetTime() - reportWritten >= REPORT_INTERVAL_MS)
        WriteLog(NULL, 0);
    LightLock_Unlock(&diagnosticLock);
    errno = savedError;
}
