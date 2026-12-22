// Host tests for stopping the updater worker, with real threads and a simulated clock
#include "memory_3ds.h"
#include "persistence_3ds.h"
#include "suspend_3ds.h"
#include "updater_3ds.h"
#include "updater_core_3ds.h"
#include "updater_net_3ds.h"

#include <3ds.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

struct Thread_tag {
    pthread_t id;
    ThreadFunc entry;
};

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

const char PAYLOAD[] = "package";
const char LOOKUP_URL_ROOT[] = "https://github.com/haritos90/gta-sa-3ds/releases/download/v99.0.0/";

u64 clockMs;
u64 lookupEndMs;
u64 writeEndMs;
int writesFinished;
int writesStarted;
int homeLocks;
int homeUnlocks;
int threadsFreed;

u64 Now()
{
    return __atomic_load_n(&clockMs, __ATOMIC_ACQUIRE);
}

// Block a worker until the simulated clock reaches a time, whatever the cancel flag says.
void WaitUntil(const u64 *end)
{
    while (Now() < __atomic_load_n(end, __ATOMIC_ACQUIRE))
        usleep(50);
}

void *ThreadMain(void *arg)
{
    ((Thread)arg)->entry(NULL);
    return NULL;
}

std::string PayloadSums()
{
    PortUpdateSha256 sha;
    uint8_t digest[32];
    char hex[65];
    PortUpdateSha256Init(&sha);
    PortUpdateSha256Update(&sha, (const uint8_t *)PAYLOAD, strlen(PAYLOAD));
    PortUpdateSha256Final(&sha, digest);
    PortUpdateSha256Hex(digest, hex);
    return std::string(hex) + "  gtasa-3ds-link.cia\n";
}

std::string ReleaseJson()
{
    const std::string root = LOOKUP_URL_ROOT;
    return "{\"tag_name\":\"v99.0.0\",\"draft\":false,\"prerelease\":false,\"assets\":["
           "{\"name\":\"gtasa-3ds-link.cia\",\"size\":7,\"browser_download_url\":\"" + root + "gtasa-3ds-link.cia\"},"
           "{\"name\":\"SHA256SUMS\",\"size\":85,\"browser_download_url\":\"" + root + "SHA256SUMS\"}]}";
}

// Let the worker reach a state while the clock advances, up to a real-time limit.
bool ReachState(PortUpdateState wanted)
{
    for (int i = 0; i < 20000; i++) {
        PortUpdateStatus status;
        PortUpdateGetStatus(&status);
        if (status.state == wanted)
            return true;
        usleep(100);
    }
    return false;
}

bool WaitForFreedThread(int before)
{
    for (int i = 0; i < 20000 && threadsFreed == before; i++) {
        PortUpdatePoll();
        usleep(100);
    }
    return threadsFreed == before + 1;
}

// Run a check to its end, so that the next request finds no worker in its way.
void FindRelease()
{
    const int freed = threadsFreed;
    __atomic_store_n(&lookupEndMs, (u64)0, __ATOMIC_RELEASE);
    PortUpdateCheckNow();
    CHECK(WaitForFreedThread(freed));
    PortUpdateStatus status;
    PortUpdateGetStatus(&status);
    CHECK(status.state == PORT_UPDATE_AVAILABLE);
}

void TestShutdownLeavesABlockedLookup()
{
    const int freed = threadsFreed;
    const u64 start = Now();
    __atomic_store_n(&lookupEndMs, start + 10000, __ATOMIC_RELEASE);
    PortUpdateCheckNow();
    CHECK(ReachState(PORT_UPDATE_CHECKING));
    PortUpdateShutdown();
    CHECK(Now() - start <= 300);
    CHECK(threadsFreed == freed);

    // The late worker ends by itself and the regular poll frees its thread.
    __atomic_store_n(&clockMs, start + 10000, __ATOMIC_RELEASE);
    CHECK(WaitForFreedThread(freed));
    PortUpdateStatus status;
    PortUpdateGetStatus(&status);
    CHECK(status.state == PORT_UPDATE_IDLE);

    // A later check starts a worker again.
    FindRelease();
    CHECK(threadsFreed == freed + 2);
}

void TestShutdownFinishesAPackageWrite()
{
    FindRelease();
    const int locks = homeLocks;
    const int unlocks = homeUnlocks;
    const int finished = writesFinished;
    const u64 start = Now();
    __atomic_store_n(&writeEndMs, start + 3000, __ATOMIC_RELEASE);
    const int started = __atomic_load_n(&writesStarted, __ATOMIC_ACQUIRE);
    PortUpdateStartInstall();
    for (int i = 0; i < 20000 && __atomic_load_n(&writesStarted, __ATOMIC_ACQUIRE) == started; i++)
        usleep(100);
    PortUpdateShutdown();
    CHECK(__atomic_load_n(&writesFinished, __ATOMIC_ACQUIRE) == finished + 1);
    CHECK(Now() - start >= 3000);
    CHECK(homeLocks == locks + 1);
    CHECK(homeUnlocks == unlocks + 1);
}

void TestSuspendStaysBounded()
{
    FindRelease();
    const u64 start = Now();
    __atomic_store_n(&lookupEndMs, start + 10000, __ATOMIC_RELEASE);
    PortUpdateCheckNow();
    PortUpdateSuspend();
    CHECK(Now() - start <= 300);
    __atomic_store_n(&clockMs, start + 10000, __ATOMIC_RELEASE);
    CHECK(ReachState(PORT_UPDATE_IDLE));
}

void TestShutdownWithoutAWorker()
{
    const u64 start = Now();
    PortUpdateShutdown();
    CHECK(Now() == start);
}

}  // namespace

extern "C" {

u64 osGetTime() { return Now(); }

void svcSleepThread(int64_t ns)
{
    __atomic_add_fetch(&clockMs, (u64)(ns / 1000000), __ATOMIC_ACQ_REL);
    usleep(100);
}

void LightLock_Init(LightLock *lock) { __atomic_store_n(lock, 0, __ATOMIC_RELEASE); }

void LightLock_Lock(LightLock *lock)
{
    while (__sync_lock_test_and_set(lock, 1))
        usleep(20);
}

void LightLock_Unlock(LightLock *lock) { __sync_lock_release(lock); }

Thread threadCreate(ThreadFunc entrypoint, void *, size_t, int, int, bool)
{
    Thread thread = new Thread_tag;
    thread->entry = entrypoint;
    if (pthread_create(&thread->id, NULL, ThreadMain, thread) != 0) {
        delete thread;
        return NULL;
    }
    return thread;
}

Handle threadGetHandle(Thread) { return 1; }

void aptSetHomeAllowed(bool allowed) { allowed ? homeUnlocks++ : homeLocks++; }
void aptSetSleepAllowed(bool) {}

Result FSUSER_GetSdmcArchiveResource(FS_ArchiveResource *) { return -1; }

int PortUpdateNetWifiReady(void) { return 1; }

int PortUpdateNetHttpsRequest(const char *, uint16_t, const char *path, const char *, const char *, const char *,
                              PortUpdateHeaderFn onHeader, PortUpdateBodyFn onBody, PortUpdateCancelFn shouldCancel,
                              void *user, char *errorOut, size_t errorSize)
{
    WaitUntil(&lookupEndMs);
    if (shouldCancel(user)) {
        snprintf(errorOut, errorSize, "Cancelled");
        return -1;
    }
    std::string body = PAYLOAD;
    if (strstr(path, "SHA256SUMS"))
        body = PayloadSums();
    else if (strstr(path, "latest"))
        body = ReleaseJson();
    char header[96];
    int length = snprintf(header, sizeof(header), "HTTP/1.1 200 OK\r\nContent-Length: %u\r\n\r\n",
                          (unsigned)body.size());
    if (onHeader(header, (size_t)length, user) <= 0)
        return -1;
    return onBody((const uint8_t *)body.data(), body.size(), user) > 0 ? 0 : -1;
}

int PortUpdateNetInstallCia(const char *, PortUpdateProgressFn, PortUpdateCancelFn, void *, char *, size_t)
{
    __atomic_add_fetch(&writesStarted, 1, __ATOMIC_ACQ_REL);
    WaitUntil(&writeEndMs);
    __atomic_add_fetch(&writesFinished, 1, __ATOMIC_ACQ_REL);
    return 0;
}

int PortUpdateNetRelaunchCia(uint64_t) { return 0; }

}  // extern "C"

void PortDiagEvent(const char *, const char *) {}
void PortDiagFailure(const char *, const char *, int) {}
int PortReadTestUpdateMock(char *, unsigned) { return 0; }
const char *PortGameUserDirectory() { return "."; }
int PortMemoryWorkerStackAlloc(size_t) { return 1; }
void PortMemoryWorkerStackFree(size_t) {}
void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *, size_t) {}
void PortMemoryWorkerStackCancel(PortWorkerStackWatermark *) {}
size_t PortMemoryWorkerStackLeave(PortWorkerStackWatermark *) { return 0; }

bool PortThreadFreeEnded(Thread thread, uint32_t)
{
    pthread_join(thread->id, NULL);
    delete thread;
    threadsFreed++;
    return true;
}

int main()
{
    char folder[] = "/tmp/updater-worker-XXXXXX";
    if (!mkdtemp(folder) || chdir(folder) != 0 || mkdir("sdmc:", 0755) != 0) {
        printf("FAIL: no scratch folder\n");
        return 1;
    }
    PortUpdateInit(0, NULL, true);
    TestShutdownWithoutAWorker();
    TestShutdownLeavesABlockedLookup();
    TestShutdownFinishesAPackageWrite();
    TestSuspendStaysBounded();
    if (chdir("/") == 0) {
        rmdir((std::string(folder) + "/sdmc:/cias").c_str());
        rmdir((std::string(folder) + "/sdmc:").c_str());
        rmdir(folder);
    }
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("PASS\n");
    return 0;
}
