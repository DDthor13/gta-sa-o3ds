#include "sound_dump_3ds.h"

#include <3ds.h>

#include "threads_3ds.h"

namespace {

// Writer stack and priority match the log worker, below the mixer and stream threads.
const size_t WRITER_STACK_BYTES = 16 * 1024;
const int WRITER_PRIORITY = 0x32;
const s64 WRITER_WAIT_NS = 50000000LL;

PortSoundDumpQueue queue;
FILE *dumpFile;
uint32_t dumpFrames;
bool dumpOk;
Thread writerThread;
LightEvent writerWake;
PortWorkerStackWatermark writerWatermark;
// Mixer handshake: a block is copied only while active, and pushing covers the copy.
bool active;
bool pushing;
bool writerQuit;

void WriterMain(void *)
{
    for (;;) {
        // Read the quit flag first so the last pass sees every queued block.
        bool last = __atomic_load_n(&writerQuit, __ATOMIC_ACQUIRE);
        if (dumpOk)
            dumpOk = PortSoundDumpDrain(&queue, dumpFile, &dumpFrames);
        if (last)
            break;
        LightEvent_WaitTimeout(&writerWake, WRITER_WAIT_NS);
    }
    PortMemoryWorkerStackLeave(&writerWatermark);
}

// Create the writer beside the disc reader, falling back to the default core.
bool StartWriter()
{
    if (!PortMemoryWorkerStackAlloc(WRITER_STACK_BYTES))
        return false;
    int core = PortThreadCore(PORT_THREAD_READER);
    PortMemoryWorkerStackPrepare(&writerWatermark, WRITER_STACK_BYTES);
    writerThread = threadCreate(WriterMain, NULL, WRITER_STACK_BYTES, WRITER_PRIORITY, core > 0 ? core : -2, false);
    if (!writerThread && core > 0) {
        PortMemoryWorkerStackPrepare(&writerWatermark, WRITER_STACK_BYTES);
        writerThread = threadCreate(WriterMain, NULL, WRITER_STACK_BYTES, WRITER_PRIORITY, -2, false);
    }
    if (writerThread)
        return true;
    PortMemoryWorkerStackCancel(&writerWatermark);
    PortMemoryWorkerStackFree(WRITER_STACK_BYTES);
    return false;
}

}  // namespace

bool PortSoundDumpOpen(const char *path)
{
    if (dumpFile)
        return false;
    dumpFile = fopen(path, "wb");
    if (!dumpFile)
        return false;
    PortSoundDumpReset(&queue);
    dumpFrames = 0;
    dumpOk = PortSoundDumpWriteHeader(dumpFile, (uint32_t)NDSP_SAMPLE_RATE, 0);
    writerQuit = false;
    LightEvent_Init(&writerWake, RESET_ONESHOT);
    if (!dumpOk || !StartWriter()) {
        fclose(dumpFile);
        dumpFile = NULL;
        return false;
    }
    return true;
}

void PortSoundDumpStart()
{
    __atomic_store_n(&active, true, __ATOMIC_SEQ_CST);
}

bool PortSoundDumpStop(PortSoundDumpResult *result)
{
    if (!dumpFile)
        return false;
    __atomic_store_n(&active, false, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&pushing, __ATOMIC_SEQ_CST))
        svcSleepThread(1000000LL);
    // Take the kernel handle while the writer runs; it is gone once it ends.
    Handle handle = threadGetHandle(writerThread);
    __atomic_store_n(&writerQuit, true, __ATOMIC_RELEASE);
    LightEvent_Signal(&writerWake);
    PortThreadFreeEnded(writerThread, handle);
    writerThread = NULL;
    PortMemoryWorkerStackFree(WRITER_STACK_BYTES);
    // Close the file whatever the header write returned.
    bool ok = PortSoundDumpWriteHeader(dumpFile, (uint32_t)NDSP_SAMPLE_RATE, dumpFrames);
    ok = fclose(dumpFile) == 0 && ok;
    dumpFile = NULL;
    result->frames = dumpFrames;
    result->dropped = queue.dropped;
    result->ok = dumpOk && ok;
    return true;
}

void PortSoundDumpBlock(const short *block)
{
    __atomic_store_n(&pushing, true, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&active, __ATOMIC_SEQ_CST))
        PortSoundDumpPush(&queue, block);
    __atomic_store_n(&pushing, false, __ATOMIC_SEQ_CST);
}
