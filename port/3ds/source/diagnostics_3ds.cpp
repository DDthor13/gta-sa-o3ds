#include <3ds.h>

#include "platform/platform.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#undef fopen
#undef mkdir

namespace {

const unsigned int LOG_SIZE_LIMIT = 32 * 1024;
const unsigned int MAX_FAILURE_DETAILS = 48;
const unsigned int RECENT_FAILURE_COUNT = 16;
const char LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.log";
const char PREVIOUS_LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.prev.log";

LightLock diagnosticLock;
bool diagnosticReady;
char recentFailures[RECENT_FAILURE_COUNT][320];
unsigned int recentFailureNext;
unsigned int recentFailureSize;
unsigned int failureDetailCount;

void EnsureUserDirectory()
{
    mkdir("sdmc:/3ds", 0755);
    mkdir("sdmc:/3ds/gtasa", 0755);
    mkdir(PortGameUserDirectory(), 0755);
}

void RotateLog(size_t incoming)
{
    struct stat info;
    if (stat(LOG_PATH, &info) != 0 || info.st_size < 0 ||
        (unsigned long long)info.st_size + incoming <= LOG_SIZE_LIMIT)
        return;

    remove(PREVIOUS_LOG_PATH);
    if (rename(LOG_PATH, PREVIOUS_LOG_PATH) == 0)
        return;

    FILE *file = fopen(LOG_PATH, "wb");
    if (file)
        fclose(file);
}

void WriteEvent(const char *text)
{
    char line[384];
    int result = snprintf(line, sizeof(line), "[%llu] %s\n", osGetTime(), text);
    if (result <= 0)
        return;
    size_t length = (size_t)result;
    if (length >= sizeof(line)) {
        length = sizeof(line) - 1;
        line[length - 1] = '\n';
    }

    EnsureUserDirectory();
    RotateLog(length);
    FILE *file = fopen(LOG_PATH, "ab");
    if (!file)
        return;
    fwrite(line, 1, length, file);
    fflush(file);
    fclose(file);
}

// task-8.5: log writes are a counted cost
void TimedWriteEvent(const char *text)
{
    unsigned long long start = PortCountersNow();
    WriteEvent(text);
    PortCountersLog(start);
}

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
    TimedWriteEvent(text);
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
        TimedWriteEvent(text);
    LightLock_Unlock(&diagnosticLock);
    errno = savedError;
}
