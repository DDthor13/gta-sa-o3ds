// The hang watchdog (#4843): a thread that notices the main thread has made no progress (no turn of the main loop,
// no frame shown) for $GTASA_PORT_HANG_SECONDS (10 by default; 0: only on demand), and writes a report once: every
// thread's backtrace, symbolised from the exe's symbols file (gta_sa.symbols.txt, #4750), what each thread is waiting
// on, and the game's state, to stderr and to hang-<date>-<time>.txt in the user's folder. SIGQUIT or SIGUSR1 asks for
// the same report at any time (`kill -QUIT <pid>`); the game goes on after either.
//
// The backtraces: the watchdog sends each thread a signal whose handler takes its own backtrace (glibc's backtrace(),
// on the unwind tables), so a thread blocked in a wait answers and goes back to it. A thread that blocks every signal
// (the drivers' and OpenAL Soft's own threads may) has none; its system call, from /proc, still says where it waits.
// What a thread waits on: the port's own waits say it (PortWaitNote: the render queue's flush and finish, its sleep,
// the swap, the CD stream, Win32's semaphores and threads, a suspended thread), and a thread in a futex wait whose
// address is a glibc mutex's has that mutex's owner named (glibc keeps the owner's thread id in the mutex).
//
// A crash (crash_report.cpp, #5619) asks this thread for the same report: the crashing thread's backtrace, taken in its
// handler, and every other thread's, written to its crash-<date>-<time>.txt in place of the handler's short report.
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <execinfo.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

// ---- what each thread waits on (PortWaitNote) ----

// Each word is written by its own thread and read by the watchdog's while that thread runs on, so both sides use
// atomics (a 64-bit `since` read plainly could tear on i386). A report taken as a wait begins may pair the new wait's
// what with the last one's object or time: it's a moment's picture
struct WaitRecord
{
    WaitRecord *next;
    int tid;
    const char *volatile what;  // NULL: not in one of the port's waits
    const void *volatile object;
    volatile unsigned long long since __attribute__((aligned(8)));  // 8-aligned: an i386 atomic needs it to be lock-free
};

WaitRecord *volatile records;
__thread WaitRecord *ownRecord;

int CurrentTid() { return (int)syscall(SYS_gettid); }

// ---- the main thread's progress, and the watchdog ----

volatile unsigned long long lastBeat;
volatile unsigned beats;
volatile int userWaits;  // PortHangWaitForUser's: the main thread waits for the user, which isn't a hang
int mainTid;
unsigned long long hangNs;
void (*describeGame)(char *text, unsigned size);
sem_t wake;
volatile sig_atomic_t demanded;
bool started;
// a crash's report, asked for by the crashing thread's handler (PortHangWatchdogCrashReport)
const PortCrash *volatile crashRequest;
volatile int crashDone;

// ---- the backtraces, each taken by its thread in the signal's handler ----

const int MAX_FRAMES = 48;
struct Capture
{
    volatile int tid;
    void *frames[MAX_FRAMES];
    volatile int count;  // -1 until the thread answered
};
Capture capture;
int captureSignal;

void CaptureHandler(int)
{
    int saved = errno;
    if (__atomic_load_n(&capture.tid, __ATOMIC_ACQUIRE) == CurrentTid()) {
        int count = backtrace(capture.frames, MAX_FRAMES);
        __atomic_store_n(&capture.count, count, __ATOMIC_RELEASE);
    }
    errno = saved;
}

void DemandHandler(int)
{
    int saved = errno;
    __atomic_store_n(&demanded, 1, __ATOMIC_RELEASE);
    sem_post(&wake);
    errno = saved;
}

// ---- symbols: the exe's from its symbols file, a library's from dladdr ----

struct Symbol
{
    unsigned long address;
    std::string name;
};
bool SymbolBefore(const Symbol &a, const Symbol &b) { return a.address < b.address; }
std::vector<Symbol> symbols;
bool symbolsLoaded;
unsigned long symbolsBase, exeBias;
std::string exePath;

int FindExeBias(struct dl_phdr_info *info, size_t, void *bias)
{
    *(unsigned long *)bias = info->dlpi_addr;  // the main program comes first
    return 1;
}

pthread_mutex_t symbolsLock = PTHREAD_MUTEX_INITIALIZER;

void LoadSymbolsLocked();

// the symbols, read once (the watchdog's and PortDescribeAddress's threads may both ask)
void LoadSymbols()
{
    pthread_mutex_lock(&symbolsLock);
    LoadSymbolsLocked();
    pthread_mutex_unlock(&symbolsLock);
}

void LoadSymbolsLocked()
{
    if (symbolsLoaded)
        return;
    symbolsLoaded = true;
    char path[4096];
    ssize_t length = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (length <= 0)
        return;
    path[length] = '\0';
    exePath = path;
    dl_iterate_phdr(FindExeBias, &exeBias);
    FILE *file = fopen((exePath + ".symbols.txt").c_str(), "r");
    if (!file)
        return;
    char line[4096];
    while (fgets(line, sizeof(line), file)) {
        if (line[0] == '#') {
            const char *base = strstr(line, ", base ");
            if (base)
                symbolsBase = strtoul(base + 7, NULL, 16);
            continue;
        }
        char *end;
        unsigned long address = strtoul(line, &end, 16);
        if (end == line || *end != ' ')
            continue;
        std::string name(end + 1);
        while (!name.empty() && (name[name.size() - 1] == '\n' || name[name.size() - 1] == '\r'))
            name.erase(name.size() - 1);
        // the readable name after the tab, when the file has one
        size_t tab = name.find('\t');
        if (tab != std::string::npos)
            name = name.substr(tab + 1);
        Symbol symbol = {address, name};
        symbols.push_back(symbol);
    }
    fclose(file);
    std::sort(symbols.begin(), symbols.end(), SymbolBefore);
}

// exact: the address is the instruction's own (a crash's program counter), not a return address
std::string Describe(void *frame, bool exact = false)
{
    char text[256];
    unsigned long address = (unsigned long)frame;
    Dl_info info;
    bool found = dladdr(frame, &info) != 0;
    // the exe is a PIE linked at 0 (or at the symbols file's base): its load address is its bias
    bool inExe = found && (unsigned long)info.dli_fbase == exeBias + symbolsBase;
    if (inExe && !symbols.empty()) {
        // a return address: the call is the byte before it
        unsigned long at = address - exeBias + symbolsBase - (exact ? 0 : 1);
        Symbol key = {at, std::string()};
        std::vector<Symbol>::const_iterator it = std::upper_bound(symbols.begin(), symbols.end(), key, SymbolBefore);
        if (it != symbols.begin()) {
            --it;
            snprintf(text, sizeof(text), "%#lx %s+%#lx", address, it->name.c_str(), at + 1 - it->address);
            return text;
        }
    }
    if (found && info.dli_sname)
        snprintf(text, sizeof(text), "%#lx %s+%#lx (%s)", address, info.dli_sname,
                 address - (unsigned long)info.dli_saddr, info.dli_fname ? info.dli_fname : "?");
    else if (found && info.dli_fname)
        snprintf(text, sizeof(text), "%#lx %s+%#lx", address, info.dli_fname, address - (unsigned long)info.dli_fbase);
    else
        snprintf(text, sizeof(text), "%#lx", address);
    return text;
}

// ---- /proc ----

std::string ReadSmallFile(const char *path)
{
    char text[512];
    int file = open(path, O_RDONLY);
    if (file < 0)
        return "";
    ssize_t length = read(file, text, sizeof(text) - 1);
    close(file);
    if (length <= 0)
        return "";
    text[length] = '\0';
    while (length > 0 && (text[length - 1] == '\n' || text[length - 1] == '\r'))
        text[--length] = '\0';
    return text;
}

std::vector<int> Threads()
{
    std::vector<int> tids;
    DIR *dir = opendir("/proc/self/task");
    if (!dir)
        return tids;
    while (struct dirent *entry = readdir(dir))
        if (entry->d_name[0] >= '0' && entry->d_name[0] <= '9')
            tids.push_back(atoi(entry->d_name));
    closedir(dir);
    std::sort(tids.begin(), tids.end());
    return tids;
}

std::string ThreadName(int tid)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/task/%d/comm", tid);
    return ReadSmallFile(path);
}

// the thread's state letter and its CPU time in clock ticks
void ThreadStat(int tid, char *state, unsigned long long *ticks)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/task/%d/stat", tid);
    std::string stat = ReadSmallFile(path);
    *state = '?';
    *ticks = 0;
    size_t paren = stat.rfind(')');
    if (paren == std::string::npos)
        return;
    unsigned long utime = 0, stime = 0;
    char letter;
    // after the name: state, then fields 4-13, utime (14), stime (15)
    if (sscanf(stat.c_str() + paren + 1, " %c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &letter, &utime,
               &stime) == 3) {
        *state = letter;
        *ticks = (unsigned long long)utime + stime;
    }
}

bool LiveThread(int tid)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/task/%d", tid);
    return access(path, F_OK) == 0;
}

// the system call a thread is in, said plainly; a futex wait on a glibc mutex names the mutex's owner
std::string ThreadSyscall(int tid)
{
    char path[64];
    snprintf(path, sizeof(path), "/proc/self/task/%d/syscall", tid);
    std::string text = ReadSmallFile(path);
    if (text.empty() || text == "running")
        return text;
    long number = -1;
    unsigned long args[6] = {0};
    if (sscanf(text.c_str(), "%ld %lx %lx %lx %lx %lx %lx", &number, &args[0], &args[1], &args[2], &args[3],
               &args[4], &args[5]) < 1)
        return text;
    char out[256];
    bool futex = false;
#if defined(SYS_futex)
    futex = futex || number == SYS_futex;
#endif
#if defined(SYS_futex_time64)
    futex = futex || number == SYS_futex_time64;
#endif
    if (futex) {
        snprintf(out, sizeof(out), "futex(%#lx, op %lu)", args[0], args[1] & 0x7f);
        std::string said = out;
        // glibc's mutex: __lock first, __owner (a thread id) two ints on; read so that an address that's gone fails
        int words[3] = {0, 0, 0};
        struct iovec local = {words, sizeof(words)}, remote = {(void *)args[0], sizeof(words)};
        int owner = process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)sizeof(words) ? words[2] : 0;
        if (owner > 0 && LiveThread(owner)) {
            snprintf(out, sizeof(out), ": if a mutex, held by thread %d \"%s\"", owner, ThreadName(owner).c_str());
            said += out;
        }
        return said;
    }
    const char *name = NULL;
    switch (number) {
#if defined(SYS_poll)
    case SYS_poll: name = "poll"; break;
#endif
#if defined(SYS_ppoll)
    case SYS_ppoll: name = "ppoll"; break;
#endif
#if defined(SYS_ppoll_time64)
    case SYS_ppoll_time64: name = "ppoll"; break;
#endif
#if defined(SYS_read)
    case SYS_read: name = "read"; break;
#endif
#if defined(SYS_ioctl)
    case SYS_ioctl: name = "ioctl"; break;
#endif
#if defined(SYS_nanosleep)
    case SYS_nanosleep: name = "nanosleep"; break;
#endif
#if defined(SYS_clock_nanosleep)
    case SYS_clock_nanosleep: name = "clock_nanosleep"; break;
#endif
#if defined(SYS_clock_nanosleep_time64)
    case SYS_clock_nanosleep_time64: name = "clock_nanosleep"; break;
#endif
#if defined(SYS_epoll_wait)
    case SYS_epoll_wait: name = "epoll_wait"; break;
#endif
#if defined(SYS_pread64)
    case SYS_pread64: name = "pread"; break;
#endif
    default: break;
    }
    if (name)
        snprintf(out, sizeof(out), "%s(%#lx, %#lx, %#lx)", name, args[0], args[1], args[2]);
    else
        snprintf(out, sizeof(out), "system call %ld", number);
    return out;
}

WaitRecord *RecordOf(int tid)
{
    for (WaitRecord *record = __atomic_load_n(&records, __ATOMIC_ACQUIRE); record; record = record->next)
        if (record->tid == tid)
            return record;
    return NULL;
}

// ---- the report ----

// seconds since a time PortNanoseconds gave (0 for one after now: a wait or beat that began during the report)
double SecondsSince(unsigned long long then)
{
    unsigned long long now = PortNanoseconds();
    return now > then ? (now - then) / 1e9 : 0.0;
}

// the home folder as ~: no user names in a report the player sends (#5619)
std::string Private(std::string text)
{
    const char *home = getenv("HOME");
    size_t length = home ? strlen(home) : 0;
    if (length < 2)
        return text;
    for (size_t at = text.find(home); at != std::string::npos; at = text.find(home, at + 1))
        if (at + length == text.size() || text[at + length] == '/' || text[at + length] == ' ' ||
            text[at + length] == '\n' || text[at + length] == ')')
            text.replace(at, length, "~");
    return text;
}

const char *SignalName(int signal)
{
    switch (signal) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    default: return "signal";
    }
}

// A hang's report (crash NULL), or a crash's: the crashing thread's backtrace is the one its handler took
void Report(const char *why, const PortCrash *crash = NULL)
{
    LoadSymbols();
    const char *prefix = crash ? "crash" : "hang watchdog";
    char *text = NULL;
    size_t length = 0;
    FILE *out = open_memstream(&text, &length);
    if (!out)
        return;
    time_t wall = time(NULL);
    struct tm local;
    localtime_r(&wall, &local);
    char stamp[32];
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
    fprintf(out, "%s: %s (%s)\n", prefix, why, stamp);
    const char *diagnostics = PortDiagnosticsLine();
    fprintf(out, "%s: build %s, %s\n", prefix, PortBuildId(),
            diagnostics[0] ? diagnostics : "no diagnostics line yet (the renderer hadn't started)");
    if (crash) {
        fprintf(out, "crash: %s\n", crash->game[0] ? crash->game : "no game state");
    } else if (describeGame) {
        char game[512];
        game[0] = '\0';
        describeGame(game, sizeof(game));
        fprintf(out, "hang watchdog: %s; the main thread's last progress %.1f s ago\n", game,
                SecondsSince(__atomic_load_n(&lastBeat, __ATOMIC_ACQUIRE)));
    }
    fprintf(out, "%s: exe %s, symbols %s (%u)\n", prefix, exePath.c_str(),
            symbols.empty() ? "not found" : "from its symbols file", (unsigned)symbols.size());
    if (crash) {
        // the crashing thread first, with the backtrace its handler took
        fprintf(out, "thread %d \"%s\"%s crashed:", crash->tid, ThreadName(crash->tid).c_str(),
                crash->tid == mainTid ? " (main)" : "");
        if (crash->pc)
            fprintf(out, " %s", Describe(crash->pc, true).c_str());
        fprintf(out, "\n");
        for (int f = crash->first; f < crash->count; f++) {
            void *frame = crash->frames[f];
            fprintf(out, "  #%-2d %s\n", f - crash->first, Describe(frame, frame == crash->pc).c_str());
        }
        if (crash->callerHint)
            fprintf(out, "  (the call's return address, from the stack's top word: a call to %p)\n  #1  %s\n",
                    crash->pc, Describe(crash->callerHint).c_str());
        fprintf(out, "the other threads:\n");
    }

    std::vector<int> tids = Threads();
    int self = CurrentTid();
    // CPU time over the report: a thread that spins shows it
    std::vector<unsigned long long> ticksBefore(tids.size());
    for (size_t i = 0; i < tids.size(); i++) {
        char state;
        ThreadStat(tids[i], &state, &ticksBefore[i]);
    }
    unsigned long long reportStart = PortNanoseconds();
    std::vector<std::string> bodies(tids.size());
    for (size_t i = 0; i < tids.size(); i++) {
        int tid = tids[i];
        std::string body;
        char line[512];
        WaitRecord *record = RecordOf(tid);
        const char *what = record ? __atomic_load_n(&record->what, __ATOMIC_ACQUIRE) : NULL;
        if (what) {
            snprintf(line, sizeof(line), "  waiting on %s", what);
            body += line;
            const void *object = __atomic_load_n(&record->object, __ATOMIC_RELAXED);
            if (object) {
                snprintf(line, sizeof(line), " (%p)", object);
                body += line;
            }
            snprintf(line, sizeof(line), " for %.1f s\n",
                     SecondsSince(__atomic_load_n(&record->since, __ATOMIC_RELAXED)));
            body += line;
        }
        std::string call = ThreadSyscall(tid);
        if (!call.empty()) {
            body += "  in " + call + "\n";
        }
        if (tid == self) {
            body += "  (the watchdog)\n";
            bodies[i] = body;
            continue;
        }
        if (crash && tid == crash->tid) {
            bodies[i] = "  (the crashing thread, above)\n";
            continue;
        }
        __atomic_store_n(&capture.count, -1, __ATOMIC_RELEASE);
        __atomic_store_n(&capture.tid, tid, __ATOMIC_RELEASE);
        int count = -1;
        if (syscall(SYS_tgkill, getpid(), tid, captureSignal) == 0) {
            for (int wait = 0; wait < 100 && count < 0; wait++) {
                count = __atomic_load_n(&capture.count, __ATOMIC_ACQUIRE);
                if (count < 0)
                    usleep(2000);
            }
        }
        __atomic_store_n(&capture.tid, 0, __ATOMIC_RELEASE);
        if (count < 0) {
            body += "  no backtrace (the thread blocks signals, or didn't run in 200 ms)\n";
        } else {
            // the handler's own frames first: from the frame after the signal's
            int first = 0;
            for (int f = 0; f < count; f++)
                if (Describe(capture.frames[f]).find("CaptureHandler") != std::string::npos)
                    first = f + 1;
            // the signal trampoline (__restore_rt / __kernel_sigreturn) comes next
            if (first < count && first > 0)
                first++;
            for (int f = first; f < count; f++) {
                snprintf(line, sizeof(line), "  #%-2d %s\n", f - first, Describe(capture.frames[f]).c_str());
                body += line;
            }
        }
        bodies[i] = body;
    }
    double seconds = (PortNanoseconds() - reportStart) / 1e9;
    long ticksPerSecond = sysconf(_SC_CLK_TCK);
    for (size_t i = 0; i < tids.size(); i++) {
        if (crash && tids[i] == crash->tid)
            continue;
        char state;
        unsigned long long ticks;
        ThreadStat(tids[i], &state, &ticks);
        double cpu = ticksPerSecond > 0 && seconds > 0.05
                         ? 100.0 * (ticks - ticksBefore[i]) / ticksPerSecond / seconds
                         : -1.0;
        fprintf(out, "thread %d \"%s\"%s: state %c", tids[i], ThreadName(tids[i]).c_str(),
                tids[i] == mainTid ? " (main)" : "", state);
        if (cpu >= 0.0)
            fprintf(out, ", %.0f%% CPU over the report's %.2f s", cpu, seconds);
        fprintf(out, "\n%s", bodies[i].c_str());
    }
    fprintf(out, "%s: end of the report\n", prefix);
    fclose(out);
    std::string report = Private(std::string(text, length));
    free(text);

    if (write(2, report.data(), report.size()) < 0) {
    }
    std::string path;
    if (crash) {
        path = crash->path;
    } else {
        char name[64];
        strftime(name, sizeof(name), "/hang-%Y%m%d-%H%M%S.txt", &local);
        path = std::string(PortUserDirectory()) + name;
    }
    // a crash's replaces the handler's short report whole, or not at all
    std::string written = crash ? path + ".part" : path;
    FILE *file = fopen(written.c_str(), "w");
    if (file) {
        bool ok = fwrite(report.data(), 1, report.size(), file) == report.size();
        ok = fclose(file) == 0 && ok;
        if (crash && ok)
            ok = rename(written.c_str(), path.c_str()) == 0;
        if (!crash && ok)
            fprintf(stderr, "hang watchdog: the report is in %s\n", path.c_str());
    }
}

// exit()'s static destructors free what a report reads: the symbols above, the user folder's name (paths.cpp's
// PortUserDirectory) and win32.cpp's paths, which the report's fopen goes through. The detached watchdog ran on through
// them: a report asked for (SIGQUIT), a hang's or a crash's while the game exited read them freed, and could crash the
// quit. Reports are made under this lock, and none once exit has begun (StopReports)
pthread_mutex_t reportLock = PTHREAD_MUTEX_INITIALIZER;
volatile int exiting;

// a report, unless the game is exiting; false if none was made
bool ReportUnlessExiting(const char *why, const PortCrash *crash = NULL)
{
    pthread_mutex_lock(&reportLock);
    bool report = !__atomic_load_n(&exiting, __ATOMIC_ACQUIRE);
    if (report)
        Report(why, crash);
    pthread_mutex_unlock(&reportLock);
    return report;
}

// exit's first step (atexit, registered after every static is made, so before their destructors): a report under way
// is finished, and none starts after
void StopReports()
{
    pthread_mutex_lock(&reportLock);
    __atomic_store_n(&exiting, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&reportLock);
}

void *WatchdogMain(void *)
{
    PortCrashReportSetWatchdogThread(CurrentTid());
    const int MAX_AUTOMATIC = 3;  // reports a run makes on its own; SIGQUIT and SIGUSR1 always make one
    int automatic = 0;
    bool stalled = false;
    unsigned long long stallStart = 0;
    for (;;) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += 1;
        while (sem_timedwait(&wake, &until) != 0 && errno == EINTR) {
        }
        const PortCrash *crash = __atomic_load_n(&crashRequest, __ATOMIC_ACQUIRE);
        if (crash) {
            char why[256];
            snprintf(why, sizeof(why), "GTA: San Andreas (sa_modern) crashed: %s (signal %d%s%s)",
                     SignalName(crash->signal), crash->signal, crash->what[0] ? ", " : "", crash->what);
            if (crash->signal != SIGABRT)
                snprintf(why + strlen(why), sizeof(why) - strlen(why), " at address 0x%lx",
                         (unsigned long)crash->address);
            if (ReportUnlessExiting(why, crash))
                __atomic_store_n(&crashDone, 1, __ATOMIC_RELEASE);
            // the game ends: no more reports
            for (;;)
                pause();
        }
        // taken and cleared in one step: a SIGQUIT between a read and a clear would be lost
        if (__atomic_exchange_n(&demanded, 0, __ATOMIC_ACQ_REL)) {
            ReportUnlessExiting("asked for (SIGQUIT or SIGUSR1)");
        }
        if (!hangNs || !__atomic_load_n(&lastBeat, __ATOMIC_ACQUIRE) || __atomic_load_n(&userWaits, __ATOMIC_ACQUIRE))
            continue;
        // the beat first: one after the clock is read would be ahead of it
        unsigned long long beat = __atomic_load_n(&lastBeat, __ATOMIC_ACQUIRE);
        unsigned long long now = PortNanoseconds();
        if (!stalled && now - beat >= hangNs) {
            stalled = true;
            stallStart = beat;
            if (automatic < MAX_AUTOMATIC) {
                automatic++;
                char why[128];
                snprintf(why, sizeof(why), "the main thread has made no progress for %.1f s", (now - beat) / 1e9);
                ReportUnlessExiting(why);
            }
        } else if (stalled && beat != stallStart) {
            stalled = false;
            fprintf(stderr, "hang watchdog: the main thread went on after %.1f s (a long stall, not a hang)\n",
                    (beat - stallStart) / 1e9);
        }
    }
    return NULL;
}

}  // namespace

void PortHangWatchdogStart(void (*describe)(char *text, unsigned size))
{
    if (started)
        return;
    started = true;
    describeGame = describe;
    mainTid = CurrentTid();
    const char *setting = getenv("GTASA_PORT_HANG_SECONDS");
    double seconds = setting ? atof(setting) : 10.0;
    hangNs = seconds > 0.0 ? (unsigned long long)(seconds * 1e9) : 0;
    // backtrace() loads libgcc's unwinder on its first call: done here, not in a signal handler
    void *frame[2];
    backtrace(frame, 2);
    sem_init(&wake, 0, 0);
    captureSignal = SIGRTMIN + 4;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = CaptureHandler;
    action.sa_flags = SA_RESTART;
    sigaction(captureSignal, &action, NULL);
    action.sa_handler = DemandHandler;
    sigaction(SIGQUIT, &action, NULL);
    sigaction(SIGUSR1, &action, NULL);
    PortHangBeat();
    atexit(StopReports);
    // the watchdog's own thread takes neither signal: they're for the others, and wake it through the semaphore
    sigset_t blocked, previous;
    sigemptyset(&blocked);
    sigaddset(&blocked, captureSignal);
    sigaddset(&blocked, SIGQUIT);
    sigaddset(&blocked, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &blocked, &previous);
    pthread_t thread;
    if (pthread_create(&thread, NULL, WatchdogMain, NULL) == 0) {
        pthread_setname_np(thread, "HangWatchdog");
        pthread_detach(thread);
    }
    pthread_sigmask(SIG_SETMASK, &previous, NULL);
}

bool PortHangWatchdogCrashReport(const PortCrash *crash, unsigned timeoutMs)
{
    // in the crashing thread's signal handler: only atomics, sem_post and nanosleep
    int watchdogTid = __atomic_load_n(&crash->watchdogTid, __ATOMIC_ACQUIRE);
    if (!started || crash->tid == watchdogTid || watchdogTid <= 0 || __atomic_load_n(&exiting, __ATOMIC_ACQUIRE))
        return false;
    __atomic_store_n(&crashRequest, crash, __ATOMIC_RELEASE);
    sem_post(&wake);
    for (unsigned waited = 0; waited < timeoutMs; waited += 10) {
        if (__atomic_load_n(&crashDone, __ATOMIC_ACQUIRE))
            return true;
        struct timespec wait = {0, 10000000};
        nanosleep(&wait, NULL);
    }
    return false;
}

void PortDescribeAddress(const void *address, char *text, unsigned size)
{
    LoadSymbols();
    snprintf(text, size, "%s", Describe((void *)address).c_str());
}

void PortHangBeat()
{
    __atomic_store_n(&lastBeat, PortNanoseconds(), __ATOMIC_RELEASE);
}

void PortHangWaitForUser(bool waiting)
{
    if (waiting) {
        __atomic_add_fetch(&userWaits, 1, __ATOMIC_ACQ_REL);
        return;
    }
    // the beat before the count goes down: the watchdog that sees no wait sees a beat from after it
    PortHangBeat();
    __atomic_sub_fetch(&userWaits, 1, __ATOMIC_ACQ_REL);
}

void PortWaitNote(const char *what, const void *object)
{
    WaitRecord *record = ownRecord;
    if (!record) {
        if (!what)
            return;
        record = ownRecord = new WaitRecord();
        record->tid = CurrentTid();
        WaitRecord *head = __atomic_load_n(&records, __ATOMIC_ACQUIRE);
        do
            record->next = head;
        while (!__atomic_compare_exchange_n(&records, &head, record, true, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    }
    if (what) {
        __atomic_store_n(&record->object, object, __ATOMIC_RELAXED);
        __atomic_store_n(&record->since, PortNanoseconds(), __ATOMIC_RELAXED);
    }
    __atomic_store_n(&record->what, what, __ATOMIC_RELEASE);
}

#else  // macOS: no /proc to read the threads from; the watchdog isn't there yet

void PortHangWatchdogStart(void (*)(char *, unsigned)) {}
void PortHangBeat() {}
void PortHangWaitForUser(bool) {}
void PortDescribeAddress(const void *address, char *text, unsigned size) { snprintf(text, size, "%p", address); }
void PortWaitNote(const char *, const void *) {}
bool PortHangWatchdogCrashReport(const PortCrash *, unsigned) { return false; }

#endif
