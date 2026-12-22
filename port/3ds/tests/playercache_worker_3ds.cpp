#include <3ds.h>

#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "platform/platform.h"
#include "playercache_3ds.h"
#include "suspend_3ds.h"
#include "threads_3ds.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// Run the console's background save worker on a small libctru model:
// - a closed gate holds the worker just before it writes the file
// - an owner that waits meanwhile is counted, and opens the gate
struct Thread_tag {
    pthread_t pthread;
    ThreadFunc entry;
    void *argument;
};

namespace {

int failures;
pthread_mutex_t lightLock = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t model = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
bool gateClosed;
int ownerWaits;
int workersRunning;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

void *Begin(void *argument)
{
    Thread thread = (Thread)argument;
    thread->entry(thread->argument);
    return NULL;
}

void SetGate(bool closed)
{
    pthread_mutex_lock(&model);
    gateClosed = closed;
    ownerWaits = 0;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&model);
}

int Waits()
{
    pthread_mutex_lock(&model);
    int waits = ownerWaits;
    pthread_mutex_unlock(&model);
    return waits;
}

}  // namespace

extern "C" {

void LightLock_Init(LightLock *) {}
void LightLock_Lock(LightLock *) { pthread_mutex_lock(&lightLock); }
void LightLock_Unlock(LightLock *) { pthread_mutex_unlock(&lightLock); }

void LightEvent_Init(LightEvent *event, ResetType)
{
    pthread_mutex_lock(&model);
    event->signaled = 0;
    pthread_mutex_unlock(&model);
}

void LightEvent_Signal(LightEvent *event)
{
    pthread_mutex_lock(&model);
    event->signaled = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&model);
}

void LightEvent_Wait(LightEvent *event)
{
    pthread_mutex_lock(&model);
    if (gateClosed) {
        ownerWaits++;
        gateClosed = false;
        pthread_cond_broadcast(&changed);
    }
    while (!event->signaled)
        pthread_cond_wait(&changed, &model);
    event->signaled = 0;
    pthread_mutex_unlock(&model);
}

int LightEvent_WaitTimeout(LightEvent *event, s64)
{
    LightEvent_Wait(event);
    return 0;
}

Thread threadCreate(ThreadFunc entry, void *argument, size_t, int, int, bool)
{
    Thread thread = (Thread)calloc(1, sizeof(Thread_tag));
    thread->entry = entry;
    thread->argument = argument;
    workersRunning++;
    pthread_create(&thread->pthread, NULL, Begin, thread);
    return thread;
}

Thread threadGetCurrent() { return NULL; }
Handle threadGetHandle(Thread) { return 1; }

void svcSleepThread(int64_t)
{
    pthread_mutex_lock(&model);
    while (gateClosed)
        pthread_cond_wait(&changed, &model);
    pthread_mutex_unlock(&model);
}

u64 osGetTime()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (u64)now.tv_sec * 1000u + (u64)now.tv_nsec / 1000000u;
}

u64 svcGetSystemTick() { return osGetTime() * (SYSCLOCK_ARM11 / 1000); }

bool PortAudioStreamReading(void)
{
    pthread_mutex_lock(&model);
    bool closed = gateClosed;
    pthread_mutex_unlock(&model);
    return closed;
}

}

bool PortThreadRetire(Thread) { return false; }
void PortThreadReap(Thread) {}
int PortThreadCore(PortThread) { return 1; }

bool PortThreadFreeEnded(Thread thread, uint32_t)
{
    pthread_join(thread->pthread, NULL);
    free(thread);
    workersRunning--;
    return true;
}

int PortMemoryWorkerStackAlloc(size_t) { return 1; }
void PortMemoryWorkerStackFree(size_t) {}
void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *, size_t) {}
void PortMemoryWorkerStackCancel(PortWorkerStackWatermark *) {}
size_t PortMemoryWorkerStackLeave(PortWorkerStackWatermark *) { return 0; }
void PortDiagEvent(const char *, const char *) {}
bool PortSuspendActive() { return false; }
bool PortSuspendExiting() { return false; }
std::string ResolvePath(const char *path) { return path; }

namespace {

const uint32_t GEOMETRY_BYTES = 60000;
std::string workDir, cacheDir;

std::string CachePath(uint32_t key)
{
    char path[256];
    PortPlayerCachePath(path, sizeof(path), cacheDir.c_str(), &key, sizeof(key));
    return path;
}

bool Exists(uint32_t key)
{
    struct stat info;
    return stat(CachePath(key).c_str(), &info) == 0;
}

bool Save(uint32_t key)
{
    PortPlayerModel model;
    memset(&model, 0, sizeof(model));
    model.geometryBytes = GEOMETRY_BYTES;
    model.geometry = (uint8_t *)malloc(GEOMETRY_BYTES);
    for (uint32_t i = 0; i < GEOMETRY_BYTES; i++)
        model.geometry[i] = (uint8_t)(key * 31 + i * 7 + i / 253);
    return PortPlayerCacheSaveAsync(workDir.c_str(), cacheDir.c_str(), &key, sizeof(key), &model, 8, 0);
}

bool LoadMatches(uint32_t key)
{
    PortPlayerModel *model = PortPlayerCacheLoad(cacheDir.c_str(), &key, sizeof(key));
    bool same = model && model->geometryBytes == GEOMETRY_BYTES;
    for (uint32_t i = 0; same && i < GEOMETRY_BYTES; i++)
        same = model->geometry[i] == (uint8_t)(key * 31 + i * 7 + i / 253);
    PortPlayerCacheFree(model);
    return same;
}

void CheckOtherEntry()
{
    CHECK(Save(1));
    PortPlayerCacheFlush();

    // Neither a hit nor a miss of another entry waits for the held write.
    SetGate(true);
    CHECK(Save(2));
    CHECK(LoadMatches(1));
    CHECK(Waits() == 0);
    CHECK(!LoadMatches(3));
    CHECK(Waits() == 0);
    CHECK(PortPlayerCacheHasPendingSave());
    CHECK(!Exists(2));

    // The next outfits are queued without waiting either, and the newest is kept.
    CHECK(Save(3));
    CHECK(Save(4));
    CHECK(Waits() == 0);
    SetGate(false);
    PortPlayerCacheFlush();
    CHECK(!PortPlayerCacheHasPendingSave());
    CHECK(LoadMatches(2));
    CHECK(!Exists(3));
    CHECK(LoadMatches(4));
    CHECK(workersRunning == 0);
}

void CheckSameEntry()
{
    // The held entry itself is waited for and then read complete.
    SetGate(true);
    CHECK(Save(10));
    CHECK(LoadMatches(10));
    CHECK(Waits() == 1);

    // The same holds for an entry still queued behind another write.
    PortPlayerCacheFlush();
    SetGate(true);
    CHECK(Save(11));
    CHECK(Save(12));
    CHECK(LoadMatches(12));
    CHECK(Waits() == 1);
    CHECK(LoadMatches(11));
    PortPlayerCacheFlush();
    CHECK(workersRunning == 0);
}

void CheckFailedWrite()
{
    // The file size limit stops the write halfway, as a full card does.
    signal(SIGXFSZ, SIG_IGN);
    struct rlimit before, limit;
    getrlimit(RLIMIT_FSIZE, &before);
    limit = before;
    limit.rlim_cur = GEOMETRY_BYTES / 2;
    SetGate(true);
    CHECK(Save(20));
    CHECK(setrlimit(RLIMIT_FSIZE, &limit) == 0);
    CHECK(!LoadMatches(20));
    CHECK(Waits() == 1);
    CHECK(!Exists(20));
    PortPlayerCacheFlush();
    CHECK(setrlimit(RLIMIT_FSIZE, &before) == 0);

    // The entry queued behind a failing one is still written.
    CHECK(mkdir(CachePath(21).c_str(), 0755) == 0);
    SetGate(true);
    CHECK(Save(21));
    CHECK(Save(22));
    SetGate(false);
    CHECK(!LoadMatches(21));
    CHECK(LoadMatches(22));
    PortPlayerCacheFlush();
    CHECK(rmdir(CachePath(21).c_str()) == 0);
    CHECK(Save(21));
    CHECK(LoadMatches(21));
    PortPlayerCacheFlush();
    CHECK(workersRunning == 0);
}

void CheckSuspend()
{
    // A suspend finishes the running write and gives up the queued one.
    SetGate(true);
    CHECK(Save(30));
    CHECK(Save(31));
    PortPlayerCacheSuspend();
    CHECK(!PortPlayerCacheHasPendingSave());
    CHECK(workersRunning == 0);
    CHECK(LoadMatches(30));
    CHECK(!Exists(31));
}

}  // namespace

int main(int argc, char **argv)
{
    workDir = argc > 1 ? argv[1] : "playercache-worker-work";
    cacheDir = workDir + "/player";
    std::string clear = "rm -rf '" + workDir + "'";
    CHECK(system(clear.c_str()) == 0);
    mkdir(workDir.c_str(), 0755);
    CheckOtherEntry();
    CheckSameEntry();
    CheckFailedWrite();
    CheckSuspend();
    if (failures)
        printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
