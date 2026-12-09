#include "diagnostics_3ds.h"

#include <3ds.h>

#include "threads_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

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
// task-6.63: workers started, listed by themselves, freed
int startedThreads;
int retiredThreads;
int freedThreads;
bool inWorker;
Thread retiredThread;
int sleeps;
int lineNumber;
// task-6.63: locks held now, and at the create
// - the worker lists itself past a create-time lock
std::vector<LightLock *> heldLocks;
std::vector<LightLock *> heldAtCreate;
bool passedGate;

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
    inWorker = true;
    if (entry)
        entry(pendingArgument);
    inWorker = false;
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
    CHECK(freedThreads == startedThreads - 1);

    // The next line takes the waiting ones along
    NumberedEvent();
    CHECK(freedThreads == startedThreads);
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
    CHECK(freedThreads == startedThreads);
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
    CHECK(freedThreads == startedThreads);
    CHECK(ReadFile(LOG_PATH).find("open failed errno=2 path=sdmc:/missing") != std::string::npos);
}

void TestNoThread()
{
    refuseThreads = true;
    std::string before = ReadFile(LOG_PATH);
    FillUntilRotation();
    // Rotated on the writing thread instead
    CHECK(pendingEntry == NULL);
    CHECK(freedThreads == startedThreads);
    std::string previous = ReadFile(PREVIOUS_LOG_PATH);
    CHECK(previous.compare(0, before.size(), before) == 0);
    NumberedEvent();
    CHECK(ReadFile(LOG_PATH).find("log rotated: worker=") != std::string::npos);
    refuseThreads = false;
}

}  // namespace

extern "C" {

void LightLock_Init(LightLock *) {}

// The worker never meets a held lock here
void LightLock_Lock(LightLock *lock)
{
    bool held = false;
    for (size_t i = 0; i < heldLocks.size(); i++)
        held = held || heldLocks[i] == lock;
    if (inWorker) {
        CHECK(!held);
        for (size_t i = 0; i < heldAtCreate.size(); i++)
            passedGate = passedGate || heldAtCreate[i] == lock;
    }
    heldLocks.push_back(lock);
}

void LightLock_Unlock(LightLock *lock)
{
    for (size_t i = heldLocks.size(); i-- > 0;) {
        if (heldLocks[i] == lock) {
            heldLocks.erase(heldLocks.begin() + i);
            return;
        }
    }
    CHECK(!"unlock of a lock not held");
}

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

// task-6.63: the worker's thread while it runs
Thread threadGetCurrent()
{
    return inWorker ? (Thread)&pendingEntry : NULL;
}

Thread threadCreate(ThreadFunc entrypoint, void *arg, size_t, int, int, bool detached)
{
    createCalls++;
    // task-6.63: superseded, the worker was detached
    // CHECK(detached);
    CHECK(!detached);
    if (refuseThreads)
        return NULL;
    startedThreads++;
    // task-6.63: its handle is stored once this returns
    heldAtCreate = heldLocks;
    passedGate = false;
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

// task-6.63: only the worker lists itself
bool PortThreadRetire(Thread thread)
{
    CHECK(inWorker);
    CHECK(thread == (Thread)&pendingEntry);
    CHECK(passedGate);
    retiredThreads++;
    retiredThread = thread;
    return true;
}

// The taker frees the listed worker
void PortThreadReap(Thread waitFor)
{
    CHECK(waitFor == retiredThread);
    CHECK(retiredThreads == freedThreads + 1);
    retiredThread = NULL;
    freedThreads++;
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
