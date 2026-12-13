#include <3ds.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "threads_3ds.h"
#include "IOP/cdstream/CdStream.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>
#include <unistd.h>
#include <vector>

// Model SD reader thread shutdown under libctru exit semantics:
// - threadExit sets finished, then stores the exit code
// - the kernel handle signals only after svcExitThread
// - threadJoin returns at once when finished is set
// - worst case: the reader runs on core 2 and ends
//   just as the owner looks, the store still to come

struct Thread_tag {
    pthread_t pthread;
    ThreadFunc entry;
    void *argument;
    int index;
    bool detached;
    volatile bool finished;
    volatile bool ended;
    volatile int freed;
    volatile int rc;
    volatile Handle handle;
};

namespace {

int failures;
pthread_mutex_t registryLock = PTHREAD_MUTEX_INITIALIZER;
std::vector<Thread_tag *> threads;
__thread Thread_tag *current;
// Frees before the end; stores into a freed block
volatile int runningFrees;
volatile int lateStores;
// The owner's libctru calls, which end the window
volatile int ownerCalls;
// The owner signalled: the reader runs to its end
volatile bool ownerSignalled;
const Result WAIT_TIMED_OUT = 0x09401BFE;
const Result INVALID_HANDLE = (Result)0xD8E007F7;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

unsigned long long NowNs()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (unsigned long long)now.tv_sec * 1000000000ull + (unsigned long long)now.tv_nsec;
}

void OwnerCall()
{
    if (!current)
        __sync_fetch_and_add(&ownerCalls, 1);
}

void *Begin(void *argument)
{
    Thread_tag *thread = static_cast<Thread_tag *>(argument);
    current = thread;
    thread->entry(thread->argument);
    threadExit(0);
    return NULL;
}

Thread_tag *Lookup(Handle handle)
{
    pthread_mutex_lock(&registryLock);
    Thread_tag *thread = handle >= 1 && handle <= threads.size() ? threads[handle - 1] : NULL;
    pthread_mutex_unlock(&registryLock);
    return thread;
}

bool AllFinished()
{
    bool all = true;
    pthread_mutex_lock(&registryLock);
    for (size_t i = 0; i < threads.size(); i++)
        all = all && (threads[i]->finished || threads[i]->freed);
    pthread_mutex_unlock(&registryLock);
    return all;
}

}  // namespace

extern "C" {

Thread threadCreate(ThreadFunc entry, void *argument, size_t, int, int, bool detached)
{
    Thread_tag *thread = new Thread_tag();
    thread->entry = entry;
    thread->argument = argument;
    thread->detached = detached;
    pthread_mutex_lock(&registryLock);
    threads.push_back(thread);
    thread->index = (int)threads.size();
    pthread_mutex_unlock(&registryLock);
    if (pthread_create(&thread->pthread, NULL, Begin, thread) != 0)
        return NULL;
    pthread_detach(thread->pthread);
    thread->handle = (Handle)thread->index;
    return thread;
}

Thread threadGetCurrent()
{
    return current;
}

// libctru: the flag, then the exit code, then the exit
void threadExit(int rc)
{
    Thread_tag *thread = current;
    int calls = ownerCalls;
    thread->finished = true;
    // Open until the owner acts, or 50 ms
    unsigned long long start = NowNs();
    while (ownerCalls == calls && NowNs() - start < 50000000ull)
        usleep(20);
    usleep(200);
    if (thread->freed)
        __sync_fetch_and_add(&lateStores, 1);
    thread->rc = rc;
    __sync_synchronize();
    thread->ended = true;
    pthread_exit(NULL);
}

void threadFree(Thread thread)
{
    OwnerCall();
    if (!thread || !thread->finished)
        return;
    if (!thread->ended)
        __sync_fetch_and_add(&runningFrees, 1);
    __sync_fetch_and_add(&thread->freed, 1);
}

// libctru: ~0 once finished is set
Handle threadGetHandle(Thread thread)
{
    OwnerCall();
    return thread->finished ? ~(Handle)0 : thread->handle;
}

Result svcWaitSynchronization(Handle handle, s64 nanoseconds)
{
    OwnerCall();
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

// libctru: trusts the flag, else the handle
Result threadJoin(Thread thread, u64 timeout_ns)
{
    OwnerCall();
    if (!thread || thread->finished)
        return 0;
    return svcWaitSynchronization(thread->handle, (s64)timeout_ns);
}

void svcSleepThread(int64_t nanoseconds)
{
    usleep((useconds_t)(nanoseconds / 1000));
}

u64 svcGetSystemTick()
{
    return NowNs() / 1000 * (SYSCLOCK_ARM11 / 1000000);
}

void LightLock_Init(LightLock *lock)
{
    __sync_lock_release(lock);
}

void LightLock_Lock(LightLock *lock)
{
    while (__sync_lock_test_and_set(lock, 1))
        sched_yield();
}

// After a signal the reader reaches its end first
void LightLock_Unlock(LightLock *lock)
{
    __sync_lock_release(lock);
    if (!current && ownerSignalled) {
        ownerSignalled = false;
        unsigned long long start = NowNs();
        while (!AllFinished() && NowNs() - start < 1000000000ull)
            usleep(20);
    }
}

void CondVar_Init(CondVar *cv)
{
    *cv = 0;
}

int CondVar_WaitTimeout(CondVar *cv, LightLock *lock, s64 timeout_ns)
{
    int seen = __sync_fetch_and_add(cv, 0);
    __sync_lock_release(lock);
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
    if (!current)
        ownerSignalled = true;
    __sync_fetch_and_add(cv, 1);
}

Result APT_CheckNew3DS(bool *out)
{
    *out = false;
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
    return false;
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

namespace {

std::string imagePath;
const unsigned SECTORS = 64;

void WriteImage()
{
    const char *base = getenv("TMPDIR");
    imagePath = std::string(base && *base ? base : "/tmp") + "/cdstream_3ds_image.img";
    FILE *file = fopen(imagePath.c_str(), "wb");
    for (unsigned i = 0; i < SECTORS * CDSTREAM_SECTOR_SIZE; i++)
        fputc((int)(i * 7 % 251), file);
    fclose(file);
}

// The reader's block: once, after its end
void CheckFreed()
{
    pthread_mutex_lock(&registryLock);
    CHECK(!threads.empty());
    for (size_t i = 0; i < threads.size(); i++)
        CHECK(threads[i]->freed == 1);
    pthread_mutex_unlock(&registryLock);
    CHECK(runningFrees == 0);
    CHECK(lateStores == 0);
}

void IdleStop()
{
    CdStreamInit(2);
    CdStreamShutdown();
    CheckFreed();
}

// A read still queued at the stop completes
void ReadInFlight()
{
    CdStreamInit(2);
    CHECK(CdStreamOpen(imagePath.c_str(), false) == 0);
    std::vector<unsigned char> buffer(SECTORS * CDSTREAM_SECTOR_SIZE);
    CHECK(CdStreamRead(0, &buffer[0], 0, SECTORS) == 1);
    CdStreamShutdown();
    for (unsigned i = 0; i < buffer.size(); i += 997)
        CHECK(buffer[i] == (unsigned char)(i * 7 % 251));
    CheckFreed();
}

}  // namespace

int main()
{
    WriteImage();
    IdleStop();
    ReadInFlight();
    remove(imagePath.c_str());
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("cdstream_3ds: all checks passed\n");
    return 0;
}
