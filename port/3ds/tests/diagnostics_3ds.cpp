#include "diagnostics_3ds.h"

#include <3ds.h>

#include "memory_3ds.h"
#include "suspend_3ds.h"
#include "threads_3ds.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stdarg.h>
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
// Unrotated measurement log path written only during scripted runs.
const char MEASURE_PATH[] = "sdmc:/3ds/gtasa/user/measure.log";
const size_t MEASURE_LIMIT = 2 * 1024 * 1024;
// Measurement log family header written by this test binary.
const char FAMILIES[] = "counters=1 visibility=1 visrest=1 bands=1 update=1 render=1 visparts=0";
const size_t EXPECTED_STACK_BYTES = 16 * 1024;

int failures;
u64 now;
// Persistent worker model stepped deterministically on the test thread via setjmp.
ThreadFunc workerEntry;
void *workerArg;
bool workerAlive;
bool workerExited;
int createCalls;
int startedThreads;
int joinedThreads;
int freedThreads;
int lastCore;
int readerCore = -1;
bool refuseThreads;
bool refuseCore2;
bool refuseStack;
int stackAllocs;
int stackFrees;
int stackPrepares;
int stackCancels;
int stackLeaves;
LightEvent *workEvent;
int workSignals;
int doneSignals;
int waits;
bool inWorker;
// A stuck worker never finishes its job, and waits for it only pass time.
bool workerStuck;
// Card calls made by the code under test, split by the thread that made them.
int callerCalls;
int workerWrites;
int workerSyncs;
int callerSyncs;
jmp_buf workerYield;
int lineNumber;
std::vector<LightLock *> heldLocks;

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

bool WorkerPending()
{
    return workerAlive && !workerExited && workEvent && workEvent->signaled != 0;
}

// Steps the persistent worker until it parks on workEvent or exits cleanly.
void RunWorker()
{
    if (!workerAlive || workerExited || !workerEntry)
        return;
    inWorker = true;
    if (setjmp(workerYield) == 0) {
        workerEntry(workerArg);
        workerExited = true;
    }
    inWorker = false;
    CHECK(PortDiagHeldHere() == !heldLocks.empty());
}

// Drains any in-flight worker job, then hands off and runs pending buffered lines.
void FlushWorker()
{
    if (WorkerPending())
        RunWorker();
    PortDiagPoll();
    if (WorkerPending())
        RunWorker();
}

// One numbered routine event of about 105 bytes.
void NumberedEvent()
{
    char detail[128];
    snprintf(detail, sizeof(detail), "line %05d ..........................................................................",
             lineNumber++);
    PortDiagEvent("test", detail);
    now++;
}

// One numbered critical event that writes synchronously to the main log file.
void CriticalNumberedEvent()
{
    char detail[128];
    snprintf(detail, sizeof(detail), "line %05d ..........................................................................",
             lineNumber++);
    PortDiagEvent("startup", detail);
    now++;
}

// Hands the worker a job that takes the log past the limit.
void FillUntilRotation()
{
    FlushWorker();
    while (ReadFile(LOG_PATH).size() + 2048 <= LOG_SIZE_LIMIT) {
        for (int i = 0; i < 16; i++)
            NumberedEvent();
        FlushWorker();
    }
    for (int i = 0; i < 32; i++)
        NumberedEvent();
    PortDiagPoll();
}

// Every numbered line once, in order.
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
    CHECK(first.size() <= LOG_SIZE_LIMIT);
    CHECK(WorkerPending());
    int calls = callerCalls;

    // Rotating: routine events and reports buffer without touching files or waiting.
    NumberedEvent();
    NumberedEvent();
    PortDiagReport("report", "while rotating");
    PortDiagPoll();
    CHECK(ReadFile(LOG_PATH) == first);
    CHECK(access(PREVIOUS_LOG_PATH, F_OK) != 0);
    CHECK(waits == 0);
    CHECK(callerCalls == calls);

    // The append that crossed the limit stays in the rotated file.
    RunWorker();
    std::string rotated = ReadFile(PREVIOUS_LOG_PATH);
    CHECK(rotated.compare(0, first.size(), first) == 0);
    CHECK(rotated.size() > LOG_SIZE_LIMIT);
    CHECK(rotated.size() < LOG_SIZE_LIMIT + 4096);
    CHECK(ReadFile(LOG_PATH).empty());
    CHECK(workerAlive);

    // The next flush reclaims the descriptor and writes waiting lines plus rotation timing.
    NumberedEvent();
    FlushWorker();
    std::string second = ReadFile(LOG_PATH);
    CHECK(second.find("log rotated: worker=") != std::string::npos);
    CHECK(second.find("report: while rotating") != std::string::npos);
    CheckAllLines(ReadFile(PREVIOUS_LOG_PATH) + second);
    CHECK(waits == 0);
}

void TestExitWaits()
{
    std::string before = ReadFile(LOG_PATH);
    FillUntilRotation();
    CHECK(WorkerPending());
    int waited = waits;
    // The exit event drains the worker, syncs the log, and joins the thread.
    PortDiagEvent("clean exit", "test");
    CHECK(waits > waited);
    CHECK(!WorkerPending());
    CHECK(!workerAlive);
    CHECK(joinedThreads == startedThreads);
    CHECK(freedThreads == startedThreads);
    CHECK(stackAllocs == stackFrees);
    std::string current = ReadFile(LOG_PATH);
    CHECK(current.find("clean exit: test") != std::string::npos);
    std::string previous = ReadFile(PREVIOUS_LOG_PATH);
    CHECK(previous.compare(0, before.size(), before) == 0);
    CHECK(previous.size() > LOG_SIZE_LIMIT);
}

// Verify a failure reaches the card through the worker alone, in order and synced.
void TestFailureStaysOffCaller()
{
    NumberedEvent();
    FlushWorker();
    std::string before = ReadFile(LOG_PATH);
    int waited = waits;
    int calls = callerCalls;
    int syncs = workerSyncs;
    NumberedEvent();
    PortDiagFailure("open", "sdmc:/missing", 2);
    CHECK(callerCalls == calls);
    CHECK(waits == waited);
    CHECK(ReadFile(LOG_PATH) == before);
    // Handed over at once, without waiting for the frame poll.
    CHECK(WorkerPending());

    // A second failure during the write neither waits nor touches the card.
    PortDiagFailure("open", "sdmc:/second", 2);
    CHECK(callerCalls == calls);
    CHECK(waits == waited);
    RunWorker();
    CHECK(workerSyncs == syncs + 1);
    std::string text = ReadFile(LOG_PATH);
    size_t first = text.find("open failed errno=2 path=sdmc:/missing");
    CHECK(first != std::string::npos);
    CHECK(text.find("sdmc:/second") == std::string::npos);
    PortDiagPoll();
    CHECK(WorkerPending());
    RunWorker();
    CHECK(workerSyncs == syncs + 2);
    CHECK(ReadFile(LOG_PATH).find("open failed errno=2 path=sdmc:/second") > first);

    // A repeated failure adds no line, and a routine event adds no sync.
    PortDiagFailure("open", "sdmc:/missing", 2);
    CHECK(!WorkerPending());
    NumberedEvent();
    FlushWorker();
    CHECK(workerSyncs == syncs + 2);
    CHECK(callerCalls == calls);
}

// Verify a refused worker leaves lines buffered until a flush point writes them.
void TestNoThread()
{
    for (int refuse = 0; refuse < 2; refuse++) {
        // Stop the active worker so its creation is attempted under refusal.
        PortDiagEvent("clean exit", "before no thread");
        CHECK(!workerAlive);
        refuseThreads = refuse == 0;
        refuseStack = refuse == 1;
        now += 10000;
        std::string before = ReadFile(LOG_PATH);
        int calls = callerCalls;
        int creates = createCalls;
        char marker[32];
        snprintf(marker, sizeof(marker), "sdmc:/refused%d", refuse);
        PortDiagFailure("open", marker, 2);
        int tried = createCalls - creates;
        CHECK((tried > 0) == (refuse == 0));
        // The poll does not retry the refused start in every frame.
        NumberedEvent();
        PortDiagPoll();
        CHECK(createCalls - creates == tried);
        CHECK(!workerAlive);
        CHECK(stackAllocs == stackFrees);
        CHECK(callerCalls == calls);
        CHECK(ReadFile(LOG_PATH) == before);
        PortDiagFlush();
        CHECK(ReadFile(LOG_PATH).find(marker) != std::string::npos);
        refuseThreads = false;
        refuseStack = false;
        now += 10000;
        PortDiagEvent("renderer", "worker back");
        CHECK(WorkerPending());
        RunWorker();
    }
}

// Return byte offset of needle in log, or npos if absent.
size_t Find(const char *needle)
{
    return ReadFile(LOG_PATH).find(needle);
}

// Verify numbered lines from first onward appear once in order.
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

// Return byte offset of the last generated numbered event line.
size_t FindLastLine()
{
    char key[32];
    snprintf(key, sizeof(key), "line %05d ", lineNumber - 1);
    return Find(key);
}

// Verify periodic report appends run asynchronously on the persistent worker thread.
void TestPeriodicAppendOffThread()
{
    NumberedEvent();
    FlushWorker();
    int first = lineNumber - 1;
    int calls = createCalls;
    int signals = workSignals;
    int waited = waits;
    std::string before = ReadFile(LOG_PATH);
    now += 10000;
    PortDiagReport("report", "periodic one");
    // Handed to the worker without creating an extra thread or writing inline.
    CHECK(createCalls == calls);
    CHECK(workSignals == signals + 1);
    CHECK(WorkerPending());
    CHECK(ReadFile(LOG_PATH) == before);
    // A busy worker leaves the next report waiting with no second wake.
    now += 10000;
    PortDiagReport("report", "periodic two");
    CHECK(createCalls == calls);
    CHECK(workSignals == signals + 1);
    RunWorker();
    CHECK(Find("report: periodic one") != std::string::npos);
    CHECK(Find("report: periodic two") == std::string::npos);
    // The next flush reclaims the descriptor and writes the waiting report and event.
    NumberedEvent();
    FlushWorker();
    CHECK(createCalls == calls);
    CHECK(waits == waited);
    size_t one = Find("report: periodic one");
    size_t two = Find("report: periodic two");
    size_t event = FindLastLine();
    CHECK(one < two && two != std::string::npos && two < event && event != std::string::npos);
    CHECK(Find("log rotated: worker=") == before.find("log rotated: worker="));
    CheckLinesFrom(first);
}

// Verify lines arriving during a pending append preserve chronological ordering:
// - failures and routine events buffer without blocking and follow the pending report
// - a lifecycle event waits synchronously and follows pending reports
void TestLinesWhileAppendPending()
{
    NumberedEvent();
    FlushWorker();
    int first = lineNumber - 1;
    now += 10000;
    PortDiagReport("report", "before failure");
    CHECK(WorkerPending());
    int waited = waits;
    PortDiagFailure("open", "sdmc:/pending", 2);
    NumberedEvent();
    CHECK(waits == waited);
    CHECK(WorkerPending());
    FlushWorker();
    size_t report = Find("report: before failure");
    size_t failure = Find("open failed errno=2 path=sdmc:/pending");
    size_t event = FindLastLine();
    CHECK(report != std::string::npos && failure != std::string::npos && report < failure);
    CHECK(event != std::string::npos && failure < event);

    now += 10000;
    PortDiagReport("report", "before critical");
    CHECK(WorkerPending());
    waited = waits;
    CriticalNumberedEvent();
    CHECK(waits > waited);
    CHECK(!WorkerPending());
    report = Find("report: before critical");
    event = FindLastLine();
    CHECK(report != std::string::npos && event != std::string::npos && report < event);
    CheckLinesFrom(first);
}

// Verify scripted run lines batch onto the persistent worker on poll:
// - a frame's lines wait for its poll, then leave together on the same worker
// - failures and explicit screen dumps leave at once behind the waiting lines
// - shutdown flushes waiting lines synchronously first
void TestScriptLinesQueued()
{
    NumberedEvent();
    FlushWorker();
    int first = lineNumber - 1;
    PortDiagScriptLines(true);
    std::string before = ReadFile(LOG_PATH);
    int calls = createCalls;
    int signals = workSignals;
    int waited = waits;
    NumberedEvent();
    int handed = lineNumber - 1;
    CHECK(workSignals == signals);
    PortDiagPoll();
    CHECK(createCalls == calls);
    CHECK(workSignals == signals + 1);
    CHECK(WorkerPending());
    CHECK(ReadFile(LOG_PATH) == before);
    // A busy worker leaves lines and snap reports waiting with no extra wake.
    NumberedEvent();
    NumberedEvent();
    PortDiagReport("report snap", "script report");
    PortDiagPoll();
    CHECK(createCalls == calls);
    CHECK(workSignals == signals + 1);
    CHECK(ReadFile(LOG_PATH) == before);
    RunWorker();
    char key[32];
    snprintf(key, sizeof(key), "line %05d ", handed);
    CHECK(Find(key) != std::string::npos);
    CHECK(FindLastLine() == std::string::npos);
    // The poll reclaims the descriptor and reuses the same worker for the rest.
    PortDiagPoll();
    CHECK(createCalls == calls);
    CHECK(workSignals == signals + 2);
    RunWorker();
    size_t last = FindLastLine();
    size_t report = Find("report snap: script report");
    CHECK(last != std::string::npos && report != std::string::npos && last < report);
    CHECK(waits == waited);
    // Nothing waits: a poll does not wake the worker.
    PortDiagPoll();
    CHECK(workSignals == signals + 2);
    // A non-snap periodic report alone waits for its interval.
    PortDiagReport("report", "periodic in script");
    PortDiagPoll();
    CHECK(workSignals == signals + 2);

    // A failure while lines wait for a busy worker keeps strict order.
    NumberedEvent();
    PortDiagPoll();
    CHECK(workSignals == signals + 3);
    NumberedEvent();
    NumberedEvent();
    PortDiagPoll();
    CHECK(workSignals == signals + 3);
    PortDiagFailure("open", "sdmc:/script", 2);
    CHECK(waits == waited);
    FlushWorker();
    last = FindLastLine();
    size_t failure = Find("open failed errno=2 path=sdmc:/script");
    CHECK(last != std::string::npos && failure != std::string::npos && last < failure);
    CheckLinesFrom(first);

    // Explicit screen log dump leaves at once behind the queued lines.
    NumberedEvent();
    PortDiagEvent("screen", "pages written");
    CHECK(WorkerPending());
    RunWorker();
    last = FindLastLine();
    size_t pages = Find("screen: pages written");
    CHECK(last != std::string::npos && pages != std::string::npos && last < pages);

    // Shutdown stays synchronous, flushes queued lines, and joins the persistent worker.
    NumberedEvent();
    NumberedEvent();
    PortDiagEvent("shutdown", "script");
    CHECK(!WorkerPending());
    CHECK(!workerAlive);
    CHECK(joinedThreads == startedThreads);
    CHECK(freedThreads == startedThreads);
    CHECK(stackAllocs == stackFrees);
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

// Sample snap report covering all active measurement families:
// - nine lines totaling about 2.4 KiB with timestamps
// - the last kind verifies unmatched snap suffixes still pass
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
    // Advance the clock to the next periodic flush window.
    now += 10000;
}

// Every label once and in order.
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
    // Start-up lines before any script.
    PortDiagEvent("build", "819684127+ 3dsx");
    PortDiagEvent("memory grant", "limit=126976 KiB granted=117916 KiB mode=full");
    // No script: lines stay in the main log only.
    PortDiagReport("counters snap", "label=early");
    PortDiagEvent("test switch", "player control");
    PortDiagEvent("exit requested", "Home");
    FlushWorker();
    CHECK(access(MEASURE_PATH, F_OK) != 0);
    CHECK(ReadFile(LOG_PATH).find("exit requested: Home") != std::string::npos);

    // A script starts the measurement log anew.
    FILE *stale = fopen(MEASURE_PATH, "wb");
    CHECK(stale != NULL);
    if (stale) {
        fputs("stale line\n", stale);
        fclose(stale);
    }
    PortDiagMeasureBegin(FAMILIES);
    // The header replays cached start-up lines, then the families line.
    PortDiagEvent("draw distance", "scale 0.50");
    PortDiagEvent("test input: script loaded", "3 steps");
    PortDiagEvent("test", "not a measurement");
    PortDiagReport("counters", "no label");
    PortDiagReport("counters pools", "tex=1");
    PortDiagReport("draw cost", "x");
    // Periodic stage lines stay in the main log only.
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
    FlushWorker();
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
    // A new run repeats the cached header.
    PortDiagMeasureBegin(FAMILIES);
    text = ReadFile(MEASURE_PATH);
    CHECK(text.empty());
    PortDiagEvent("test input: script loaded", "3 steps");
    FlushWorker();
    text = ReadFile(MEASURE_PATH);
    // Build, grant, draw distance, measure, and script loaded lines.
    CHECK(Count(text, "\n") == 5);
    CHECK(text.find("] build: 819684127+ 3dsx\n") != std::string::npos);
    CHECK(text.find("] draw distance: scale 0.50\n") < text.find("] measure: "));
    CHECK(Count(text, "] draw distance: ") == 1);
    // A newer value logged before the next run replaces the cached line.
    PortDiagEvent("draw distance", "scale 0.25");
    PortDiagMeasureBegin(FAMILIES);
    PortDiagEvent("build", "later 3dsx");
    PortDiagEvent("memory grant", "mode=late");
    PortDiagEvent("test input: script error", "line 4");
    PortDiagEvent("test input: script loaded", "3 steps");
    FlushWorker();
    text = ReadFile(MEASURE_PATH);
    CHECK(text.find("] memory grant: mode=late\n") != std::string::npos);
    CHECK(text.find("] memory grant: mode=late\n") > text.find("] measure: "));
    CHECK(text.find("] test input: script error: line 4\n") != std::string::npos);
    CHECK(Count(text, "] draw distance: scale 0.25\n") == 1);
    CHECK(text.find("scale 0.50") == std::string::npos);
    // The header keeps the prior build; a later build follows the measure line.
    CHECK(text.find("] build: 819684127+ 3dsx\n") < text.find("] measure: "));
    CHECK(text.find("] build: later 3dsx\n") != std::string::npos);
    CHECK(text.find("] build: later 3dsx\n") > text.find("] measure: "));
    CHECK(ReadFile(LOG_PATH).find("test switch: player control") != std::string::npos);
}

void TestMeasurementSurvivesRotation()
{
    PortDiagMeasureBegin(FAMILIES);
    PortDiagEvent("test input: script loaded", "60 steps");
    PortDiagEvent("test switch", "player control");
    int creates = createCalls;
    int rotations = 0;
    std::string prevSnapshot = ReadFile(PREVIOUS_LOG_PATH);
    for (int i = 0; i < 60; i++) {
        Snap(i);
        FlushWorker();
        for (int k = 0; k < 30; k++) {
            NumberedEvent();
            if (k == 14 || k == 29)
                FlushWorker();
        }
        std::string currentPrev = ReadFile(PREVIOUS_LOG_PATH);
        if (currentPrev != prevSnapshot) {
            rotations++;
            prevSnapshot = currentPrev;
        }
    }
    // The main log rotated repeatedly on the same persistent worker without recreating it.
    CHECK(rotations >= 5);
    CHECK(createCalls == creates);
    std::string kept = ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH);
    CHECK(Count(kept, "counters snap: ") < 60);
    // Rotated files stay near the configured log size limit.
    CHECK(kept.size() < 2 * (LOG_SIZE_LIMIT + 4096));
    CHECK(ReadFile(PREVIOUS_LOG_PATH).size() > LOG_SIZE_LIMIT);
    CHECK(ReadFile(PREVIOUS_LOG_PATH).size() < LOG_SIZE_LIMIT + 4096);
    CHECK(ReadFile(LOG_PATH).size() < LOG_SIZE_LIMIT + 4096);

    // Rotation pending: measurement lines buffer off-thread and flush once drained.
    FillUntilRotation();
    CHECK(WorkerPending());
    PortDiagEvent("test input: snap", "last clock=13:00 weather=1/1 far=300");
    PortDiagEvent("exit requested", "Home");
    FlushWorker();
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.find("test input: snap: last clock=13:00") != std::string::npos);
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
    // The cached header opens the measurement file.
    CHECK(text.find("] build: ") < text.find("] measure: "));
    CHECK(text.find("] measure: ") < text.find("] test input: script loaded"));
    CHECK(text.size() < MEASURE_LIMIT);
    // Only measurement lines appear, ending with the exit request.
    CHECK(text.find("] test:") == std::string::npos);
    CHECK(text.find("log rotated") == std::string::npos);
    CHECK(text.find("exit requested: Home\n") == text.size() - strlen("exit requested: Home\n"));
}

void TestMeasurementCap()
{
    PortDiagMeasureBegin(FAMILIES);
    PortDiagEvent("test input: script loaded", "9 steps");
    for (int i = 0; i < 1000; i++) {
        Snap(i);
        // A full measurement log no longer waits for the worker, so step it here.
        if (i >= 900)
            FlushWorker();
    }
    FlushWorker();
    std::string text = ReadFile(MEASURE_PATH);
    CHECK(text.size() <= MEASURE_LIMIT);
    CHECK(text.size() > MEASURE_LIMIT - 4096);
    CHECK(Count(text, "measurement log full at ") == 1);
    const char tail[] = "later lines dropped\n";
    CHECK(text.compare(text.size() - strlen(tail), strlen(tail), tail) == 0);
    size_t kept = Count(text, "counters snap: ");
    CHECK(kept > 500 && kept < 1000);
    // Later measurement lines are dropped while the main log continues normally.
    PortDiagEvent("test input: snap", "after the limit clock=1 weather=1/1 far=1");
    PortDiagEvent("exit requested", "Home");
    FlushWorker();
    CHECK(ReadFile(MEASURE_PATH) == text);
    CHECK(ReadFile(LOG_PATH).find("exit requested: Home") != std::string::npos);
    char key[48];
    snprintf(key, sizeof(key), "label=snap%03d ", 999);
    CHECK(text.find(key) == std::string::npos);
    CHECK((ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH)).find(key) != std::string::npos);
    // A new script run resets the measurement file and repeats the header.
    PortDiagMeasureBegin(FAMILIES);
    CHECK(ReadFile(MEASURE_PATH).empty());
    PortDiagEvent("test input: script loaded", "9 steps");
    FlushWorker();
    CHECK(Count(ReadFile(MEASURE_PATH), "\n") == 5);
}

// Verify short lines fill the measurement log right up to its size cap.
void TestMeasurementCapEdge()
{
    PortDiagMeasureBegin(FAMILIES);
    for (int i = 0; i < 80000; i++)
        PortDiagReport("counters snap", "x");
    now += 10000;
    PortDiagEvent("test input: script loaded", "after");
    FlushWorker();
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
    // The clean exit drains any pending work and flushes synchronously.
    PortDiagEvent("clean exit", "test");
    CHECK(ReadFile(LOG_PATH).find("measure log failed errno=") != std::string::npos);
    CHECK(ReadFile(LOG_PATH).find("counters snap: label=none") != std::string::npos);
    rmdir("sdmc:/3ds/gtasa/user/measure.log/inner");
    rmdir(MEASURE_PATH);
}

// Verify long counters lines over 512 bytes are never truncated.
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

// Verify one persistent worker handles multiple periodic windows, rotation, and clean join.
void TestWorkerReusedAcrossPeriodicWindows()
{
    CHECK(!workerAlive);
    readerCore = 2;
    int creates = createCalls;
    int started = startedThreads;
    int joined = joinedThreads;
    int freed = freedThreads;
    int allocs = stackAllocs;
    int frees = stackFrees;
    int leaves = stackLeaves;
    int waited = waits;

    // First periodic window creates the worker once on core 2.
    now += 10000;
    PortDiagReport("report", "reuse window 1");
    CHECK(createCalls == creates + 1);
    CHECK(startedThreads == started + 1);
    CHECK(lastCore == 2);
    CHECK(stackAllocs == allocs + 1);
    CHECK(WorkerPending());
    RunWorker();
    // The same job may have moved a full log aside.
    CHECK((ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH)).find("report: reuse window 1") != std::string::npos);

    // Subsequent periodic windows reuse the same worker without recreating it.
    now += 10000;
    PortDiagReport("report", "reuse window 2");
    CHECK(createCalls == creates + 1);
    CHECK(stackAllocs == allocs + 1);
    CHECK(WorkerPending());
    RunWorker();
    CHECK(Find("report: reuse window 2") != std::string::npos);

    now += 10000;
    PortDiagReport("report", "reuse window 3");
    CHECK(createCalls == creates + 1);
    CHECK(WorkerPending());
    RunWorker();
    CHECK(Find("report: reuse window 3") != std::string::npos);

    // Async rotation also runs on the same worker without blocking Core 0.
    std::string prevBefore = ReadFile(PREVIOUS_LOG_PATH);
    while (ReadFile(PREVIOUS_LOG_PATH) == prevBefore) {
        for (int i = 0; i < 16; i++)
            NumberedEvent();
        FlushWorker();
    }
    PortDiagEvent("renderer", "after async rotate");
    FlushWorker();
    CHECK(createCalls == creates + 1);
    CHECK(waits == waited);
    CHECK(Find("log rotated: worker=") != std::string::npos);
    CHECK(Find("renderer: after async rotate") != std::string::npos);

    // Clean exit joins, frees, and accounts the worker stack cleanly.
    PortDiagEvent("clean exit", "reuse done");
    CHECK(!workerAlive);
    CHECK(joinedThreads == joined + 1);
    CHECK(freedThreads == freed + 1);
    CHECK(stackLeaves == leaves + 1);
    CHECK(stackFrees == frees + 1);
    CHECK(stackAllocs == stackFrees);

    // When core 2 refuses creation, the worker falls back to the default core.
    refuseCore2 = true;
    now += 10000;
    PortDiagReport("report", "core2 fallback");
    CHECK(lastCore == -2);
    CHECK(workerAlive);
    RunWorker();
    CHECK(Find("report: core2 fallback") != std::string::npos);
    PortDiagEvent("clean exit", "fallback done");
    CHECK(!workerAlive);
    CHECK(stackAllocs == stackFrees);
    refuseCore2 = false;
    readerCore = -1;
}

// Verify PortDiagSuspend drains any in-flight worker and flushes both buffers while staying parked.
void TestSuspendDrainsAndFlushes()
{
    PortDiagMeasureBegin(FAMILIES);
    FlushWorker();
    PortDiagEvent("renderer", "before suspend");
    PortDiagPoll();
    CHECK(WorkerPending());
    int creates = createCalls;
    int waited = waits;
    int freed = freedThreads;

    // Buffer routine events, measurement snaps, and reports while the worker is busy.
    PortDiagEvent("stereo", "while busy");
    PortDiagReport("counters snap", "label=suspend_snap");
    PortDiagReport("report", "buffered before suspend");
    CHECK(Find("renderer: before suspend") == std::string::npos);
    CHECK(Find("stereo: while busy") == std::string::npos);
    CHECK(ReadFile(MEASURE_PATH).find("label=suspend_snap") == std::string::npos);

    PortDiagSuspend();
    CHECK(waits > waited);
    CHECK(!WorkerPending());
    CHECK(workerAlive);
    CHECK(freedThreads == freed);
    size_t first = Find("renderer: before suspend");
    size_t second = Find("stereo: while busy");
    size_t third = Find("counters snap: label=suspend_snap");
    size_t fourth = Find("report: buffered before suspend");
    CHECK(first != std::string::npos && second != std::string::npos);
    CHECK(third != std::string::npos && fourth != std::string::npos);
    CHECK(first < second && second < third && third < fourth);
    CHECK(ReadFile(MEASURE_PATH).find("counters snap: label=suspend_snap") != std::string::npos);

    // Resume reuses the parked worker without spawning a new thread.
    PortDiagResume();
    PortDiagEvent("renderer", "after resume");
    FlushWorker();
    CHECK(createCalls == creates);
    size_t fifth = Find("renderer: after resume");
    CHECK(fifth != std::string::npos && fourth < fifth);
    PortDiagEvent("clean exit", "suspend done");
    CHECK(!workerAlive);
    CHECK(stackAllocs == stackFrees);
}

// Verify only lifecycle events write on the caller, and other events never wait.
void TestRoutineEventAsyncAndCriticalSync()
{
    PortDiagScriptLines(false);
    PortDiagEvent("startup", "async check");
    CHECK(Find("startup: async check") != std::string::npos);
    int waited = waits;
    int calls = callerCalls;

    // Routine gameplay events buffer without synchronous writes or blocking waits.
    std::string before = ReadFile(LOG_PATH);
    PortDiagEvent("renderer", "vehicle specular on");
    PortDiagEvent("stereo", "toggle on");
    CHECK(ReadFile(LOG_PATH) == before);
    CHECK(!WorkerPending());

    // Per-frame poll hands the batch to the worker without stalling the caller.
    PortDiagPoll();
    CHECK(WorkerPending());
    CHECK(ReadFile(LOG_PATH) == before);
    RunWorker();
    size_t p1 = Find("renderer: vehicle specular on");
    size_t p2 = Find("stereo: toggle on");
    CHECK(p1 != std::string::npos && p2 != std::string::npos && p1 < p2);

    // Without a poll, as during loading, waiting lines leave after the interval.
    PortDiagEvent("renderer", "loading one");
    CHECK(!WorkerPending());
    now += 10000;
    PortDiagEvent("renderer", "loading two");
    CHECK(WorkerPending());
    RunWorker();

    struct Case {
        const char *tag;
        const char *detail;
        const char *needle;
    };
    // Urgent events leave at once, are synced by the worker and never wait.
    static const Case urgent[] = {
        {"state", "GS_PLAYING_GAME", "state: GS_PLAYING_GAME"},
        {"screen", "pages written", "screen: pages written"},
        {"texcache unavailable", "miss", "texcache unavailable: miss"},
        {"fs objects", "refused", "fs objects: refused"},
    };
    for (size_t i = 0; i < sizeof(urgent) / sizeof(urgent[0]); i++) {
        int syncs = workerSyncs;
        PortDiagEvent(urgent[i].tag, urgent[i].detail);
        CHECK(WorkerPending());
        RunWorker();
        CHECK(workerSyncs == syncs + 1);
        CHECK(Find(urgent[i].needle) != std::string::npos);
    }
    CHECK(waits == waited);
    CHECK(callerCalls == calls);

    // Lifecycle tags and PortDiagEventNow write buffered lines and sync on the caller.
    static const Case cases[] = {
        {"build", "sync build", "build: sync build"},
        {"memory grant", "sync grant", "memory grant: sync grant"},
        {"memory grant halt", "sync halt", "memory grant halt: sync halt"},
        {"startup", "sync startup", "startup: sync startup"},
        {"startup failed", "sync failed", "startup failed: sync failed"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char marker[64];
        snprintf(marker, sizeof(marker), "before critical %u", (unsigned)i);
        PortDiagEvent("renderer", marker);
        CHECK(Find(marker) == std::string::npos);
        int syncs = callerSyncs;
        PortDiagEvent(cases[i].tag, cases[i].detail);
        CHECK(callerSyncs > syncs);
        size_t beforePos = Find(marker);
        size_t critPos = Find(cases[i].needle);
        CHECK(beforePos != std::string::npos && critPos != std::string::npos && beforePos < critPos);
    }

    PortDiagEvent("renderer", "before event now");
    CHECK(Find("before event now") == std::string::npos);
    PortDiagEventNow("fs objects", "immediate");
    CHECK(Find("before event now") < Find("fs objects: immediate"));

    // Clean exit drains pending routine events and shuts down the persistent worker.
    PortDiagEvent("renderer", "before final exit");
    PortDiagPoll();
    CHECK(WorkerPending());
    PortDiagEvent("clean exit", "routine async done");
    CHECK(!WorkerPending());
    CHECK(!workerAlive);
    CHECK(stackAllocs == stackFrees);
    size_t beforeExit = Find("renderer: before final exit");
    size_t finalExit = Find("clean exit: routine async done");
    CHECK(beforeExit != std::string::npos && finalExit != std::string::npos && beforeExit < finalExit);
}

// Verify a failure queued behind a busy worker is on the card after each flush point.
void TestFlushPoints()
{
    void (*const points[])() = {PortDiagSuspend, PortDiagFlush};
    for (int i = 0; i < 3; i++) {
        PortDiagEvent("state", "busy worker");
        CHECK(WorkerPending());
        char path[32];
        snprintf(path, sizeof(path), "sdmc:/flush%d", i);
        PortDiagFailure("fatal error", path, 0);
        CHECK(Find(path) == std::string::npos);
        int syncs = callerSyncs;
        if (i < 2)
            points[i]();
        else
            PortDiagEvent("clean exit", "flush");
        CHECK(callerSyncs > syncs);
        CHECK(Find(path) != std::string::npos);
        CHECK(!WorkerPending());
    }
    CHECK(!workerAlive);
}

// Verify every wait for a stuck worker ends, and that its lines survive or are counted.
void TestStuckWorkerIsBounded()
{
    PortDiagEvent("state", "stuck job");
    CHECK(WorkerPending());
    workerStuck = true;
    int calls = callerCalls;
    std::string before = ReadFile(LOG_PATH);

    u64 started = now;
    PortDiagSuspend();
    CHECK(now - started == 500);
    started = now;
    PortDiagFlush();
    CHECK(now - started == 2000);
    started = now;
    PortDiagEvent("startup", "while stuck");
    CHECK(now - started == 2000);

    // A failure takes no time at all, even once the buffer is full.
    started = now;
    for (int i = 0; i < 400; i++)
        PortDiagEvent("test", "a line of some length that fills the report buffer");
    PortDiagFailure("open", "sdmc:/stuck", 2);
    CHECK(now == started);
    CHECK(callerCalls == calls);
    CHECK(ReadFile(LOG_PATH) == before);

    // A recovered worker leaves the kept lines and the count of dropped ones.
    workerStuck = false;
    RunWorker();
    FlushWorker();
    FlushWorker();
    std::string text = ReadFile(PREVIOUS_LOG_PATH) + ReadFile(LOG_PATH);
    CHECK(text.find("startup: while stuck") != std::string::npos);
    CHECK(text.find("log lines dropped: ") != std::string::npos);
    PortDiagEvent("clean exit", "recovered");
    CHECK(!workerAlive);

    // An exit behind a stuck worker returns without joining it.
    PortDiagEvent("state", "stuck at exit");
    workerStuck = true;
    int joined = joinedThreads;
    started = now;
    PortDiagEvent("clean exit", "stuck");
    CHECK(now - started == 2000);
    CHECK(joinedThreads == joined);
    CHECK(workerAlive);
    workerStuck = false;
    PortDiagEvent("clean exit", "done");
    CHECK(!workerAlive);
}

// Records a card call and reports whether the worker made it.
bool NoteCardCall()
{
    if (inWorker)
        return true;
    // The test's own file reads happen without the diagnostics lock.
    if (!heldLocks.empty())
        callerCalls++;
    return false;
}

}  // namespace

extern "C" {

// Replace the C library's calls in this program to see which thread uses the card.
ssize_t write(int file, const void *data, size_t length)
{
    static ssize_t (*real)(int, const void *, size_t);
    if (!real)
        *(void **)&real = dlsym(RTLD_NEXT, "write");
    if (NoteCardCall())
        workerWrites++;
    return real(file, data, length);
}

int fsync(int file)
{
    static int (*real)(int);
    if (!real)
        *(void **)&real = dlsym(RTLD_NEXT, "fsync");
    if (NoteCardCall())
        workerSyncs++;
    else
        callerSyncs++;
    return real(file);
}

int open(const char *path, int flags, ...)
{
    static int (*real)(const char *, int, ...);
    if (!real)
        *(void **)&real = dlsym(RTLD_NEXT, "open");
    va_list arguments;
    va_start(arguments, flags);
    int mode = (flags & O_CREAT) ? va_arg(arguments, int) : 0;
    va_end(arguments);
    NoteCardCall();
    return real(path, flags, mode);
}

void LightLock_Init(LightLock *) {}

// Worker thread must never acquire any caller LightLock.
void LightLock_Lock(LightLock *lock)
{
    CHECK(!inWorker);
    for (size_t i = 0; i < heldLocks.size(); i++)
        CHECK(heldLocks[i] != lock);
    heldLocks.push_back(lock);
}

void LightLock_Unlock(LightLock *lock)
{
    CHECK(!inWorker);
    for (size_t i = heldLocks.size(); i-- > 0;) {
        if (heldLocks[i] == lock) {
            heldLocks.erase(heldLocks.begin() + i);
            return;
        }
    }
    CHECK(!"unlock of a lock not held");
}

void LightEvent_Init(LightEvent *event, ResetType reset_type)
{
    CHECK(reset_type == RESET_ONESHOT);
    event->signaled = 0;
    event->resetType = reset_type;
}

void LightEvent_Signal(LightEvent *event)
{
    event->signaled = 1;
    if (!inWorker) {
        workEvent = event;
        workSignals++;
    } else {
        doneSignals++;
    }
}

void LightEvent_Wait(LightEvent *event)
{
    if (inWorker) {
        CHECK(PortDiagHeldHere() == !heldLocks.empty());
        if (!event->signaled)
            longjmp(workerYield, 1);
        event->signaled = 0;
        return;
    }
    // Consume stale one-shot signal first, otherwise step the worker to completion.
    if (event->signaled) {
        event->signaled = 0;
        return;
    }
    waits++;
    CHECK(workerAlive && !workerExited);
    CHECK(workEvent && workEvent->signaled);
    RunWorker();
    CHECK(event->signaled);
    event->signaled = 0;
}

int LightEvent_WaitTimeout(LightEvent *event, s64 timeout_ns)
{
    CHECK(!inWorker);
    CHECK(timeout_ns > 0);
    if (workerStuck) {
        now += (u64)timeout_ns / 1000000;
        return 1;
    }
    LightEvent_Wait(event);
    return 0;
}

u64 osGetTime()
{
    return now;
}

u64 svcGetSystemTick()
{
    return now * (SYSCLOCK_ARM11 / 1000);
}

Thread threadCreate(ThreadFunc entrypoint, void *arg, size_t stack_size, int prio, int core_id, bool detached)
{
    createCalls++;
    lastCore = core_id;
    // Diagnostics worker stack and priority stay bounded below higher-priority workers.
    CHECK(stack_size == EXPECTED_STACK_BYTES);
    CHECK(prio == 0x32);
    CHECK(!detached);
    CHECK(!workerAlive);
    if (refuseThreads || (refuseCore2 && core_id == 2))
        return NULL;
    startedThreads++;
    workerEntry = entrypoint;
    workerArg = arg;
    workerAlive = true;
    workerExited = false;
    return (Thread)&workerEntry;
}

Result threadJoin(Thread thread, u64 timeout_ns)
{
    CHECK(!inWorker);
    CHECK(thread == (Thread)&workerEntry);
    CHECK(timeout_ns == U64_MAX);
    CHECK(workerAlive);
    while (!workerExited) {
        CHECK(workEvent && workEvent->signaled);
        RunWorker();
    }
    joinedThreads++;
    return 0;
}

void threadFree(Thread thread)
{
    CHECK(!inWorker);
    CHECK(thread == (Thread)&workerEntry);
    CHECK(workerAlive && workerExited);
    workerAlive = false;
    workerExited = false;
    workerEntry = NULL;
    workerArg = NULL;
    workEvent = NULL;
    freedThreads++;
}

int PortMemoryWorkerStackAlloc(size_t bytes)
{
    CHECK(bytes == EXPECTED_STACK_BYTES);
    if (refuseStack)
        return 0;
    stackAllocs++;
    return 1;
}

void PortMemoryWorkerStackFree(size_t bytes)
{
    CHECK(bytes == EXPECTED_STACK_BYTES);
    stackFrees++;
}

void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *watermark, size_t stackBytes)
{
    CHECK(watermark != NULL);
    CHECK(stackBytes == EXPECTED_STACK_BYTES);
    memset(watermark, 0, sizeof(*watermark));
    stackPrepares++;
}

void PortMemoryWorkerStackCancel(PortWorkerStackWatermark *watermark)
{
    CHECK(watermark != NULL);
    stackCancels++;
}

size_t PortMemoryWorkerStackLeave(PortWorkerStackWatermark *watermark)
{
    CHECK(inWorker);
    CHECK(watermark != NULL);
    stackLeaves++;
    return 0;
}

}  // extern "C"

const char *PortGameUserDirectory()
{
    return "sdmc:/3ds/gtasa/user";
}

int PortThreadCore(PortThread which)
{
    return which == PORT_THREAD_READER ? readerCore : -1;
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
    TestFailureStaysOffCaller();
    TestNoThread();
    TestPeriodicAppendOffThread();
    TestLinesWhileAppendPending();
    TestScriptLinesQueued();
    TestMeasurementNeedsAScript();
    TestMeasurementSurvivesRotation();
    TestMeasurementCap();
    TestMeasurementCapEdge();
    TestMeasurementOpenFailure();
    TestLongReportNotTruncated();
    TestWorkerReusedAcrossPeriodicWindows();
    TestSuspendDrainsAndFlushes();
    TestRoutineEventAsyncAndCriticalSync();
    TestFlushPoints();
    TestStuckWorkerIsBounded();
    CHECK(workerWrites > 0);

    CHECK(!workerAlive);
    CHECK(joinedThreads == startedThreads);
    CHECK(freedThreads == startedThreads);
    CHECK(stackAllocs == stackFrees);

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
