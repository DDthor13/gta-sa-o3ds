// task-7.6: audio output and stream stats
#include <3ds.h>
#include <dsound.h>

#include "Audio/AEAudioHardware.h"
#include "Audio/AEAudioUtility.h"
#include "Audio/AESmoothFadeThread.h"
#include "Audio/AEStreamingChannel.h"
#include "Audio/AEStreamingDecoder.h"
#include "audio_stats_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "threads_3ds.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CAEAudioHardware AEAudioHardware;
CAESmoothFadeThread AESmoothFadeThread;

struct Thread_tag {
    pthread_t thread;
    ThreadFunc entry;
    void *arg;
};

namespace {

const u64 TICKS_PER_US = SYSCLOCK_ARM11 / 1000000ULL;
int failures;
volatile u64 fakeTick;
uint64 fakeTimeMs;
Result fakeNdspInitResult;
ndspAuxCallback activeCallback;
void *activeCallbackData;
ndspWaveBuf *queuedBufs[GTASA_3DS_AUDIO_OUTPUT_BUFFERS];
unsigned int queuedCount;
u64 flushTickCost;
pthread_mutex_t ndspMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t eventMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t eventCond = PTHREAD_COND_INITIALIZER;
pthread_cond_t wakeCountCond = PTHREAD_COND_INITIALIZER;
unsigned int ndspAdds;
unsigned int silentMixTicks;
unsigned int reportCount;
char lastReportEvent[64];
char lastReportDetail[256];

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void ResetHostStubs(Result ndspResult)
{
    pthread_mutex_lock(&ndspMutex);
    fakeNdspInitResult = ndspResult;
    activeCallback = NULL;
    activeCallbackData = NULL;
    memset(queuedBufs, 0, sizeof(queuedBufs));
    queuedCount = 0;
    ndspAdds = 0;
    silentMixTicks = 0;
    flushTickCost = 0;
    reportCount = 0;
    lastReportEvent[0] = 0;
    lastReportDetail[0] = 0;
    fakeTick = 100000ULL * TICKS_PER_US;
    fakeTimeMs = 1000;
    pthread_mutex_unlock(&ndspMutex);
}

void WaitForNdspAdds(unsigned int target)
{
    pthread_mutex_lock(&ndspMutex);
    while (ndspAdds < target)
        pthread_cond_wait(&wakeCountCond, &ndspMutex);
    pthread_mutex_unlock(&ndspMutex);
}

void WaitForSilentMixes(unsigned int target)
{
    pthread_mutex_lock(&ndspMutex);
    while (silentMixTicks < target)
        pthread_cond_wait(&wakeCountCond, &ndspMutex);
    pthread_mutex_unlock(&ndspMutex);
}

void *ThreadStart(void *raw)
{
    Thread_tag *t = (Thread_tag *)raw;
    t->entry(t->arg);
    return NULL;
}

class TimedDecoder : public CAEStreamingDecoder {
    int id;
    unsigned long remaining;
    u64 decodeTicks;

public:
    TimedDecoder(int trackId, unsigned long bytes, u64 ticksPerCall)
        : CAEStreamingDecoder(NULL), id(trackId), remaining(bytes), decodeTicks(ticksPerCall)
    {
    }
    bool Initialise() { return true; }
    long FillBuffer(void *out, unsigned long wanted)
    {
        __atomic_add_fetch(&fakeTick, decodeTicks, __ATOMIC_RELAXED);
        unsigned long take = wanted < remaining ? wanted : remaining;
        if (take > 0)
            memset(out, 0x24, take);
        remaining -= take;
        return (long)take;
    }
    long GetStreamLengthMs() { return 10000; }
    long GetStreamPlayTimeMs() { return 0; }
    void SetCursor(unsigned long) {}
    long GetSampleRate() { return 48000; }
    int GetStreamID() { return id; }
};

void TestNormalAndOutputStarved()
{
    ResetHostStubs(0);
    // Prime fills all buffers without underrun
    flushTickCost = 100ULL * TICKS_PER_US;
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);
    CHECK(device != NULL);

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.active);
    CHECK(!snap.silentFallback);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerPasses == 1);
    CHECK(snap.mixerBlocks == GTASA_3DS_AUDIO_OUTPUT_BUFFERS);
    CHECK(snap.mixerMaxUs >= 350);
    CHECK(snap.streamStarved == 0);
    CHECK(reportCount == 0);

    // One drained buffer is not starved
    pthread_mutex_lock(&ndspMutex);
    unsigned int before = ndspAdds;
    flushTickCost = 250ULL * TICKS_PER_US;
    queuedBufs[0]->status = NDSP_WBUF_DONE;
    ndspAuxCallback cb = activeCallback;
    void *cbData = activeCallbackData;
    pthread_mutex_unlock(&ndspMutex);
    CHECK(cb != NULL);
    cb(cbData);
    WaitForNdspAdds(before + 1);

    PortAudioStatsGet(&snap);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerBlocks >= GTASA_3DS_AUDIO_OUTPUT_BUFFERS + 1);
    CHECK(snap.streamStarved == 0);

    // All drained buffers count one underrun
    pthread_mutex_lock(&ndspMutex);
    before = ndspAdds;
    flushTickCost = 500ULL * TICKS_PER_US;
    for (unsigned int i = 0; i < GTASA_3DS_AUDIO_OUTPUT_BUFFERS; i++)
        queuedBufs[i]->status = NDSP_WBUF_DONE;
    pthread_mutex_unlock(&ndspMutex);
    cb(cbData);
    WaitForNdspAdds(before + GTASA_3DS_AUDIO_OUTPUT_BUFFERS);

    PortAudioStatsGet(&snap);
    CHECK(snap.outputUnderruns == 1);
    CHECK(snap.mixerMaxUs >= 1900);
    CHECK(snap.streamStarved == 0);
    CHECK(reportCount == 0);

    device->Release();
    // Device close emits one bounded report
    CHECK(reportCount == 1);
    CHECK(strcmp(lastReportEvent, "audio stats") == 0);
    CHECK(strstr(lastReportDetail, "mode=ndsp") != NULL);
    CHECK(strstr(lastReportDetail, "ndspUnderruns=1") != NULL);
    CHECK(strstr(lastReportDetail, "streamStarved=0") != NULL);
}

void TestDecoderStarved()
{
    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);

    CAEStreamingChannel channel(device, 0);
    CHECK(channel.Initialise());

    // Half-slot tail starves on first refill
    TimedDecoder *decoder =
        new TimedDecoder(77, STREAM_SLOT_SIZE * 2 + STREAM_SLOT_SIZE / 2, 1200ULL * TICKS_PER_US);
    CHECK(channel.PrepareStream(decoder, 0, false) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();

    // Drive mixer until play cursor wraps slot 1
    for (int iter = 0; iter < 512; iter++) {
        channel.Service();
        if (channel.GetPlayTime() == STREAM_STATUS_STARVED)
            break;
        pthread_mutex_lock(&ndspMutex);
        unsigned int before = ndspAdds;
        queuedBufs[0]->status = NDSP_WBUF_DONE;
        ndspAuxCallback cb = activeCallback;
        void *cbData = activeCallbackData;
        pthread_mutex_unlock(&ndspMutex);
        cb(cbData);
        WaitForNdspAdds(before + 1);
    }

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.streamStarved == 1);
    CHECK(snap.streamRefills >= 1);
    CHECK(snap.streamShortRefills >= 1);
    CHECK(snap.streamRefillMaxUs >= 1100);

    PortAudioStatsReport();
    CHECK(strstr(lastReportDetail, "ndspUnderruns=0") != NULL);
    CHECK(strstr(lastReportDetail, "streamStarved=1") != NULL);

    channel.Stop();
    device->Release();
}

void TestSilentFallback()
{
    // Force ndspInit failure (0xd880a7fa)
    ResetHostStubs((Result)0xd880a7fa);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);
    CHECK(device != NULL);

    WaitForSilentMixes(3);

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.active);
    CHECK(snap.silentFallback);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerPasses >= 3);
    CHECK(snap.mixerBlocks >= 3);
    CHECK(snap.streamStarved == 0);

    // Silent mode never counts NDSP underruns
    PortAudioStatsOutputService(GTASA_3DS_AUDIO_OUTPUT_BUFFERS, GTASA_3DS_AUDIO_OUTPUT_BUFFERS,
                                GTASA_3DS_AUDIO_OUTPUT_BUFFERS, 777);
    PortAudioStatsGet(&snap);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerMaxUs >= 777);

    char small[24];
    PortAudioStatsFormat(small, sizeof(small));
    CHECK(strlen(small) < sizeof(small));

    device->Release();
    CHECK(reportCount == 1);
    CHECK(strstr(lastReportDetail, "mode=silent") != NULL);
    CHECK(strstr(lastReportDetail, "ndspUnderruns=0") != NULL);
}

}  // namespace

// Libctru, port, and Win32 stubs
extern "C" {
void LightLock_Init(LightLock *lock) { *lock = 0; }
void LightLock_Lock(LightLock *lock)
{
    while (__sync_lock_test_and_set(lock, 1)) {
    }
}
void LightLock_Unlock(LightLock *lock) { __sync_lock_release(lock); }
void LightEvent_Init(LightEvent *event, ResetType resetType)
{
    event->signaled = 0;
    event->resetType = resetType;
}
void LightEvent_Signal(LightEvent *event)
{
    pthread_mutex_lock(&eventMutex);
    event->signaled = 1;
    pthread_cond_broadcast(&eventCond);
    pthread_mutex_unlock(&eventMutex);
}
int LightEvent_WaitTimeout(LightEvent *event, s64)
{
    pthread_mutex_lock(&eventMutex);
    if (fakeNdspInitResult < 0) {
        int wasSignaled = event->signaled;
        event->signaled = 0;
        pthread_mutex_unlock(&eventMutex);
        pthread_mutex_lock(&ndspMutex);
        silentMixTicks++;
        pthread_cond_broadcast(&wakeCountCond);
        pthread_mutex_unlock(&ndspMutex);
        return wasSignaled ? 0 : 1;
    }
    while (!event->signaled)
        pthread_cond_wait(&eventCond, &eventMutex);
    event->signaled = 0;
    pthread_mutex_unlock(&eventMutex);
    return 0;
}
u64 svcGetSystemTick() { return __atomic_load_n(&fakeTick, __ATOMIC_RELAXED); }
Result ndspInit() { return fakeNdspInitResult; }
void ndspExit() {}
void ndspSetOutputMode(ndspOutputMode) {}
void ndspSetCallback(ndspAuxCallback callback, void *data)
{
    pthread_mutex_lock(&ndspMutex);
    activeCallback = callback;
    activeCallbackData = data;
    pthread_mutex_unlock(&ndspMutex);
}
void ndspChnSetInterp(int, ndspInterpType) {}
void ndspChnSetRate(int, float) {}
void ndspChnSetFormat(int, u16) {}
void ndspChnSetMix(int, float[12]) {}
void ndspChnWaveBufAdd(int, ndspWaveBuf *buf)
{
    pthread_mutex_lock(&ndspMutex);
    buf->status = NDSP_WBUF_QUEUED;
    bool found = false;
    for (unsigned int i = 0; i < queuedCount; i++) {
        if (queuedBufs[i] == buf)
            found = true;
    }
    if (!found && queuedCount < GTASA_3DS_AUDIO_OUTPUT_BUFFERS)
        queuedBufs[queuedCount++] = buf;
    ndspAdds++;
    pthread_cond_broadcast(&wakeCountCond);
    pthread_mutex_unlock(&ndspMutex);
}
void ndspChnWaveBufClear(int) {}
Result DSP_FlushDataCache(const void *, u32)
{
    if (flushTickCost)
        __atomic_add_fetch(&fakeTick, flushTickCost, __ATOMIC_RELAXED);
    return 0;
}
void *linearAlloc(size_t size) { return calloc(1, size); }
void linearFree(void *mem) { free(mem); }
Handle threadGetHandle(Thread) { return 1; }
int PortMemoryWorkerStackAlloc(size_t) { return 1; }
void PortMemoryWorkerStackFree(size_t) {}
void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *wm, size_t bytes)
{
    memset(wm, 0, sizeof(*wm));
    wm->measured = bytes;
}
void PortMemoryWorkerStackCancel(PortWorkerStackWatermark *) {}
size_t PortMemoryWorkerStackLeave(PortWorkerStackWatermark *) { return 0; }
void WINAPI Sleep(DWORD) {}
void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section) { memset(section, 0, sizeof(*section)); }
void WINAPI EnterCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}
}

Thread PortThreadCreate(PortThread, ThreadFunc entry, void *arg, size_t, int, bool, PortWorkerStackWatermark *)
{
    Thread_tag *t = (Thread_tag *)malloc(sizeof(Thread_tag));
    t->entry = entry;
    t->arg = arg;
    pthread_create(&t->thread, NULL, ThreadStart, t);
    return t;
}
bool PortThreadFreeEnded(Thread thread, Handle)
{
    pthread_join(thread->thread, NULL);
    free(thread);
    return true;
}
void PortDiagEvent(const char *, const char *) {}
void PortDiagFailure(const char *, const char *, int) {}
void PortDiagReport(const char *event, const char *detail)
{
    reportCount++;
    snprintf(lastReportEvent, sizeof(lastReportEvent), "%s", event ? event : "");
    snprintf(lastReportDetail, sizeof(lastReportDetail), "%s", detail ? detail : "");
}

CAEStreamThread::CAEStreamThread() {}
CAEStreamThread::~CAEStreamThread() {}
CAEAudioHardware::CAEAudioHardware() : m_nDA8(0) {}
CAESmoothFadeThread::CAESmoothFadeThread() {}
CAESmoothFadeThread::~CAESmoothFadeThread() {}
bool CAESmoothFadeThread::RequestFade(IDirectSoundBuffer *, float, Int16, bool) { return false; }
void CAESmoothFadeThread::CancelFade(IDirectSoundBuffer *) {}
void CAESmoothFadeThread::SetBufferVolume(IDirectSoundBuffer *buffer, float volume)
{
    if (buffer)
        buffer->SetVolume((LONG)(volume * 100.0f));
}
uint64 CAEAudioUtility::GetCurrentTimeInMilliseconds() { return fakeTimeMs; }
Int32 CAEAudioUtility::ConvertFromBytesToMS(UInt32 bytes, UInt32 rate, UInt16 channels)
{
    return (Int32)((uint64_t)bytes * 1000 / ((uint64_t)rate * channels * 2));
}
Int32 CAEAudioUtility::ConvertFromMSToBytes(UInt32 ms, UInt32 rate, UInt16 channels)
{
    return (Int32)((uint64_t)ms * rate * channels * 2 / 1000);
}
CAEDataStream::~CAEDataStream() {}
bool CAEDataStream::Initialise() { return true; }
HRESULT STDMETHODCALLTYPE CAEDataStream::QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
ULONG STDMETHODCALLTYPE CAEDataStream::AddRef() { return 1; }
ULONG STDMETHODCALLTYPE CAEDataStream::Release() { return 0; }
HRESULT STDMETHODCALLTYPE CAEDataStream::Read(void *, ULONG, ULONG *) { return E_NOTIMPL; }
HRESULT STDMETHODCALLTYPE CAEDataStream::Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) { return E_NOTIMPL; }
HRESULT STDMETHODCALLTYPE CAEDataStream::Stat(STATSTG *, DWORD) { return E_NOTIMPL; }

int main()
{
    TestNormalAndOutputStarved();
    TestDecoderStarved();
    TestSilentFallback();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return 0;
}
