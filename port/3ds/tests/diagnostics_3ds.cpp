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
#ifdef GTASA_3DS_LOG_SIZE_LIMIT
const size_t LOG_SIZE_LIMIT = GTASA_3DS_LOG_SIZE_LIMIT;
#else
const size_t LOG_SIZE_LIMIT = 32 * 1024;
#endif
// task-8.19: the measurement file of a scripted run
const char MEASURE_PATH[] = "sdmc:/3ds/gtasa/user/measure.log";
const size_t MEASURE_LIMIT = 2 * 1024 * 1024;
// task-8.21: families a build writes
const char FAMILIES[] = "counters=1 visibility=1 visrest=1 bands=1 update=1 render=1 visparts=0";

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

// task-8.38: where a line is in the log, or npos
size_t Find(const char *needle)
{
    return ReadFile(LOG_PATH).find(needle);
}

// task-8.38: the numbered lines from first on, once, in order
void CheckLinesFrom(int first)
{
    std::string text = ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH);
    size_t at = 0;
    for (int i = first; i < lineNumber; i++) {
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

// task-8.38: where the last numbered line is in the log
size_t FindLastLine()
{
    char key[32];
    snprintf(key, sizeof(key), "line %05d ", lineNumber - 1);
    return Find(key);
}

// task-8.38: the periodic append runs on a worker
void TestPeriodicAppendOffThread()
{
    NumberedEvent();
    int first = lineNumber - 1;
    int calls = createCalls;
    int slept = sleeps;
    std::string before = ReadFile(LOG_PATH);
    now += 10000;
    PortDiagReport("report", "periodic one");
    // Handed to a worker: nothing written yet
    CHECK(createCalls == calls + 1);
    CHECK(pendingEntry != NULL);
    CHECK(ReadFile(LOG_PATH) == before);
    // A busy worker: the next report waits, no second worker
    now += 10000;
    PortDiagReport("report", "periodic two");
    CHECK(createCalls == calls + 1);
    RunWorker();
    CHECK(Find("report: periodic one") != std::string::npos);
    CHECK(Find("report: periodic two") == std::string::npos);
    // The next event takes the worker's file and the waiting report
    NumberedEvent();
    CHECK(freedThreads == startedThreads);
    CHECK(sleeps == slept);
    size_t one = Find("report: periodic one");
    size_t two = Find("report: periodic two");
    size_t event = FindLastLine();
    CHECK(one < two && two != std::string::npos && two < event && event != std::string::npos);
    CHECK(Find("log rotated: worker=") == before.find("log rotated: worker="));
    CheckLinesFrom(first);
}

// task-8.38: lines that arrive while an append is pending
// - a failure waits for it and follows its reports
// - an ordinary event waits too: lines stay synchronous
void TestLinesWhileAppendPending()
{
    NumberedEvent();
    int first = lineNumber - 1;
    now += 10000;
    PortDiagReport("report", "before failure");
    CHECK(pendingEntry != NULL);
    int slept = sleeps;
    PortDiagFailure("open", "sdmc:/pending", 2);
    CHECK(sleeps > slept);
    CHECK(pendingEntry == NULL);
    CHECK(freedThreads == startedThreads);
    size_t report = Find("report: before failure");
    size_t failure = Find("open failed errno=2 path=sdmc:/pending");
    CHECK(report != std::string::npos && failure != std::string::npos && report < failure);

    now += 10000;
    PortDiagReport("report", "before event");
    CHECK(pendingEntry != NULL);
    slept = sleeps;
    NumberedEvent();
    CHECK(sleeps > slept);
    report = Find("report: before event");
    size_t event = FindLastLine();
    CHECK(report != std::string::npos && event != std::string::npos && report < event);
    CheckLinesFrom(first);
}

// task-8.38: no worker: the append happens on the caller
void TestPeriodicNoThread()
{
    NumberedEvent();
    refuseThreads = true;
    now += 10000;
    PortDiagReport("report", "no worker");
    CHECK(pendingEntry == NULL);
    CHECK(Find("report: no worker") != std::string::npos);
    NumberedEvent();
    CHECK(Find("report: no worker") < FindLastLine());
    CHECK(FindLastLine() != std::string::npos);
    refuseThreads = false;
}

// task-8.58: a running script's lines go to the worker
// - a frame's lines wait for its poll, then leave together
// - a failure while some wait: they go first, then it
void TestScriptLinesQueued()
{
    NumberedEvent();
    int first = lineNumber - 1;
    PortDiagScriptLines(true);
    std::string before = ReadFile(LOG_PATH);
    int calls = createCalls;
    int slept = sleeps;
    NumberedEvent();
    int handed = lineNumber - 1;
    CHECK(createCalls == calls);
    PortDiagPoll();
    CHECK(createCalls == calls + 1);
    CHECK(pendingEntry != NULL);
    CHECK(ReadFile(LOG_PATH) == before);
    // A busy worker: lines and reports wait, no second worker
    NumberedEvent();
    NumberedEvent();
    PortDiagReport("report snap", "script report");
    PortDiagPoll();
    CHECK(createCalls == calls + 1);
    CHECK(ReadFile(LOG_PATH) == before);
    RunWorker();
    char key[32];
    snprintf(key, sizeof(key), "line %05d ", handed);
    CHECK(Find(key) != std::string::npos);
    CHECK(FindLastLine() == std::string::npos);
    // The poll takes the worker's file and hands the rest
    PortDiagPoll();
    CHECK(createCalls == calls + 2);
    CHECK(freedThreads == startedThreads - 1);
    RunWorker();
    size_t last = FindLastLine();
    size_t report = Find("report snap: script report");
    CHECK(last != std::string::npos && report != std::string::npos && last < report);
    CHECK(sleeps == slept);
    // Nothing waits: a poll starts no worker
    PortDiagPoll();
    CHECK(createCalls == calls + 2);
    // A periodic report alone waits for its interval
    PortDiagReport("report", "periodic in script");
    PortDiagPoll();
    CHECK(createCalls == calls + 2);

    // A failure while lines wait for a busy worker
    NumberedEvent();
    PortDiagPoll();
    CHECK(createCalls == calls + 3);
    NumberedEvent();
    NumberedEvent();
    PortDiagPoll();
    CHECK(createCalls == calls + 3);
    PortDiagFailure("open", "sdmc:/script", 2);
    CHECK(sleeps > slept);
    CHECK(pendingEntry == NULL);
    CHECK(freedThreads == startedThreads);
    last = FindLastLine();
    size_t failure = Find("open failed errno=2 path=sdmc:/script");
    CHECK(last != std::string::npos && failure != std::string::npos && last < failure);
    CheckLinesFrom(first);

    // Explicit screen log dump flushes queued lines at once
    NumberedEvent();
    PortDiagEvent("screen", "pages written");
    CHECK(pendingEntry == NULL);
    last = FindLastLine();
    size_t pages = Find("screen: pages written");
    CHECK(last != std::string::npos && pages != std::string::npos && last < pages);

    // The last lines stay synchronous and take the waiting ones
    NumberedEvent();
    NumberedEvent();
    PortDiagEvent("shutdown", "script");
    CHECK(pendingEntry == NULL);
    last = FindLastLine();
    size_t shutdown = Find("shutdown: script");
    CHECK(last != std::string::npos && shutdown != std::string::npos && last < shutdown);
    CheckLinesFrom(first);
    PortDiagScriptLines(false);
}

size_t Count(const std::string &text, const char *needle)
{
    size_t count = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1))
        count++;
    return count;
}

// task-8.19: a snap as the counters write it
// - task-8.21: nine lines, about 2.4 KiB with the stamps
// - the last kind is no family the whitelist knows
const char *const SNAP_KINDS[] = {"counters snap",
                                  "visibility snap",
                                  "counters render snap",
                                  "counters update snap",
                                  "counters update counts snap",
                                  "counters vis snap",
                                  "visibility rest snap",
                                  "vehicle bands snap",
                                  "later family snap"};
const int SNAP_PADDING[] = {380, 280, 330, 290, 130, 330, 150, 130, 100};
const int SNAP_KIND_COUNT = sizeof(SNAP_KINDS) / sizeof(SNAP_KINDS[0]);

void Snap(int number)
{
    char detail[512];
    for (int i = 0; i < SNAP_KIND_COUNT; i++) {
        snprintf(detail, sizeof(detail), "label=snap%03d n=1 frame=1/2 fps=20.0 %0*d", number, SNAP_PADDING[i], 0);
        PortDiagReport(SNAP_KINDS[i], detail);
    }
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
        for (int k = 0; k < SNAP_KIND_COUNT; k++) {
            char key[80];
            snprintf(key, sizeof(key), "%s: label=snap%03d ", SNAP_KINDS[k], i);
            size_t found = text.find(key, at);
            CHECK(found != std::string::npos);
            if (found == std::string::npos)
                return;
            CHECK(text.find(key, found + 1) == std::string::npos);
            at = found;
        }
    }
}

void TestMeasurementNeedsAScript()
{
    // Start-up lines before any script
    PortDiagEvent("build", "819684127+ 3dsx");
    PortDiagEvent("memory grant", "limit=126976 KiB granted=117916 KiB mode=full");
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
    PortDiagMeasureBegin(FAMILIES);
    // The header: the start-up lines, then the families
    PortDiagEvent("draw distance", "scale 0.50");
    PortDiagEvent("test input: script loaded", "3 steps");
    PortDiagEvent("test", "not a measurement");
    PortDiagReport("counters", "no label");
    PortDiagReport("counters pools", "tex=1");
    PortDiagReport("draw cost", "x");
    // The periodic stage lines stay in the log
    PortDiagReport("counters update", "n=1");
    PortDiagReport("counters update counts", "n=1");
    PortDiagReport("counters vis", "n=1");
    PortDiagReport("counters render", "n=1");
    PortDiagReport("visibility rest", "grass=1/2");
    PortDiagReport("vehicle bands", "b0=1/2/3/4");
    PortDiagEvent("test", "snap: not a family");
    PortDiagEvent("counters snapshot", "label=x");
    PortDiagEvent("ssnap", "label=x");
    PortDiagEvent("test switch", "new game");
    PortDiagEvent("test switch", "player control");
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(Count(text, "\n") == 6);
    size_t build = text.find("] build: 819684127+ 3dsx\n");
    size_t grant = text.find("] memory grant: limit=126976 KiB granted=117916 KiB mode=full\n");
    size_t measure = text.find("] measure: counters=1 visibility=1 visrest=1 bands=1 update=1 render=1 visparts=0\n");
    size_t distance = text.find("] draw distance: scale 0.50\n");
    size_t loaded = text.find("] test input: script loaded: 3 steps\n");
    CHECK(build != std::string::npos && grant != std::string::npos && measure != std::string::npos);
    CHECK(build < grant && grant < measure && measure < distance && distance < loaded);
    CHECK(text.find("test input: script loaded: 3 steps\n") != std::string::npos);
    CHECK(text.find("test switch: player control\n") != std::string::npos);
    CHECK(text.find("stale") == std::string::npos);
    // A new run repeats the header
    PortDiagMeasureBegin(FAMILIES);
    text = ReadFile(MEASURE_PATH);
    CHECK(text.empty());
    PortDiagEvent("test input: script loaded", "3 steps");
    text = ReadFile(MEASURE_PATH);
    // Build, grant, draw distance (logged after the first header), measure, script
    CHECK(Count(text, "\n") == 5);
    CHECK(text.find("] build: 819684127+ 3dsx\n") != std::string::npos);
    CHECK(text.find("] draw distance: scale 0.50\n") < text.find("] measure: "));
    CHECK(Count(text, "] draw distance: ") == 1);
    // A new value logged before the next run replaces the kept line
    PortDiagEvent("draw distance", "scale 0.25");
    PortDiagMeasureBegin(FAMILIES);
    PortDiagEvent("build", "later 3dsx");
    PortDiagEvent("memory grant", "mode=late");
    PortDiagEvent("test input: script error", "line 4");
    PortDiagEvent("test input: script loaded", "3 steps");
    text = ReadFile(MEASURE_PATH);
    CHECK(text.find("] memory grant: mode=late\n") != std::string::npos);
    CHECK(text.find("] memory grant: mode=late\n") > text.find("] measure: "));
    CHECK(text.find("] test input: script error: line 4\n") != std::string::npos);
    CHECK(Count(text, "] draw distance: scale 0.25\n") == 1);
    CHECK(text.find("scale 0.50") == std::string::npos);
    // The header has the old build; a build logged now follows the measure line
    CHECK(text.find("] build: 819684127+ 3dsx\n") < text.find("] measure: "));
    CHECK(text.find("] build: later 3dsx\n") != std::string::npos);
    CHECK(text.find("] build: later 3dsx\n") > text.find("] measure: "));
    // The same lines are in the log
    CHECK(ReadFile(LOG_PATH).find("test switch: player control") != std::string::npos);
}

void TestMeasurementSurvivesRotation()
{
    PortDiagMeasureBegin(FAMILIES);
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
    for (int k = 0; k < SNAP_KIND_COUNT; k++) {
        char key[48];
        snprintf(key, sizeof(key), "%s: ", SNAP_KINDS[k]);
        CHECK(Count(text, key) == 60);
    }
    CHECK(Count(text, "test input: snap: snap") == 60);
    CHECK(Count(text, "test input: script loaded: 60 steps") == 1);
    CHECK(Count(text, "test switch: player control") == 1);
    CHECK(text.size() > 60 * 2000);
    // The header opens the file
    CHECK(text.find("] build: ") < text.find("] measure: "));
    CHECK(text.find("] measure: ") < text.find("] test input: script loaded"));
    CHECK(text.size() < MEASURE_LIMIT);
    // Only measurement lines, ending with the exit
    CHECK(text.find("] test:") == std::string::npos);
    CHECK(text.find("log rotated") == std::string::npos);
    CHECK(text.find("exit requested: Home\n") == text.size() - strlen("exit requested: Home\n"));
}

void TestMeasurementCap()
{
    PortDiagMeasureBegin(FAMILIES);
    PortDiagEvent("test input: script loaded", "9 steps");
    for (int i = 0; i < 1000; i++)
        Snap(i);
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.size() <= MEASURE_LIMIT);
    CHECK(text.size() > MEASURE_LIMIT - 4096);
    CHECK(Count(text, "measurement log full at ") == 1);
    const char tail[] = "later lines dropped\n";
    CHECK(text.compare(text.size() - strlen(tail), strlen(tail), tail) == 0);
    size_t kept = Count(text, "counters snap: ");
    CHECK(kept > 500 && kept < 1000);
    // Later lines are dropped, the log goes on
    PortDiagEvent("test input: snap", "after the limit clock=1 weather=1/1 far=1");
    PortDiagEvent("exit requested", "Home");
    CHECK(ReadFile(MEASURE_PATH) == text);
    CHECK(ReadFile(LOG_PATH).find("exit requested: Home") != std::string::npos);
    char key[48];
    snprintf(key, sizeof(key), "label=snap%03d ", 999);
    CHECK(text.find(key) == std::string::npos);
    CHECK((ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH)).find(key) != std::string::npos);
    // A new script run starts over
    PortDiagMeasureBegin(FAMILIES);
    CHECK(ReadFile(MEASURE_PATH).empty());
    PortDiagEvent("test input: script loaded", "9 steps");
    // The header repeats (build, grant, draw distance, measure), then the script line
    CHECK(Count(ReadFile(MEASURE_PATH), "\n") == 5);
}

// task-8.19: short lines end the file just under the limit
void TestMeasurementCapEdge()
{
    PortDiagMeasureBegin(FAMILIES);
    for (int i = 0; i < 80000; i++)
        PortDiagReport("counters snap", "x");
    now += 10000;
    PortDiagEvent("test input: script loaded", "after");
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.size() <= MEASURE_LIMIT);
    CHECK(text.size() > MEASURE_LIMIT - 400);
    CHECK(Count(text, "measurement log full at ") == 1);
    CHECK(text.find("script loaded") == std::string::npos);
    PortDiagMeasureBegin(FAMILIES);
}

void TestMeasurementOpenFailure()
{
    remove(MEASURE_PATH);
    CHECK(mkdir(MEASURE_PATH, 0755) == 0);
    CHECK(mkdir("sdmc:/3ds/gtasa/user/measure.log/inner", 0755) == 0);
    PortDiagMeasureBegin(FAMILIES);
    PortDiagReport("counters snap", "label=none");
    PortDiagEvent("exit requested", "Home");
    // The last event waits for a rotation in progress
    PortDiagEvent("clean exit", "test");
    CHECK(ReadFile(LOG_PATH).find("measure log failed errno=") != std::string::npos);
    CHECK(ReadFile(LOG_PATH).find("counters snap: label=none") != std::string::npos);
    rmdir("sdmc:/3ds/gtasa/user/measure.log/inner");
    rmdir(MEASURE_PATH);
}

// task-63: counters lines over 512 bytes must not truncate
void TestLongReportNotTruncated()
{
    PortDiagMeasureBegin(FAMILIES);
    char detail[600];
    memset(detail, 'x', 540);
    snprintf(detail + 540, sizeof(detail) - 540, " pct=33500/34000/42000 o33=12/3");
    PortDiagReport("counters snap", detail);
    now += 10000;
    PortDiagEvent("clean exit", "long");
    const char suffix[] = " pct=33500/34000/42000 o33=12/3\n";
    CHECK(ReadFile(LOG_PATH).find(suffix) != std::string::npos);
    CHECK(ReadFile(MEASURE_PATH).find(suffix) != std::string::npos);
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

Thread threadCreate(ThreadFunc entrypoint, void *arg, size_t, int prio, int, bool detached)
{
    createCalls++;
    // task-50: diagnostics worker stays below skinning
    CHECK(prio == 0x32);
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
    // task-8.38: the periodic append
    TestPeriodicAppendOffThread();
    TestLinesWhileAppendPending();
    TestPeriodicNoThread();
    // task-8.58: a running script's lines
    TestScriptLinesQueued();
    // task-8.19: the measurement file
    TestMeasurementNeedsAScript();
    TestMeasurementSurvivesRotation();
    TestMeasurementCap();
    TestMeasurementCapEdge();
    TestMeasurementOpenFailure();
    // task-63: long counters snap report
    TestLongReportNotTruncated();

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
