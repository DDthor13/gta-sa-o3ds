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
// task-8.19: the measurement file of a scripted run
const char MEASURE_PATH[] = "sdmc:/3ds/gtasa/user/measure.log";
const size_t MEASURE_LIMIT = 256 * 1024;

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

size_t Count(const std::string &text, const char *needle)
{
    size_t count = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1))
        count++;
    return count;
}

// task-8.19: a snap as the counters write it
// - counters, visibility and script lines
void Snap(int number)
{
    char detail[512];
    snprintf(detail, sizeof(detail), "label=snap%03d n=1 frame=1/2 fps=20.0 %0380d", number, 0);
    PortDiagReport("counters snap", detail);
    snprintf(detail, sizeof(detail), "label=snap%03d considered=1 tested=2 %0280d", number, 0);
    PortDiagReport("visibility snap", detail);
    snprintf(detail, sizeof(detail), "snap%03d clock=12:00 weather=1/1 far=300", number);
    PortDiagEvent("test input: snap", detail);
    // The next periodic flush
    now += 10000;
}

// Every label once and in order
void CheckSnaps(const std::string &text, int first, int last)
{
    size_t at = 0;
    for (int i = first; i <= last; i++) {
        char key[2][48];
        snprintf(key[0], sizeof(key[0]), "counters snap: label=snap%03d ", i);
        snprintf(key[1], sizeof(key[1]), "visibility snap: label=snap%03d ", i);
        for (int k = 0; k < 2; k++) {
            size_t found = text.find(key[k], at);
            CHECK(found != std::string::npos);
            if (found == std::string::npos)
                return;
            CHECK(text.find(key[k], found + 1) == std::string::npos);
            at = found;
        }
    }
}

void TestMeasurementNeedsAScript()
{
    // No script: the lines stay in the log only
    PortDiagReport("counters snap", "label=early");
    PortDiagEvent("test switch", "player control");
    PortDiagEvent("exit requested", "Home");
    CHECK(access(MEASURE_PATH, F_OK) != 0);
    CHECK(ReadFile(LOG_PATH).find("exit requested: Home") != std::string::npos);

    // A script starts the file anew
    FILE *stale = fopen(MEASURE_PATH, "wb");
    CHECK(stale != NULL);
    if (stale) {
        fputs("stale line\n", stale);
        fclose(stale);
    }
    PortDiagMeasureBegin();
    CHECK(ReadFile(MEASURE_PATH).empty());
    PortDiagEvent("test input: script loaded", "3 steps");
    PortDiagEvent("test", "not a measurement");
    PortDiagReport("counters", "no label");
    PortDiagReport("counters pools", "tex=1");
    PortDiagReport("draw cost", "x");
    PortDiagEvent("test switch", "new game");
    PortDiagEvent("test switch", "player control");
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(Count(text, "\n") == 2);
    CHECK(text.find("test input: script loaded: 3 steps\n") != std::string::npos);
    CHECK(text.find("test switch: player control\n") != std::string::npos);
    CHECK(text.find("stale") == std::string::npos);
    // The same lines are in the log
    CHECK(ReadFile(LOG_PATH).find("test switch: player control") != std::string::npos);
}

void TestMeasurementSurvivesRotation()
{
    PortDiagMeasureBegin();
    PortDiagEvent("test input: script loaded", "60 steps");
    PortDiagEvent("test switch", "player control");
    int rotations = createCalls;
    for (int i = 0; i < 60; i++) {
        Snap(i);
        for (int k = 0; k < 30; k++)
            NumberedEvent();
    }
    // The log rotated and lost snaps
    CHECK(createCalls - rotations >= 5);
    std::string kept = ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH);
    CHECK(Count(kept, "counters snap: ") < 60);
    // Rotation as before, near the limit
    CHECK(kept.size() < 2 * (LOG_SIZE_LIMIT + 4096));
    CHECK(ReadFile(PREVIOUS_LOG_PATH).size() > LOG_SIZE_LIMIT);
    CHECK(ReadFile(PREVIOUS_LOG_PATH).size() < LOG_SIZE_LIMIT + 4096);
    CHECK(ReadFile(LOG_PATH).size() < LOG_SIZE_LIMIT + 4096);

    // Rotation pending: the file still takes lines
    FillUntilRotation();
    CHECK(pendingEntry != NULL);
    PortDiagEvent("test input: snap", "last clock=13:00 weather=1/1 far=300");
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.find("test input: snap: last clock=13:00") != std::string::npos);
    PortDiagEvent("exit requested", "Home");
    RunWorker();
    text = ReadFile(MEASURE_PATH);
    CheckSnaps(text, 0, 59);
    CHECK(Count(text, "counters snap: ") == 60);
    CHECK(Count(text, "visibility snap: ") == 60);
    CHECK(Count(text, "test input: snap: snap") == 60);
    CHECK(Count(text, "test input: script loaded: 60 steps") == 1);
    CHECK(Count(text, "test switch: player control") == 1);
    CHECK(text.size() > 60 * 700);
    CHECK(text.size() < MEASURE_LIMIT);
    // Only measurement lines, ending with the exit
    CHECK(text.find("] test:") == std::string::npos);
    CHECK(text.find("log rotated") == std::string::npos);
    CHECK(text.find("exit requested: Home\n") == text.size() - strlen("exit requested: Home\n"));
}

void TestMeasurementCap()
{
    PortDiagMeasureBegin();
    PortDiagEvent("test input: script loaded", "9 steps");
    for (int i = 0; i < 400; i++)
        Snap(i);
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.size() <= MEASURE_LIMIT);
    CHECK(text.size() > MEASURE_LIMIT - 4096);
    CHECK(Count(text, "measurement log full at ") == 1);
    const char tail[] = "later lines dropped\n";
    CHECK(text.compare(text.size() - strlen(tail), strlen(tail), tail) == 0);
    size_t kept = Count(text, "counters snap: ");
    CHECK(kept > 100 && kept < 400);
    // Later lines are dropped, the log goes on
    PortDiagEvent("test input: snap", "after the limit clock=1 weather=1/1 far=1");
    PortDiagEvent("exit requested", "Home");
    CHECK(ReadFile(MEASURE_PATH) == text);
    CHECK(ReadFile(LOG_PATH).find("exit requested: Home") != std::string::npos);
    char key[48];
    snprintf(key, sizeof(key), "label=snap%03d ", 399);
    CHECK(text.find(key) == std::string::npos);
    CHECK((ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH)).find(key) != std::string::npos);
    // A new script run starts over
    PortDiagMeasureBegin();
    CHECK(ReadFile(MEASURE_PATH).empty());
    PortDiagEvent("test input: script loaded", "9 steps");
    CHECK(Count(ReadFile(MEASURE_PATH), "\n") == 1);
}

// task-8.19: short lines end the file just under the limit
void TestMeasurementCapEdge()
{
    PortDiagMeasureBegin();
    for (int i = 0; i < 20000; i++)
        PortDiagReport("counters snap", "x");
    now += 10000;
    PortDiagEvent("test input: script loaded", "after");
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.size() <= MEASURE_LIMIT);
    CHECK(text.size() > MEASURE_LIMIT - 400);
    CHECK(Count(text, "measurement log full at ") == 1);
    CHECK(text.find("script loaded") == std::string::npos);
    PortDiagMeasureBegin();
}

void TestMeasurementOpenFailure()
{
    remove(MEASURE_PATH);
    CHECK(mkdir(MEASURE_PATH, 0755) == 0);
    CHECK(mkdir("sdmc:/3ds/gtasa/user/measure.log/inner", 0755) == 0);
    PortDiagMeasureBegin();
    PortDiagReport("counters snap", "label=none");
    PortDiagEvent("exit requested", "Home");
    CHECK(ReadFile(LOG_PATH).find("measure log failed errno=") != std::string::npos);
    CHECK(ReadFile(LOG_PATH).find("counters snap: label=none") != std::string::npos);
    rmdir("sdmc:/3ds/gtasa/user/measure.log/inner");
    rmdir(MEASURE_PATH);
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
    // task-8.19: the measurement file
    TestMeasurementNeedsAScript();
    TestMeasurementSurvivesRotation();
    TestMeasurementCap();
    TestMeasurementCapEdge();
    TestMeasurementOpenFailure();

    remove(MEASURE_PATH);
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
