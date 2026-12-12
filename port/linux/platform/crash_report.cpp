// The crash report (#5619): SIGSEGV, SIGBUS, SIGILL, SIGFPE and SIGABRT, on a stack of their own, write
// crash-<date>-<time>.txt in the user's folder for the player to send us, and the same to stderr.
//
// Two steps, so that the report is there even when the second can't be made:
// 1. The crashing thread's handler writes a short report itself, with only what's safe in a signal's handler (no
//    malloc, no stdio, no locks: preformatted text, open() and write()): the build, the signal and its address, the
//    crashing thread's backtrace (raw addresses, the exe's as gta_sa+<offset>, which gta_sa.symbols.txt names) and the
//    game's state.
// 2. It then asks the hang watchdog's thread (hang_watchdog.cpp, #4843) for its report of the crash, which replaces
//    the short one when it's done: the same report as a hang's, with every function named from gta_sa.symbols.txt and
//    the other threads' backtraces. That thread didn't crash, so it may use malloc and stdio, unless the crash broke
//    the heap; a crash in it leaves the short report as it is. The crashing thread waits for it up to 20 s.
// The game then ends as before, with 128 + the signal's number. macOS has no watchdog yet: there it's the short
// report, with backtrace_symbols_fd's names (the image and its exported symbol).
#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <execinfo.h>

#if defined(__linux__)
#include <link.h>
#include <sys/syscall.h>
#include <ucontext.h>
#endif

#if !defined(GTASA_PORT_BUILD_ID)
#define GTASA_PORT_BUILD_ID "unknown"
#endif

namespace {

void (*describeGame)(char *text, unsigned size);
char userFolder[1024];  // PortUserDirectory's, copied at the start
long utcOffset;          // the local time's, at the start (a crash in the hours after a DST change is an hour off)
unsigned long exeStart, exeEnd, exeBias;  // the exe's mapping, for its frames' offsets
int mainTid;

const int MAX_FRAMES = 64;
PortCrash crash;
volatile int crashingTid;  // the thread whose crash is being reported, 0 before

// ---- text, without stdio: appended to a fixed buffer ----

struct Text
{
    char data[16384];
    unsigned length;
};
Text text;

void Append(Text &out, const char *s)
{
    while (*s && out.length < sizeof(out.data) - 1)
        out.data[out.length++] = *s++;
    out.data[out.length] = '\0';
}

void AppendUnsigned(Text &out, unsigned long value, unsigned base, int width = 0)
{
    char digits[32];
    int count = 0;
    do {
        digits[count++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value && count < (int)sizeof(digits));
    while (count < width && count < (int)sizeof(digits))
        digits[count++] = '0';
    char reversed[34];
    for (int i = 0; i < count; i++)
        reversed[i] = digits[count - 1 - i];
    reversed[count] = '\0';
    Append(out, reversed);
}

void AppendHex(Text &out, unsigned long value)
{
    Append(out, "0x");
    AppendUnsigned(out, value, 16);
}

void WriteAll(int fd, const char *data, size_t length)
{
    while (length) {
        ssize_t written = write(fd, data, length);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return;
        data += written;
        length -= written;
    }
}

const char *SignalName(int signal)
{
    switch (signal) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    default: return "a signal";
    }
}

// what si_code says, for the signals that have an address
const char *CodeName(int signal, int code)
{
    if (code <= 0)
#if defined(SI_TKILL)
        return code == SI_USER || code == SI_TKILL ? "sent by kill or abort" : "";
#else
        return code == SI_USER ? "sent by kill or abort" : "";
#endif
    switch (signal) {
    case SIGSEGV:
        return code == SEGV_MAPERR   ? "no memory at the address"
               : code == SEGV_ACCERR ? "the address's memory may not be used so"
                                     : "";
    case SIGBUS:
        return code == BUS_ADRALN ? "a misaligned address" : code == BUS_ADRERR ? "no such physical address" : "";
    case SIGFPE:
        return code == FPE_INTDIV ? "an integer divided by zero" : code == FPE_INTOVF ? "an integer overflow" : "";
    case SIGILL:
        return code == ILL_ILLOPC ? "an illegal opcode" : code == ILL_PRVOPC ? "a privileged opcode" : "";
    default: return "";
    }
}

int CurrentTid()
{
#if defined(__linux__)
    return (int)syscall(SYS_gettid);
#else
    return (int)getpid();
#endif
}

// the local date and time, as the file's name wants it: days from the civil calendar's (H. Hinnant's algorithm)
void LocalTime(int *year, int *month, int *day, int *hour, int *minute, int *second)
{
    long long t = (long long)time(NULL) + utcOffset;
    long long days = t / 86400, rest = t % 86400;
    if (rest < 0) {
        rest += 86400;
        days--;
    }
    *hour = (int)(rest / 3600);
    *minute = (int)(rest / 60 % 60);
    *second = (int)(rest % 60);
    days += 719468;
    long long era = (days >= 0 ? days : days - 146096) / 146097;
    long long doe = days - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    *day = (int)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year = (int)(yoe + era * 400 + (*month <= 2));
}

#if defined(__linux__)
int FindExe(struct dl_phdr_info *info, size_t, void *)
{
    // the main program comes first
    exeBias = info->dlpi_addr;
    unsigned long low = ~0ul, high = 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (info->dlpi_phdr[i].p_type != PT_LOAD)
            continue;
        unsigned long start = info->dlpi_phdr[i].p_vaddr, end = start + info->dlpi_phdr[i].p_memsz;
        low = start < low ? start : low;
        high = end > high ? end : high;
    }
    if (high > low) {
        exeStart = exeBias + low;
        exeEnd = exeBias + high;
    }
    return 1;
}

void AppendThreadName(Text &out, int tid)
{
    Text path;
    path.length = 0;
    Append(path, "/proc/self/task/");
    AppendUnsigned(path, tid, 10);
    Append(path, "/comm");
    char name[32];
    int file = open(path.data, O_RDONLY);
    if (file < 0)
        return;
    ssize_t length = read(file, name, sizeof(name) - 1);
    close(file);
    if (length <= 0)
        return;
    while (length > 0 && name[length - 1] == '\n')
        length--;
    name[length] = '\0';
    Append(out, " \"");
    Append(out, name);
    Append(out, "\"");
}
#endif

// the crash's program counter and stack pointer, from its context (Linux's; NULL where unknown)
void ContextRegisters(void *context, void **pc, void **sp)
{
    *pc = *sp = NULL;
#if defined(__linux__)
    ucontext_t *uc = (ucontext_t *)context;
    if (!uc)
        return;
#if defined(__i386__)
    *pc = (void *)uc->uc_mcontext.gregs[REG_EIP];
    *sp = (void *)uc->uc_mcontext.gregs[REG_ESP];
#elif defined(__x86_64__)
    *pc = (void *)uc->uc_mcontext.gregs[REG_RIP];
    *sp = (void *)uc->uc_mcontext.gregs[REG_RSP];
#elif defined(__aarch64__)
    *pc = (void *)uc->uc_mcontext.pc;
    *sp = (void *)uc->uc_mcontext.sp;
#endif
#else
    (void)context;
#endif
}

#if !defined(__APPLE__)
void AppendFrame(Text &out, int number, void *frame)
{
    Append(out, "  #");
    AppendUnsigned(out, number, 10);
    Append(out, number < 10 ? "  " : " ");
    unsigned long address = (unsigned long)frame;
    AppendHex(out, address);
    if (exeEnd && address >= exeStart && address < exeEnd) {
        Append(out, " gta_sa+");
        AppendHex(out, address - exeBias);
    }
    Append(out, "\n");
}
#endif

// step 1: the short report, in the crashing thread
void WriteShortReport(int fd, bool withGame)
{
    text.length = 0;
    Append(text, "crash: GTA: San Andreas (sa_modern) crashed: ");
    Append(text, SignalName(crash.signal));
    Append(text, " (signal ");
    AppendUnsigned(text, crash.signal, 10);
    const char *code = CodeName(crash.signal, crash.code);
    if (*code) {
        Append(text, ", ");
        Append(text, code);
    }
    Append(text, ")");
    if (crash.signal != SIGABRT) {
        Append(text, " at address ");
        AppendHex(text, (unsigned long)crash.address);
    }
    Append(text, "\ncrash: build ");
    Append(text, PortBuildId());
    Append(text, ", ");
    Append(text, crash.diagnostics[0] ? crash.diagnostics : "no diagnostics line yet (the renderer hadn't started)");
    Append(text, "\ncrash: the crashing thread ");
    AppendUnsigned(text, crash.tid, 10);
#if defined(__linux__)
    AppendThreadName(text, crash.tid);
#endif
    if (crash.tid == mainTid)
        Append(text, " (main)");
    if (crash.pc) {
        Append(text, ", at ");
        AppendHex(text, (unsigned long)crash.pc);
        if (exeEnd && (unsigned long)crash.pc >= exeStart && (unsigned long)crash.pc < exeEnd) {
            Append(text, " gta_sa+");
            AppendHex(text, (unsigned long)crash.pc - exeBias);
        }
    }
    Append(text, "; its backtrace (gta_sa+<offset>: the offset's function in gta_sa.symbols.txt):\n");
#if defined(__APPLE__)
    WriteAll(fd, text.data, text.length);
    text.length = 0;
    backtrace_symbols_fd(crash.frames + crash.first, crash.count - crash.first, fd);
#else
    for (int f = crash.first; f < crash.count; f++)
        AppendFrame(text, f - crash.first, crash.frames[f]);
    if (crash.callerHint) {
        Append(text, "  (the stack's top word, the call's return address if the crash was a call to ");
        AppendHex(text, (unsigned long)crash.pc);
        Append(text, "):\n");
        AppendFrame(text, 1, crash.callerHint);
    }
#endif
    if (withGame) {
        Append(text, "crash: ");
        Append(text, crash.game[0] ? crash.game : "no game state");
        Append(text, "\n");
    }
    WriteAll(fd, text.data, text.length);
}

void CrashHandler(int signal, siginfo_t *info, void *context)
{
    int saved = errno;
    int self = CurrentTid();
    int expected = 0;
    if (!__atomic_compare_exchange_n(&crashingTid, &expected, self, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        // a crash while one is being reported
        int watchdogTid = __atomic_load_n(&crash.watchdogTid, __ATOMIC_ACQUIRE);
        if (expected == self || expected == watchdogTid || self == watchdogTid) {
            // in the report itself (the game's state, or the watchdog's report): the short one stands
            static const char note[] = "crash: the crash report crashed; the short report stands\n";
            WriteAll(2, note, sizeof(note) - 1);
            _exit(128 + crash.signal);
        }
        // another thread's: it waits for the first report, then the game ends
        for (int i = 0; i < 300; i++) {
            struct timespec wait = {0, 100000000};
            nanosleep(&wait, NULL);
        }
        _exit(128 + crash.signal);
    }

    crash.signal = signal;
    crash.code = info ? info->si_code : 0;
    crash.what = CodeName(signal, crash.code);
    crash.address = info ? info->si_addr : NULL;
    crash.tid = self;
    void *sp;
    ContextRegisters(context, &crash.pc, &sp);
    crash.count = backtrace(crash.frames, MAX_FRAMES);
    // the handler's own frames and the signal's trampoline first: the crash's starts at its program counter
    crash.first = 0;
    if (crash.pc) {
        for (int f = 0; f < crash.count; f++)
            if (crash.frames[f] == crash.pc) {
                crash.first = f;
                break;
            }
        // the unwinder can't go on from an address in no code (a call through a null pointer): the call's return
        // address is the stack's top word, on x86
#if defined(__i386__) || defined(__x86_64__)
        if (crash.first == 0 && (unsigned long)crash.pc < 65536 && sp)
            crash.callerHint = *(void **)sp;
#endif
    }
    if (crash.first == 0 && crash.count > 2) {
        // no program counter (macOS): after this handler's frame and the trampoline
        crash.first = 2;
    }
    const char *diagnostics = PortDiagnosticsLine();
    strncpy(crash.diagnostics, diagnostics ? diagnostics : "", sizeof(crash.diagnostics) - 1);

    // the file's name
    int year, month, day, hour, minute, second;
    LocalTime(&year, &month, &day, &hour, &minute, &second);
    Text name;
    name.length = 0;
    Append(name, userFolder);
    Append(name, "/crash-");
    AppendUnsigned(name, year, 10, 4);
    AppendUnsigned(name, month, 10, 2);
    AppendUnsigned(name, day, 10, 2);
    Append(name, "-");
    AppendUnsigned(name, hour, 10, 2);
    AppendUnsigned(name, minute, 10, 2);
    AppendUnsigned(name, second, 10, 2);
    Append(name, ".txt");
    strncpy(crash.path, name.data, sizeof(crash.path) - 1);

    int fd = userFolder[0] ? open(crash.path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644) : -1;
    // the short report without the game's state first: reading the game's globals may fault in a broken game
    if (fd >= 0)
        WriteShortReport(fd, false);
    if (describeGame)
        describeGame(crash.game, sizeof(crash.game));
    if (fd >= 0) {
        text.length = 0;
        Append(text, "crash: ");
        Append(text, crash.game[0] ? crash.game : "no game state");
        Append(text, "\ncrash: the short report (the watchdog's, with every function named and the other threads, "
                     "didn't come)\n");
        WriteAll(fd, text.data, text.length);
        close(fd);
    }

    // step 2: the watchdog's report, which replaces the short one and goes to stderr; the short one there if it fails
    bool full = fd >= 0 && PortHangWatchdogCrashReport(&crash, 20000);
    if (!full)
        WriteShortReport(2, true);
    text.length = 0;
    if (fd >= 0) {
        Append(text, "crash: the report is in ");
        Append(text, crash.path);
        Append(text, "\ncrash: please attach it to a \"Crash report\" issue: "
                     "https://github.com/Almamu/sa_modern/issues/new?template=crash_report.md\n");
    } else {
        Append(text, "crash: no report file (the user folder can't be written)\n");
    }
    WriteAll(2, text.data, text.length);
    errno = saved;
    _exit(128 + signal);
}

}  // namespace

const char *PortBuildId() { return GTASA_PORT_BUILD_ID; }

void PortCrashReportInstall(void (*describe)(char *text, unsigned size))
{
    describeGame = describe;
    mainTid = CurrentTid();
    crash.watchdogTid = -1;
    const char *folder = PortUserDirectory();
    strncpy(userFolder, folder ? folder : "", sizeof(userFolder) - 1);
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    utcOffset = local.tm_gmtoff;
#if defined(__linux__)
    dl_iterate_phdr(FindExe, NULL);
#endif
    // backtrace() loads libgcc's unwinder on its first call: done here, not in the handler
    void *frame[2];
    backtrace(frame, 2);

    // on a stack of its own, as a crash may be the stack's (a stack overflow)
    static char crashStack[65536];
    stack_t alternate;
    alternate.ss_sp = crashStack;
    alternate.ss_size = sizeof(crashStack);
    alternate.ss_flags = 0;
    sigaltstack(&alternate, NULL);
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = CrashHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    // the other crash signals wait while one is reported
    sigemptyset(&action.sa_mask);
    const int signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (unsigned i = 0; i < sizeof(signals) / sizeof(signals[0]); i++)
        sigaction(signals[i], &action, NULL);
}

// on the watchdog's thread as it starts, read by a crashing thread's handler: an atomic word
void PortCrashReportSetWatchdogThread(int tid) { __atomic_store_n(&crash.watchdogTid, tid, __ATOMIC_RELEASE); }
