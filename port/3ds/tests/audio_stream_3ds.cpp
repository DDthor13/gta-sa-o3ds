// Host unit tests for audio streaming ring headroom, refills, and starvation
#include "Audio/AEAudioHardware.h"
#include "Audio/AEAudioUtility.h"
#include "Audio/AESmoothFadeThread.h"
#include "Audio/AEStreamingChannel.h"
#include "Audio/AEStreamingDecoder.h"
#include "memory_3ds.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

CAEAudioHardware AEAudioHardware;
CAESmoothFadeThread AESmoothFadeThread;

extern "C" {
extern const GUID GUID_NULL = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
extern const GUID IID_IKsPropertySet = {0x31efac30, 0x515c, 0x11d0, {0xa9, 0xaa, 0x00, 0xaa, 0x00, 0x61, 0xbe, 0x93}};
extern const GUID IID_IDirectSoundFXParamEq = {0xc03ca9fe, 0xfe90, 0x4204, {0x80, 0x78, 0x82, 0x33, 0x4c, 0xd1, 0x77, 0xda}};
extern const GUID GUID_DSFX_STANDARD_PARAMEQ = {0x120ced89, 0x3bf4, 0x4173, {0xa1, 0x32, 0x3c, 0xb4, 0x06, 0xcf, 0x32, 0x31}};
extern const GUID GUID_All_Objects = {0xaa114de5, 0xc262, 0x4169, {0xa1, 0xc8, 0x23, 0xd6, 0x98, 0xcc, 0x73, 0xb5}};
extern const GUID EAXPROPERTYID_EAX40_FXSlot0 = {0xc4d79f1e, 0xf1ac, 0x436b, {0xa8, 0x1d, 0xa7, 0x38, 0xe7, 0x04, 0x54, 0x69}};
extern const GUID EAXPROPERTYID_EAX40_Source = {0x1b86b823, 0x22df, 0x4eae, {0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27}};
HRESULT WINAPI CoInitialize(LPVOID) { return S_OK; }
void WINAPI Sleep(DWORD) {}
void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section) { memset(section, 0, sizeof(*section)); }
void WINAPI EnterCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION) {}
void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}
}

namespace {

int failures;
uint64 currentTimeMs;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

class MockBuffer : public IDirectSoundBuffer8 {
public:
    std::vector<unsigned char> data;
    DWORD playPos;
    DWORD frequency;
    LONG volume;
    bool playing;
    bool looping;
    unsigned int stopCalls;
    unsigned int playCalls;

    explicit MockBuffer(DWORD bytes, DWORD sampleRate)
        : data(bytes, 0), playPos(0), frequency(sampleRate), volume(DSBVOLUME_MAX), playing(false), looping(false),
          stopCalls(0), playCalls(0)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **out)
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return 1; }
    ULONG STDMETHODCALLTYPE Release()
    {
        delete this;
        return 0;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentPosition(LPDWORD play, LPDWORD write)
    {
        if (play)
            *play = playPos;
        if (write)
            *write = playPos;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVolume(LPLONG out)
    {
        *out = volume;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStatus(LPDWORD status)
    {
        *status = playing ? (DSBSTATUS_PLAYING | (looping ? DSBSTATUS_LOOPING : 0)) : 0;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Lock(DWORD offset, DWORD bytes, LPVOID *audio1, LPDWORD bytes1, LPVOID *audio2,
                                   LPDWORD bytes2, DWORD flags)
    {
        if (flags & DSBLOCK_ENTIREBUFFER) {
            offset = 0;
            bytes = (DWORD)data.size();
        }
        if (offset >= data.size() || offset + bytes > data.size())
            return DSERR_INVALIDPARAM;
        *audio1 = &data[offset];
        *bytes1 = bytes;
        if (audio2)
            *audio2 = NULL;
        if (bytes2)
            *bytes2 = 0;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Play(DWORD, DWORD, DWORD flags)
    {
        playing = true;
        looping = (flags & DSBPLAY_LOOPING) != 0;
        playCalls++;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCurrentPosition(DWORD pos)
    {
        playPos = pos < data.size() ? pos : 0;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFormat(LPCWAVEFORMATEX) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE SetVolume(LONG value)
    {
        volume = value;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetFrequency(DWORD rate)
    {
        frequency = rate;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop()
    {
        playing = false;
        stopCalls++;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE Unlock(LPVOID, DWORD, LPVOID, DWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE Restore() { return DS_OK; }
    HRESULT STDMETHODCALLTYPE SetFX(DWORD, LPDSEFFECTDESC, LPDWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE GetObjectInPath(REFGUID, DWORD, REFGUID, LPVOID *out)
    {
        *out = NULL;
        return DSERR_OBJECTNOTFOUND;
    }
};

class MockDevice : public IDirectSound {
public:
    MockBuffer *streamBuffer;
    MockBuffer *silenceBuffer;
    DWORD streamBytes;
    DWORD silenceBytes;

    MockDevice() : streamBuffer(NULL), silenceBuffer(NULL), streamBytes(0), silenceBytes(0) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **out)
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return 1; }
    ULONG STDMETHODCALLTYPE Release() { return 1; }
    HRESULT STDMETHODCALLTYPE CreateSoundBuffer(LPCDSBUFFERDESC desc, IDirectSoundBuffer **out, LPUNKNOWN)
    {
        MockBuffer *buffer = new MockBuffer(desc->dwBufferBytes, desc->lpwfxFormat->nSamplesPerSec);
        if (!streamBuffer) {
            streamBuffer = buffer;
            streamBytes = desc->dwBufferBytes;
        } else {
            silenceBuffer = buffer;
            silenceBytes = desc->dwBufferBytes;
        }
        *out = buffer;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCaps(LPDSCAPS) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE GetSpeakerConfig(LPDWORD) { return DS_OK; }
};

class MockDecoder : public CAEStreamingDecoder {
    int id;
    long sampleRate;
    unsigned long totalBytes;
    unsigned long cursorBytes;
    unsigned char fillByte;
    unsigned int *cursorCalls;

public:
    MockDecoder(int trackId, long rate, unsigned long bytes, unsigned char tag, unsigned int *rewinds = NULL)
        : CAEStreamingDecoder(NULL), id(trackId), sampleRate(rate), totalBytes(bytes), cursorBytes(0), fillByte(tag),
          cursorCalls(rewinds)
    {
    }

    bool Initialise() { return true; }
    long FillBuffer(void *out, unsigned long wanted)
    {
        unsigned long left = cursorBytes < totalBytes ? totalBytes - cursorBytes : 0;
        unsigned long take = wanted < left ? wanted : left;
        if (take > 0)
            memset(out, fillByte, take);
        cursorBytes += take;
        return (long)take;
    }
    long GetStreamLengthMs() { return (long)((uint64_t)totalBytes * 1000 / ((uint64_t)sampleRate * 4)); }
    long GetStreamPlayTimeMs() { return (long)((uint64_t)cursorBytes * 1000 / ((uint64_t)sampleRate * 4)); }
    void SetCursor(unsigned long)
    {
        cursorBytes = 0;
        if (cursorCalls)
            (*cursorCalls)++;
    }
    long GetSampleRate() { return sampleRate; }
    int GetStreamID() { return id; }
};

void TestBudgetsAndHeadroom()
{
    CHECK(STREAM_SLOT_SIZE == GTASA_3DS_AUDIO_STREAM_SLOT_SIZE);
    CHECK(STREAM_NUM_SLOTS == 2);
    // At 48 kHz stereo PCM16 (192000 B/s), slot >= 500 ms and ring >= 1000 ms
    unsigned long slotMs = (unsigned long)STREAM_SLOT_SIZE * 1000UL / 192000UL;
    unsigned long ringMs = (unsigned long)(STREAM_SLOT_SIZE * STREAM_NUM_SLOTS) * 1000UL / 192000UL;
    CHECK(slotMs >= 500UL);
    CHECK(ringMs >= 1000UL);
    CHECK(STREAM_SLOT_SIZE * STREAM_NUM_SLOTS <= GTASA_3DS_AUDIO_MAX_BUFFER_BYTES);
    CHECK(STREAM_SLOT_SIZE * STREAM_NUM_SLOTS + 0x8000 <= GTASA_3DS_AUDIO_PCM_BUDGET);

    MockDevice device;
    CAEStreamingChannel channel(&device, 0);
    CHECK(channel.Initialise());
    CHECK(device.streamBytes == STREAM_SLOT_SIZE * STREAM_NUM_SLOTS);
    // Verify 3DS skips allocating the unused DirectSound dummy silence buffer
    CHECK(device.silenceBuffer == NULL && device.silenceBytes == 0);
}

void TestLooping()
{
    MockDevice device;
    CAEStreamingChannel channel(&device, 0);
    CHECK(channel.Initialise());

    unsigned int rewinds = 0;
    // Shorter than one slot so PrepareStream and refills both wrap
    MockDecoder *decoder = new MockDecoder(10, 48000, STREAM_SLOT_SIZE / 2, 0x22, &rewinds);
    CHECK(channel.PrepareStream(decoder, 1, false) == 0);
    CHECK(rewinds >= 3);
    channel.Play(0, 1, 1.0f);
    channel.Service();
    CHECK(channel.IsSoundPlaying());

    for (int step = 0; step < 6; step++) {
        device.streamBuffer->playPos = (step & 1) ? 0 : STREAM_SLOT_SIZE;
        channel.Service();
        CHECK(channel.IsSoundPlaying());
        CHECK(channel.GetPlayingTrackID() == 10);
    }
    CHECK(rewinds >= 10);
}

void TestNextTrackSameRate()
{
    MockDevice device;
    CAEStreamingChannel channel(&device, 0);
    CHECK(channel.Initialise());

    // Exact 2.5 slots so first refill switches seamlessly inside FillBuffer
    MockDecoder *first = new MockDecoder(20, 48000, STREAM_SLOT_SIZE * 2 + STREAM_SLOT_SIZE / 2, 0x30);
    MockDecoder *second = new MockDecoder(21, 48000, STREAM_SLOT_SIZE * 4, 0x40);
    CHECK(channel.PrepareStream(first, 0, false) == 0);
    CHECK(channel.SetNextStream(second) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();
    CHECK(channel.GetActiveTrackID() == 20);

    device.streamBuffer->playPos = STREAM_SLOT_SIZE;
    channel.Service();
    CHECK(channel.GetActiveTrackID() == 21);
    CHECK(channel.IsSoundPlaying());
    CHECK(device.streamBuffer->frequency == 48000);
    // Low bit of each 16-bit channel is forced on by AEStreamingChannel
    CHECK(device.streamBuffer->data[0] == (0x30 | 0x01));
    CHECK(device.streamBuffer->data[STREAM_SLOT_SIZE / 2] == (0x40 | 0x01));
}

void TestNextTrackRateSwitch()
{
    MockDevice device;
    CAEStreamingChannel channel(&device, 0);
    CHECK(channel.Initialise());

    MockDecoder *first = new MockDecoder(30, 48000, STREAM_SLOT_SIZE * 2 + STREAM_SLOT_SIZE / 2, 0x50);
    MockDecoder *second = new MockDecoder(31, 22050, STREAM_SLOT_SIZE * 4, 0x60);
    CHECK(channel.PrepareStream(first, 0, false) == 0);
    CHECK(channel.SetNextStream(second) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();
    CHECK(device.streamBuffer->frequency == 48000);

    // Slot 1 entered: refills slot 0 with tail of track 30 + silence, sets m_bSilenced
    device.streamBuffer->playPos = STREAM_SLOT_SIZE;
    channel.Service();
    CHECK(channel.GetActiveTrackID() == 30);

    // Slot 0 entered: fills slot 1 with silence, sets m_bNeedSwitch
    device.streamBuffer->playPos = 0;
    channel.Service();
    CHECK(channel.GetActiveTrackID() == 30);

    // Slot 1 entered: switches to track 31, applies 22050 Hz, restarts playback
    device.streamBuffer->playPos = STREAM_SLOT_SIZE;
    channel.Service();
    CHECK(channel.GetActiveTrackID() == 31);
    CHECK(device.streamBuffer->frequency == 22050);
    CHECK(device.streamBuffer->playing);
}

void TestCursorAndPlayTime()
{
    MockDevice device;
    CAEStreamingChannel channel(&device, 0);
    CHECK(channel.Initialise());

    // 48 kHz: 1 slot = 512 ms
    const long slotMs48 = (long)((uint64_t)STREAM_SLOT_SIZE * 1000 / (48000UL * 4));
    MockDecoder *decoder = new MockDecoder(40, 48000, STREAM_SLOT_SIZE * 10, 0x10);
    CHECK(channel.PrepareStream(decoder, 0, false) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();

    // Advance simulated clock by >= 1000 ms before each UpdatePlayTime check
    currentTimeMs = 2000;
    device.streamBuffer->playPos = 0;
    CHECK(channel.UpdatePlayTime() == 0);

    currentTimeMs += 1500;
    device.streamBuffer->playPos = STREAM_SLOT_SIZE / 2;
    CHECK(channel.UpdatePlayTime() == slotMs48 / 2);

    // Cursor enters slot 1 before slot 0 is refilled
    currentTimeMs += 1500;
    device.streamBuffer->playPos = STREAM_SLOT_SIZE + STREAM_SLOT_SIZE / 4;
    CHECK(channel.UpdatePlayTime() == slotMs48 + slotMs48 / 4);

    // Refill slot 0 (streamTime advances to 3 slots, lastWrittenSlot = 1)
    channel.Service();
    currentTimeMs += 1500;
    device.streamBuffer->playPos = STREAM_SLOT_SIZE + STREAM_SLOT_SIZE / 2;
    CHECK(channel.UpdatePlayTime() == slotMs48 + slotMs48 / 2);

    // Cursor wraps to slot 0 before slot 1 is refilled
    currentTimeMs += 1500;
    device.streamBuffer->playPos = STREAM_SLOT_SIZE / 4;
    CHECK(channel.UpdatePlayTime() == 2 * slotMs48 + slotMs48 / 4);

    // Refill slot 1 (streamTime advances to 4 slots, lastWrittenSlot = 0)
    channel.Service();
    currentTimeMs += 1500;
    device.streamBuffer->playPos = STREAM_SLOT_SIZE / 2;
    CHECK(channel.UpdatePlayTime() == 2 * slotMs48 + slotMs48 / 2);

    // 32 kHz check: 1 slot = 768 ms
    const long slotMs32 = (long)((uint64_t)STREAM_SLOT_SIZE * 1000 / (32000UL * 4));
    MockDecoder *slow = new MockDecoder(41, 32000, STREAM_SLOT_SIZE * 8, 0x12);
    CHECK(channel.PrepareStream(slow, 0, true) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();
    device.streamBuffer->playPos = STREAM_SLOT_SIZE;
    channel.Service();
    currentTimeMs += 1500;
    device.streamBuffer->playPos = STREAM_SLOT_SIZE + STREAM_SLOT_SIZE / 2;
    CHECK(channel.UpdatePlayTime() == slotMs32 + slotMs32 / 2);
}

void TestStarvation()
{
    MockDevice device;
    CAEStreamingChannel channel(&device, 0);
    CHECK(channel.Initialise());

    // 2.5 slots, non-looping, no next stream
    MockDecoder *decoder = new MockDecoder(50, 48000, STREAM_SLOT_SIZE * 2 + STREAM_SLOT_SIZE / 2, 0x70);
    CHECK(channel.PrepareStream(decoder, 0, false) == 0);
    channel.Play(0, 0, 1.0f);
    channel.Service();
    CHECK(channel.IsSoundPlaying());

    // Slot 1 entered: short read marks STREAM_STATUS_STARVED
    device.streamBuffer->playPos = STREAM_SLOT_SIZE;
    channel.Service();
    CHECK(channel.GetPlayTime() == STREAM_STATUS_STARVED);
    CHECK(device.streamBuffer->playing);

    // Slot 0 entered: starved branch writes silence and arms stop
    device.streamBuffer->playPos = 0;
    channel.Service();
    CHECK(channel.GetPlayTime() == STREAM_STATUS_STARVED);
    CHECK(device.streamBuffer->playing);

    // Slot 1 entered: starved branch stops buffer and enters STREAM_STATUS_STOPPED
    device.streamBuffer->playPos = STREAM_SLOT_SIZE;
    channel.Service();
    CHECK(channel.GetPlayTime() == STREAM_STATUS_STOPPED);
    CHECK(!channel.IsSoundPlaying());
    CHECK(!device.streamBuffer->playing);
}

class TestAudioChannel : public CAEAudioChannel {
public:
    TestAudioChannel(IDirectSound *device, IDirectSoundBuffer *buffer) : CAEAudioChannel(device, 1, 44100, 16)
    {
        m_pDirectSoundBuffer = buffer;
    }
    void Service() {}
    Bool8 IsSoundPlaying() { return false; }
    long int GetPlayTime() { return -1; }
    long int GetLength() { return 0; }
    void Play(Int16, Int8, float) {}
    void SynchPlayback() {}
    void Stop() {}
};

void TestChannelCountDecrement()
{
    g_numSoundChannelsUsed = 10;
    MockDevice device;
    {
        TestAudioChannel empty(&device, NULL);
    }
    CHECK(g_numSoundChannelsUsed == 10);

    {
        TestAudioChannel active(&device, new MockBuffer(64, 44100));
    }
    CHECK(g_numSoundChannelsUsed == 9);
}

}  // namespace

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
uint64 CAEAudioUtility::GetCurrentTimeInMilliseconds() { return currentTimeMs; }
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

extern "C" {
unsigned long long PortAudioStatsNow() { return 0; }
unsigned long long PortAudioStatsElapsedUs(unsigned long long) { return 0; }
void PortAudioStatsStreamRefill(unsigned long long, unsigned long, unsigned long) {}
void PortAudioStatsStreamStarved() {}
void PortAudioStatsStreamOverrun() {}
}

int main()
{
    TestBudgetsAndHeadroom();
    TestLooping();
    TestNextTrackSameRate();
    TestNextTrackRateSwitch();
    TestCursorAndPlayTime();
    TestStarvation();
    TestChannelCountDecrement();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return 0;
}
