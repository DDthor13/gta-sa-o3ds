// Host unit tests for NDSP audio output and stream statistics
#include <3ds.h>
#include <dsound.h>

#include "Audio/AEAudioHardware.h"
#include "Audio/AEAudioUtility.h"
#include "Audio/AESmoothFadeThread.h"
#include "Audio/AEStaticChannel.h"
#include "Audio/AEStreamingChannel.h"
#include "Audio/AEStreamingDecoder.h"
#include "Audio/eax.h"
#include "Core/Timer.h"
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
uint32 CTimer::m_snTimeInMilliseconds;

struct Thread_tag {
    pthread_t thread;
    ThreadFunc entry;
    void *arg;
};

namespace {

struct UseComponentCall {
    const void *binary;
    u32 size;
    u16 progMask;
    u16 dataMask;
};
const unsigned int MAX_COMPONENT_CALLS = 8;

const u64 TICKS_PER_US = SYSCLOCK_ARM11 / 1000000ULL;
int failures;
volatile u64 fakeTick;
uint64 fakeTimeMs;
Result fakeNdspInitResult;
Result fakeNdspFallbackResult;
volatile int fakeNdspActive;
const void *activeComponentBinary;
u32 activeComponentSize;
u16 activeComponentProgMask;
u16 activeComponentDataMask;
UseComponentCall componentCalls[MAX_COMPONENT_CALLS];
unsigned int componentCallCount;
unsigned int ndspInitCalls;
unsigned int diagFailureCount;
unsigned int openDspFallbackEventCount;
ndspAuxCallback activeCallback;
void *activeCallbackData;
ndspWaveBuf *queuedBufs[GTASA_3DS_AUDIO_OUTPUT_BUFFERS];
unsigned int queuedCount;
u64 flushTickCost;
pthread_mutex_t ndspMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t eventMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t eventCond = PTHREAD_COND_INITIALIZER;
pthread_cond_t wakeCountCond = PTHREAD_COND_INITIALIZER;
int lastMixerPriority;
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

void ResetHostStubs(Result ndspResult, Result fallbackResult)
{
    pthread_mutex_lock(&ndspMutex);
    fakeNdspInitResult = ndspResult;
    fakeNdspFallbackResult = fallbackResult;
    __atomic_store_n(&fakeNdspActive, 0, __ATOMIC_RELEASE);
    activeComponentBinary = NULL;
    activeComponentSize = 0;
    activeComponentProgMask = 0;
    activeComponentDataMask = 0;
    memset(componentCalls, 0, sizeof(componentCalls));
    componentCallCount = 0;
    ndspInitCalls = 0;
    diagFailureCount = 0;
    openDspFallbackEventCount = 0;
    activeCallback = NULL;
    activeCallbackData = NULL;
    memset(queuedBufs, 0, sizeof(queuedBufs));
    queuedCount = 0;
    lastMixerPriority = -1;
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

void ResetHostStubs(Result ndspResult) { ResetHostStubs(ndspResult, ndspResult); }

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

void StepMixerBlocks(unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) {
        pthread_mutex_lock(&ndspMutex);
        unsigned int before = ndspAdds;
        queuedBufs[0]->status = NDSP_WBUF_DONE;
        ndspAuxCallback cb = activeCallback;
        void *cbData = activeCallbackData;
        pthread_mutex_unlock(&ndspMutex);
        cb(cbData);
        WaitForNdspAdds(before + 1);
    }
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
    unsigned int mixBlocksDuringRefill;
    unsigned int fillCalls;

public:
    TimedDecoder(int trackId, unsigned long bytes, u64 ticksPerCall, unsigned int mixBlocks = 0)
        : CAEStreamingDecoder(NULL), id(trackId), remaining(bytes), decodeTicks(ticksPerCall),
          mixBlocksDuringRefill(mixBlocks), fillCalls(0)
    {
    }
    bool Initialise() { return true; }
    long FillBuffer(void *out, unsigned long wanted)
    {
        fillCalls++;
        if (fillCalls > 1 && mixBlocksDuringRefill > 0)
            StepMixerBlocks(mixBlocksDuringRefill);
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

// Move the clock on by the ticks that read back as exactly this many microseconds.
void PassUs(unsigned long long us)
{
    fakeTick += (us * SYSCLOCK_ARM11 + 999999ULL) / 1000000ULL;
}

// End a wait of the given length at a place, with the game clock at gameMs.
void Wait(PortAudioWaitPlace place, unsigned us, uint32_t gameMs)
{
    unsigned long long start = PortAudioWaitBegin();
    PassUs(us);
    PortAudioWaitEnd(place, start, gameMs);
}

// Verify the waits of the game thread: what counts, the longest one, suspended time and the lines.
void TestGameThreadWaits()
{
    ResetHostStubs(0);
    char text[560];
    PortAudioWaitSnapshot wait;

    // A run without a wait says so at a snap only.
    PortAudioWaitsFormat(text, sizeof(text));
    CHECK(strcmp(text, "none") == 0);
    PortAudioWaitsReport(NULL);
    CHECK(reportCount == 0);
    PortAudioWaitsReport("start");
    CHECK(reportCount == 1 && strcmp(lastReportEvent, "audio waits snap") == 0);
    CHECK(strcmp(lastReportDetail, "label=start none") == 0);

    // A free lock or a loop without a pass is no wait.
    Wait(PORT_AUDIO_WAIT_REQUEST_LOCK, 99, 10);
    PortAudioWaitGet(PORT_AUDIO_WAIT_REQUEST_LOCK, &wait);
    CHECK(wait.count == 0 && wait.totalUs == 0 && wait.longestUs == 0);
    PortAudioWaitsReport(NULL);
    CHECK(reportCount == 1);

    // Counting writes no line by itself, and the longest wait keeps its time.
    Wait(PORT_AUDIO_WAIT_BEAT_RADIO, 40000, 5000);
    Wait(PORT_AUDIO_WAIT_BEAT_RADIO, 1250300, 65000);
    Wait(PORT_AUDIO_WAIT_BEAT_RADIO, 60000, 125000);
    Wait(PORT_AUDIO_WAIT_CUTSCENE_OPEN, 100, 90000);
    CHECK(reportCount == 1);
    PortAudioWaitGet(PORT_AUDIO_WAIT_BEAT_RADIO, &wait);
    CHECK(wait.count == 3 && wait.totalUs == 1350300 && wait.longestUs == 1250300 && wait.longestAtMs == 65000);
    PortAudioWaitsFormat(text, sizeof(text));
    CHECK(strcmp(text, "cutscene.open=1/0.1/0.1@90000 beat.radio=3/1350.3/1250.3@65000") == 0);

    // The periodic line follows a change, and a snap repeats the totals.
    PortAudioWaitsReport(NULL);
    CHECK(reportCount == 2 && strcmp(lastReportEvent, "audio waits") == 0 && strcmp(lastReportDetail, text) == 0);
    PortAudioWaitsReport(NULL);
    CHECK(reportCount == 2);
    PortAudioWaitsReport("tune");
    CHECK(reportCount == 3 && strstr(lastReportDetail, "label=tune cutscene.open=") == lastReportDetail);

    // Minutes in the HOME Menu are left out of the wait around them and of later ones.
    unsigned long long start = PortAudioWaitBegin();
    PassUs(20000);
    unsigned long long pump = PortAudioWaitBegin();
    PassUs(300000000);
    PortAudioWaitSuspended(pump);
    PassUs(10000);
    PortAudioWaitEnd(PORT_AUDIO_WAIT_CUTSCENE_STOP, start, 130000);
    PortAudioWaitGet(PORT_AUDIO_WAIT_CUTSCENE_STOP, &wait);
    CHECK(wait.count == 1 && wait.longestUs == 30000);
    Wait(PORT_AUDIO_WAIT_CUTSCENE_STOP, 45000, 140000);
    PortAudioWaitGet(PORT_AUDIO_WAIT_CUTSCENE_STOP, &wait);
    CHECK(wait.count == 2 && wait.totalUs == 75000 && wait.longestUs == 45000 && wait.longestAtMs == 140000);

    // Every place has its own name, and long lines are cut at the end of the buffer.
    static const char *const names[PORT_AUDIO_WAIT_PLACES] = {
        "reset.radio=", "reset.track=", "cutscene.radio=", "cutscene.track=", "cutscene.open=", "cutscene.stop=",
        "beat.radio=", "beat.track=", "ambience.stop=", "user.skip=", "request.lock=", "user.tracks=",
    };
    for (int i = 0; i < PORT_AUDIO_WAIT_PLACES; i++)
        Wait((PortAudioWaitPlace)i, 1000, 150000);
    PortAudioWaitsFormat(text, sizeof(text));
    const char *at = text;
    for (int i = 0; i < PORT_AUDIO_WAIT_PLACES && at; i++) {
        at = strstr(at, names[i]);
        CHECK(at != NULL);
    }
    char small[24];
    memset(small, 'x', sizeof(small));
    PortAudioWaitsFormat(small, sizeof(small) - 1);
    CHECK(strcmp(small, "reset.radio=1/1.0/1.0@") == 0 && small[sizeof(small) - 1] == 'x');
    PortAudioWaitsReport(NULL);
}

void TestNormalAndOutputStarved()
{
    ResetHostStubs(0);
    // Prime fills all buffers without underrun
    flushTickCost = 100ULL * TICKS_PER_US;
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);
    CHECK(device != NULL);
    CHECK(GTASA_3DS_AUDIO_OUTPUT_BUFFERS == 6);
    CHECK(lastMixerPriority == 0x2d);
    CHECK(ndspInitCalls == 1);
    CHECK(componentCallCount == 1);
    CHECK(componentCalls[0].binary == NULL && componentCalls[0].size == 0 && componentCalls[0].progMask == 0 &&
          componentCalls[0].dataMask == 0);
    CHECK(diagFailureCount == 0);
    CHECK(openDspFallbackEventCount == 0);

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.active);
    CHECK(!snap.silentFallback);
    CHECK(!snap.openDspFallback);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerPasses == 1);
    CHECK(snap.mixerBlocks == GTASA_3DS_AUDIO_OUTPUT_BUFFERS);
    CHECK(snap.mixerMaxUs >= 350);
    CHECK(snap.streamStarved == 0);
    CHECK(snap.streamOverruns == 0);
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
    CHECK(snap.streamOverruns == 0);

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
    CHECK(snap.streamOverruns == 0);
    CHECK(reportCount == 0);

    device->Release();
    // Device close resets component state and emits one bounded report.
    CHECK(componentCallCount == 2);
    CHECK(componentCalls[1].binary == NULL && componentCalls[1].size == 0 && componentCalls[1].progMask == 0 &&
          componentCalls[1].dataMask == 0);
    CHECK(reportCount == 1);
    CHECK(strcmp(lastReportEvent, "audio stats") == 0);
    CHECK(strstr(lastReportDetail, "mode=ndsp") != NULL);
    CHECK(strstr(lastReportDetail, "ndspUnderruns=1") != NULL);
    CHECK(strstr(lastReportDetail, "streamStarved=0") != NULL);
    CHECK(strstr(lastReportDetail, "streamOverruns=0") != NULL);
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
        StepMixerBlocks(1);
    }

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.streamStarved == 1);
    CHECK(snap.streamOverruns == 0);
    CHECK(snap.streamRefills >= 1);
    CHECK(snap.streamShortRefills >= 1);
    CHECK(snap.streamRefillMaxUs >= 1100);

    PortAudioStatsReport();
    CHECK(strstr(lastReportDetail, "ndspUnderruns=0") != NULL);
    CHECK(strstr(lastReportDetail, "streamStarved=1") != NULL);
    CHECK(strstr(lastReportDetail, "streamOverruns=0") != NULL);

    channel.Stop();
    device->Release();
}

void TestStreamOverrun()
{
    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);

    CAEStreamingChannel channel(device, 0);
    CHECK(channel.Initialise());

    // Mixer advances 40 blocks (> 512 ms) inside FillBuffer
    TimedDecoder *overtake = new TimedDecoder(88, STREAM_SLOT_SIZE * 8, 5000ULL * TICKS_PER_US, 40);
    CHECK(channel.PrepareStream(overtake, 0, false) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();

    // Advance into slot 1, then service triggers overrun
    StepMixerBlocks(35);
    channel.Service();

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.streamRefills == 1);
    CHECK(snap.streamOverruns == 1);

    // Refill taking >= 1 full slot duration also counts overrun
    TimedDecoder *stalled = new TimedDecoder(89, STREAM_SLOT_SIZE * 8, 600000ULL * TICKS_PER_US, 0);
    CHECK(channel.PrepareStream(stalled, 0, true) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();
    StepMixerBlocks(35);
    channel.Service();

    PortAudioStatsGet(&snap);
    CHECK(snap.streamRefills == 2);
    CHECK(snap.streamOverruns == 2);
    CHECK(snap.streamRefillMaxUs >= 590000);

    PortAudioStatsReport();
    CHECK(strstr(lastReportDetail, "streamOverruns=2") != NULL);

    channel.Stop();
    device->Release();
}

void TestSilentBufferFastPath()
{
    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);

    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = 32728;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = 32728 * 2;

    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_LOCSOFTWARE | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLFREQUENCY;
    desc.dwBufferBytes = 1024 * 2;
    desc.lpwfxFormat = &format;

    IDirectSoundBuffer *loopBuf = NULL;
    IDirectSoundBuffer *oneShotBuf = NULL;
    CHECK(device->CreateSoundBuffer(&desc, &loopBuf, NULL) == DS_OK);
    CHECK(device->CreateSoundBuffer(&desc, &oneShotBuf, NULL) == DS_OK);

    void *audio = NULL;
    DWORD bytes = 0;
    CHECK(loopBuf->Lock(0, 0, &audio, &bytes, NULL, NULL, DSBLOCK_ENTIREBUFFER) == DS_OK);
    memset(audio, 0x33, bytes);
    loopBuf->Unlock(audio, bytes, NULL, 0);
    CHECK(oneShotBuf->Lock(0, 0, &audio, &bytes, NULL, NULL, DSBLOCK_ENTIREBUFFER) == DS_OK);
    memset(audio, 0x33, bytes);
    oneShotBuf->Unlock(audio, bytes, NULL, 0);

    loopBuf->SetVolume(DSBVOLUME_MIN);
    oneShotBuf->SetVolume(DSBVOLUME_MIN);
    loopBuf->Play(0, 0, DSBPLAY_LOOPING);
    oneShotBuf->Play(0, 0, 0);

    // 1 block = 512 frames: both at halfway
    StepMixerBlocks(1);
    DWORD pos = 0;
    DWORD status = 0;
    loopBuf->GetCurrentPosition(&pos, NULL);
    CHECK(pos == 512 * 2);
    oneShotBuf->GetCurrentPosition(&pos, NULL);
    oneShotBuf->GetStatus(&status);
    CHECK(pos == 512 * 2);
    CHECK((status & DSBSTATUS_PLAYING) != 0);

    // Silent fast-path writes zero output samples
    const short *mixedOut = queuedBufs[0]->data_pcm16;
    bool allZero = true;
    for (unsigned int i = 0; i < GTASA_3DS_AUDIO_OUTPUT_FRAMES * 2; i++) {
        if (mixedOut[i] != 0)
            allZero = false;
    }
    CHECK(allZero);

    // 2 more blocks: loop wraps to 512, one-shot stops
    StepMixerBlocks(2);
    loopBuf->GetCurrentPosition(&pos, NULL);
    CHECK(pos == 512 * 2);
    oneShotBuf->GetStatus(&status);
    CHECK(status == 0);

    loopBuf->Release();
    oneShotBuf->Release();
    device->Release();
}

// Verify bundled OpenDSP fallback activates cleanly when dspfirm.cdc is absent.
void TestOpenDspFallback()
{
    ResetHostStubs((Result)0xd880a7fa, 0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);
    CHECK(device != NULL);
    CHECK(ndspInitCalls == 2);
    CHECK(componentCallCount == 2);
    CHECK(componentCalls[0].binary == NULL && componentCalls[0].size == 0 && componentCalls[0].progMask == 0 &&
          componentCalls[0].dataMask == 0);
    CHECK(componentCalls[1].binary != NULL && componentCalls[1].size > 0 && componentCalls[1].progMask == 0xFF &&
          componentCalls[1].dataMask == 0xFF);
    CHECK(diagFailureCount == 0);
    CHECK(openDspFallbackEventCount == 1);

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.active);
    CHECK(!snap.silentFallback);
    CHECK(snap.openDspFallback);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerPasses == 1);
    CHECK(snap.mixerBlocks == GTASA_3DS_AUDIO_OUTPUT_BUFFERS);

    StepMixerBlocks(1);
    PortAudioStatsGet(&snap);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerBlocks >= GTASA_3DS_AUDIO_OUTPUT_BUFFERS + 1);

    device->Release();
    CHECK(componentCallCount == 3);
    CHECK(componentCalls[2].binary == NULL && componentCalls[2].size == 0 && componentCalls[2].progMask == 0 &&
          componentCalls[2].dataMask == 0);
    CHECK(reportCount == 1);
    CHECK(strstr(lastReportDetail, "mode=opendsp") != NULL);
    CHECK(strstr(lastReportDetail, "ndspUnderruns=0") != NULL);
}

void TestSilentFallback()
{
    // Force primary and OpenDSP ndspInit failure (0xd880a7fa)
    ResetHostStubs((Result)0xd880a7fa, (Result)0xd880a7fa);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);
    CHECK(device != NULL);
    CHECK(ndspInitCalls == 2);
    CHECK(componentCallCount == 3);
    CHECK(componentCalls[0].binary == NULL && componentCalls[0].size == 0 && componentCalls[0].progMask == 0 &&
          componentCalls[0].dataMask == 0);
    CHECK(componentCalls[1].binary != NULL && componentCalls[1].size > 0 && componentCalls[1].progMask == 0xFF &&
          componentCalls[1].dataMask == 0xFF);
    CHECK(componentCalls[2].binary == NULL && componentCalls[2].size == 0 && componentCalls[2].progMask == 0 &&
          componentCalls[2].dataMask == 0);
    CHECK(diagFailureCount == 1);
    CHECK(openDspFallbackEventCount == 0);

    WaitForSilentMixes(3);

    PortAudioStatsSnapshot snap;
    PortAudioStatsGet(&snap);
    CHECK(snap.active);
    CHECK(snap.silentFallback);
    CHECK(!snap.openDspFallback);
    CHECK(snap.outputUnderruns == 0);
    CHECK(snap.mixerPasses >= 3);
    CHECK(snap.mixerBlocks >= 3);
    CHECK(snap.streamStarved == 0);
    CHECK(snap.streamOverruns == 0);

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
    CHECK(strstr(lastReportDetail, "streamOverruns=0") != NULL);
}

void FillConstantMono16(IDirectSoundBuffer *buffer, short sample)
{
    void *audio = NULL;
    DWORD bytes = 0;
    CHECK(buffer->Lock(0, 0, &audio, &bytes, NULL, NULL, DSBLOCK_ENTIREBUFFER) == DS_OK);
    short *pcm = (short *)audio;
    for (DWORD i = 0; i < bytes / 2; i++)
        pcm[i] = sample;
    buffer->Unlock(audio, bytes, NULL, 0);
}

void ReadMixedStereoSample(short &left, short &right)
{
    pthread_mutex_lock(&ndspMutex);
    left = queuedBufs[0]->data_pcm16[0];
    right = queuedBufs[0]->data_pcm16[1];
    pthread_mutex_unlock(&ndspMutex);
}

// Verify DS3D_DEFERRED waits for CommitDeferredSettings while DS3D_IMMEDIATE applies immediately.
void TestDeferredAndImmediate3D()
{
    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);

    DSBUFFERDESC primaryDesc;
    memset(&primaryDesc, 0, sizeof(primaryDesc));
    primaryDesc.dwSize = sizeof(primaryDesc);
    primaryDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    IDirectSoundBuffer *primary = NULL;
    CHECK(device->CreateSoundBuffer(&primaryDesc, &primary, NULL) == DS_OK);
    IDirectSound3DListener *listener = NULL;
    CHECK(primary->QueryInterface(IID_IDirectSound3DListener, (void **)&listener) == DS_OK);

    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = 32728;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = 32728 * 2;

    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_LOCSOFTWARE | DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = 1024 * 2;
    desc.lpwfxFormat = &format;

    IDirectSoundBuffer *buf = NULL;
    CHECK(device->CreateSoundBuffer(&desc, &buf, NULL) == DS_OK);
    FillConstantMono16(buf, 16384);
    IDirectSound3DBuffer *buf3d = NULL;
    CHECK(buf->QueryInterface(IID_IDirectSound3DBuffer, (void **)&buf3d) == DS_OK);

    CHECK(buf3d->SetPosition(0.0f, 0.0f, 10.0f, DS3D_IMMEDIATE) == DS_OK);
    CHECK(buf->Play(0, 0, DSBPLAY_LOOPING) == DS_OK);
    StepMixerBlocks(2);

    short left = 0, right = 0;
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && right > 500);
    CHECK(abs(left - right) <= 1);

    // Deferred buffer position change does not alter pan until CommitDeferredSettings.
    CHECK(buf3d->SetPosition(10.0f, 0.0f, 0.0f, DS3D_DEFERRED) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && abs(left - right) <= 1);

    CHECK(listener->CommitDeferredSettings() == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left == 0 && right > 500);

    // Immediate buffer position change applies without CommitDeferredSettings.
    CHECK(buf3d->SetPosition(-10.0f, 0.0f, 0.0f, DS3D_IMMEDIATE) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && right == 0);

    // Restore centered source ahead of listener, then verify deferred listener position, orientation, and rolloff.
    CHECK(buf3d->SetPosition(0.0f, 0.0f, 10.0f, DS3D_IMMEDIATE) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && abs(left - right) <= 1);

    CHECK(listener->SetPosition(-10.0f, 0.0f, 10.0f, DS3D_DEFERRED) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && abs(left - right) <= 1);

    CHECK(listener->CommitDeferredSettings() == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left == 0 && right > 500);

    CHECK(listener->SetPosition(0.0f, 0.0f, 0.0f, DS3D_IMMEDIATE) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && abs(left - right) <= 1);

    CHECK(listener->SetOrientation(-1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, DS3D_DEFERRED) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && abs(left - right) <= 1);

    CHECK(listener->CommitDeferredSettings() == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left == 0 && right > 500);

    CHECK(listener->SetOrientation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, DS3D_IMMEDIATE) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && right == 0);

    CHECK(listener->SetOrientation(0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, DS3D_IMMEDIATE) == DS_OK);
    CHECK(listener->SetRolloffFactor(0.0f, DS3D_DEFERRED) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && left < 1500);

    CHECK(listener->CommitDeferredSettings() == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 5000 && abs(left - right) <= 1);

    CHECK(listener->SetRolloffFactor(1.0f, DS3D_IMMEDIATE) == DS_OK);
    StepMixerBlocks(2);
    ReadMixedStereoSample(left, right);
    CHECK(left > 500 && left < 1500);

    buf3d->Release();
    buf->Release();
    listener->Release();
    primary->Release();
    device->Release();
}

struct MixerDriverContext {
    volatile int stop;
};

void *MixerDriverMain(void *raw)
{
    MixerDriverContext *ctx = (MixerDriverContext *)raw;
    while (!__atomic_load_n(&ctx->stop, __ATOMIC_ACQUIRE))
        StepMixerBlocks(1);
    return NULL;
}

// Verify concurrent Release and CommitDeferredSettings while MixOutput snapshots and mixes buffers.
void TestConcurrentMixAndRelease()
{
    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);

    DSBUFFERDESC primaryDesc;
    memset(&primaryDesc, 0, sizeof(primaryDesc));
    primaryDesc.dwSize = sizeof(primaryDesc);
    primaryDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    IDirectSoundBuffer *primary = NULL;
    CHECK(device->CreateSoundBuffer(&primaryDesc, &primary, NULL) == DS_OK);
    IDirectSound3DListener *listener = NULL;
    CHECK(primary->QueryInterface(IID_IDirectSound3DListener, (void **)&listener) == DS_OK);

    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = 32728;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = 32728 * 2;

    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_LOCSOFTWARE | DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = 1024 * 2;
    desc.lpwfxFormat = &format;

    IDirectSoundBuffer *persistent = NULL;
    CHECK(device->CreateSoundBuffer(&desc, &persistent, NULL) == DS_OK);
    FillConstantMono16(persistent, 4096);
    CHECK(persistent->Play(0, 0, DSBPLAY_LOOPING) == DS_OK);

    MixerDriverContext driverCtx;
    driverCtx.stop = 0;
    pthread_t driver;
    CHECK(pthread_create(&driver, NULL, MixerDriverMain, &driverCtx) == 0);

    for (int iter = 0; iter < 200; iter++) {
        IDirectSoundBuffer *temp = NULL;
        CHECK(device->CreateSoundBuffer(&desc, &temp, NULL) == DS_OK);
        if (!temp)
            continue;
        FillConstantMono16(temp, 2048);
        IDirectSound3DBuffer *temp3d = NULL;
        CHECK(temp->QueryInterface(IID_IDirectSound3DBuffer, (void **)&temp3d) == DS_OK);
        if (temp3d) {
            temp3d->SetPosition((float)(iter % 11) - 5.0f, 0.0f, 4.0f,
                                (iter & 1) ? DS3D_DEFERRED : DS3D_IMMEDIATE);
            temp3d->Release();
        }
        temp->Play(0, 0, DSBPLAY_LOOPING);
        if ((iter & 3) == 0) {
            listener->SetPosition((float)(iter % 5), 0.0f, 0.0f, DS3D_DEFERRED);
            listener->CommitDeferredSettings();
        }
        temp->Release();
    }

    __atomic_store_n(&driverCtx.stop, 1, __ATOMIC_RELEASE);
    pthread_join(driver, NULL);

    persistent->Release();
    // Verify all MAX_BUFFERS slots remain available with zero leaked buffer references.
    IDirectSoundBuffer *allSlots[GTASA_3DS_AUDIO_MAX_BUFFERS];
    for (unsigned int i = 0; i < GTASA_3DS_AUDIO_MAX_BUFFERS; i++) {
        allSlots[i] = NULL;
        CHECK(device->CreateSoundBuffer(&desc, &allSlots[i], NULL) == DS_OK);
    }
    for (unsigned int i = 0; i < GTASA_3DS_AUDIO_MAX_BUFFERS; i++) {
        if (allSlots[i])
            allSlots[i]->Release();
    }

    listener->Release();
    primary->Release();
    device->Release();
}

void TestEaxReverbPropertySetAndWetTail()
{
    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(EAXDirectSoundCreate8(NULL, &device, NULL) == DS_OK);

    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = 32728;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = 32728 * 2;

    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_LOCSOFTWARE | DSBCAPS_CTRL3D | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = 512 * 2;
    desc.lpwfxFormat = &format;

    IDirectSoundBuffer *buf = NULL;
    CHECK(device->CreateSoundBuffer(&desc, &buf, NULL) == DS_OK);
    FillConstantMono16(buf, 16000);

    IDirectSound3DBuffer *buf3d = NULL;
    CHECK(buf->QueryInterface(IID_IDirectSound3DBuffer, (void **)&buf3d) == DS_OK);
    IKsPropertySet *props = NULL;
    CHECK(buf3d->QueryInterface(IID_IKsPropertySet, (void **)&props) == DS_OK);

    GUID fxSlot = EAXPROPERTYID_EAX40_FXSlot0;
    CHECK(props->Set(EAXPROPERTYID_EAX40_Context, EAXCONTEXT_PRIMARYFXSLOTID, NULL, 0, &fxSlot, sizeof(fxSlot)) ==
          DS_OK);
    GUID badSlot = GUID_NULL;
    CHECK(props->Set(EAXPROPERTYID_EAX40_Context, EAXCONTEXT_PRIMARYFXSLOTID, NULL, 0, &badSlot, sizeof(badSlot)) ==
          E_INVALIDARG);

    uint32_t env = EAX_ENVIRONMENT_SEWERPIPE;
    int32_t roomMb = -400;
    int32_t srcRoom = EAXSOURCE_DEFAULTROOM;
    CHECK(props->Set(EAXPROPERTYID_EAX40_FXSlot0, EAXREVERB_ENVIRONMENT, NULL, 0, &env, sizeof(env)) == DS_OK);
    uint32_t badEnv = 99u;
    CHECK(props->Set(EAXPROPERTYID_EAX40_FXSlot0, EAXREVERB_ENVIRONMENT, NULL, 0, &badEnv, sizeof(badEnv)) ==
          E_INVALIDARG);
    CHECK(props->Set(EAXPROPERTYID_EAX40_FXSlot0, EAXREVERB_ROOM, NULL, 0, &roomMb, sizeof(roomMb)) == DS_OK);
    CHECK(props->Set(EAXPROPERTYID_EAX40_Source, EAXSOURCE_ROOM, NULL, 0, &srcRoom, sizeof(srcRoom)) == DS_OK);

    // Play a short burst then stop; wet tail must continue ringing in output buffers.
    CHECK(buf->Play(0, 0, 0) == DS_OK);
    StepMixerBlocks(2);
    CHECK(buf->Stop() == DS_OK);

    long long tailAbsSum = 0;
    for (int step = 0; step < 12; step++) {
        StepMixerBlocks(1);
        const short *pcm = queuedBufs[0]->data_pcm16;
        for (unsigned int i = 0; i < GTASA_3DS_AUDIO_OUTPUT_FRAMES * 2u; i++)
            tailAbsSum += pcm[i] >= 0 ? pcm[i] : -pcm[i];
    }
    CHECK(tailAbsSum > 5000);

    // Mute room depth and verify reverb drains back to dry silence.
    int32_t dryRoom = EAXREVERB_MINROOM;
    CHECK(props->Set(EAXPROPERTYID_EAX40_FXSlot0, EAXREVERB_ROOM, NULL, 0, &dryRoom, sizeof(dryRoom)) == DS_OK);
    StepMixerBlocks(GTASA_3DS_AUDIO_OUTPUT_BUFFERS + 2);
    long long dryAbsSum = 0;
    for (unsigned int b = 0; b < GTASA_3DS_AUDIO_OUTPUT_BUFFERS; b++) {
        const short *pcm = queuedBufs[b]->data_pcm16;
        for (unsigned int i = 0; i < GTASA_3DS_AUDIO_OUTPUT_FRAMES * 2u; i++)
            dryAbsSum += pcm[i] >= 0 ? pcm[i] : -pcm[i];
    }
    CHECK(dryAbsSum == 0);

    props->Release();
    buf3d->Release();
    buf->Release();
    device->Release();
}

// Every channel stops an audible sound and starts another in the same pass
void TestReplaceAllChannelsInOnePass()
{
    // Channels as the game allocates them: one stream and the rest static
    const unsigned int STATIC_CHANNELS = 23;
    const unsigned int SOUND_BYTES = 8 * 1024;
    static short sound[SOUND_BYTES / 2];
    for (unsigned int i = 0; i < SOUND_BYTES / 2; i++)
        sound[i] = 8000;

    ResetHostStubs(0);
    LPDIRECTSOUND8 device = NULL;
    CHECK(DirectSoundCreate8(NULL, &device, NULL) == DS_OK);
    AESmoothFadeThread.SetSmoothFadeLimit(STATIC_CHANNELS + 1);
    CHECK(AESmoothFadeThread.Initialise());
    AESmoothFadeThread.Start();

    CAEStreamingChannel stream(device, 0);
    CHECK(stream.Initialise());
    CAEStaticChannel *channels[STATIC_CHANNELS];
    unsigned int started = 0;
    for (unsigned int i = 0; i < STATIC_CHANNELS; i++) {
        channels[i] = new CAEStaticChannel(device, (UInt16)(i + 1), false, 32728, 16);
        if (channels[i]->SetAudioData(sound, SOUND_BYTES, (UInt16)i, 0, 0, 32728)) {
            started++;
            channels[i]->SetVolume(0.0f);
            channels[i]->Play(0, 0, 1.0f);
            channels[i]->SynchPlayback();
            channels[i]->Service();
        }
    }
    CHECK(started == STATIC_CHANNELS);
    StepMixerBlocks(1);

    for (unsigned int pass = 0; pass < 3; pass++) {
        unsigned int replaced = 0;
        for (unsigned int i = 0; i < STATIC_CHANNELS; i++)
            channels[i]->Stop();
        for (unsigned int i = 0; i < STATIC_CHANNELS; i++) {
            if (!channels[i]->SetAudioData(sound, SOUND_BYTES, (UInt16)i, 0, 0, 32728))
                continue;
            replaced++;
            channels[i]->SetVolume(0.0f);
            channels[i]->Play(0, 0, 1.0f);
            channels[i]->SynchPlayback();
            channels[i]->Service();
        }
        printf("replaced in pass %u: %u of %u\n", pass, replaced, STATIC_CHANNELS);
        CHECK(replaced == STATIC_CHANNELS);

        // The stopped sounds fade out and give their places back
        for (unsigned int step = 0; step < 6; step++) {
            fakeTimeMs += 16;
            StepMixerBlocks(1);
        }
    }

    for (unsigned int i = 0; i < STATIC_CHANNELS; i++)
        delete channels[i];
    AESmoothFadeThread.Stop();
    AESmoothFadeThread.WaitForExit();
    device->Release();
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
    if (!__atomic_load_n(&fakeNdspActive, __ATOMIC_ACQUIRE)) {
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
void ndspUseComponent(const void *binary, u32 size, u16 progMask, u16 dataMask)
{
    pthread_mutex_lock(&ndspMutex);
    activeComponentBinary = binary;
    activeComponentSize = size;
    activeComponentProgMask = progMask;
    activeComponentDataMask = dataMask;
    if (componentCallCount < MAX_COMPONENT_CALLS) {
        componentCalls[componentCallCount].binary = binary;
        componentCalls[componentCallCount].size = size;
        componentCalls[componentCallCount].progMask = progMask;
        componentCalls[componentCallCount].dataMask = dataMask;
    }
    componentCallCount++;
    pthread_mutex_unlock(&ndspMutex);
}
Result ndspInit()
{
    pthread_mutex_lock(&ndspMutex);
    ndspInitCalls++;
    Result res = activeComponentBinary ? fakeNdspFallbackResult : fakeNdspInitResult;
    if (res >= 0)
        __atomic_store_n(&fakeNdspActive, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&ndspMutex);
    return res;
}
void ndspExit() { __atomic_store_n(&fakeNdspActive, 0, __ATOMIC_RELEASE); }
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

Thread PortThreadCreate(PortThread, ThreadFunc entry, void *arg, size_t, int priority, bool, PortWorkerStackWatermark *)
{
    lastMixerPriority = priority;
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
void PortDiagEvent(const char *event, const char *)
{
    if (event && strcmp(event, "audio: OpenDSP fallback") == 0)
        openDspFallbackEventCount++;
}
void PortDiagFailure(const char *, const char *, int) { diagFailureCount++; }
void PortDiagReport(const char *event, const char *detail)
{
    reportCount++;
    snprintf(lastReportEvent, sizeof(lastReportEvent), "%s", event ? event : "");
    snprintf(lastReportDetail, sizeof(lastReportDetail), "%s", detail ? detail : "");
}

CAEStreamThread::CAEStreamThread() {}
CAEStreamThread::~CAEStreamThread() {}
CAEAudioHardware::CAEAudioHardware() : m_nDA8(0) {}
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
    TestGameThreadWaits();
    TestNormalAndOutputStarved();
    TestDecoderStarved();
    TestStreamOverrun();
    TestSilentBufferFastPath();
    TestOpenDspFallback();
    TestSilentFallback();
    TestDeferredAndImmediate3D();
    TestConcurrentMixAndRelease();
    TestEaxReverbPropertySetAndWetTail();
    TestReplaceAllChannelsInOnePass();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return 0;
}
