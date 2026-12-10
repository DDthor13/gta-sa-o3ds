#include <3ds.h>

#include "platform/platform.h"
#include "counters_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "repeatable_3ds.h"
#include "startup_3ds.h"
#include "threads_3ds.h"
#include "IOP/cdstream/CdStream.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

char gCdImageNames[MAX_CDIMAGES][64];

namespace {

struct Channel {
    unsigned int posn;
    unsigned int size;
    void *buffer;
    FILE *file;
    bool loading;
    int error;
};

const int MAX_STREAM_CHANNELS = 5;
// Above the 0x30 main thread
const int READER_PRIORITY = 0x2f;

FILE *imageFiles[MAX_CDIMAGES];
int numChannels;
Channel channels[MAX_STREAM_CHANNELS];
int lastPosnRead;
Thread reader;
bool readerRunning;
bool readerStopping;
LightLock lock;
CondVar queued;
CondVar done;
int queue[MAX_STREAM_CHANNELS + 1];
int queueFirst, queueLast;
PortWorkerStackWatermark readerWatermark;

bool SeekImage(FILE *file, unsigned int sector);

const char *ImageName(FILE *file)
{
    for (int i = 0; i < MAX_CDIMAGES; i++)
        if (imageFiles[i] == file)
            return gCdImageNames[i];
    return "<unknown>";
}

void ReaderMain(void *)
{
    LightLock_Lock(&lock);
    for (;;) {
        while (queueFirst == queueLast && !readerStopping)
            CondVar_Wait(&queued, &lock);
        if (readerStopping && queueFirst == queueLast)
            break;
        Channel &channel = channels[queue[queueFirst]];
        channel.loading = true;
        FILE *file = channel.file;
        void *buffer = channel.buffer;
        size_t bytes = (size_t)channel.size * CDSTREAM_SECTOR_SIZE;
        unsigned int position = channel.posn;
        LightLock_Unlock(&lock);

        int error = 0;
        size_t total = 0;
        // task-8.9: superseded, counted as main-thread overhead
        // unsigned long long readStart = PortCountersNow();
        unsigned long long readStart = PortThreadsNow();
        if (!file) {
            error = CDSTREAM_STATUS_READ_ERROR;
            PortDiagFailure("cd read", "<no image>", 0);
        } else if (!SeekImage(file, position)) {
            error = CDSTREAM_STATUS_READ_ERROR;
            PortDiagFailure("cd seek", ImageName(file), errno);
        } else {
            while (total < bytes) {
                size_t got = fread((char *)buffer + total, 1, bytes - total, file);
                if (!got) {
                    if (ferror(file)) {
                        error = CDSTREAM_STATUS_READ_ERROR;
                        PortDiagFailure("cd read", ImageName(file), errno);
                    }
                    break;
                }
                total += got;
            }
            // task-31: superseded error for reads crossing the end.
            // if (total != bytes && !error) {
            //     error = CDSTREAM_STATUS_READ_ERROR;
            //     PortDiagFailure("cd short read", ImageName(file), 0);
            // }
            // PC succeeds when a read crosses the end
            if (total != bytes && !error && total)
                memset((char *)buffer + total, 0, bytes - total);
            else if (total != bytes && !error) {
                error = CDSTREAM_STATUS_READ_ERROR;
                PortDiagFailure("cd read past end", ImageName(file), 0);
            }
        }
        PortCountersStream(total, readStart);
        PortThreadsBusy(PORT_THREAD_READER, readStart);

        LightLock_Lock(&lock);
        channel.error = error;
        channel.size = 0;
        channel.loading = false;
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

bool SeekImage(FILE *file, unsigned int sector)
{
    if (fseek(file, 0, SEEK_SET) != 0)
        return false;
    unsigned long long remaining = (unsigned long long)sector * CDSTREAM_SECTOR_SIZE;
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
    struct stat info;
    if (!imageFiles[0] || fstat(fileno(imageFiles[0]), &info) != 0)
        return 0;
    return (int32)(uint32)info.st_size;
}

void CdStreamInit(int count)
{
    if (count <= 0 || numChannels)
        return;
    for (int i = 0; i < MAX_CDIMAGES; i++) {
        imageFiles[i] = NULL;
        gCdImageNames[i][0] = '\0';
    }
    numChannels = count < MAX_STREAM_CHANNELS ? count : MAX_STREAM_CHANNELS;
    memset(channels, 0, sizeof(channels));
    queueFirst = queueLast = 0;
    readerStopping = false;
    LightLock_Init(&lock);
    CondVar_Init(&queued);
    CondVar_Init(&done);
    bool stackReserved = PortMemoryWorkerStackAlloc(GTASA_3DS_WORKER_STACK_SIZE) != 0;
    if (stackReserved)
        PortMemoryWorkerStackPrepare(&readerWatermark, GTASA_3DS_WORKER_STACK_SIZE);
    // task-31: superseded below-main reader priority.
    // reader = stackReserved ? threadCreate(ReaderMain, NULL, GTASA_3DS_WORKER_STACK_SIZE, 0x31, -2, false) : NULL;
    // task-8.9: superseded, default core only
    // reader = stackReserved
    //              ? threadCreate(ReaderMain, NULL, GTASA_3DS_WORKER_STACK_SIZE, READER_PRIORITY, -2, false)
    //              : NULL;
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
        // task-6.66: taken while the reader still runs
        Handle readerHandle = threadGetHandle(reader);
        LightLock_Lock(&lock);
        readerStopping = true;
        CondVar_Broadcast(&queued);
        LightLock_Unlock(&lock);
        // task-6.66: superseded, freed before the kernel exit
        // threadJoin(reader, U64_MAX);
        // threadFree(reader);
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
    int i;
    for (i = 0; i < MAX_CDIMAGES; i++)
        if (!imageFiles[i])
            break;
    if (i == MAX_CDIMAGES)
        return 0;
    // task-6.91: superseded, resolved twice before the open
    // FILE *file = gtasa_fopen(ResolvePath(filename).c_str(), "rb");
    FILE *file = gtasa_fopen(filename, "rb");
    if (!file) {
        PortDiagFailure("cd open", filename, errno);
        return 0;
    }
    imageFiles[i] = file;
    strncpy(gCdImageNames[i], filename, sizeof(gCdImageNames[i]) - 1);
    gCdImageNames[i][sizeof(gCdImageNames[i]) - 1] = '\0';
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
    channel.file = imageFiles[image];
    channel.error = 0;
    channel.posn = posn & CDSTREAM_SECTOR_MASK;
    channel.size = size;
    channel.buffer = buffer;
    queue[queueLast] = cid;
    queueLast = (queueLast + 1) % (numChannels + 1);
    CondVar_Signal(&queued);
    // task-8.16: repeatable runs complete the read here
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
    // task-6.91: main thread time waiting for reads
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

void CdStreamRemoveImages()
{
    for (int i = 0; i < numChannels; i++)
        CdStreamSync(i);
    for (int i = 0; i < MAX_CDIMAGES; i++) {
        if (imageFiles[i])
            fclose(imageFiles[i]);
        imageFiles[i] = NULL;
        gCdImageNames[i][0] = '\0';
    }
}
