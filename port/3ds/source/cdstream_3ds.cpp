#include <3ds.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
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

FILE *imageFiles[MAX_CDIMAGES];
int numChannels;
Channel *channels;
int lastPosnRead;
Thread reader;
bool readerRunning;
bool readerStopping;
LightLock lock;
CondVar queued;
CondVar done;
int *queue;
int queueFirst, queueLast;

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
    PortWorkerStackWatermark watermark;
    PortMemoryWorkerStackEnter(&watermark, GTASA_3DS_WORKER_STACK_SIZE);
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
            if (total != bytes && !error)
                PortDiagFailure("cd short read", ImageName(file), 0);
        }

        LightLock_Lock(&lock);
        channel.error = error;
        channel.size = 0;
        channel.loading = false;
        queueFirst = (queueFirst + 1) % (numChannels + 1);
        CondVar_Broadcast(&done);
    }
    LightLock_Unlock(&lock);
    PortMemoryWorkerStackLeave(&watermark);
}

bool ValidChannel(int cid)
{
    return channels && cid >= 0 && cid < numChannels;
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
    if (count <= 0 || channels)
        return;
    for (int i = 0; i < MAX_CDIMAGES; i++) {
        imageFiles[i] = NULL;
        gCdImageNames[i][0] = '\0';
    }
    numChannels = count;
    channels = new Channel[count];
    memset(channels, 0, sizeof(Channel) * count);
    queue = new int[count + 1];
    queueFirst = queueLast = 0;
    readerStopping = false;
    LightLock_Init(&lock);
    CondVar_Init(&queued);
    CondVar_Init(&done);
    bool stackReserved = PortMemoryWorkerStackAlloc(GTASA_3DS_WORKER_STACK_SIZE) != 0;
    reader = stackReserved ? threadCreate(ReaderMain, NULL, GTASA_3DS_WORKER_STACK_SIZE, 0x31, -2, false) : NULL;
    readerRunning = reader != NULL;
    if (!readerRunning) {
        if (stackReserved)
            PortMemoryWorkerStackFree(GTASA_3DS_WORKER_STACK_SIZE);
        delete[] queue;
        delete[] channels;
        queue = NULL;
        channels = NULL;
        numChannels = 0;
    }
}

void CdStreamShutdown()
{
    if (readerRunning) {
        LightLock_Lock(&lock);
        readerStopping = true;
        CondVar_Broadcast(&queued);
        LightLock_Unlock(&lock);
        threadJoin(reader, U64_MAX);
        threadFree(reader);
        PortMemoryWorkerStackFree(GTASA_3DS_WORKER_STACK_SIZE);
        readerRunning = false;
        reader = NULL;
    }
    CdStreamRemoveImages();
    delete[] queue;
    delete[] channels;
    queue = NULL;
    channels = NULL;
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
    FILE *file = gtasa_fopen(ResolvePath(filename).c_str(), "rb");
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
    while (channel.size)
        CondVar_Wait(&done, &lock);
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
