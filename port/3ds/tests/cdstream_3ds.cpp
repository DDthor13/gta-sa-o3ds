#include <3ds.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "geocache_3ds.h"
#include "memory_3ds.h"
#include "stream_tuning_3ds.h"
#include "threads_3ds.h"
#include "IOP/cdstream/CdStream.h"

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

void PortCdStreamSuspend();
void PortCdStreamResume();
int PortCdStreamOpenCount();
bool PortCdStreamIsOpen(int slot);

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
bool waitExitOnBroadcast = true;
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
    if (!current && waitExitOnBroadcast)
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

// Verify reading at zero, mid-file, and high sector offsets in arbitrary order.
void SeekOffsets()
{
    CdStreamInit(2);
    CHECK(CdStreamOpen(imagePath.c_str(), false) == 0);

    std::vector<unsigned char> buf(4 * CDSTREAM_SECTOR_SIZE);
    const unsigned offsets[] = {0u, SECTORS - 4u, SECTORS / 2u - 1u, 0u, SECTORS - 1u};
    const unsigned counts[] = {1u, 4u, 3u, 2u, 1u};

    for (unsigned r = 0; r < sizeof(offsets) / sizeof(offsets[0]); r++) {
        unsigned start = offsets[r];
        unsigned count = counts[r];
        size_t bytes = (size_t)count * CDSTREAM_SECTOR_SIZE;
        memset(&buf[0], 0xaa, bytes);
        CHECK(CdStreamRead(0, &buf[0], start, count) == 1);
        CHECK(CdStreamSync(0) == 0);
        unsigned base = start * CDSTREAM_SECTOR_SIZE;
        for (size_t i = 0; i < bytes; i++) {
            unsigned char expected = (unsigned char)((base + (unsigned)i) * 7 % 251);
            if (buf[i] != expected) {
                CHECK(buf[i] == expected);
                break;
            }
        }
    }

    CdStreamShutdown();
    CheckFreed();
}

const unsigned ARCHIVE_SECTORS = 4;

std::string MakeTempDir(const char *tag)
{
    const char *base = getenv("TMPDIR");
    std::string pattern = std::string(base && *base ? base : "/tmp") + "/cdstream_3ds_" + tag + "_XXXXXX";
    std::vector<char> writable(pattern.begin(), pattern.end());
    writable.push_back('\0');
    char *created = mkdtemp(&writable[0]);
    CHECK(created != NULL);
    return created ? std::string(created) : std::string();
}

void WriteArchive(const std::string &path, int index, unsigned sectors)
{
    FILE *file = fopen(path.c_str(), "wb");
    CHECK(file != NULL);
    if (!file)
        return;
    unsigned total = sectors * CDSTREAM_SECTOR_SIZE;
    for (unsigned i = 0; i < total; i++)
        fputc((int)((index * 31 + i * 7) % 251), file);
    fclose(file);
}

void CheckArchiveBytes(const std::vector<unsigned char> &buffer, int index, unsigned startSector)
{
    unsigned base = startSector * CDSTREAM_SECTOR_SIZE;
    for (size_t i = 0; i < buffer.size(); i++) {
        unsigned char expected = (unsigned char)((index * 31 + (base + (unsigned)i) * 7) % 251);
        if (buffer[i] != expected) {
            CHECK(buffer[i] == expected);
            return;
        }
    }
}

std::string ArchiveName(int index)
{
    char name[32];
    snprintf(name, sizeof(name), "archive_%02d.img", index);
    return name;
}

// Keep at most five open handles across sixteen archives while pinning slot zero.
void LruPoolAndPinning()
{
    const int ARCHIVE_COUNT = 16;
    std::string dir = MakeTempDir("lru");
    std::vector<std::string> paths(ARCHIVE_COUNT);
    std::vector<int> handles(ARCHIVE_COUNT);

    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        paths[i] = dir + "/" + ArchiveName(i);
        WriteArchive(paths[i], i, ARCHIVE_SECTORS);
    }

    CdStreamInit(2);
    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        handles[i] = CdStreamOpen(paths[i].c_str(), false);
        CHECK(handles[i] == (i << CDSTREAM_IMAGE_SHIFT));
        CHECK(PortCdStreamOpenCount() <= 5);
        CHECK(PortCdStreamIsOpen(0));
    }

    CHECK(GetGTA3ImgSize() == (int32)(ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE));
    CHECK(PortCdStreamOpenCount() == 5);
    int liveCount = 0;
    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        if (PortCdStreamIsOpen(i))
            liveCount++;
    }
    CHECK(liveCount == 5);
    CHECK(PortCdStreamIsOpen(0));
    for (int i = 1; i <= 11; i++)
        CHECK(!PortCdStreamIsOpen(i));
    for (int i = 12; i < ARCHIVE_COUNT; i++)
        CHECK(PortCdStreamIsOpen(i));

    const int reads[] = {1, 0, 5, 15, 2};
    std::vector<unsigned char> buffer(ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE);
    for (unsigned r = 0; r < sizeof(reads) / sizeof(reads[0]); r++) {
        int slot = reads[r];
        memset(&buffer[0], 0xff, buffer.size());
        CHECK(CdStreamRead(0, &buffer[0], (unsigned int)handles[slot], ARCHIVE_SECTORS) == 1);
        CHECK(CdStreamSync(0) == 0);
        CheckArchiveBytes(buffer, slot, 0);
        CHECK(PortCdStreamOpenCount() == 5);
        CHECK(PortCdStreamIsOpen(0));
        CHECK(PortCdStreamIsOpen(slot));
    }

    CdStreamShutdown();
    CHECK(PortCdStreamOpenCount() == 0);
    CheckFreed();

    for (int i = 0; i < ARCHIVE_COUNT; i++)
        remove(paths[i].c_str());
    rmdir(dir.c_str());
}

// Reopen evicted relative archives after the current working directory changes elsewhere.
void ChdirAfterOpen()
{
    const int ARCHIVE_COUNT = 8;
    std::string dir = MakeTempDir("chdir");
    std::string otherDir = dir + "/other";
    CHECK(mkdir(otherDir.c_str(), 0700) == 0);

    std::vector<std::string> relNames(ARCHIVE_COUNT);
    std::vector<int> handles(ARCHIVE_COUNT);
    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        relNames[i] = ArchiveName(i);
        WriteArchive(dir + "/" + relNames[i], i, ARCHIVE_SECTORS);
    }

    char savedCwd[512];
    CHECK(getcwd(savedCwd, sizeof(savedCwd)) != NULL);
    CHECK(chdir(dir.c_str()) == 0);

    CdStreamInit(2);
    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        handles[i] = CdStreamOpen(relNames[i].c_str(), false);
        CHECK(handles[i] == (i << CDSTREAM_IMAGE_SHIFT));
    }
    CHECK(PortCdStreamOpenCount() == 5);
    CHECK(PortCdStreamIsOpen(0));
    CHECK(!PortCdStreamIsOpen(1));
    CHECK(!PortCdStreamIsOpen(2));
    CHECK(!PortCdStreamIsOpen(3));

    CHECK(chdir(otherDir.c_str()) == 0);

    std::vector<unsigned char> twoSectors(2 * CDSTREAM_SECTOR_SIZE);
    std::vector<unsigned char> fourSectors(ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE);

    CHECK(CdStreamRead(0, &twoSectors[0], (unsigned int)handles[1] | 1u, 2) == 1);
    CHECK(CdStreamSync(0) == 0);
    CheckArchiveBytes(twoSectors, 1, 1);

    CHECK(CdStreamRead(0, &fourSectors[0], (unsigned int)handles[2], ARCHIVE_SECTORS) == 1);
    CHECK(CdStreamSync(0) == 0);
    CheckArchiveBytes(fourSectors, 2, 0);

    CHECK(CdStreamRead(0, &twoSectors[0], (unsigned int)handles[3] | 2u, 2) == 1);
    CHECK(CdStreamSync(0) == 0);
    CheckArchiveBytes(twoSectors, 3, 2);

    CHECK(CdStreamRead(0, &fourSectors[0], (unsigned int)handles[0], ARCHIVE_SECTORS) == 1);
    CHECK(CdStreamSync(0) == 0);
    CheckArchiveBytes(fourSectors, 0, 0);

    CHECK(GetGTA3ImgSize() == (int32)(ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE));
    CHECK(PortCdStreamOpenCount() == 5);
    CHECK(PortCdStreamIsOpen(0));

    CHECK(chdir(savedCwd) == 0);
    CdStreamShutdown();
    CheckFreed();

    for (int i = 0; i < ARCHIVE_COUNT; i++)
        remove((dir + "/" + relNames[i]).c_str());
    rmdir(otherDir.c_str());
    rmdir(dir.c_str());
}

// Verify suspend settles active reads, holds queued reads, and resume drains them.
void SuspendAndResume()
{
    PortCdStreamSuspend();
    PortCdStreamResume();

    std::string dir = MakeTempDir("suspend");
    std::string secondPath = dir + "/second.img";
    WriteArchive(secondPath, 1, ARCHIVE_SECTORS);

    CdStreamInit(4);
    CHECK(CdStreamOpen(imagePath.c_str(), false) == 0);
    int secondHandle = CdStreamOpen(secondPath.c_str(), false);
    CHECK(secondHandle == (1 << CDSTREAM_IMAGE_SHIFT));

    std::vector<unsigned char> buf0(SECTORS * CDSTREAM_SECTOR_SIZE, 0xaa);
    std::vector<unsigned char> buf1(ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE, 0xaa);
    std::vector<unsigned char> buf2(SECTORS * CDSTREAM_SECTOR_SIZE, 0xaa);
    std::vector<unsigned char> buf3(ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE, 0xaa);

    waitExitOnBroadcast = false;
    CHECK(CdStreamRead(0, &buf0[0], 0, SECTORS) == 1);
    CHECK(CdStreamRead(1, &buf1[0], (unsigned int)secondHandle, ARCHIVE_SECTORS) == 1);
    PortCdStreamSuspend();

    CHECK(CdStreamGetStatus(0) != CDSTREAM_STATUS_READING);
    CHECK(CdStreamGetStatus(1) != CDSTREAM_STATUS_READING);

    CHECK(CdStreamRead(2, &buf2[0], 0, SECTORS) == 1);
    CHECK(CdStreamRead(3, &buf3[0], (unsigned int)secondHandle, ARCHIVE_SECTORS) == 1);
    usleep(20000);
    CHECK(CdStreamGetStatus(2) == CDSTREAM_STATUS_QUEUED);
    CHECK(CdStreamGetStatus(3) == CDSTREAM_STATUS_QUEUED);
    CHECK(buf2[0] == 0xaa);
    CHECK(buf3[0] == 0xaa);

    PortCdStreamSuspend();
    CHECK(CdStreamGetStatus(2) == CDSTREAM_STATUS_QUEUED);
    CHECK(CdStreamGetStatus(3) == CDSTREAM_STATUS_QUEUED);

    PortCdStreamResume();
    CHECK(CdStreamSync(0) == 0);
    CHECK(CdStreamSync(1) == 0);
    CHECK(CdStreamSync(2) == 0);
    CHECK(CdStreamSync(3) == 0);

    for (unsigned i = 0; i < buf0.size(); i += 997)
        CHECK(buf0[i] == (unsigned char)(i * 7 % 251));
    for (unsigned i = 0; i < buf2.size(); i += 997)
        CHECK(buf2[i] == (unsigned char)(i * 7 % 251));
    CheckArchiveBytes(buf1, 1, 0);
    CheckArchiveBytes(buf3, 1, 0);

    PortCdStreamSuspend();
    waitExitOnBroadcast = true;
    CdStreamShutdown();
    CheckFreed();

    PortCdStreamSuspend();
    PortCdStreamResume();

    remove(secondPath.c_str());
    rmdir(dir.c_str());
}

unsigned delegateReadCalls = 0;
bool delegateFailReads = false;

bool TestGeoDelegateRead(uint32_t sector, void *buffer, uint32_t bytes)
{
    delegateReadCalls++;
    if (delegateFailReads)
        return false;
    uint8_t *dst = (uint8_t *)buffer;
    for (uint32_t i = 0; i < bytes; i++)
        dst[i] = (uint8_t)(((sector * 13u) + i) % 251u);
    return true;
}

void DelegatedImageZeroLru()
{
    std::string dir = MakeTempDir("delegate");
    std::vector<std::string> paths(5);
    for (int i = 0; i < 5; i++) {
        paths[i] = dir + "/" + ArchiveName(i);
        WriteArchive(paths[i], i, ARCHIVE_SECTORS);
    }

    delegateReadCalls = 0;
    delegateFailReads = false;
    const char *delegatePath = "virtual-geometry.cache";
    PortCdStreamRegisterDelegate(delegatePath, TestGeoDelegateRead);

    CdStreamInit(2);
    for (int i = 0; i < 5; i++)
        CHECK(CdStreamOpen(paths[i].c_str(), false) == (i << CDSTREAM_IMAGE_SHIFT));
    CHECK(PortCdStreamOpenCount() == 5);

    // Opening a delegated archive must consume zero LRU slots and zero FS handles.
    int delegateHandle = CdStreamOpen(delegatePath, false);
    CHECK(delegateHandle == (5 << CDSTREAM_IMAGE_SHIFT));
    CHECK(PortCdStreamOpenCount() == 5);
    CHECK(!PortCdStreamIsOpen(5));

    for (int i = 0; i < 5; i++)
        CHECK(PortCdStreamIsOpen(i));

    const unsigned readSectors = 3;
    std::vector<unsigned char> buf(readSectors * CDSTREAM_SECTOR_SIZE, 0xaa);
    CHECK(CdStreamRead(0, &buf[0], (unsigned int)delegateHandle + 10u, readSectors) == 1);
    CHECK(CdStreamSync(0) == 0);
    CHECK(delegateReadCalls == 1);
    for (size_t i = 0; i < buf.size(); i++) {
        unsigned char expected = (unsigned char)(((10u * 13u) + (unsigned)i) % 251u);
        if (buf[i] != expected) {
            CHECK(buf[i] == expected);
            break;
        }
    }

    PortCdStreamSuspend();
    CHECK(CdStreamRead(1, &buf[0], (unsigned int)delegateHandle + 4u, 1) == 1);
    usleep(20000);
    CHECK(CdStreamGetStatus(1) == CDSTREAM_STATUS_QUEUED);
    PortCdStreamResume();
    CHECK(CdStreamSync(1) == 0);
    CHECK(delegateReadCalls == 2);

    delegateFailReads = true;
    CHECK(CdStreamRead(0, &buf[0], (unsigned int)delegateHandle + 1u, 1) == 1);
    CHECK(CdStreamSync(0) == CDSTREAM_STATUS_READ_ERROR);
    CHECK(delegateReadCalls == 3);

    PortCdStreamClearDelegates();
    CdStreamShutdown();
    CheckFreed();

    for (int i = 0; i < 5; i++)
        remove(paths[i].c_str());
    rmdir(dir.c_str());
}

// Verify unbuffered sector reads across EOF padding and post-eviction reopen paths.
void UnbufferedTailAndReopenReads()
{
    const int ARCHIVE_COUNT = 6;
    const unsigned TAIL_ARCHIVE_SECTORS = 5;
    std::string dir = MakeTempDir("unbuf");
    std::vector<std::string> paths(ARCHIVE_COUNT);
    std::vector<int> handles(ARCHIVE_COUNT);

    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        paths[i] = dir + "/" + ArchiveName(i);
        WriteArchive(paths[i], i, TAIL_ARCHIVE_SECTORS);
    }

    CdStreamInit(2);
    for (int i = 0; i < ARCHIVE_COUNT; i++) {
        handles[i] = CdStreamOpen(paths[i].c_str(), false);
        CHECK(handles[i] == (i << CDSTREAM_IMAGE_SHIFT));
    }
    CHECK(PortCdStreamOpenCount() == 5);
    CHECK(!PortCdStreamIsOpen(1));

    // Reopen evicted slot 1 and read across its end to verify zero-padded tail bytes.
    std::vector<unsigned char> tailBuf(4 * CDSTREAM_SECTOR_SIZE, 0x55);
    CHECK(CdStreamRead(0, &tailBuf[0], (unsigned int)handles[1] | 3u, 4) == 1);
    CHECK(CdStreamSync(0) == 0);
    CHECK(PortCdStreamIsOpen(1));

    unsigned base = 3u * CDSTREAM_SECTOR_SIZE;
    for (size_t i = 0; i < 2 * CDSTREAM_SECTOR_SIZE; i++) {
        unsigned char expected = (unsigned char)((1 * 31 + (base + (unsigned)i) * 7) % 251);
        if (tailBuf[i] != expected) {
            CHECK(tailBuf[i] == expected);
            break;
        }
    }
    for (size_t i = 2 * CDSTREAM_SECTOR_SIZE; i < tailBuf.size(); i++) {
        if (tailBuf[i] != 0) {
            CHECK(tailBuf[i] == 0);
            break;
        }
    }

    // Confirm subsequent backward seek on the same reopened unbuffered handle reads cleanly.
    std::vector<unsigned char> fullBuf(TAIL_ARCHIVE_SECTORS * CDSTREAM_SECTOR_SIZE, 0xaa);
    CHECK(CdStreamRead(0, &fullBuf[0], (unsigned int)handles[1], TAIL_ARCHIVE_SECTORS) == 1);
    CHECK(CdStreamSync(0) == 0);
    CheckArchiveBytes(fullBuf, 1, 0);

    CdStreamShutdown();
    CheckFreed();

    for (int i = 0; i < ARCHIVE_COUNT; i++)
        remove(paths[i].c_str());
    rmdir(dir.c_str());
}

// Verify CdStreamOpen returns -1 on error paths while keeping slot 0 valid.
void OpenErrorsReturnMinusOne()
{
    std::string dir = MakeTempDir("openerr");
    std::string missingPath = dir + "/missing.img";

    CdStreamInit(2);
    CHECK(CdStreamOpen(NULL, false) == -1);
    CHECK(CdStreamOpen("", false) == -1);
    CHECK(CdStreamOpen(missingPath.c_str(), false) == -1);

    // Slot 0 remains valid and returns 0 when opened cleanly.
    CHECK(CdStreamOpen(imagePath.c_str(), false) == 0);
    for (int i = 1; i < MAX_CDIMAGES; i++)
        CHECK(CdStreamOpen(imagePath.c_str(), false) == (i << CDSTREAM_IMAGE_SHIFT));
    CHECK(CdStreamOpen(imagePath.c_str(), false) == -1);

    CdStreamShutdown();
    CheckFreed();
    rmdir(dir.c_str());
}

// Verify CdStreamWait respects timeouts, wakes on completion, and preserves read errors for CdStreamGetStatus.
void WaitTimeoutAndCompletion()
{
    CdStreamInit(2);
    CHECK(CdStreamWait(-1, 1000) == 1);
    CHECK(CdStreamWait(99, 1000) == 1);
    CHECK(CdStreamWait(0, 1000) == 1);

    CHECK(CdStreamOpen(imagePath.c_str(), false) == 0);

    const char *delegatePath = "wait-error.cache";
    delegateReadCalls = 0;
    delegateFailReads = true;
    PortCdStreamRegisterDelegate(delegatePath, TestGeoDelegateRead);
    int errHandle = CdStreamOpen(delegatePath, false);
    CHECK(errHandle == (1 << CDSTREAM_IMAGE_SHIFT));

    std::vector<unsigned char> buf(2 * CDSTREAM_SECTOR_SIZE, 0xaa);
    waitExitOnBroadcast = false;
    PortCdStreamSuspend();
    CHECK(CdStreamRead(0, &buf[0], 0, 2) == 1);
    CHECK(CdStreamWait(0, 0) == 0);
    CHECK(CdStreamWait(0, 5000) == 0);
    CHECK(CdStreamGetStatus(0) == CDSTREAM_STATUS_QUEUED);

    PortCdStreamResume();
    CHECK(CdStreamWait(0, 2000000) == 1);
    CHECK(CdStreamGetStatus(0) == 0);
    for (size_t i = 0; i < buf.size(); i++) {
        unsigned char expected = (unsigned char)((unsigned)i * 7 % 251);
        if (buf[i] != expected) {
            CHECK(buf[i] == expected);
            break;
        }
    }

    // Confirm CdStreamWait reports completion without clearing channel.error before CdStreamGetStatus runs.
    CHECK(CdStreamRead(0, &buf[0], (unsigned int)errHandle + 1u, 1) == 1);
    CHECK(CdStreamWait(0, 2000000) == 1);
    CHECK(CdStreamGetStatus(0) == CDSTREAM_STATUS_READ_ERROR);
    CHECK(CdStreamGetStatus(0) == 0);

    waitExitOnBroadcast = true;
    PortCdStreamClearDelegates();
    CdStreamShutdown();
    CheckFreed();
}

// Verify PortCdStreamIsReady reports failed channels ready without erasing their read errors.
void ReadyCheckPreservesErrors()
{
    CHECK(!PortCdStreamIsReady(-1));
    CHECK(!PortCdStreamIsReady(0));

    CdStreamInit(2);
    CHECK(!PortCdStreamIsReady(-1));
    CHECK(!PortCdStreamIsReady(2));
    CHECK(PortCdStreamIsReady(0));
    CHECK(PortCdStreamIsReady(1));

    PortCdStreamSetHighPressure(true);
    PortCdStreamSetHighPressure(true);
    PortCdStreamSetHighPressure(false);

    CHECK(CdStreamOpen(imagePath.c_str(), false) == 0);
    const char *delegatePath = "ready-error.cache";
    delegateReadCalls = 0;
    delegateFailReads = true;
    PortCdStreamRegisterDelegate(delegatePath, TestGeoDelegateRead);
    int errHandle = CdStreamOpen(delegatePath, false);
    CHECK(errHandle == (1 << CDSTREAM_IMAGE_SHIFT));

    std::vector<unsigned char> buf(2 * CDSTREAM_SECTOR_SIZE, 0xaa);
    waitExitOnBroadcast = false;
    PortCdStreamSuspend();
    CHECK(CdStreamRead(0, &buf[0], (unsigned int)errHandle + 1u, 1) == 1);
    CHECK(!PortCdStreamIsReady(0));
    CHECK(PortCdStreamIsReady(1));

    PortCdStreamResume();
    CHECK(CdStreamWait(0, 2000000) == 1);
    CHECK(PortCdStreamIsReady(0));
    CHECK(PortCdStreamIsReady(0));
    CHECK(CdStreamGetStatus(0) == CDSTREAM_STATUS_READ_ERROR);
    CHECK(CdStreamGetStatus(0) == 0);
    CHECK(PortCdStreamIsReady(0));

    waitExitOnBroadcast = true;
    PortCdStreamClearDelegates();
    CdStreamShutdown();
    CheckFreed();
}

}  // namespace

int main()
{
    WriteImage();
    IdleStop();
    ReadInFlight();
    SeekOffsets();
    LruPoolAndPinning();
    ChdirAfterOpen();
    SuspendAndResume();
    DelegatedImageZeroLru();
    UnbufferedTailAndReopenReads();
    OpenErrorsReturnMinusOne();
    WaitTimeoutAndCompletion();
    ReadyCheckPreservesErrors();
    remove(imagePath.c_str());
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("cdstream_3ds: all checks passed\n");
    return 0;
}
