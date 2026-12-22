#include <3ds.h>
#include <dsound.h>

#include "audio_hooks_3ds.h"
#include "audio_reverb_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#ifdef GTASA_3DS_TEST_HARNESS
#include "sound_dump_3ds.h"
#endif
#include "suspend_3ds.h"
#include "threads_3ds.h"
#ifdef __3DS__
extern "C" {
#include "opendsp_cdc.h"
}
#else
static const u8 opendsp_cdc[4] = {0};
static const u32 opendsp_cdc_size = sizeof(opendsp_cdc);
#endif

#include <math.h>
#ifndef __3DS__
#include <sched.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

extern "C" {
extern const GUID GUID_NULL = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
extern const GUID IID_IDirectSound3DListener = {0x279AFA84, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
extern const GUID IID_IDirectSound3DBuffer = {0x279AFA86, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
extern const GUID IID_IKsPropertySet = {0x31efac30, 0x515c, 0x11d0, {0xa9, 0xaa, 0x00, 0xaa, 0x00, 0x61, 0xbe, 0x93}};
extern const GUID IID_IDirectSoundFXParamEq = {0xc03ca9fe, 0xfe90, 0x4204, {0x80, 0x78, 0x82, 0x33, 0x4c, 0xd1, 0x77, 0xda}};
extern const GUID GUID_DSFX_STANDARD_PARAMEQ = {0x120ced89, 0x3bf4, 0x4173, {0xa1, 0x32, 0x3c, 0xb4, 0x06, 0xcf, 0x32, 0x31}};
extern const GUID GUID_All_Objects = {0xaa114de5, 0xc262, 0x4169, {0xa1, 0xc8, 0x23, 0xd6, 0x98, 0xcc, 0x73, 0xb5}};
extern const GUID EAXPROPERTYID_EAX40_Context = {0x1d4870ad, 0x0def, 0x43c0, {0xa4, 0x0c, 0x52, 0x36, 0x32, 0x29, 0x63, 0x42}};
extern const GUID EAXPROPERTYID_EAX40_FXSlot0 = {0xc4d79f1e, 0xf1ac, 0x436b, {0xa8, 0x1d, 0xa7, 0x38, 0xe7, 0x04, 0x54, 0x69}};
extern const GUID EAXPROPERTYID_EAX40_Source = {0x1b86b823, 0x22df, 0x4eae, {0x8b, 0x3c, 0x12, 0x78, 0xce, 0x54, 0x42, 0x27}};
}

extern "C" HRESULT WINAPI CoInitialize(LPVOID) { return S_OK; }
extern "C" void WINAPI CoUninitialize(void) {}

namespace {

const unsigned int OUTPUT_RATE = 32728;
const unsigned int OUTPUT_FRAMES = GTASA_3DS_AUDIO_OUTPUT_FRAMES;
const unsigned int OUTPUT_BUFFERS = GTASA_3DS_AUDIO_OUTPUT_BUFFERS;
const unsigned int MAX_BUFFERS = GTASA_3DS_AUDIO_MAX_BUFFERS;
const unsigned int MAX_BUFFER_BYTES = GTASA_3DS_AUDIO_MAX_BUFFER_BYTES;
const unsigned int TOTAL_BUFFER_BYTES = GTASA_3DS_AUDIO_PCM_BUDGET;
const unsigned int MAX_EQ_BANDS = 2;
const float SOFTWARE_3D_GAIN = 0.5754399f;
const float REVERB_MONO_SEND_SCALE = 0.7071068f;
const ULONG EAX_DEFERRED_FLAG = 0x80000000u;
const ULONG EAXCONTEXT_PRIMARYFXSLOTID_ID = 2u;
const ULONG EAXREVERB_ENVIRONMENT_ID = 2u;
const ULONG EAXREVERB_ROOM_ID = 5u;
const ULONG EAXSOURCE_ROOM_ID = 7u;

struct ListenerState {
    float position[3];
    float front[3];
    float top[3];
    float side[3];
    float sideLength;
    float frontLength;
    float topLength;
    float rolloff;
    // Stored for bookkeeping only because the game computes Doppler in software.
    float doppler;
};

struct PendingListenerState {
    float position[3];
    float front[3];
    float top[3];
    float rolloff;
    float doppler;
    bool positionDirty;
    bool orientationDirty;
    bool rolloffDirty;
    bool dopplerDirty;
};

ListenerState listener = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f},
                          {1.0f, 0.0f, 0.0f}, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
PendingListenerState pendingListener = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f},
                                        1.0f, 1.0f, false, false, false, false};
uint32_t listenerPanGen = 1;
uint32_t deferredCommitGen = 0;
LightLock listenerLock;
LightLock buffersLock;
LightLock reverbLock;
bool audioLocksInitialized;
PortAudioReverbPending pendingReverb = {0u, 0u, PORT_AUDIO_REVERB_ROOM_MIN_MB, 0u};
PortAudioReverb3ds mixerReverb;

void UpdateListenerBasisLocked()
{
    listener.side[0] = listener.top[1] * listener.front[2] - listener.top[2] * listener.front[1];
    listener.side[1] = listener.top[2] * listener.front[0] - listener.top[0] * listener.front[2];
    listener.side[2] = listener.top[0] * listener.front[1] - listener.top[1] * listener.front[0];
    listener.sideLength = sqrtf(listener.side[0] * listener.side[0] + listener.side[1] * listener.side[1] +
                                listener.side[2] * listener.side[2]);
    listener.frontLength = sqrtf(listener.front[0] * listener.front[0] + listener.front[1] * listener.front[1] +
                                 listener.front[2] * listener.front[2]);
    listener.topLength = sqrtf(listener.top[0] * listener.top[0] + listener.top[1] * listener.top[1] +
                               listener.top[2] * listener.top[2]);
    if (listener.sideLength == 0.0f || listener.frontLength == 0.0f || listener.topLength == 0.0f) {
        listener.sideLength = listener.frontLength = listener.topLength = 1.0f;
        listener.side[0] = listener.side[1] = listener.side[2] = 0.0f;
    }
}

void BumpListenerPanGenLocked()
{
    listenerPanGen++;
    if (listenerPanGen == 0)
        listenerPanGen = 1;
}

float GainFromVolume(LONG volume)
{
    if (volume <= DSBVOLUME_MIN)
        return 0.0f;
    if (volume >= DSBVOLUME_MAX)
        return 1.0f;
    return powf(10.0f, (float)volume / 2000.0f);
}

void PanGains(const ListenerState &state, const float position[3], float &left, float &right)
{
    float relative[3] = {position[0] - state.position[0], position[1] - state.position[1],
                         position[2] - state.position[2]};
    float x = (relative[0] * state.side[0] + relative[1] * state.side[1] + relative[2] * state.side[2]) /
              state.sideLength;
    float y = (relative[0] * state.front[0] + relative[1] * state.front[1] + relative[2] * state.front[2]) /
              state.frontLength;
    float z = (relative[0] * state.top[0] + relative[1] * state.top[1] + relative[2] * state.top[2]) /
              state.topLength;
    float horizontal = sqrtf(x * x + y * y);
    float pan = 0.0f;
    if (horizontal > 0.0f) {
        pan = x / (horizontal + fabsf(y) + 0.0183f * fabsf(z));
        if (horizontal < 2.5f)
            pan *= horizontal / 2.5f;
    }

    float gain = SOFTWARE_3D_GAIN;
    float distance = sqrtf(horizontal * horizontal + z * z);
    if (state.rolloff > 0.0f && distance > 1.0f)
        gain /= 1.0f + state.rolloff * (distance - 1.0f);
    left = gain * sqrtf((1.0f - pan) * 0.5f);
    right = gain * sqrtf((1.0f + pan) * 0.5f);
}

struct EqBand {
    DSFXParamEq params;
    float b0, b1, b2, a1, a2;
    float z1[2], z2[2];

    void Reset(DWORD sampleRate)
    {
        params.fCenter = 8000.0f;
        params.fBandwidth = 12.0f;
        params.fGain = 0.0f;
        z1[0] = z1[1] = z2[0] = z2[1] = 0.0f;
        Design(sampleRate);
    }

    void Design(DWORD sampleRate)
    {
        float amplitude = powf(10.0f, params.fGain / 40.0f);
        float omega = 2.0f * (float)M_PI * params.fCenter / (float)sampleRate;
        float octaves = params.fBandwidth / 12.0f;
        float alpha = sinf(omega) * sinhf(logf(2.0f) / 2.0f * octaves * omega / sinf(omega));
        float a0 = 1.0f + alpha / amplitude;
        b0 = (1.0f + alpha * amplitude) / a0;
        b1 = -2.0f * cosf(omega) / a0;
        b2 = (1.0f - alpha * amplitude) / a0;
        a1 = b1;
        a2 = (1.0f - alpha / amplitude) / a0;
    }

    float Run(int channel, float input)
    {
        float output = b0 * input + z1[channel];
        z1[channel] = b1 * input - a1 * output + z2[channel];
        z2[channel] = b2 * input - a2 * output;
        return output;
    }
};

class Buffer;

HRESULT CreateListener(void **object);
unsigned int SnapshotBuffers(Buffer *snapshot[MAX_BUFFERS]);

Buffer *firstBuffer;
unsigned int bufferCount;
unsigned int bufferBytes;
bool deviceOpen;

class Buffer3D : public IDirectSound3DBuffer {
public:
    Buffer *owner;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object);
    ULONG STDMETHODCALLTYPE AddRef();
    ULONG STDMETHODCALLTYPE Release();
    HRESULT STDMETHODCALLTYPE SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply);
};

class Buffer : public IDirectSoundBuffer8 {
    volatile LONG refs;
    bool primary;
    bool registered;
    DWORD caps;
    unsigned char *data;
    DWORD size;
    DWORD capacity;
    DWORD sampleRate;
    DWORD playbackRate;
    WORD blockAlign;
    WORD channels;
    WORD bits;
    LONG volume;
    float gain;
    bool gainDirty;
    uint64_t position;
    bool looping;
    bool playing;
    Buffer3D facet;
    float sourcePosition[3];
    float pendingPosition[3];
    uint32_t pendingCommitGen;
    bool positionDeferred;
    float panLeft, panRight;
    bool panDirty;
    uint32_t panListenerGen;
    float mixLeft, mixRight;
    bool mixSnapPending;
    LONG mixSnapVolume;
    DWORD fxCount;
    EqBand fx[MAX_EQ_BANDS];
    LONG reverbRoomMb;
    float reverbSendGain;
    LightLock lock;

    float Sample(DWORD frame, DWORD next, int channel, unsigned int fraction)
    {
        float first;
        float second;
        if (bits == 16) {
            const short *samples = (const short *)data;
            first = samples[frame * channels + channel];
            second = samples[next * channels + channel];
        } else {
            first = (int)data[frame * channels + channel] - 128;
            second = (int)data[next * channels + channel] - 128;
            first *= 256.0f;
            second *= 256.0f;
        }
        return first + (second - first) * ((float)fraction / 4096.0f);
    }

public:
    Buffer *next;
    Buffer *previous;

    Buffer()
        : refs(1), primary(false), registered(false), caps(0), data(NULL), size(0), capacity(0), sampleRate(0),
          playbackRate(0), blockAlign(1), channels(1), bits(16), volume(DSBVOLUME_MAX), gain(1.0f), gainDirty(false),
          position(0), looping(false), playing(false), pendingCommitGen(0), positionDeferred(false), panLeft(1.0f),
          panRight(1.0f), panDirty(false), panListenerGen(0), mixLeft(1.0f), mixRight(1.0f), mixSnapPending(false),
          mixSnapVolume(DSBVOLUME_MAX), fxCount(0), reverbRoomMb(0), reverbSendGain(0.0f), next(NULL), previous(NULL)
    {
        sourcePosition[0] = sourcePosition[1] = sourcePosition[2] = 0.0f;
        pendingPosition[0] = pendingPosition[1] = pendingPosition[2] = 0.0f;
        facet.owner = this;
        LightLock_Init(&lock);
    }

    ~Buffer()
    {
        if (registered) {
            LightLock_Lock(&buffersLock);
            if (previous)
                previous->next = next;
            else
                firstBuffer = next;
            if (next)
                next->previous = previous;
            bufferCount--;
            bufferBytes -= capacity;
            LightLock_Unlock(&buffersLock);
        }
        free(data);
    }

    HRESULT Create(LPCDSBUFFERDESC desc)
    {
        caps = desc->dwFlags;
        if (caps & DSBCAPS_PRIMARYBUFFER) {
            primary = true;
            return DS_OK;
        }
        const WAVEFORMATEX *format = desc->lpwfxFormat;
        if (!format || format->wFormatTag != WAVE_FORMAT_PCM || !desc->dwBufferBytes || format->nChannels < 1 ||
            format->nChannels > 2 || (format->wBitsPerSample != 8 && format->wBitsPerSample != 16))
            return DSERR_INVALIDPARAM;
        if ((caps & DSBCAPS_CTRL3D) && format->nChannels != 1)
            return DSERR_INVALIDPARAM;

        sampleRate = playbackRate = format->nSamplesPerSec;
        channels = format->nChannels;
        bits = format->wBitsPerSample;
        blockAlign = format->nBlockAlign ? format->nBlockAlign : channels * (bits / 8);
        size = desc->dwBufferBytes / blockAlign * blockAlign;
        if (!size || size > MAX_BUFFER_BYTES)
            return DSERR_INVALIDPARAM;
        capacity = size;
        data = (unsigned char *)(caps & GTASA_3DS_DSBCAPS_UNCLEARED ? malloc(size) : calloc(1, size));
        if (!data)
            return DSERR_GENERIC;
        panLeft = panRight = 1.0f;
        panDirty = (caps & DSBCAPS_CTRL3D) != 0;
        panListenerGen = 0;
        reverbRoomMb = 0;
        reverbSendGain = (caps & DSBCAPS_CTRL3D) ? 1.0f : 0.0f;
        return DS_OK;
    }

    DWORD GetCapacity() const { return capacity; }

    bool Reuse(LPCDSBUFFERDESC desc, LONG expectedRefs)
    {
        if (primary || !data || !desc || (desc->dwFlags & DSBCAPS_PRIMARYBUFFER))
            return false;
        const WAVEFORMATEX *format = desc->lpwfxFormat;
        if (!format || format->wFormatTag != WAVE_FORMAT_PCM || !desc->dwBufferBytes || format->nChannels < 1 ||
            format->nChannels > 2 || (format->wBitsPerSample != 8 && format->wBitsPerSample != 16))
            return false;
        if ((desc->dwFlags & DSBCAPS_CTRL3D) && format->nChannels != 1)
            return false;
        WORD newBlockAlign = format->nBlockAlign ? format->nBlockAlign : format->nChannels * (format->wBitsPerSample / 8);
        DWORD newSize = desc->dwBufferBytes / newBlockAlign * newBlockAlign;
        if (!newSize || newSize > capacity)
            return false;

        LightLock_Lock(&lock);
        // Reuse only when idle and unreferenced by fade or mixer threads.
        if (playing || __atomic_load_n(&refs, __ATOMIC_ACQUIRE) != expectedRefs) {
            LightLock_Unlock(&lock);
            return false;
        }
        caps = desc->dwFlags;
        sampleRate = playbackRate = format->nSamplesPerSec;
        channels = format->nChannels;
        bits = format->wBitsPerSample;
        blockAlign = newBlockAlign;
        size = newSize;
        volume = DSBVOLUME_MAX;
        gain = 1.0f;
        gainDirty = false;
        position = 0;
        looping = false;
        playing = false;
        sourcePosition[0] = sourcePosition[1] = sourcePosition[2] = 0.0f;
        pendingPosition[0] = pendingPosition[1] = pendingPosition[2] = 0.0f;
        pendingCommitGen = 0;
        positionDeferred = false;
        panLeft = panRight = 1.0f;
        panDirty = (caps & DSBCAPS_CTRL3D) != 0;
        panListenerGen = 0;
        mixLeft = mixRight = 1.0f;
        mixSnapPending = false;
        mixSnapVolume = DSBVOLUME_MAX;
        fxCount = 0;
        reverbRoomMb = 0;
        reverbSendGain = (caps & DSBCAPS_CTRL3D) ? 1.0f : 0.0f;
        if (!(caps & GTASA_3DS_DSBCAPS_UNCLEARED))
            memset(data, 0, size);
        LightLock_Unlock(&lock);
        return true;
    }

    HRESULT Register()
    {
        if (primary)
            return DS_OK;
        LightLock_Lock(&buffersLock);
        if (bufferCount >= MAX_BUFFERS || bufferBytes + capacity > TOTAL_BUFFER_BYTES) {
            LightLock_Unlock(&buffersLock);
            return DSERR_GENERIC;
        }
        next = firstBuffer;
        if (next)
            next->previous = this;
        firstBuffer = this;
        bufferCount++;
        bufferBytes += capacity;
        registered = true;
        LightLock_Unlock(&buffersLock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object);
    // Increment reference count only while positive to block use-after-free during destruction.
    bool TryAddRef()
    {
        LONG current = __atomic_load_n(&refs, __ATOMIC_ACQUIRE);
        while (current > 0) {
            if (__atomic_compare_exchange_n(&refs, &current, current + 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                return true;
        }
        return false;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (!left)
            delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE GetCurrentPosition(LPDWORD play, LPDWORD write)
    {
        LightLock_Lock(&lock);
        DWORD cursor = (DWORD)(position >> 16) * blockAlign;
        LightLock_Unlock(&lock);
        if (play)
            *play = cursor;
        if (write)
            *write = cursor;
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE GetVolume(LPLONG out)
    {
        LightLock_Lock(&lock);
        *out = volume;
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE GetStatus(LPDWORD status)
    {
        LightLock_Lock(&lock);
        *status = 0;
        if (playing) {
            *status = DSBSTATUS_PLAYING | DSBSTATUS_LOCSOFTWARE;
            if (looping)
                *status |= DSBSTATUS_LOOPING;
        }
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE Lock(DWORD offset, DWORD bytes, LPVOID *audio1, LPDWORD bytes1, LPVOID *audio2,
                                   LPDWORD bytes2, DWORD flags)
    {
        LightLock_Lock(&lock);
        if (!data) {
            LightLock_Unlock(&lock);
            return DSERR_INVALIDPARAM;
        }
        if (flags & DSBLOCK_ENTIREBUFFER) {
            offset = 0;
            bytes = size;
        }
        if (offset >= size || bytes > size) {
            LightLock_Unlock(&lock);
            return DSERR_INVALIDPARAM;
        }
        DWORD first = size - offset < bytes ? size - offset : bytes;
        *audio1 = data + offset;
        *bytes1 = first;
        if (audio2)
            *audio2 = first < bytes ? data : NULL;
        if (bytes2)
            *bytes2 = bytes - first;
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE Unlock(LPVOID, DWORD, LPVOID, DWORD) { return DS_OK; }

    HRESULT STDMETHODCALLTYPE Play(DWORD, DWORD, DWORD flags)
    {
        if (!data)
            return DSERR_INVALIDPARAM;
        LightLock_Lock(&lock);
        looping = (flags & DSBPLAY_LOOPING) != 0;
        playing = true;
        mixSnapPending = true;
        mixSnapVolume = volume;
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE SetCurrentPosition(DWORD cursor)
    {
        LightLock_Lock(&lock);
        DWORD frame = cursor / blockAlign;
        DWORD frames = size / blockAlign;
        position = (uint64_t)(frame < frames ? frame : 0) << 16;
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE SetFormat(LPCWAVEFORMATEX) { return primary ? DS_OK : DSERR_INVALIDPARAM; }

    HRESULT STDMETHODCALLTYPE SetVolume(LONG value)
    {
        if (value < DSBVOLUME_MIN)
            value = DSBVOLUME_MIN;
        if (value > DSBVOLUME_MAX)
            value = DSBVOLUME_MAX;
        LightLock_Lock(&lock);
        if (value != volume) {
            volume = value;
            gainDirty = true;
        }
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE SetFrequency(DWORD frequency)
    {
        LightLock_Lock(&lock);
        playbackRate = frequency ? frequency : sampleRate;
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE Stop()
    {
        LightLock_Lock(&lock);
        playing = false;
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE Restore() { return DS_OK; }

    HRESULT STDMETHODCALLTYPE SetFX(DWORD count, LPDSEFFECTDESC effects, LPDWORD results)
    {
        if (primary || !(caps & DSBCAPS_CTRLFX) || count > MAX_EQ_BANDS || (count && !effects) || bits != 16)
            return DSERR_INVALIDPARAM;
        LightLock_Lock(&lock);
        if (playing) {
            LightLock_Unlock(&lock);
            return DSERR_INVALIDCALL;
        }
        for (DWORD i = 0; i < count; i++) {
            if (effects[i].guidDSFXClass != GUID_DSFX_STANDARD_PARAMEQ) {
                LightLock_Unlock(&lock);
                return DSERR_UNSUPPORTED;
            }
        }
        fxCount = count;
        for (DWORD i = 0; i < count; i++) {
            fx[i].Reset(sampleRate);
            if (results)
                results[i] = 2;
        }
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    HRESULT STDMETHODCALLTYPE GetObjectInPath(REFGUID object, DWORD index, REFGUID iid, LPVOID *out);

    HRESULT SetEq(DWORD index, LPCDSFXParamEq params)
    {
        if (!params || params->fCenter < 80.0f || params->fCenter > 16000.0f ||
            params->fCenter > (float)sampleRate / 3.0f || params->fBandwidth < 1.0f || params->fBandwidth > 36.0f ||
            params->fGain < -15.0f || params->fGain > 15.0f)
            return E_INVALIDARG;
        LightLock_Lock(&lock);
        if (index < fxCount) {
            fx[index].params = *params;
            fx[index].Design(sampleRate);
        }
        LightLock_Unlock(&lock);
        return DS_OK;
    }

    void SetPosition3D(float x, float y, float z, DWORD apply)
    {
        uint32_t commitGen = __atomic_load_n(&deferredCommitGen, __ATOMIC_ACQUIRE);
        LightLock_Lock(&lock);
        if (apply == DS3D_DEFERRED) {
            // Promote any earlier deferred position committed before the mixer ran.
            if (positionDeferred && (int32_t)(commitGen - pendingCommitGen) > 0) {
                if (sourcePosition[0] != pendingPosition[0] || sourcePosition[1] != pendingPosition[1] ||
                    sourcePosition[2] != pendingPosition[2]) {
                    sourcePosition[0] = pendingPosition[0];
                    sourcePosition[1] = pendingPosition[1];
                    sourcePosition[2] = pendingPosition[2];
                    panDirty = true;
                }
            }
            pendingPosition[0] = x;
            pendingPosition[1] = y;
            pendingPosition[2] = z;
            pendingCommitGen = commitGen;
            positionDeferred = true;
            LightLock_Unlock(&lock);
            return;
        }
        if (sourcePosition[0] != x || sourcePosition[1] != y || sourcePosition[2] != z) {
            sourcePosition[0] = x;
            sourcePosition[1] = y;
            sourcePosition[2] = z;
            panDirty = true;
        }
        positionDeferred = false;
        LightLock_Unlock(&lock);
    }

    void SetReverbRoom(LONG roomMb)
    {
        LightLock_Lock(&lock);
        reverbRoomMb = roomMb;
        reverbSendGain = (caps & DSBCAPS_CTRL3D)
                             ? PortAudioReverbGainFromMb((int32_t)roomMb, PORT_AUDIO_REVERB_SOURCE_MIN_MB,
                                                         PORT_AUDIO_REVERB_SOURCE_MAX_MB)
                             : 0.0f;
        LightLock_Unlock(&lock);
    }

    void Mix(float *output, float *reverbSend, unsigned int outputFrames, const ListenerState &mixListener,
             uint32_t mixListenerGen, uint32_t mixCommitGen)
    {
        LightLock_Lock(&lock);
        if (!playing || !size || !outputFrames) {
            LightLock_Unlock(&lock);
            return;
        }

        if (positionDeferred && (int32_t)(mixCommitGen - pendingCommitGen) > 0) {
            if (sourcePosition[0] != pendingPosition[0] || sourcePosition[1] != pendingPosition[1] ||
                sourcePosition[2] != pendingPosition[2]) {
                sourcePosition[0] = pendingPosition[0];
                sourcePosition[1] = pendingPosition[1];
                sourcePosition[2] = pendingPosition[2];
                panDirty = true;
            }
            positionDeferred = false;
        }
        if (gainDirty) {
            gain = GainFromVolume(volume);
            gainDirty = false;
        }
        float snapGain = 0.0f;
        if (mixSnapPending)
            snapGain = (mixSnapVolume == volume) ? gain : GainFromVolume(mixSnapVolume);
        // Recompute 3D panning on Core 2 only when audible and parameters changed.
        if (gain != 0.0f || (mixSnapPending && snapGain != 0.0f)) {
            if (caps & DSBCAPS_CTRL3D) {
                if (panDirty || panListenerGen != mixListenerGen) {
                    PanGains(mixListener, sourcePosition, panLeft, panRight);
                    panDirty = false;
                    panListenerGen = mixListenerGen;
                }
            } else {
                panLeft = panRight = 1.0f;
                panDirty = false;
            }
        }
        if (mixSnapPending) {
            mixLeft = snapGain * panLeft;
            mixRight = snapGain * panRight;
            mixSnapPending = false;
        }

        const DWORD frameCount = size / blockAlign;
        const uint64_t end = (uint64_t)frameCount << 16;
        const uint64_t step = ((uint64_t)playbackRate << 16) / OUTPUT_RATE;
        const float targetLeft = gain * panLeft;
        const float targetRight = gain * panRight;
        // Advance playback cursor directly without resampling when left and right gains are zero.
        if (mixLeft == 0.0f && mixRight == 0.0f && targetLeft == 0.0f && targetRight == 0.0f) {
            uint64_t advance = step * outputFrames;
            if (looping) {
                if (position >= end)
                    position = 0;
                position = (position + advance) % end;
            } else if (position >= end || end - position <= step * (outputFrames - 1)) {
                playing = false;
                position = 0;
            } else {
                position += advance;
            }
            for (DWORD band = 0; band < fxCount; band++) {
                fx[band].z1[0] = fx[band].z1[1] = 0.0f;
                fx[band].z2[0] = fx[band].z2[1] = 0.0f;
            }
            LightLock_Unlock(&lock);
            return;
        }
        const float leftStep = (targetLeft - mixLeft) / outputFrames;
        const float rightStep = (targetRight - mixRight) / outputFrames;
        const float sendScale =
            (reverbSend && (caps & DSBCAPS_CTRL3D) && reverbSendGain > 0.0f) ? (reverbSendGain * REVERB_MONO_SEND_SCALE)
                                                                             : 0.0f;
        float left = mixLeft;
        float right = mixRight;

        for (unsigned int i = 0; i < outputFrames; i++) {
            if (position >= end) {
                if (looping)
                    position = 0;
                else {
                    playing = false;
                    position = 0;
                    break;
                }
            }
            DWORD frame = (DWORD)(position >> 16);
            DWORD next = frame + 1;
            if (next >= frameCount)
                next = looping ? 0 : frame;
            unsigned int fraction = ((unsigned int)position >> 4) & 0xfff;
            left += leftStep;
            right += rightStep;

            if (channels == 1) {
                float sample = Sample(frame, next, 0, fraction);
                for (DWORD band = 0; band < fxCount; band++)
                    sample = fx[band].Run(0, sample);
                output[i * 2] += sample * left;
                output[i * 2 + 1] += sample * right;
                if (sendScale > 0.0f)
                    reverbSend[i] += sample * (left + right) * sendScale;
            } else {
                float sampleLeft = Sample(frame, next, 0, fraction);
                float sampleRight = Sample(frame, next, 1, fraction);
                for (DWORD band = 0; band < fxCount; band++) {
                    sampleLeft = fx[band].Run(0, sampleLeft);
                    sampleRight = fx[band].Run(1, sampleRight);
                }
                output[i * 2] += sampleLeft * left;
                output[i * 2 + 1] += sampleRight * right;
            }

            position += step;
            while (looping && position >= end)
                position -= end;
        }
        mixLeft = targetLeft;
        mixRight = targetRight;
        LightLock_Unlock(&lock);
    }
};

class PropertySet : public IKsPropertySet {
    volatile LONG refs;
    Buffer *owner;

public:
    explicit PropertySet(Buffer *buffer) : refs(1), owner(buffer) { owner->AddRef(); }
    ~PropertySet() { owner->Release(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **object)
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE Set(REFGUID set, ULONG id, LPVOID, ULONG, LPVOID data, ULONG length)
    {
        id &= ~EAX_DEFERRED_FLAG;
        if (!data)
            return E_INVALIDARG;
        if (set == EAXPROPERTYID_EAX40_Context && id == EAXCONTEXT_PRIMARYFXSLOTID_ID && length >= sizeof(GUID))
            return *(const GUID *)data == EAXPROPERTYID_EAX40_FXSlot0 ? DS_OK : E_INVALIDARG;
        if (set == EAXPROPERTYID_EAX40_FXSlot0 && id == EAXREVERB_ENVIRONMENT_ID && length >= 4) {
            uint32_t env = *(const uint32_t *)data;
            LightLock_Lock(&reverbLock);
            bool ok = PortAudioReverbPendingSetEnvironment(&pendingReverb, env);
            LightLock_Unlock(&reverbLock);
            return ok ? DS_OK : E_INVALIDARG;
        }
        if (set == EAXPROPERTYID_EAX40_FXSlot0 && id == EAXREVERB_ROOM_ID && length >= 4) {
            int32_t room = *(const int32_t *)data;
            uint32_t committedEnv = 0u;
            bool changed = false;
            LightLock_Lock(&reverbLock);
            uint32_t prevEnv = pendingReverb.environment;
            int32_t prevRoom = pendingReverb.roomMb;
            bool ok = PortAudioReverbPendingSetRoom(&pendingReverb, room);
            if (ok) {
                committedEnv = pendingReverb.environment;
                changed = (committedEnv != prevEnv || room != prevRoom);
            }
            LightLock_Unlock(&reverbLock);
            if (ok && changed) {
                char detail[48];
                snprintf(detail, sizeof(detail), "env=%u room=%d", (unsigned)committedEnv, (int)room);
                PortDiagEvent("audio reverb", detail);
            }
            return ok ? DS_OK : E_INVALIDARG;
        }
        if (set == EAXPROPERTYID_EAX40_Source && id == EAXSOURCE_ROOM_ID && length >= 4) {
            int32_t room = *(const int32_t *)data;
            if (room < PORT_AUDIO_REVERB_SOURCE_MIN_MB || room > PORT_AUDIO_REVERB_SOURCE_MAX_MB)
                return E_INVALIDARG;
            owner->SetReverbRoom((LONG)room);
            return DS_OK;
        }
        return E_NOTIMPL;
    }
};

HRESULT STDMETHODCALLTYPE Buffer3D::QueryInterface(REFIID iid, void **object)
{
    *object = NULL;
    if (iid == IID_IKsPropertySet) {
        *object = static_cast<IKsPropertySet *>(new PropertySet(owner));
        return DS_OK;
    }
    return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE Buffer3D::AddRef() { return owner->AddRef(); }
ULONG STDMETHODCALLTYPE Buffer3D::Release() { return owner->Release(); }
HRESULT STDMETHODCALLTYPE Buffer3D::SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply)
{
    owner->SetPosition3D(x, y, z, apply);
    return DS_OK;
}

class ParamEq : public IDirectSoundFXParamEq {
    volatile LONG refs;
    Buffer *owner;
    DWORD index;

public:
    ParamEq(Buffer *buffer, DWORD band) : refs(1), owner(buffer), index(band) { owner->AddRef(); }
    ~ParamEq() { owner->Release(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **object)
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXParamEq params) { return owner->SetEq(index, params); }
};

HRESULT STDMETHODCALLTYPE Buffer::QueryInterface(REFIID iid, void **object)
{
    *object = NULL;
    if (primary && iid == IID_IDirectSound3DListener)
        return CreateListener(object);
    if (!primary && (caps & DSBCAPS_CTRL3D) && iid == IID_IDirectSound3DBuffer) {
        AddRef();
        *object = static_cast<IDirectSound3DBuffer *>(&facet);
        return DS_OK;
    }
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE Buffer::GetObjectInPath(REFGUID object, DWORD index, REFGUID iid, LPVOID *out)
{
    *out = NULL;
    if (object != GUID_All_Objects && object != GUID_DSFX_STANDARD_PARAMEQ)
        return DSERR_OBJECTNOTFOUND;
    if (iid != IID_IDirectSoundFXParamEq)
        return E_NOINTERFACE;
    LightLock_Lock(&lock);
    DWORD count = fxCount;
    LightLock_Unlock(&lock);
    if (index >= count)
        return DSERR_OBJECTNOTFOUND;
    *out = static_cast<IDirectSoundFXParamEq *>(new ParamEq(this, index));
    return DS_OK;
}

class Listener : public IDirectSound3DListener {
    volatile LONG refs;

public:
    Listener() : refs(1) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **object)
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE SetPosition(D3DVALUE x, D3DVALUE y, D3DVALUE z, DWORD apply)
    {
        LightLock_Lock(&listenerLock);
        if (apply == DS3D_DEFERRED) {
            pendingListener.position[0] = x;
            pendingListener.position[1] = y;
            pendingListener.position[2] = z;
            pendingListener.positionDirty = true;
            LightLock_Unlock(&listenerLock);
            return DS_OK;
        }
        if (listener.position[0] != x || listener.position[1] != y || listener.position[2] != z) {
            listener.position[0] = x;
            listener.position[1] = y;
            listener.position[2] = z;
            BumpListenerPanGenLocked();
        }
        pendingListener.positionDirty = false;
        LightLock_Unlock(&listenerLock);
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetOrientation(D3DVALUE frontX, D3DVALUE frontY, D3DVALUE frontZ, D3DVALUE topX,
                                             D3DVALUE topY, D3DVALUE topZ, DWORD apply)
    {
        LightLock_Lock(&listenerLock);
        if (apply == DS3D_DEFERRED) {
            pendingListener.front[0] = frontX;
            pendingListener.front[1] = frontY;
            pendingListener.front[2] = frontZ;
            pendingListener.top[0] = topX;
            pendingListener.top[1] = topY;
            pendingListener.top[2] = topZ;
            pendingListener.orientationDirty = true;
            LightLock_Unlock(&listenerLock);
            return DS_OK;
        }
        if (listener.front[0] != frontX || listener.front[1] != frontY || listener.front[2] != frontZ ||
            listener.top[0] != topX || listener.top[1] != topY || listener.top[2] != topZ) {
            listener.front[0] = frontX;
            listener.front[1] = frontY;
            listener.front[2] = frontZ;
            listener.top[0] = topX;
            listener.top[1] = topY;
            listener.top[2] = topZ;
            UpdateListenerBasisLocked();
            BumpListenerPanGenLocked();
        }
        pendingListener.orientationDirty = false;
        LightLock_Unlock(&listenerLock);
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetRolloffFactor(D3DVALUE factor, DWORD apply)
    {
        LightLock_Lock(&listenerLock);
        if (apply == DS3D_DEFERRED) {
            pendingListener.rolloff = factor;
            pendingListener.rolloffDirty = true;
            LightLock_Unlock(&listenerLock);
            return DS_OK;
        }
        if (listener.rolloff != factor) {
            listener.rolloff = factor;
            BumpListenerPanGenLocked();
        }
        pendingListener.rolloffDirty = false;
        LightLock_Unlock(&listenerLock);
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetDopplerFactor(D3DVALUE factor, DWORD apply)
    {
        LightLock_Lock(&listenerLock);
        if (apply == DS3D_DEFERRED) {
            pendingListener.doppler = factor;
            pendingListener.dopplerDirty = true;
            LightLock_Unlock(&listenerLock);
            return DS_OK;
        }
        listener.doppler = factor;
        pendingListener.dopplerDirty = false;
        LightLock_Unlock(&listenerLock);
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE CommitDeferredSettings()
    {
        bool panChanged = false;
        LightLock_Lock(&listenerLock);
        if (pendingListener.positionDirty) {
            if (listener.position[0] != pendingListener.position[0] ||
                listener.position[1] != pendingListener.position[1] ||
                listener.position[2] != pendingListener.position[2]) {
                listener.position[0] = pendingListener.position[0];
                listener.position[1] = pendingListener.position[1];
                listener.position[2] = pendingListener.position[2];
                panChanged = true;
            }
            pendingListener.positionDirty = false;
        }
        if (pendingListener.orientationDirty) {
            if (listener.front[0] != pendingListener.front[0] || listener.front[1] != pendingListener.front[1] ||
                listener.front[2] != pendingListener.front[2] || listener.top[0] != pendingListener.top[0] ||
                listener.top[1] != pendingListener.top[1] || listener.top[2] != pendingListener.top[2]) {
                listener.front[0] = pendingListener.front[0];
                listener.front[1] = pendingListener.front[1];
                listener.front[2] = pendingListener.front[2];
                listener.top[0] = pendingListener.top[0];
                listener.top[1] = pendingListener.top[1];
                listener.top[2] = pendingListener.top[2];
                UpdateListenerBasisLocked();
                panChanged = true;
            }
            pendingListener.orientationDirty = false;
        }
        if (pendingListener.rolloffDirty) {
            if (listener.rolloff != pendingListener.rolloff) {
                listener.rolloff = pendingListener.rolloff;
                panChanged = true;
            }
            pendingListener.rolloffDirty = false;
        }
        if (pendingListener.dopplerDirty) {
            listener.doppler = pendingListener.doppler;
            pendingListener.dopplerDirty = false;
        }
        if (panChanged)
            BumpListenerPanGenLocked();
        __atomic_store_n(&deferredCommitGen, deferredCommitGen + 1, __ATOMIC_RELEASE);
        LightLock_Unlock(&listenerLock);
        return DS_OK;
    }
};

HRESULT CreateListener(void **object)
{
    *object = static_cast<IDirectSound3DListener *>(new Listener);
    return DS_OK;
}

unsigned int SnapshotBuffers(Buffer *snapshot[MAX_BUFFERS])
{
    unsigned int count = 0;
    LightLock_Lock(&buffersLock);
    for (Buffer *buffer = firstBuffer; buffer && count < MAX_BUFFERS; buffer = buffer->next) {
        if (buffer->TryAddRef())
            snapshot[count++] = buffer;
    }
    LightLock_Unlock(&buffersLock);
    return count;
}

class Device;
Device *activeDevice;
PortAudioMixerTickFn mixerTickCallback;
void *mixerTickContext;
volatile uint32_t mixerTickInFlight;

void RunMixerTick()
{
    if (!__atomic_load_n(&mixerTickCallback, __ATOMIC_ACQUIRE))
        return;
    __atomic_add_fetch(&mixerTickInFlight, 1u, __ATOMIC_SEQ_CST);
    PortAudioMixerTickFn tick = __atomic_load_n(&mixerTickCallback, __ATOMIC_SEQ_CST);
    if (tick)
        tick(__atomic_load_n(&mixerTickContext, __ATOMIC_RELAXED));
    __atomic_sub_fetch(&mixerTickInFlight, 1u, __ATOMIC_RELEASE);
}

class Device : public IDirectSound8 {
    volatile LONG refs;
    ndspWaveBuf waves[OUTPUT_BUFFERS];
    short *output;
    Thread mixerThread;
    LightEvent wake;
    LightEvent pausedEvent;
    LightEvent resumeEvent;
    PortWorkerStackWatermark mixerWatermark;
    volatile bool quit;
    volatile bool pauseRequested;
    volatile bool reverbResetPending;
    volatile uint32_t pauseEpoch;
    volatile uint32_t pausedEpoch;
    bool ndspStarted;
    bool openDspActive;
    bool silentOutput;
    bool mixerStackReserved;
    uint32_t appliedReverbGen;
    float mixed[OUTPUT_FRAMES * 2];
    float reverbSend[OUTPUT_FRAMES];

    static void MixerMain(void *parameter)
    {
        ((Device *)parameter)->RunMixer();
    }

    static void FrameCallback(void *parameter)
    {
        Device *device = (Device *)parameter;
        if (!__atomic_load_n(&device->quit, __ATOMIC_ACQUIRE))
            LightEvent_Signal(&device->wake);
    }

    void RunMixer()
    {
        while (!__atomic_load_n(&quit, __ATOMIC_ACQUIRE)) {
            if (__atomic_load_n(&pauseRequested, __ATOMIC_ACQUIRE)) {
                while (__atomic_load_n(&pauseRequested, __ATOMIC_ACQUIRE) &&
                       !__atomic_load_n(&quit, __ATOMIC_ACQUIRE)) {
                    uint32_t epoch = __atomic_load_n(&pauseEpoch, __ATOMIC_ACQUIRE);
                    if (__atomic_load_n(&pausedEpoch, __ATOMIC_RELAXED) != epoch) {
                        __atomic_store_n(&pausedEpoch, epoch, __ATOMIC_RELEASE);
                        LightEvent_Signal(&pausedEvent);
                    }
                    LightEvent_WaitTimeout(&resumeEvent, 1000000000LL);
                }
                if (__atomic_load_n(&quit, __ATOMIC_ACQUIRE))
                    break;
                if (__atomic_load_n(&pauseRequested, __ATOMIC_ACQUIRE))
                    continue;
            }
            if (!PortSuspendExiting()) {
                unsigned long long start = PortThreadsNow();
                RunMixerTick();
                ServiceOutput();
                PortThreadsBusy(PORT_THREAD_MIXER, start);
            }
            LightEvent_WaitTimeout(&wake, silentOutput ? 15000000 : 20000000);
        }
        LightEvent_Signal(&pausedEvent);
        PortMemoryWorkerStackLeave(&mixerWatermark);
    }

    void MixOutput(short *destination)
    {
        memset(mixed, 0, sizeof(mixed));
        ListenerState mixListener;
        uint32_t mixListenerGen;
        uint32_t mixCommitGen;
        LightLock_Lock(&listenerLock);
        mixListener = listener;
        mixListenerGen = listenerPanGen;
        mixCommitGen = deferredCommitGen;
        LightLock_Unlock(&listenerLock);

        if (__atomic_exchange_n(&reverbResetPending, false, __ATOMIC_ACQ_REL))
            PortAudioReverbReset(&mixerReverb);
        PortAudioReverbPending mixReverb;
        LightLock_Lock(&reverbLock);
        mixReverb = pendingReverb;
        LightLock_Unlock(&reverbLock);
        if (mixReverb.gen != appliedReverbGen) {
            PortAudioReverbConfigure(&mixerReverb, mixReverb.environment, mixReverb.roomMb);
            appliedReverbGen = mixReverb.gen;
        }
        float *sendPtr = NULL;
        if (destination && PortAudioReverbAcceptsSend(&mixerReverb)) {
            memset(reverbSend, 0, sizeof(reverbSend));
            sendPtr = reverbSend;
        }
        // Mix and release buffers off buffersLock so main-thread allocations never stall.
        Buffer *snapshot[MAX_BUFFERS];
        unsigned int count = SnapshotBuffers(snapshot);
        for (unsigned int i = 0; i < count; i++) {
            snapshot[i]->Mix(mixed, sendPtr, OUTPUT_FRAMES, mixListener, mixListenerGen, mixCommitGen);
            snapshot[i]->Release();
        }
        if (!destination)
            return;
        if (PortAudioReverbIsActive(&mixerReverb))
            PortAudioReverbProcessBlock(&mixerReverb, sendPtr, mixed, OUTPUT_FRAMES);
        for (unsigned int frame = 0; frame < OUTPUT_FRAMES * 2; frame++) {
            float sample = mixed[frame];
            int value = (int)(sample + (sample >= 0.0f ? 0.5f : -0.5f));
            destination[frame] = value > 32767 ? 32767 : value < -32768 ? -32768 : value;
        }
    }

    void ServiceOutput()
    {
        unsigned long long start = PortAudioStatsNow();
        if (silentOutput) {
            MixOutput(NULL);
            PortAudioStatsOutputService(1, 1, OUTPUT_BUFFERS, PortAudioStatsElapsedUs(start));
            return;
        }
        // Count drained NDSP wave buffers before refilling to measure audio headroom.
        unsigned int readyBefore = 0;
        for (unsigned int i = 0; i < OUTPUT_BUFFERS; i++) {
            if (waves[i].status == NDSP_WBUF_DONE || waves[i].status == NDSP_WBUF_FREE)
                readyBefore++;
        }
        unsigned int mixedBlocks = 0;
        for (unsigned int i = 0; i < OUTPUT_BUFFERS; i++) {
            if (waves[i].status != NDSP_WBUF_DONE && waves[i].status != NDSP_WBUF_FREE)
                continue;
            mixedBlocks++;
            MixOutput(waves[i].data_pcm16);
#ifdef GTASA_3DS_TEST_HARNESS
            PortSoundDumpBlock(waves[i].data_pcm16);
#endif
            DSP_FlushDataCache(waves[i].data_vaddr, OUTPUT_FRAMES * 4);
            ndspChnWaveBufAdd(0, &waves[i]);
        }
        if (mixedBlocks > 0)
            PortAudioStatsOutputService(readyBefore, mixedBlocks, OUTPUT_BUFFERS, PortAudioStatsElapsedUs(start));
    }

public:
    Device() : refs(1), output(NULL), mixerThread(NULL), quit(false), pauseRequested(false), reverbResetPending(false),
               pauseEpoch(0), pausedEpoch(0), ndspStarted(false), openDspActive(false), silentOutput(false),
               mixerStackReserved(false), appliedReverbGen(0u)
    {
        memset(waves, 0, sizeof(waves));
        LightEvent_Init(&wake, RESET_ONESHOT);
        LightEvent_Init(&pausedEvent, RESET_ONESHOT);
        LightEvent_Init(&resumeEvent, RESET_ONESHOT);
    }

    ~Device()
    {
        if (activeDevice == this)
            activeDevice = NULL;
        if (mixerThread) {
            // Capture kernel handle while mixer runs because threadGetHandle fails after exit.
            Handle mixerHandle = threadGetHandle(mixerThread);
            __atomic_store_n(&quit, true, __ATOMIC_RELEASE);
            __atomic_store_n(&pauseRequested, false, __ATOMIC_RELEASE);
            LightEvent_Signal(&resumeEvent);
            LightEvent_Signal(&wake);
            PortThreadFreeEnded(mixerThread, mixerHandle);
        }
        if (mixerStackReserved) {
            PortMemoryWorkerStackFree(GTASA_3DS_MIXER_STACK_SIZE);
            mixerStackReserved = false;
        }
        if (ndspStarted) {
            ndspSetCallback(NULL, NULL);
            ndspChnWaveBufClear(0);
            ndspExit();
            ndspUseComponent(NULL, 0, 0, 0);
        }
        if (output)
            linearFree(output);
        PortAudioStatsReport();
        deviceOpen = false;
    }

    void SuspendMixer()
    {
        if (!mixerThread || __atomic_load_n(&quit, __ATOMIC_ACQUIRE))
            return;
        uint32_t target = __atomic_add_fetch(&pauseEpoch, 1, __ATOMIC_ACQ_REL);
        __atomic_store_n(&pauseRequested, true, __ATOMIC_SEQ_CST);
        // Bound suspend wait to 500 ms (10 x 50 ms) so HOME never stalls.
        for (int attempt = 0; attempt < 10 && __atomic_load_n(&pausedEpoch, __ATOMIC_ACQUIRE) != target &&
                              !__atomic_load_n(&quit, __ATOMIC_ACQUIRE);
             attempt++) {
            LightEvent_Signal(&resumeEvent);
            LightEvent_Signal(&wake);
            LightEvent_WaitTimeout(&pausedEvent, 50000000LL);
        }
        // Clear reverb delay lines so resuming never replays stale pre-suspend tails.
        if (__atomic_load_n(&pausedEpoch, __ATOMIC_ACQUIRE) == target) {
            PortAudioReverbReset(&mixerReverb);
            __atomic_store_n(&reverbResetPending, false, __ATOMIC_RELEASE);
        } else {
            __atomic_store_n(&reverbResetPending, true, __ATOMIC_RELEASE);
        }
#ifdef __3DS__
        if (ndspStarted && !silentOutput && !__atomic_load_n(&quit, __ATOMIC_ACQUIRE))
            ndspChnSetPaused(0, true);
#endif
    }

    void ResumeMixer()
    {
        if (!mixerThread)
            return;
        __atomic_store_n(&reverbResetPending, true, __ATOMIC_RELEASE);
#ifdef __3DS__
        if (ndspStarted && !silentOutput && !PortSuspendExiting())
            ndspChnSetPaused(0, false);
#endif
        __atomic_store_n(&pauseRequested, false, __ATOMIC_RELEASE);
        LightEvent_Signal(&resumeEvent);
        LightEvent_Signal(&wake);
    }

    bool Open()
    {
        if (deviceOpen)
            return false;
        deviceOpen = true;
        if (!audioLocksInitialized) {
            LightLock_Init(&listenerLock);
            LightLock_Init(&buffersLock);
            LightLock_Init(&reverbLock);
            audioLocksInitialized = true;
        }
        LightLock_Lock(&listenerLock);
        listener.position[0] = listener.position[1] = listener.position[2] = 0.0f;
        listener.front[0] = listener.front[1] = 0.0f;
        listener.front[2] = 1.0f;
        listener.top[0] = listener.top[2] = 0.0f;
        listener.top[1] = 1.0f;
        listener.rolloff = 1.0f;
        listener.doppler = 1.0f;
        UpdateListenerBasisLocked();
        BumpListenerPanGenLocked();
        memset(&pendingListener, 0, sizeof(pendingListener));
        LightLock_Unlock(&listenerLock);
        LightLock_Lock(&reverbLock);
        PortAudioReverbPendingInit(&pendingReverb);
        LightLock_Unlock(&reverbLock);
        __atomic_store_n(&reverbResetPending, false, __ATOMIC_RELEASE);
        PortAudioReverbInit(&mixerReverb);
        appliedReverbGen = 0u;
        // Reset custom DSP component so every open prefers sdmc:/3ds/dspfirm.cdc first.
        ndspUseComponent(NULL, 0, 0, 0);
        openDspActive = false;
        Result result = ndspInit();
        if (R_FAILED(result)) {
            // Fall back to bundled OpenDSP firmware when dspfirm.cdc is unavailable.
            ndspUseComponent(opendsp_cdc, (u32)opendsp_cdc_size, 0xFF, 0xFF);
            Result fallbackResult = ndspInit();
            if (R_SUCCEEDED(fallbackResult)) {
                ndspStarted = true;
                openDspActive = true;
                PortDiagEvent("audio: OpenDSP fallback", "bundled firmware loaded; sdmc:/3ds/dspfirm.cdc absent");
            } else {
                ndspUseComponent(NULL, 0, 0, 0);
                PortDiagFailure("audio ndspInit", "ndsp", fallbackResult);
                silentOutput = true;
            }
        } else {
            ndspStarted = true;
        }
        if (ndspStarted) {
            // Move suspend hook ahead of libctru's ndsp hook installed by ndspInit.
            PortSuspendMoveToFront();
            output = (short *)linearAlloc(OUTPUT_FRAMES * OUTPUT_BUFFERS * 4);
            if (!output) {
                PortDiagFailure("audio output allocation", "linear", 0);
                silentOutput = true;
            }
        }
        PortAudioStatsInit(silentOutput, openDspActive && !silentOutput);

        if (!silentOutput) {
            ndspSetOutputMode(NDSP_OUTPUT_STEREO);
            ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
            ndspChnSetRate(0, (float)NDSP_SAMPLE_RATE);
            ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
            float mix[12];
            memset(mix, 0, sizeof(mix));
            mix[0] = mix[1] = 1.0f;
            ndspChnSetMix(0, mix);
            for (unsigned int i = 0; i < OUTPUT_BUFFERS; i++) {
                waves[i].data_vaddr = output + i * OUTPUT_FRAMES * 2;
                waves[i].nsamples = OUTPUT_FRAMES;
                waves[i].status = NDSP_WBUF_DONE;
            }
            ServiceOutput();
        }
        PortAudioStatsOutputPrimed();
        LightEvent_Init(&wake, RESET_ONESHOT);
        LightEvent_Init(&pausedEvent, RESET_ONESHOT);
        LightEvent_Init(&resumeEvent, RESET_ONESHOT);
        __atomic_store_n(&pauseRequested, false, __ATOMIC_RELEASE);
        __atomic_store_n(&pauseEpoch, 0u, __ATOMIC_RELEASE);
        __atomic_store_n(&pausedEpoch, 0u, __ATOMIC_RELEASE);
        mixerStackReserved = PortMemoryWorkerStackAlloc(GTASA_3DS_MIXER_STACK_SIZE) != 0;
        if (!mixerStackReserved)
            return false;
        PortMemoryWorkerStackPrepare(&mixerWatermark, GTASA_3DS_MIXER_STACK_SIZE);
        // Run mixer at highest Core 2 worker priority above stream and reader threads.
        mixerThread = PortThreadCreate(PORT_THREAD_MIXER, MixerMain, this, GTASA_3DS_MIXER_STACK_SIZE, 0x2d, false,
                                       &mixerWatermark);
        if (!mixerThread) {
            PortMemoryWorkerStackCancel(&mixerWatermark);
            PortMemoryWorkerStackFree(GTASA_3DS_MIXER_STACK_SIZE);
            mixerStackReserved = false;
            return false;
        }
        activeDevice = this;
        if (!silentOutput)
            ndspSetCallback(FrameCallback, this);
        PortDiagEvent(silentOutput ? "audio: silent mixer fallback"
                                   : (openDspActive ? "audio: OpenDSP mixer" : "audio: native DSP mixer"),
                      "32728 Hz; 24 channels; 192 KiB stream");
        return true;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void **object)
    {
        *object = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return __atomic_add_fetch(&refs, 1, __ATOMIC_ACQ_REL); }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = __atomic_sub_fetch(&refs, 1, __ATOMIC_ACQ_REL);
        if (!left)
            delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE CreateSoundBuffer(LPCDSBUFFERDESC desc, IDirectSoundBuffer **out, LPUNKNOWN)
    {
        *out = NULL;
        Buffer *buffer = new Buffer;
        HRESULT result = buffer->Create(desc);
        if (SUCCEEDED(result) && (desc->dwFlags & DSBCAPS_PRIMARYBUFFER)) {
            *out = buffer;
            return DS_OK;
        }
        if (SUCCEEDED(result))
            result = buffer->Register();
        if (FAILED(result)) {
            buffer->Release();
            return result;
        }
        *out = buffer;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCaps(LPDSCAPS caps)
    {
        DWORD size = caps->dwSize;
        memset(caps, 0, sizeof(*caps));
        caps->dwSize = size;
        caps->dwMinSecondarySampleRate = 100;
        caps->dwMaxSecondarySampleRate = 200000;
        caps->dwPrimaryBuffers = 1;
        return DS_OK;
    }
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND, DWORD) { return DS_OK; }
    HRESULT STDMETHODCALLTYPE GetSpeakerConfig(LPDWORD config)
    {
        *config = 4;
        return DS_OK;
    }
};

HRESULT CreateDevice(LPDIRECTSOUND8 *out)
{
    Device *device = new Device;
    if (!device->Open()) {
        device->Release();
        *out = NULL;
        return DSERR_GENERIC;
    }
    *out = device;
    return DS_OK;
}

}  // namespace

void PortAudioSuspend()
{
    if (activeDevice)
        activeDevice->SuspendMixer();
}

void PortAudioResume()
{
    if (activeDevice)
        activeDevice->ResumeMixer();
}

extern "C" void PortAudioSetMixerTickCallback(PortAudioMixerTickFn callback, void *context)
{
    __atomic_store_n(&mixerTickCallback, (PortAudioMixerTickFn)NULL, __ATOMIC_SEQ_CST);
    // Wait until any in-flight mixer tick finishes before changing callback state.
    while (__atomic_load_n(&mixerTickInFlight, __ATOMIC_SEQ_CST) != 0u) {
#ifdef __3DS__
        svcSleepThread(100000LL);
#else
        sched_yield();
#endif
    }
    __atomic_store_n(&mixerTickContext, context, __ATOMIC_RELAXED);
    if (callback)
        __atomic_store_n(&mixerTickCallback, callback, __ATOMIC_RELEASE);
}

extern "C" bool PortAudioReuseStaticBuffer(IDirectSoundBuffer *buffer, LPCDSBUFFERDESC desc, int has3D)
{
    if (!buffer || !desc)
        return false;
    return static_cast<Buffer *>(buffer)->Reuse(desc, has3D ? 2 : 1);
}

extern "C" DWORD PortAudioGetBufferCapacity(IDirectSoundBuffer *buffer)
{
    if (!buffer)
        return 0;
    return static_cast<Buffer *>(buffer)->GetCapacity();
}

extern "C" HRESULT WINAPI EAXDirectSoundCreate8(GUID *, LPDIRECTSOUND8 *out, IUnknown *)
{
    return CreateDevice(out);
}

extern "C" HRESULT WINAPI DirectSoundCreate8(const GUID *, LPDIRECTSOUND8 *out, LPUNKNOWN)
{
    return CreateDevice(out);
}
