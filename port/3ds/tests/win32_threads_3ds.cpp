#include <3ds.h>
#include <windows.h>

#include "platform/platform.h"
#include "memory_3ds.h"
#include "threads_3ds.h"
#include "win32_threads_3ds.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>

// Model Win32 thread emulation behavior on libctru thread primitives:
// - libctru's exit frees a detached thread's block, stack included
// - the thread runs on it until the kernel exit
// - the kernel handle signals only after that exit
// - threadGetHandle answers ~0 once finished is set
// - each block freed once, by another thread, after its end
// - the creator stores the handle after the svc returns
// - a higher-priority worker runs first, until it blocks

struct Thread_tag {
    pthread_t pthread;
    ThreadFunc entry;
    void *argument;
    int index;
    bool detached;
    volatile bool finished;
    volatile bool ended;
    volatile int freed;
    // 0 until threadCreate stores it
    volatile Handle handle;
    // Waited on something: the creator runs
    volatile bool blocked;
};

namespace {

int failures;
pthread_mutex_t registryLock = PTHREAD_MUTEX_INITIALIZER;
std::vector<Thread_tag *> threads;
// Frees by the ending thread, and before the end
volatile int selfFrees;
volatile int runningFrees;
__thread Thread_tag *current;
bool fakeNew3ds;
bool fakeCore0Only;
bool refuseCore2;
int lastCreateCore = -1;
int lastCreatePriority = -1;
size_t lastCreateStack;
int createCalls;
// Not negative: R_FAILED misses it
const Result WAIT_TIMED_OUT = 0x09401BFE;
const Result INVALID_HANDLE = (Result)0xD8E007F7;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

unsigned long long NowNs()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (unsigned long long)now.tv_sec * 1000000000ull + (unsigned long long)now.tv_nsec;
}

void *Begin(void *argument)
{
    Thread_tag *thread = static_cast<Thread_tag *>(argument);
    current = thread;
    thread->entry(thread->argument);
    threadExit(0);
    return NULL;
}

// A worker that waits lets its creator run
void Blocks()
{
    if (current)
        current->blocked = true;
}

Thread_tag *Lookup(Handle handle)
{
    pthread_mutex_lock(&registryLock);
    Thread_tag *thread = handle >= 1 && handle <= threads.size() ? threads[handle - 1] : NULL;
    pthread_mutex_unlock(&registryLock);
    return thread;
}

}  // namespace

extern "C" {

Thread threadCreate(ThreadFunc entry, void *argument, size_t stack, int prio, int core, bool detached)
{
    lastCreateCore = core;
    lastCreatePriority = prio;
    lastCreateStack = stack;
    createCalls++;
    if (refuseCore2 && core == 2)
        return NULL;
    Thread_tag *thread = new Thread_tag();
    thread->entry = entry;
    thread->argument = argument;
    thread->detached = detached;
    pthread_mutex_lock(&registryLock);
    threads.push_back(thread);
    thread->index = (int)threads.size();
    pthread_mutex_unlock(&registryLock);
    if (pthread_create(&thread->pthread, NULL, Begin, thread) != 0) {
        thread->ended = true;
        return NULL;
    }
    pthread_detach(thread->pthread);
    // svcCreateThread's wrapper stores the handle last
    unsigned long long start = NowNs();
    while (!thread->finished && !thread->blocked && NowNs() - start < 1000000000ull)
        usleep(50);
    __sync_synchronize();
    thread->handle = (Handle)thread->index;
    return thread;
}

Thread threadGetCurrent()
{
    return current;
}

// libctru: the flag, a detached free, the kernel exit
void threadExit(int)
{
    Thread_tag *thread = current;
    thread->finished = true;
    if (thread->detached) {
        __sync_fetch_and_add(&selfFrees, 1);
        threadFree(thread);
    }
    // Still running: the window a free must miss
    usleep(200);
    __sync_synchronize();
    thread->ended = true;
    pthread_exit(NULL);
}

void threadFree(Thread thread)
{
    if (!thread || !thread->finished)
        return;
    if (!thread->ended)
        __sync_fetch_and_add(&runningFrees, 1);
    __sync_fetch_and_add(&thread->freed, 1);
}

// libctru: ~0 once finished is set
Handle threadGetHandle(Thread thread)
{
    return thread->finished ? ~(Handle)0 : thread->handle;
}

Result svcWaitSynchronization(Handle handle, s64 nanoseconds)
{
    Thread_tag *thread = Lookup(handle);
    CHECK(thread != NULL);
    if (!thread)
        return INVALID_HANDLE;
    unsigned long long start = NowNs();
    while (!thread->ended) {
        if (nanoseconds >= 0 && NowNs() - start >= (unsigned long long)nanoseconds)
            return WAIT_TIMED_OUT;
        usleep(50);
    }
    return 0;
}

Result svcSetThreadPriority(Handle, s32)
{
    return 0;
}

void svcSleepThread(int64_t nanoseconds)
{
    Blocks();
    usleep((useconds_t)(nanoseconds / 1000));
}

u64 svcGetSystemTick()
{
    return NowNs() / 1000 * (SYSCLOCK_ARM11 / 1000000);
}

u64 osGetTime()
{
    return NowNs() / 1000000;
}

osTimeRef_s osGetTimeRef()
{
    osTimeRef_s reference = {0, 0, SYSCLOCK_ARM11, 0};
    return reference;
}

// Spin lock: 0 free, 1 held
void LightLock_Init(LightLock *lock)
{
    __sync_lock_release(lock);
}

void LightLock_Lock(LightLock *lock)
{
    while (__sync_lock_test_and_set(lock, 1)) {
        Blocks();
        sched_yield();
    }
}

void LightLock_Unlock(LightLock *lock)
{
    __sync_lock_release(lock);
}

// Condition: a counter bumped by each wake
void CondVar_Init(CondVar *cv)
{
    *cv = 0;
}

int CondVar_WaitTimeout(CondVar *cv, LightLock *lock, s64 timeout_ns)
{
    int seen = __sync_fetch_and_add(cv, 0);
    Blocks();
    LightLock_Unlock(lock);
    unsigned long long start = NowNs();
    int timedOut = 0;
    while (__sync_fetch_and_add(cv, 0) == seen) {
        if (timeout_ns >= 0 && NowNs() - start >= (unsigned long long)timeout_ns) {
            timedOut = 1;
            break;
        }
        usleep(50);
    }
    LightLock_Lock(lock);
    return timedOut;
}

void CondVar_Wait(CondVar *cv, LightLock *lock)
{
    CondVar_WaitTimeout(cv, lock, -1);
}

void CondVar_WakeUp(CondVar *cv, s32)
{
    __sync_fetch_and_add(cv, 1);
}

void CondVar_Broadcast(CondVar *cv)
{
    __sync_fetch_and_add(cv, 1);
}

void RecursiveLock_Init(RecursiveLock *lock)
{
    lock->lock = 0;
    lock->thread_tag = 0;
    lock->counter = 0;
}

void RecursiveLock_Lock(RecursiveLock *lock)
{
    u32 tag = (u32)(uintptr_t)current + 1;
    if (lock->thread_tag != tag) {
        LightLock_Lock(&lock->lock);
        lock->thread_tag = tag;
    }
    lock->counter++;
}

void RecursiveLock_Unlock(RecursiveLock *lock)
{
    if (--lock->counter == 0) {
        lock->thread_tag = 0;
        LightLock_Unlock(&lock->lock);
    }
}

Result APT_CheckNew3DS(bool *out)
{
    *out = fakeNew3ds;
    return 0;
}

int PortMemoryWorkerStackAlloc(size_t)
{
    return 1;
}

void PortMemoryWorkerStackFree(size_t) {}
void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *, size_t) {}
void PortMemoryWorkerStackCancel(PortWorkerStackWatermark *) {}

size_t PortMemoryWorkerStackLeave(PortWorkerStackWatermark *)
{
    return 0;
}

}  // extern "C"

bool PortTestCore0Requested()
{
    return fakeCore0Only;
}

void PortDiagEvent(const char *, const char *) {}
void PortDiagFailure(const char *, const char *, int) {}

bool PortPersistReplace(const char *, const char *, bool)
{
    return false;
}

std::string ResolvePath(const char *path)
{
    return path;
}

// Provide host fopen wrapper matching port path resolution interface
FILE *PortOpenPath(const char *path, const char *mode)
{
    return fopen(path, mode);
}

namespace {

volatile int quickRuns;
volatile bool released;

DWORD WINAPI Quick(LPVOID)
{
    __sync_fetch_and_add(&quickRuns, 1);
    return 3;
}

DWORD WINAPI Waits(LPVOID)
{
    while (!released)
        Sleep(1);
    return 4;
}

DWORD WINAPI Loops(LPVOID)
{
    for (;;)
        Sleep(1);
    return 0;
}

// Until the kernel ended every thread
void AwaitEnded()
{
    for (;;) {
        bool all = true;
        pthread_mutex_lock(&registryLock);
        for (size_t i = 0; i < threads.size(); i++)
            all = all && threads[i]->ended;
        pthread_mutex_unlock(&registryLock);
        if (all)
            return;
        usleep(100);
    }
}

int FreedThreads()
{
    int freed = 0;
    pthread_mutex_lock(&registryLock);
    for (size_t i = 0; i < threads.size(); i++)
        freed += threads[i]->freed;
    pthread_mutex_unlock(&registryLock);
    return freed;
}

// Each block once, never by itself or early
void CheckAllFreed()
{
    AwaitEnded();
    PortThreadReap(NULL);
    pthread_mutex_lock(&registryLock);
    for (size_t i = 0; i < threads.size(); i++)
        CHECK(threads[i]->freed == 1);
    pthread_mutex_unlock(&registryLock);
    CHECK(selfFrees == 0);
    CHECK(runningFrees == 0);
}

void RunToEnd()
{
    for (int i = 0; i < 40; i++) {
        HANDLE thread = CreateThread(NULL, 0, Quick, NULL, 0, NULL);
        CHECK(thread != NULL);
        CHECK(WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
        CHECK(CloseHandle(thread));
    }
    CHECK(quickRuns == 40);
    AwaitEnded();
    // The next create frees every ended worker
    HANDLE last = CreateThread(NULL, 0, Quick, NULL, 0, NULL);
    CHECK(FreedThreads() == (int)threads.size() - 1);
    CHECK(WaitForSingleObject(last, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(last));
    CheckAllFreed();
}

void ClosedFirst()
{
    released = false;
    HANDLE thread = CreateThread(NULL, 0, Waits, NULL, 0, NULL);
    CHECK(thread != NULL);
    CHECK(CloseHandle(thread));
    released = true;
    CheckAllFreed();
}

void Terminated()
{
    HANDLE thread = CreateThread(NULL, 0, Loops, NULL, 0, NULL);
    CHECK(thread != NULL);
    usleep(2000);
    CHECK(TerminateThread(thread, 7));
    CHECK(WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(thread));
    CheckAllFreed();
}

void Suspended()
{
    int runs = quickRuns;
    HANDLE thread = CreateThread(NULL, 0, Quick, NULL, CREATE_SUSPENDED, NULL);
    CHECK(thread != NULL);
    usleep(2000);
    CHECK(quickRuns == runs);
    CHECK(ResumeThread(thread) == 1);
    CHECK(WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
    CHECK(quickRuns == runs + 1);
    CHECK(CloseHandle(thread));
    CheckAllFreed();
}

// The placed path: core 2, else core 0
void Placed()
{
    HANDLE thread = PortCreateThreadCore2(0, Quick, NULL, CREATE_SUSPENDED, NULL, 0x2e, PORT_THREAD_STREAM);
    CHECK(thread != NULL);
    CHECK(ResumeThread(thread) == 1);
    CHECK(WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(thread));
    CheckAllFreed();
}

// Verify Core 2 placement on New 3DS and Core 0 fallback behavior.
void PlacedFallback()
{
    int runs = quickRuns;

    fakeNew3ds = true;
    fakeCore0Only = false;
    refuseCore2 = false;
    createCalls = 0;
    HANDLE core2Thread = PortCreateThreadCore2Fallback(16 * 1024, Quick, NULL, CREATE_SUSPENDED, NULL, 0x30, 0x31);
    CHECK(core2Thread != NULL);
    CHECK(createCalls == 1);
    CHECK(lastCreateCore == 2);
    CHECK(lastCreatePriority == 0x30);
    CHECK(lastCreateStack == 16 * 1024);
    CHECK(ResumeThread(core2Thread) == 1);
    CHECK(WaitForSingleObject(core2Thread, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(core2Thread));
    CHECK(quickRuns == runs + 1);

    // Force Core 0 fallback via core0-only switch.
    fakeCore0Only = true;
    createCalls = 0;
    HANDLE core0Thread = PortCreateThreadCore2Fallback(16 * 1024, Quick, NULL, 0, NULL, 0x30, 0x31);
    CHECK(core0Thread != NULL);
    CHECK(createCalls == 1);
    CHECK(lastCreateCore == 0);
    CHECK(lastCreatePriority == 0x31);
    CHECK(lastCreateStack == 16 * 1024);
    CHECK(WaitForSingleObject(core0Thread, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(core0Thread));
    CHECK(quickRuns == runs + 2);

    // Fall back to Core 0 when Core 2 thread creation refuses.
    fakeCore0Only = false;
    refuseCore2 = true;
    createCalls = 0;
    HANDLE retryThread = PortCreateThreadCore2Fallback(16 * 1024, Quick, NULL, 0, NULL, 0x30, 0x31);
    CHECK(retryThread != NULL);
    CHECK(createCalls == 2);
    CHECK(lastCreateCore == 0);
    CHECK(lastCreatePriority == 0x31);
    CHECK(WaitForSingleObject(retryThread, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(retryThread));
    CHECK(quickRuns == runs + 3);

    // Fall back to Core 0 on non-New 3DS hardware.
    fakeNew3ds = false;
    refuseCore2 = false;
    createCalls = 0;
    HANDLE oldThread = PortCreateThreadCore2Fallback(16 * 1024, Quick, NULL, 0, NULL, 0x30, 0x31);
    CHECK(oldThread != NULL);
    CHECK(createCalls == 1);
    CHECK(lastCreateCore == 0);
    CHECK(lastCreatePriority == 0x31);
    CHECK(WaitForSingleObject(oldThread, INFINITE) == WAIT_OBJECT_0);
    CHECK(CloseHandle(oldThread));
    CHECK(quickRuns == runs + 4);

    CheckAllFreed();
}

// Verify buffered read-only Win32 file handles and SetFilePointer seeking
void BufferedFileSeekAndTell()
{
    char path[] = "/tmp/gtasa_win32_file_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    if (fd < 0)
        return;

    const size_t total = 80 * 1024;
    std::vector<unsigned char> expected(total);
    for (size_t i = 0; i < total; i++)
        expected[i] = (unsigned char)((i * 37 + 11) & 0xff);
    CHECK(write(fd, &expected[0], total) == (ssize_t)total);
    close(fd);

    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(file != INVALID_HANDLE_VALUE);
    if (file != INVALID_HANDLE_VALUE) {
        CHECK(GetFileSize(file, NULL) == total);
        CHECK(SetFilePointer(file, 0, NULL, FILE_CURRENT) == 0);

        unsigned char chunk[2048];
        DWORD got = 0;
        CHECK(ReadFile(file, chunk, sizeof(chunk), &got, NULL) && got == sizeof(chunk));
        CHECK(memcmp(chunk, &expected[0], sizeof(chunk)) == 0);
        CHECK(SetFilePointer(file, 0, NULL, FILE_CURRENT) == sizeof(chunk));

        // Same-position seek and in-buffer backward/forward seeks
        CHECK(SetFilePointer(file, sizeof(chunk), NULL, FILE_BEGIN) == sizeof(chunk));
        CHECK(SetFilePointer(file, 1024, NULL, FILE_BEGIN) == 1024);
        CHECK(ReadFile(file, chunk, 512, &got, NULL) && got == 512);
        CHECK(memcmp(chunk, &expected[1024], 512) == 0);
        CHECK(SetFilePointer(file, 0, NULL, FILE_CURRENT) == 1536);

        // Seek past 32 KiB buffer window and via FILE_END
        CHECK(SetFilePointer(file, 60000, NULL, FILE_BEGIN) == 60000);
        CHECK(ReadFile(file, chunk, 1024, &got, NULL) && got == 1024);
        CHECK(memcmp(chunk, &expected[60000], 1024) == 0);

        CHECK(SetFilePointer(file, -256, NULL, FILE_END) == total - 256);
        CHECK(ReadFile(file, chunk, 256, &got, NULL) && got == 256);
        CHECK(memcmp(chunk, &expected[total - 256], 256) == 0);
        CHECK(SetFilePointer(file, 0, NULL, FILE_CURRENT) == total);
        CHECK(CloseHandle(file));
    }

    // Open more concurrent read-only handles than static pool slots to exercise fallback and reuse.
    const int openCount = 10;
    HANDLE handles[openCount];
    for (int i = 0; i < openCount; i++) {
        handles[i] = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(handles[i] != INVALID_HANDLE_VALUE);
    }
    for (int i = 0; i < openCount; i++) {
        if (handles[i] == INVALID_HANDLE_VALUE)
            continue;
        DWORD offset = (DWORD)(i * 4096);
        CHECK(SetFilePointer(handles[i], (LONG)offset, NULL, FILE_BEGIN) == offset);
        unsigned char sample[512];
        DWORD got = 0;
        CHECK(ReadFile(handles[i], sample, sizeof(sample), &got, NULL) && got == sizeof(sample));
        CHECK(memcmp(sample, &expected[offset], sizeof(sample)) == 0);
    }
    for (int i = 0; i < openCount; i++) {
        if (handles[i] != INVALID_HANDLE_VALUE)
            CHECK(CloseHandle(handles[i]));
    }
    HANDLE reused = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(reused != INVALID_HANDLE_VALUE);
    if (reused != INVALID_HANDLE_VALUE) {
        unsigned char sample[256];
        DWORD got = 0;
        CHECK(ReadFile(reused, sample, sizeof(sample), &got, NULL) && got == sizeof(sample));
        CHECK(memcmp(sample, &expected[0], sizeof(sample)) == 0);
        CHECK(CloseHandle(reused));
    }
    unlink(path);
}

void FindFilesAndAttributes()
{
    char dirPath[128];
    snprintf(dirPath, sizeof(dirPath), "/tmp/gtasa-3ds-find-%ld", (long)getpid());
    CHECK(mkdir(dirPath, 0755) == 0);
    std::string subDir = std::string(dirPath) + "/SubAlbum";
    CHECK(mkdir(subDir.c_str(), 0755) == 0);

    const char *files[] = {"zeta.OGG", "Alpha.mp3", "beta.wav", "ignore.txt"};
    for (int i = 0; i < 4; i++) {
        std::string p = std::string(dirPath) + "/" + files[i];
        FILE *f = fopen(p.c_str(), "wb");
        CHECK(f != NULL);
        if (f) {
            fwrite("abc", 1, 3, f);
            fclose(f);
        }
    }

    CHECK(GetFileAttributesA(dirPath) == FILE_ATTRIBUTE_DIRECTORY);
    CHECK(GetFileAttributesA(subDir.c_str()) == FILE_ATTRIBUTE_DIRECTORY);
    CHECK(GetFileAttributesA((std::string(dirPath) + "/Alpha.mp3").c_str()) == FILE_ATTRIBUTE_NORMAL);
    CHECK(GetFileAttributesA((std::string(dirPath) + "/missing.mp3").c_str()) == INVALID_FILE_ATTRIBUTES);

    // Match the double-backslash pattern produced by AEUserRadioTrackManager::writeSaUtraxDat.
    std::string allPattern = std::string(dirPath) + "\\\\*.*";
    WIN32_FIND_DATAA data;
    HANDLE h = FindFirstFileA(allPattern.c_str(), &data);
    CHECK(h != INVALID_HANDLE_VALUE);
    std::vector<std::string> found;
    bool sawSubDir = false;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (data.cFileName[0] == '.')
                continue;
            found.push_back(data.cFileName);
            if (strcmp(data.cFileName, "SubAlbum") == 0)
                sawSubDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        } while (FindNextFileA(h, &data));
        CHECK(FindClose(h));
        CHECK(!FindClose(h));
    }
    CHECK(sawSubDir);
    CHECK(found.size() == 5);
    if (found.size() == 5) {
        CHECK(found[0] == "Alpha.mp3");
        CHECK(found[1] == "beta.wav");
        CHECK(found[2] == "ignore.txt");
        CHECK(found[3] == "SubAlbum");
        CHECK(found[4] == "zeta.OGG");
    }

    // Wildcard matching is case-insensitive and handles non-matching masks cleanly.
    std::string mp3Pattern = std::string(dirPath) + "\\*.MP3";
    h = FindFirstFileA(mp3Pattern.c_str(), &data);
    CHECK(h != INVALID_HANDLE_VALUE);
    if (h != INVALID_HANDLE_VALUE) {
        CHECK(strcmp(data.cFileName, "Alpha.mp3") == 0);
        CHECK((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0);
        CHECK(data.nFileSizeLow == 3);
        CHECK(!FindNextFileA(h, &data));
        CHECK(FindClose(h));
    }
    CHECK(FindFirstFileA((std::string(dirPath) + "\\*.flac").c_str(), &data) == INVALID_HANDLE_VALUE);
    CHECK(FindFirstFileA((std::string(dirPath) + "/missing/*.*").c_str(), &data) == INVALID_HANDLE_VALUE);

    for (int i = 0; i < 4; i++)
        unlink((std::string(dirPath) + "/" + files[i]).c_str());
    rmdir(subDir.c_str());
    rmdir(dirPath);
}

}  // namespace

int main()
{
    RunToEnd();
    ClosedFirst();
    Terminated();
    Suspended();
    Placed();
    PlacedFallback();
    BufferedFileSeekAndTell();
    FindFilesAndAttributes();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("win32_threads_3ds: all checks passed\n");
    return 0;
}
