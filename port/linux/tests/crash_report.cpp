// The crash report's test (#5619; crash_report.cpp and hang_watchdog.cpp as they are): each case runs in a child
// process with a user folder of its own, which installs the report and the watchdog as main does and then crashes (on
// its main thread, on a worker thread, by abort()) or doesn't. The parent checks what the folder holds: one
// crash-*.txt with the signal and the crashing function named from this program's symbols file
// (crash_report_test.symbols.txt, written by the build), the watchdog's report rather than the handler's short one, and
// the other thread's backtrace; with no watchdog, the handler's short report; and no file at all for the run that
// doesn't crash.
#include "../platform/platform.h"

#include <dirent.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <string>
#include <vector>

// ---- what the two files take from the rest of the port ----

static std::string userFolder;
const char *PortUserDirectory() { return userFolder.c_str(); }
unsigned long long PortNanoseconds()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000000000ull + now.tv_nsec;
}
const char *PortDiagnosticsLine() { return "diagnostics: crash_report_test"; }

static void DescribeTest(char *text, unsigned size) { snprintf(text, size, "the test's game state"); }

// ---- the crashes: extern "C", so that their names are the symbols file's as they are ----

static int *volatile nullPointer;
static volatile int sink;

extern "C" __attribute__((noinline)) void CrashTestOnMainThread() { *nullPointer = 1; }

extern "C" __attribute__((noinline)) void *CrashTestOnWorker(void *)
{
    *nullPointer = 2;
    return NULL;
}

extern "C" __attribute__((noinline)) void CrashTestAbort()
{
    abort();
    sink = 1;
}

extern "C" __attribute__((noinline)) void CrashTestMainWaits(pthread_t worker)
{
    pthread_join(worker, NULL);
    sink = 2;
}

static void RunChild(const char *mode)
{
    PortCrashReportInstall(DescribeTest);
    // "short": no watchdog, so the handler's short report is the one left
    if (strcmp(mode, "short") != 0)
        PortHangWatchdogStart(DescribeTest);
    // the watchdog's thread names itself as it starts
    struct timespec wait = {0, 50000000};
    nanosleep(&wait, NULL);
    if (strcmp(mode, "main") == 0 || strcmp(mode, "short") == 0)
        CrashTestOnMainThread();
    else if (strcmp(mode, "worker") == 0) {
        pthread_t worker;
        pthread_create(&worker, NULL, CrashTestOnWorker, NULL);
        CrashTestMainWaits(worker);
    } else if (strcmp(mode, "abort") == 0)
        CrashTestAbort();
    _exit(0);
}

// ---- the parent's checks ----

static int failures;

static void Check(bool ok, const char *mode, const char *what)
{
    printf("%s  %s: %s\n", ok ? "ok  " : "FAIL", mode, what);
    if (!ok)
        failures++;
}

static std::string ReadFile(const std::string &path)
{
    std::string text;
    FILE *file = fopen(path.c_str(), "r");
    if (!file)
        return text;
    char buffer[4096];
    size_t length;
    while ((length = fread(buffer, 1, sizeof(buffer), file)) > 0)
        text.append(buffer, length);
    fclose(file);
    return text;
}

// wanted: the texts the report must have, NULL-ended
static void RunCase(const char *mode, int expectedSignal, const char *const *wanted)
{
    char folder[] = "/tmp/crash_report_test.XXXXXX";
    if (!mkdtemp(folder)) {
        Check(false, mode, "a scratch folder");
        return;
    }
    userFolder = folder;
    fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        // the report's stderr isn't the test's
        if (!freopen((userFolder + "/stderr.log").c_str(), "w", stderr))
            _exit(99);
        RunChild(mode);
    }
    int status = 0;
    waitpid(child, &status, 0);
    int expectedExit = expectedSignal ? 128 + expectedSignal : 0;
    char said[128];
    snprintf(said, sizeof(said), "ends with %d (status %#x)", expectedExit, status);
    Check(WIFEXITED(status) && WEXITSTATUS(status) == expectedExit, mode, said);

    std::vector<std::string> reports, others;
    DIR *dir = opendir(folder);
    while (struct dirent *entry = dir ? readdir(dir) : NULL) {
        std::string name = entry->d_name;
        if (name == "." || name == ".." || name == "stderr.log")
            continue;
        (name.compare(0, 6, "crash-") == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".txt") == 0
             ? reports
             : others)
            .push_back(name);
    }
    if (dir)
        closedir(dir);
    std::string log = ReadFile(userFolder + "/stderr.log");
    if (!expectedSignal) {
        Check(reports.empty() && others.empty(), mode, "no file written");
        Check(log.empty(), mode, "nothing on stderr");
    } else {
        Check(reports.size() == 1 && others.empty(), mode, "one crash-<date>-<time>.txt, nothing else");
        std::string report = reports.empty() ? "" : ReadFile(userFolder + "/" + reports[0]);
        for (size_t i = 0; wanted[i]; i++) {
            snprintf(said, sizeof(said), "the report has \"%s\"", wanted[i]);
            Check(report.find(wanted[i]) != std::string::npos, mode, said);
        }
        if (strcmp(mode, "short") != 0)
            Check(report.find("crash: end of the report") != std::string::npos, mode,
                  "the watchdog's report replaced the handler's short one");
        Check(log.find("crash: the report is in " + userFolder + "/" + (reports.empty() ? "" : reports[0])) !=
                  std::string::npos,
              mode, "stderr says where the report is");
        // $CRASH_REPORT_TEST_SHOW: each report shown, to see one
        if (failures || getenv("CRASH_REPORT_TEST_SHOW"))
            printf("--- the report ---\n%s--- stderr ---\n%s---\n", report.c_str(), log.c_str());
    }
    std::string clean = std::string("rm -rf ") + folder;
    if (system(clean.c_str()) != 0) {
    }
}

int main()
{
    static const char *const onMain[] = {"crashed: SIGSEGV (signal 11", "at address 0x0", "CrashTestOnMainThread+0x",
                                         "(main) crashed", "RunChild", "the test's game state",
                                         "diagnostics: crash_report_test", "HangWatchdog", NULL};
    static const char *const onWorker[] = {"crashed: SIGSEGV (signal 11", "CrashTestOnWorker+0x", "the other threads:",
                                           "(main): state", "CrashTestMainWaits", NULL};
    static const char *const aborted[] = {"crashed: SIGABRT (signal 6, sent by kill or abort)", "CrashTestAbort",
                                          "RunChild", NULL};
    static const char *const shortReport[] = {"crashed: SIGSEGV (signal 11, no memory at the address) at address 0x0",
                                              "crash: build ", "(main), at 0x", "  #0  0x", "the test's game state",
                                              "crash: the short report", NULL};
    static const char *const none[] = {NULL};
    RunCase("main", SIGSEGV, onMain);
    RunCase("worker", SIGSEGV, onWorker);
    RunCase("abort", SIGABRT, aborted);
    RunCase("short", SIGSEGV, shortReport);
    RunCase("none", 0, none);
    printf("%s\n", failures ? "crash report: FAILED" : "crash report: all passed");
    return failures ? 1 : 0;
}
