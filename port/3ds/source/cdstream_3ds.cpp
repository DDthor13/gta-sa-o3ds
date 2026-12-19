#include <3ds.h>

#include "platform/platform.h"
#include "audio_stats_3ds.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "geocache_3ds.h"
#include "memory_3ds.h"
#include "repeatable_3ds.h"
#include "startup_3ds.h"
#include "stream_tuning_3ds.h"
#include "threads_3ds.h"
#include "IOP/cdstream/CdStream.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

char gCdImageNames[MAX_CDIMAGES][64];

namespace {

struct Channel {
    unsigned int posn;
    unsigned int size;
    void *buffer;
    int image;
    bool loading;
    int error;
};

struct DelegateEntry {
    char path[256];
    PortCdStreamDelegateReadFn readFn;
};

const int MAX_STREAM_CHANNELS = 5;
const int MAX_OPEN_IMAGES = 5;
const int MAX_DELEGATES = 4;
// Slice large reads so audio refills can interleave on the shared SD channel.
const size_t READ_CHUNK_BYTES = 64 * 1024;
#ifdef __3DS__
const int AUDIO_YIELD_MAX_WAITS = 30;
const s64 AUDIO_YIELD_STEP_NS = 1000000LL;
#endif
// Below audio stream decoding and above the 0x30 main thread.
const int READER_PRIORITY = 0x2f;

FILE *imageFiles[MAX_CDIMAGES];
char imagePaths[MAX_CDIMAGES][256];
unsigned long long imageLru[MAX_CDIMAGES];
PortCdStreamDelegateReadFn imageDelegates[MAX_CDIMAGES];
DelegateEntry delegates[MAX_DELEGATES];
int delegateCount = 0;
unsigned long long lruCounter = 0;
int openImageCount = 0;
uint32_t gta3ImgSizeBytes = 0;
int activeReaderImage = -1;
LightLock filesLock;

// Isolate the atomic pressure flag on its own 32-byte ARM11 cache line.
struct __attribute__((aligned(32))) PressureState {
    volatile int value;
    unsigned char pad[32 - sizeof(volatile int)];
};

int numChannels;
Channel channels[MAX_STREAM_CHANNELS];
int lastPosnRead;
Thread reader;
bool readerRunning;
bool readerStopping;
bool readerPaused = false;
bool readerBusy = false;
PressureState highPressure;
LightLock lock;
CondVar queued;
CondVar done;
int queue[MAX_STREAM_CHANNELS + 1];
int queueFirst, queueLast;
PortWorkerStackWatermark readerWatermark;

bool SeekImage(FILE *file, unsigned int sector);

PortCdStreamDelegateReadFn FindDelegateLocked(const char *raw, const char *resolved)
{
    for (int d = 0; d < delegateCount; d++) {
        if ((raw && strcmp(delegates[d].path, raw) == 0) ||
            (resolved && strcmp(delegates[d].path, resolved) == 0))
            return delegates[d].readFn;
    }
    return NULL;
}

PortCdStreamDelegateReadFn AcquireImageDelegateAndName(int image, char *nameOut, size_t nameSize)
{
    snprintf(nameOut, nameSize, "<no image>");
    if (image < 0 || image >= MAX_CDIMAGES)
        return NULL;
    LightLock_Lock(&filesLock);
    if (gCdImageNames[image][0])
        snprintf(nameOut, nameSize, "%s", gCdImageNames[image]);
    PortCdStreamDelegateReadFn fn = imageDelegates[image];
    LightLock_Unlock(&filesLock);
    return fn;
}

// Evict the oldest unpinned inactive image slot to stay within the pool limit.
bool EvictLruImage(int protectedSlot)
{
    int victim = -1;
    unsigned long long oldestLru = 0;
    for (int j = 1; j < MAX_CDIMAGES; j++) {
        if (j == protectedSlot || j == activeReaderImage || !imageFiles[j])
            continue;
        if (victim == -1 || imageLru[j] < oldestLru) {
            victim = j;
            oldestLru = imageLru[j];
        }
    }
    if (victim == -1)
        return false;
    fclose(imageFiles[victim]);
    imageFiles[victim] = NULL;
    openImageCount--;
    return true;
}

// Resolve and return an open handle for the image slot, reopening if evicted.
FILE *AcquireImageFile(int image)
{
    LightLock_Lock(&filesLock);
    if (image < 0 || image >= MAX_CDIMAGES || imagePaths[image][0] == '\0') {
        LightLock_Unlock(&filesLock);
        return NULL;
    }
    if (imageFiles[image]) {
        imageLru[image] = ++lruCounter;
        activeReaderImage = image;
        FILE *file = imageFiles[image];
        LightLock_Unlock(&filesLock);
        return file;
    }
    while (openImageCount >= MAX_OPEN_IMAGES) {
        if (!EvictLruImage(image))
            break;
    }
    FILE *file = gtasa_fopen(imagePaths[image], "rb");
    if (!file) {
        LightLock_Unlock(&filesLock);
        return NULL;
    }
    // Disable stdio buffering so sector reads issue one aligned card transfer.
    setvbuf(file, NULL, _IONBF, 0);
    imageFiles[image] = file;
    imageLru[image] = ++lruCounter;
    openImageCount++;
    activeReaderImage = image;
    LightLock_Unlock(&filesLock);
    return file;
}

void ReleaseImageFile()
{
    LightLock_Lock(&filesLock);
    activeReaderImage = -1;
    LightLock_Unlock(&filesLock);
}

void ReaderMain(void *)
{
    LightLock_Lock(&lock);
    for (;;) {
        while ((readerPaused || queueFirst == queueLast) && !readerStopping)
            CondVar_Wait(&queued, &lock);
        if (readerStopping && (queueFirst == queueLast || readerPaused)) {
            while (queueFirst != queueLast) {
                Channel &pending = channels[queue[queueFirst]];
                pending.error = CDSTREAM_STATUS_READ_ERROR;
                pending.size = 0;
                pending.loading = false;
                queueFirst = (queueFirst + 1) % (numChannels + 1);
            }
            CondVar_Broadcast(&done);
            break;
        }
        Channel &channel = channels[queue[queueFirst]];
        channel.loading = true;
        int image = channel.image;
        void *buffer = channel.buffer;
        size_t bytes = (size_t)channel.size * CDSTREAM_SECTOR_SIZE;
        unsigned int position = channel.posn;
        readerBusy = true;
        LightLock_Unlock(&lock);

        int error = 0;
        size_t total = 0;
        unsigned long long readStart = PortThreadsNow();
        char name[64];
        PortCdStreamDelegateReadFn delegate = AcquireImageDelegateAndName(image, name, sizeof(name));
        if (delegate) {
            if (delegate(position, buffer, (uint32_t)bytes))
                total = bytes;
            else {
                error = CDSTREAM_STATUS_READ_ERROR;
                PortDiagFailure("cd read", name, 0);
            }
        } else {
            FILE *file = AcquireImageFile(image);
            if (!file) {
                error = CDSTREAM_STATUS_READ_ERROR;
                PortDiagFailure("cd read", name, 0);
            } else {
                clearerr(file);
                if (!SeekImage(file, position)) {
                    error = CDSTREAM_STATUS_READ_ERROR;
                    PortDiagFailure("cd seek", name, errno);
                } else {
                    clearerr(file);
                    while (total < bytes) {
                        size_t remaining = bytes - total;
                        size_t chunk = remaining > READ_CHUNK_BYTES ? READ_CHUNK_BYTES : remaining;
                        size_t got = fread((char *)buffer + total, 1, chunk, file);
                        if (!got) {
                            if (ferror(file)) {
                                error = CDSTREAM_STATUS_READ_ERROR;
                                PortDiagFailure("cd read", name, errno);
                            }
                            break;
                        }
                        total += got;
                        if (got < chunk && feof(file))
                            break;
#ifdef __3DS__
                        if (total < bytes && PortAudioStreamReading()) {
                            // Yield briefly between chunks so audio refills win the SD channel.
                            bool pressured = __atomic_load_n(&highPressure.value, __ATOMIC_RELAXED) != 0;
                            int maxWaits = PortStreamAudioYieldMaxWaits(AUDIO_YIELD_MAX_WAITS, pressured);
                            for (int waits = 0; waits < maxWaits && PortAudioStreamReading(); waits++)
                                svcSleepThread(AUDIO_YIELD_STEP_NS);
                        }
#endif
                    }
                    // PC succeeds when a read crosses the end
                    if (total != bytes && !error && total)
                        memset((char *)buffer + total, 0, bytes - total);
                    else if (total != bytes && !error) {
                        error = CDSTREAM_STATUS_READ_ERROR;
                        PortDiagFailure("cd read past end", name, 0);
                    }
                }
            }
            ReleaseImageFile();
        }
        PortCountersStream(total, readStart);
        PortThreadsBusy(PORT_THREAD_READER, readStart);

        LightLock_Lock(&lock);
        channel.error = error;
        channel.size = 0;
        channel.loading = false;
        readerBusy = false;
        queueFirst = (queueFirst + 1) % (numChannels + 1);
        CondVar_Broadcast(&done);
    }
    LightLock_Unlock(&lock);
    PortMemoryWorkerStackLeave(&readerWatermark);
}

bool ValidChannel(int cid)
{
    return cid >= 0 && cid < numChannels;
}

u64 TicksToUs(u64 ticks)
{
    return (ticks / (u64)SYSCLOCK_ARM11) * 1000000ULL +
           ((ticks % (u64)SYSCLOCK_ARM11) * 1000000ULL) / (u64)SYSCLOCK_ARM11;
}

bool SeekImage(FILE *file, unsigned int sector)
{
    unsigned long long offset = (unsigned long long)sector * CDSTREAM_SECTOR_SIZE;
    if (offset <= 0x40000000ull)
        return fseek(file, (long)offset, SEEK_SET) == 0;
    if (fseek(file, 0, SEEK_SET) != 0)
        return false;
    unsigned long long remaining = offset;
    while (remaining) {
        long step = remaining > 0x40000000ull ? 0x40000000 : (long)remaining;
        if (fseek(file, step, SEEK_CUR) != 0)
            return false;
        remaining -= (unsigned long)step;
    }
    return true;
}

}  // namespace

int32 GetGTA3ImgSize()
{
    return (int32)gta3ImgSizeBytes;
}

void CdStreamInit(int count)
{
    if (count <= 0 || numChannels)
        return;
    for (int i = 0; i < MAX_CDIMAGES; i++) {
        imageFiles[i] = NULL;
        imagePaths[i][0] = '\0';
        imageLru[i] = 0;
        gCdImageNames[i][0] = '\0';
    }
    openImageCount = 0;
    lruCounter = 0;
    gta3ImgSizeBytes = 0;
    activeReaderImage = -1;
    numChannels = count < MAX_STREAM_CHANNELS ? count : MAX_STREAM_CHANNELS;
    memset(channels, 0, sizeof(channels));
    queueFirst = queueLast = 0;
    readerStopping = false;
    readerPaused = false;
    readerBusy = false;
    __atomic_store_n(&highPressure.value, 0, __ATOMIC_RELAXED);
    LightLock_Init(&lock);
    CondVar_Init(&queued);
    CondVar_Init(&done);
    bool stackReserved = PortMemoryWorkerStackAlloc(GTASA_3DS_WORKER_STACK_SIZE) != 0;
    if (stackReserved)
        PortMemoryWorkerStackPrepare(&readerWatermark, GTASA_3DS_WORKER_STACK_SIZE);
    reader = stackReserved ? PortThreadCreate(PORT_THREAD_READER, ReaderMain, NULL, GTASA_3DS_WORKER_STACK_SIZE,
                                              READER_PRIORITY, false, &readerWatermark)
                           : NULL;
    readerRunning = reader != NULL;
    if (!readerRunning) {
        PortMemoryWorkerStackCancel(&readerWatermark);
        if (stackReserved)
            PortMemoryWorkerStackFree(GTASA_3DS_WORKER_STACK_SIZE);
        numChannels = 0;
    }
}

void CdStreamShutdown()
{
    if (readerRunning) {
        // Capture kernel handle while running because threadGetHandle fails after exit.
        Handle readerHandle = threadGetHandle(reader);
        LightLock_Lock(&lock);
        readerStopping = true;
        CondVar_Broadcast(&queued);
        LightLock_Unlock(&lock);
        PortThreadFreeEnded(reader, readerHandle);
        PortMemoryWorkerStackFree(GTASA_3DS_WORKER_STACK_SIZE);
        readerRunning = false;
        reader = NULL;
    }
    CdStreamRemoveImages();
    numChannels = 0;
}

int CdStreamOpen(const char *filename, bool)
{
    if (!filename || !filename[0]) {
        PortDiagFailure("cd open", filename ? filename : "", EINVAL);
        return -1;
    }
    std::string resolved = ResolvePath(filename);
    // Anchor relative paths to the current directory so later chdir calls stay valid.
    if (!resolved.empty() && !strchr(resolved.c_str(), ':') && resolved[0] != '/') {
        char cwd[512];
        if (getcwd(cwd, sizeof(cwd)) != NULL && cwd[0] != '\0') {
            size_t len = strlen(cwd);
            if (cwd[len - 1] == '/')
                resolved = std::string(cwd) + resolved;
            else
                resolved = std::string(cwd) + "/" + resolved;
        }
    }
    if (resolved.empty() || resolved.size() >= sizeof(imagePaths[0])) {
        PortDiagFailure("cd open", filename, resolved.empty() ? EINVAL : ENAMETOOLONG);
        return -1;
    }

    LightLock_Lock(&filesLock);
    int i;
    for (i = 0; i < MAX_CDIMAGES; i++)
        if (imagePaths[i][0] == '\0')
            break;
    if (i == MAX_CDIMAGES) {
        LightLock_Unlock(&filesLock);
        return -1;
    }
    PortCdStreamDelegateReadFn delegate = FindDelegateLocked(filename, resolved.c_str());
    if (delegate) {
        imageFiles[i] = NULL;
        imageDelegates[i] = delegate;
        memcpy(imagePaths[i], resolved.c_str(), resolved.size() + 1);
        imageLru[i] = 0;
        strncpy(gCdImageNames[i], filename, sizeof(gCdImageNames[i]) - 1);
        gCdImageNames[i][sizeof(gCdImageNames[i]) - 1] = '\0';
        LightLock_Unlock(&filesLock);
        return i << CDSTREAM_IMAGE_SHIFT;
    }
    while (openImageCount >= MAX_OPEN_IMAGES) {
        if (!EvictLruImage(-1))
            break;
    }
    FILE *file = gtasa_fopen(resolved.c_str(), "rb");
    if (!file) {
        int err = errno;
        LightLock_Unlock(&filesLock);
        PortDiagFailure("cd open", filename, err);
        return -1;
    }
    // Disable stdio buffering so sector reads issue one aligned card transfer.
    setvbuf(file, NULL, _IONBF, 0);
    if (i == 0) {
        struct stat info;
        gta3ImgSizeBytes = fstat(fileno(file), &info) == 0 ? (uint32_t)info.st_size : 0;
    }
    imageFiles[i] = file;
    imageDelegates[i] = NULL;
    memcpy(imagePaths[i], resolved.c_str(), resolved.size() + 1);
    imageLru[i] = ++lruCounter;
    openImageCount++;
    strncpy(gCdImageNames[i], filename, sizeof(gCdImageNames[i]) - 1);
    gCdImageNames[i][sizeof(gCdImageNames[i]) - 1] = '\0';
    LightLock_Unlock(&filesLock);
    return i << CDSTREAM_IMAGE_SHIFT;
}

int CdStreamRead(int cid, void *buffer, unsigned int posn, unsigned int size)
{
    lastPosnRead = posn + size;
    if (!ValidChannel(cid) || !buffer || !size)
        return 0;
    int image = posn >> CDSTREAM_IMAGE_SHIFT;
    if (image < 0 || image >= MAX_CDIMAGES)
        return 0;
    LightLock_Lock(&lock);
    Channel &channel = channels[cid];
    if (channel.size || channel.loading) {
        LightLock_Unlock(&lock);
        return 0;
    }
    channel.image = image;
    channel.error = 0;
    channel.posn = posn & CDSTREAM_SECTOR_MASK;
    channel.size = size;
    channel.buffer = buffer;
    queue[queueLast] = cid;
    queueLast = (queueLast + 1) % (numChannels + 1);
    CondVar_Signal(&queued);
    // Repeatable runs block until the read finishes to avoid timing variance.
    if (PortRepeatable())
        while (channel.size || channel.loading)
            CondVar_Wait(&done, &lock);
    LightLock_Unlock(&lock);
    return 1;
}

int CdStreamGetStatus(int cid)
{
    if (!ValidChannel(cid))
        return CDSTREAM_STATUS_READ_ERROR;
    int status = 0;
    LightLock_Lock(&lock);
    Channel &channel = channels[cid];
    if (channel.loading)
        status = CDSTREAM_STATUS_READING;
    else if (channel.size)
        status = CDSTREAM_STATUS_QUEUED;
    else if (channel.error) {
        status = channel.error;
        channel.error = 0;
    }
    LightLock_Unlock(&lock);
    return status;
}

int CdStreamGetLastPosn()
{
    return lastPosnRead;
}

int CdStreamSync(int cid)
{
    if (!ValidChannel(cid))
        return CDSTREAM_STATUS_READ_ERROR;
    LightLock_Lock(&lock);
    Channel &channel = channels[cid];
    // Record main-thread time spent waiting for the background stream reader.
    unsigned long long waitStart = channel.size ? PortStartupNow() : 0;
    while (channel.size)
        CondVar_Wait(&done, &lock);
    if (waitStart)
        PortStartupWaited(PORT_STARTUP_WAIT_READER, PortStartupNow() - waitStart);
    channel.loading = false;
    int error = channel.error;
    LightLock_Unlock(&lock);
    return error;
}

int CdStreamWait(int cid, unsigned int microseconds)
{
    if (!ValidChannel(cid))
        return 1;
    LightLock_Lock(&lock);
    Channel &channel = channels[cid];
    if ((channel.size || channel.loading) && microseconds > 0) {
        u64 startTick = svcGetSystemTick();
        while (channel.size || channel.loading) {
            u64 elapsedUs = TicksToUs(svcGetSystemTick() - startTick);
            if (elapsedUs >= (u64)microseconds)
                break;
            s64 remainingNs = (s64)(((u64)microseconds - elapsedUs) * 1000ULL);
            if (CondVar_WaitTimeout(&done, &lock, remainingNs) != 0)
                break;
        }
    }
    int ended = !channel.size && !channel.loading ? 1 : 0;
    LightLock_Unlock(&lock);
    return ended;
}

void CdStreamRemoveImages()
{
    for (int i = 0; i < numChannels; i++)
        CdStreamSync(i);
    LightLock_Lock(&filesLock);
    for (int i = 0; i < MAX_CDIMAGES; i++) {
        if (imageFiles[i])
            fclose(imageFiles[i]);
        imageFiles[i] = NULL;
        imageDelegates[i] = NULL;
        imagePaths[i][0] = '\0';
        imageLru[i] = 0;
        gCdImageNames[i][0] = '\0';
    }
    openImageCount = 0;
    lruCounter = 0;
    gta3ImgSizeBytes = 0;
    activeReaderImage = -1;
    LightLock_Unlock(&filesLock);
}

void PortCdStreamRegisterDelegate(const char *path, PortCdStreamDelegateReadFn readFn)
{
    if (!path || !path[0] || !readFn)
        return;
    size_t len = strlen(path);
    if (len >= sizeof(delegates[0].path))
        return;
    LightLock_Lock(&filesLock);
    for (int d = 0; d < delegateCount; d++) {
        if (strcmp(delegates[d].path, path) == 0) {
            delegates[d].readFn = readFn;
            LightLock_Unlock(&filesLock);
            return;
        }
    }
    if (delegateCount < MAX_DELEGATES) {
        memcpy(delegates[delegateCount].path, path, len + 1);
        delegates[delegateCount].readFn = readFn;
        delegateCount++;
    }
    LightLock_Unlock(&filesLock);
}

void PortCdStreamClearDelegates()
{
    LightLock_Lock(&filesLock);
    delegateCount = 0;
    memset(delegates, 0, sizeof(delegates));
    for (int i = 0; i < MAX_CDIMAGES; i++)
        imageDelegates[i] = NULL;
    LightLock_Unlock(&filesLock);
}

void PortCdStreamSuspend()
{
    if (!readerRunning)
        return;
    LightLock_Lock(&lock);
    readerPaused = true;
    CondVar_Broadcast(&queued);
    const u64 started = svcGetSystemTick();
    while (readerBusy) {
        u64 elapsedUs = TicksToUs(svcGetSystemTick() - started);
        if (elapsedUs >= 1000000ULL)
            break;
        s64 remainingNs = (s64)((1000000ULL - elapsedUs) * 1000ULL);
        if (CondVar_WaitTimeout(&done, &lock, remainingNs) != 0)
            break;
    }
    LightLock_Unlock(&lock);
}

void PortCdStreamResume()
{
    if (!readerRunning)
        return;
    LightLock_Lock(&lock);
    readerPaused = false;
    CondVar_Broadcast(&queued);
    LightLock_Unlock(&lock);
}

int PortCdStreamOpenCount()
{
    LightLock_Lock(&filesLock);
    int count = openImageCount;
    LightLock_Unlock(&filesLock);
    return count;
}

bool PortCdStreamIsOpen(int slot)
{
    if (slot < 0 || slot >= MAX_CDIMAGES)
        return false;
    LightLock_Lock(&filesLock);
    bool open = imageFiles[slot] != NULL;
    LightLock_Unlock(&filesLock);
    return open;
}

void PortCdStreamSetHighPressure(bool high)
{
    int next = high ? 1 : 0;
    if (__atomic_load_n(&highPressure.value, __ATOMIC_RELAXED) == next)
        return;
    __atomic_store_n(&highPressure.value, next, __ATOMIC_RELAXED);
}

bool PortCdStreamIsReady(int cid)
{
    if (!ValidChannel(cid))
        return false;
    LightLock_Lock(&lock);
    const Channel &channel = channels[cid];
    bool ready = !channel.loading && channel.size == 0;
    LightLock_Unlock(&lock);
    return ready;
}
