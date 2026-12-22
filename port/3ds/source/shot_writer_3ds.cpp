#include "shot_writer_3ds.h"

#include <3ds.h>

#include <stdio.h>
#include <sys/stat.h>

#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "render_3ds.h"
#include "screen_grab_3ds.h"
#include "threads_3ds.h"

namespace {

const char DIRECTORY[] = "sdmc:/3ds/gtasa/user/Shots";
// Below the disc reader, stream and log threads that share the core.
const int WRITER_PRIORITY = 0x34;
const size_t WRITER_STACK_BYTES = 16 * 1024;
// Native frames at their largest: 800x240 BGR8 above, 320x240 RGB565 below.
const size_t TOP_BYTES = 800 * 240 * 3;
const size_t BOTTOM_BYTES = 320 * 240 * 2;
// Whole-block writes replace the C library's 1 KiB ones.
const size_t FILE_BUFFER_BYTES = 64 * 1024;

struct Frame {
    unsigned char *pixels;
    char path[96];
    int fbWidth, fbHeight;
    // Copied by the main thread, then written by the writer
    bool copied, written;
};

unsigned char *storage;
Frame top, bottom;
char shotLabel[32];
u64 writeTicks;
// A pair was taken and its result is not logged yet.
bool pending;

Thread writerThread;
int writerCore;
bool writerQuit;
bool writerDone;
LightEvent writerWake, writerIdle;
PortWorkerStackWatermark writerWatermark;

unsigned Microseconds(u64 ticks)
{
    return (unsigned)(ticks / (SYSCLOCK_ARM11 / 1000000));
}

bool WriteFrame(const Frame &frame, bool rgb565, int width)
{
    if (!frame.copied)
        return false;
    FILE *file = fopen(frame.path, "wb");
    if (!file)
        return false;
    setvbuf(file, (char *)storage + TOP_BYTES + BOTTOM_BYTES, _IOFBF, FILE_BUFFER_BYTES);
    bool ok = PortScreenGrabWriteBmp(file, frame.pixels, rgb565, frame.fbWidth, frame.fbHeight, width, 240);
    return fclose(file) == 0 && ok;
}

void WritePair()
{
    u64 start = svcGetSystemTick();
    mkdir(DIRECTORY, 0777);
    top.written = WriteFrame(top, false, 400);
    bottom.written = WriteFrame(bottom, true, 320);
    writeTicks = svcGetSystemTick() - start;
}

void WriterMain(void *)
{
    for (;;) {
        LightEvent_Wait(&writerWake);
        if (__atomic_load_n(&writerQuit, __ATOMIC_ACQUIRE))
            break;
        WritePair();
        __atomic_store_n(&writerDone, true, __ATOMIC_RELEASE);
        LightEvent_Signal(&writerIdle);
    }
    PortMemoryWorkerStackLeave(&writerWatermark);
}

// Create the writer beside the disc reader or on core 2, never on core 0.
bool StartWriter()
{
    if (writerThread)
        return true;
    int core = PortThreadCore(PORT_THREAD_READER);
    if (core != 1 && core != 2)
        return false;
    if (!PortMemoryWorkerStackAlloc(WRITER_STACK_BYTES))
        return false;
    writerQuit = false;
    LightEvent_Init(&writerWake, RESET_ONESHOT);
    LightEvent_Init(&writerIdle, RESET_ONESHOT);
    for (; !writerThread && core <= 2; core++) {
        PortMemoryWorkerStackPrepare(&writerWatermark, WRITER_STACK_BYTES);
        writerThread = threadCreate(WriterMain, NULL, WRITER_STACK_BYTES, WRITER_PRIORITY, core, false);
        writerCore = core;
    }
    if (writerThread)
        return true;
    PortMemoryWorkerStackCancel(&writerWatermark);
    PortMemoryWorkerStackFree(WRITER_STACK_BYTES);
    return false;
}

// Wait for the pending pair and log how it was written.
void Finish()
{
    if (!pending)
        return;
    while (!__atomic_load_n(&writerDone, __ATOMIC_ACQUIRE))
        LightEvent_Wait(&writerIdle);
    pending = false;
    char detail[96];
    snprintf(detail, sizeof(detail), "%s top=%d bottom=%d write=%uus core=%d", shotLabel, top.written ? 1 : 0,
             bottom.written ? 1 : 0, Microseconds(writeTicks), writerCore);
    PortDiagEvent("test input: shot saved", detail);
}

}  // namespace

void PortShotTake(const char *name, const char *label)
{
    u64 start = svcGetSystemTick();
    Finish();
    u64 waited = svcGetSystemTick() - start;
    // Taken once and kept, so only scripts with pictures pay for it.
    if (!storage)
        storage = (unsigned char *)linearAlloc(TOP_BYTES + BOTTOM_BYTES + FILE_BUFFER_BYTES);
    top.copied = bottom.copied = false;
    if (storage) {
        top.pixels = storage;
        bottom.pixels = storage + TOP_BYTES;
        snprintf(shotLabel, sizeof(shotLabel), "%s", label);
        snprintf(top.path, sizeof(top.path), "%s/%s-%s-top.bmp", DIRECTORY, name, label);
        snprintf(bottom.path, sizeof(bottom.path), "%s/%s-%s-bottom.bmp", DIRECTORY, name, label);
        top.copied = PortRenderCopyTopFrame(top.pixels, TOP_BYTES, &top.fbWidth, &top.fbHeight);
        bottom.copied = PortRenderCopyBottomFrame(bottom.pixels, BOTTOM_BYTES, &bottom.fbWidth, &bottom.fbHeight);
    }
    if (top.copied || bottom.copied) {
        pending = true;
        writerDone = false;
        if (StartWriter()) {
            LightEvent_Signal(&writerWake);
        } else {
            writerCore = 0;
            WritePair();
            writerDone = true;
        }
    }
    char detail[96];
    snprintf(detail, sizeof(detail), "%s top=%d bottom=%d step=%uus waited=%uus", label, top.copied ? 1 : 0,
             bottom.copied ? 1 : 0, Microseconds(svcGetSystemTick() - start), Microseconds(waited));
    PortDiagEvent("test input: shot", detail);
}

void PortShotPoll()
{
    if (pending && __atomic_load_n(&writerDone, __ATOMIC_ACQUIRE))
        Finish();
}

void PortShotShutdown()
{
    Finish();
    if (writerThread) {
        // Take the kernel handle while the writer runs; it is gone once it ends.
        Handle handle = threadGetHandle(writerThread);
        __atomic_store_n(&writerQuit, true, __ATOMIC_RELEASE);
        LightEvent_Signal(&writerWake);
        PortThreadFreeEnded(writerThread, handle);
        writerThread = NULL;
        PortMemoryWorkerStackFree(WRITER_STACK_BYTES);
    }
    if (storage) {
        linearFree(storage);
        storage = NULL;
    }
}
