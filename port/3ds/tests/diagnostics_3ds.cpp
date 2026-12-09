#include "diagnostics_3ds.h"

#include <3ds.h>

#include "threads_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

const char LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.log";
const char PREVIOUS_LOG_PATH[] = "sdmc:/3ds/gtasa/user/headless.prev.log";
const size_t LOG_SIZE_LIMIT = 32 * 1024;

int failures;
u64 now;
// threadCreate model: the worker runs when told
ThreadFunc pendingEntry;
void *pendingArgument;
int createCalls;
bool refuseThreads;
int sleeps;
int lineNumber;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

std::string ReadFile(const char *path)
{
    std::string text;
    FILE *file = fopen(path, "rb");
    if (!file)
        return text;
    char buffer[4096];
    size_t got;
    while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, got);
    fclose(file);
    return text;
}

void RunWorker()
{
    ThreadFunc entry = pendingEntry;
    pendingEntry = NULL;
    if (entry)
        entry(pendingArgument);
}

// One numbered event of about 120 bytes
void NumberedEvent()
{
    char detail[128];
    snprintf(detail, sizeof(detail), "line %05d ..........................................................................",
             lineNumber++);
    PortDiagEvent("test", detail);
    now++;
}

// Events until the log hands itself to a worker
void FillUntilRotation()
{
    int calls = createCalls;
    while (createCalls == calls)
        NumberedEvent();
}

// Every numbered line once, in order
void CheckAllLines(const std::string &text)
{
    size_t at = 0;
    for (int i = 0; i < lineNumber; i++) {
        char key[32];
        snprintf(key, sizeof(key), "line %05d ", i);
        size_t found = text.find(key, at);
        CHECK(found != std::string::npos);
        if (found == std::string::npos)
            return;
        CHECK(text.find(key, found + 1) == std::string::npos);
        at = found;
    }
}

void TestRotationOffThread()
{
    FillUntilRotation();
    std::string first = ReadFile(LOG_PATH);
    // The append that crossed the limit stays in it
    CHECK(first.size() > LOG_SIZE_LIMIT);
    CHECK(first.size() < LOG_SIZE_LIMIT + 512);
    CHECK(pendingEntry != NULL);

    // Rotating: lines wait, no file changes
    NumberedEvent();
    NumberedEvent();
    PortDiagReport("report", "while rotating");
    CHECK(ReadFile(LOG_PATH) == first);
    CHECK(access(PREVIOUS_LOG_PATH, F_OK) != 0);
    CHECK(sleeps == 0);

    RunWorker();
    CHECK(ReadFile(PREVIOUS_LOG_PATH) == first);
    CHECK(ReadFile(LOG_PATH).empty());

    // The next line takes the waiting ones along
    NumberedEvent();
    std::string second = ReadFile(LOG_PATH);
    CHECK(second.find("log rotated: worker=") != std::string::npos);
    CHECK(second.find("report: while rotating") != std::string::npos);
    CheckAllLines(ReadFile(PREVIOUS_LOG_PATH) + second);
    CHECK(sleeps == 0);
}

void TestExitWaits()
{
    std::string before = ReadFile(LOG_PATH);
    FillUntilRotation();
    CHECK(pendingEntry != NULL);
    // The exit event waits for the worker
    PortDiagEvent("clean exit", "test");
    CHECK(sleeps > 0);
    CHECK(pendingEntry == NULL);
    std::string current = ReadFile(LOG_PATH);
    CHECK(current.find("clean exit: test") != std::string::npos);
    std::string previous = ReadFile(PREVIOUS_LOG_PATH);
    CHECK(previous.compare(0, before.size(), before) == 0);
    CHECK(previous.size() > LOG_SIZE_LIMIT);
}

void TestFailureWaits()
{
    FillUntilRotation();
    int slept = sleeps;
    PortDiagFailure("open", "sdmc:/missing", 2);
    CHECK(sleeps > slept);
    CHECK(ReadFile(LOG_PATH).find("open failed errno=2 path=sdmc:/missing") != std::string::npos);
}

void TestNoThread()
{
    refuseThreads = true;
    std::string before = ReadFile(LOG_PATH);
    FillUntilRotation();
    // Rotated on the writing thread instead
    CHECK(pendingEntry == NULL);
    std::string previous = ReadFile(PREVIOUS_LOG_PATH);
    CHECK(previous.compare(0, before.size(), before) == 0);
    NumberedEvent();
    CHECK(ReadFile(LOG_PATH).find("log rotated: worker=") != std::string::npos);
    refuseThreads = false;
}

}  // namespace

extern "C" {

void LightLock_Init(LightLock *) {}
void LightLock_Lock(LightLock *) {}
void LightLock_Unlock(LightLock *) {}

u64 osGetTime()
{
    return now;
}

u64 svcGetSystemTick()
{
    return now * (SYSCLOCK_ARM11 / 1000);
}

// A waiting writer lets the worker run
void svcSleepThread(int64_t)
{
    sleeps++;
    RunWorker();
}

Thread threadCreate(ThreadFunc entrypoint, void *arg, size_t, int, int, bool detached)
{
    createCalls++;
    CHECK(detached);
    if (refuseThreads)
        return NULL;
    pendingEntry = entrypoint;
    pendingArgument = arg;
    return (Thread)&pendingEntry;
}

}  // extern "C"

const char *PortGameUserDirectory()
{
    return "sdmc:/3ds/gtasa/user";
}

int PortThreadCore(PortThread)
{
    return -1;
}

int main()
{
    const char *base = getenv("TMPDIR");
    std::string pattern = std::string(base && *base ? base : "/tmp") + "/diagnostics_3ds.XXXXXX";
    char directory[1024];
    snprintf(directory, sizeof(directory), "%s", pattern.c_str());
    if (!mkdtemp(directory) || chdir(directory) != 0 || mkdir("sdmc:", 0755) != 0) {
        printf("FAIL: no scratch directory\n");
        return 1;
    }

    TestRotationOffThread();
    TestExitWaits();
    TestFailureWaits();
    TestNoThread();

    remove(LOG_PATH);
    remove(PREVIOUS_LOG_PATH);
    rmdir("sdmc:/3ds/gtasa/user");
    rmdir("sdmc:/3ds/gtasa");
    rmdir("sdmc:/3ds");
    rmdir("sdmc:");
    if (chdir("/") == 0)
        rmdir(directory);
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("diagnostics_3ds: all checks passed\n");
    return 0;
}
