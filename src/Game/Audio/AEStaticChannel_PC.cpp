#include "AEStaticChannel.h"
#include "AESmoothFadeThread.h"
#include "../Core/Timer.h"
#include <string.h>
#ifdef PLATFORM_3DS
#include "memory_3ds.h"

extern "C" bool PortAudioReuseStaticBuffer(IDirectSoundBuffer *buffer, LPCDSBUFFERDESC desc, int has3D);
extern "C" DWORD PortAudioGetBufferCapacity(IDirectSoundBuffer *buffer);

static const unsigned int MAX_STATIC_CACHE_CHANNELS = 64;
// Cap retained PCM size per channel to stay safely within the 3DS audio budget.
static const DWORD MAX_REUSABLE_STATIC_PCM_BYTES = 64 * 1024;

struct ParkedStaticBuffer
{
    IDirectSoundBuffer *buffer;
    IDirectSound3DBuffer *buffer3D;
};

static ParkedStaticBuffer sParkedStaticBuffers[MAX_STATIC_CACHE_CHANNELS];

static void ReleaseParkedBuffer(UInt16 channelID)
{
    if (channelID >= MAX_STATIC_CACHE_CHANNELS)
        return;
    if (sParkedStaticBuffers[channelID].buffer)
    {
        sParkedStaticBuffers[channelID].buffer->Release();
        sParkedStaticBuffers[channelID].buffer = NULL;
    }
    if (sParkedStaticBuffers[channelID].buffer3D)
    {
        sParkedStaticBuffers[channelID].buffer3D->Release();
        sParkedStaticBuffers[channelID].buffer3D = NULL;
    }
}

static void EvictAllParkedBuffers()
{
    for (unsigned int i = 0; i < MAX_STATIC_CACHE_CHANNELS; i++)
        ReleaseParkedBuffer((UInt16)i);
}

static void ParkOrReleaseBuffer(UInt16 channelID, IDirectSoundBuffer *&buffer, IDirectSound3DBuffer *&buffer3D,
                                bool canPark)
{
    if (canPark && buffer && channelID < MAX_STATIC_CACHE_CHANNELS &&
        PortAudioGetBufferCapacity(buffer) <= MAX_REUSABLE_STATIC_PCM_BYTES)
    {
        ReleaseParkedBuffer(channelID);
        sParkedStaticBuffers[channelID].buffer = buffer;
        sParkedStaticBuffers[channelID].buffer3D = buffer3D;
        buffer = NULL;
        buffer3D = NULL;
        return;
    }
    if (buffer)
    {
        buffer->Release();
        buffer = NULL;
    }
    if (buffer3D)
    {
        buffer3D->Release();
        buffer3D = NULL;
    }
}
static inline void IncrementSoundChannelsUsed()
{
    __atomic_fetch_add(&g_numSoundChannelsUsed, 1, __ATOMIC_RELAXED);
}

static inline void DecrementSoundChannelsUsed()
{
    __atomic_fetch_sub(&g_numSoundChannelsUsed, 1, __ATOMIC_RELAXED);
}
#else
static inline void IncrementSoundChannelsUsed() { g_numSoundChannelsUsed++; }
static inline void DecrementSoundChannelsUsed() { g_numSoundChannelsUsed--; }
#endif

// The numbers left bare in this file (#4452): the 16-bit samples (a loop start's samples * 16 >> 3 in bytes), a
// looped buffer's 24000-byte least size, the silent -100 dB and DirectSound's hundredths of a dB (* 100)

// from this binary, where Android's is written for OpenAL: the buffer's filled through Lock and Unlock

CAEStaticChannel::CAEStaticChannel(IDirectSound *pDirectSound, UInt16 channelID, Bool8 bHardwareMixing, UInt32 frequency,
                                   UInt16 bitsPerSample)
    : CAEAudioChannel(pDirectSound, channelID, frequency, bitsPerSample)
{
    m_bHardwareMixing = bHardwareMixing;
    m_bNeedData = false;
    m_bShouldPlay = false;
}

CAEStaticChannel::~CAEStaticChannel()
{
    if (m_pDirectSoundBuffer)
        DecrementSoundChannelsUsed();

    if (m_pDirectSoundBuffer)
        m_pDirectSoundBuffer->Release();
    m_pDirectSoundBuffer = NULL;

    if (m_pDirectSound3DBuffer)
        m_pDirectSound3DBuffer->Release();
    m_pDirectSound3DBuffer = NULL;
#ifdef PLATFORM_3DS
    ReleaseParkedBuffer(m_channelID);
#endif
}

// Android's statement order, with the bool written as an if/else
void CAEStaticChannel::Play(Int16 StartOffsetMs, Int8 SoundFlags, float freqFac)
{
    if ((!m_bLooping || !m_dwLoopStart) && StartOffsetMs)
    {
        m_pDirectSoundBuffer->SetCurrentPosition(ConvertFromMsToBytes(StartOffsetMs));
        m_bNeedFade = true;
    }
    else
        m_bNeedFade = false;

    if (freqFac == 0.0f)
        m_bPaused = true;
    else
        m_bPaused = false;
    m_bShouldPlay = true;
}

Bool8 CAEStaticChannel::SetAudioData(void *buffer, UInt32 numBytes, UInt16 SoundID, Int16 BankSlotID,
                                     Int16 loopStartOffset, UInt16 SampleRate)
{
    DSBUFFERDESC desc;
    void *pAudioPtr;
    DWORD dwAudioBytes;
    UInt32 offset = 0, minSize;

    if (!numBytes || !SampleRate)
        return false;

    if (m_pDirectSoundBuffer)
        DecrementSoundChannelsUsed();

#ifdef PLATFORM_3DS
    ParkOrReleaseBuffer(m_channelID, m_pDirectSoundBuffer, m_pDirectSound3DBuffer,
                        !(m_dwBufferStatus & DSBSTATUS_PLAYING));
#else
    if (m_pDirectSoundBuffer)
        m_pDirectSoundBuffer->Release();
    m_pDirectSoundBuffer = NULL;

    if (m_pDirectSound3DBuffer)
        m_pDirectSound3DBuffer->Release();
    m_pDirectSound3DBuffer = NULL;
#endif

    m_dwLoopStart = 0;
    m_dwLoopEnd = 0;
    m_bLooping = false;
    m_bNeedData = false;
    m_bPaused = false;
    m_dwLoopSlots = 0;

    m_pAudioData = buffer;
    m_dwBufSize = numBytes;

    m_soundID = SoundID;
    m_bankSlotID = BankSlotID;

    if (loopStartOffset != -1)
    {
        m_bLooping = true;
        m_dwLoopStart = (loopStartOffset * 16) >> 3;
        m_dwLoopEnd = numBytes;
    }

    if (m_bLooping && m_dwLoopStart)
    {
        m_dwLoopLength = m_dwLoopEnd - m_dwLoopStart;
        minSize = m_dwLoopEnd < 24000 ? 24000 : m_dwLoopEnd;
        m_dwLoopSlots = minSize / m_dwLoopLength + 1;
        m_dwTotalBufferBytes = desc.dwBufferBytes = m_dwLoopSlots * m_dwLoopLength;
    }
    else
        m_dwTotalBufferBytes = desc.dwBufferBytes = numBytes;

    desc.dwFlags = m_bHardwareMixing ? DSBCAPS_LOCHARDWARE | DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS
                                     : DSBCAPS_LOCSOFTWARE | DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME | DSBCAPS_GLOBALFOCUS;
    desc.guid3DAlgorithm = DS3DALG_DEFAULT;
    desc.dwReserved = 0;
    desc.dwSize = sizeof(DSBUFFERDESC);
    desc.lpwfxFormat = &m_WaveFormat;
    m_WaveFormat.nAvgBytesPerSec = SampleRate * 2;
    m_WaveFormat.nSamplesPerSec = SampleRate;
    m_originalFrequency = SampleRate;
    m_frequency = SampleRate;
    m_WaveFormat.cbSize = 0;
    m_WaveFormat.nChannels = 1;
    m_WaveFormat.wBitsPerSample = 16;
    m_WaveFormat.nBlockAlign = 2;
    m_WaveFormat.wFormatTag = WAVE_FORMAT_PCM;
#ifdef PLATFORM_3DS
    // Skip zero-initializing whole-frame buffers because every byte is overwritten below:
    // - Non-looped buffers fill the entire allocation; looped buffers fill head, loops, and gap.
    if (!(desc.dwBufferBytes % m_WaveFormat.nBlockAlign))
        desc.dwFlags |= GTASA_3DS_DSBCAPS_UNCLEARED;

    bool reused = false;
    if (m_channelID < MAX_STATIC_CACHE_CHANNELS && sParkedStaticBuffers[m_channelID].buffer)
    {
        IDirectSoundBuffer *cachedBuf = sParkedStaticBuffers[m_channelID].buffer;
        IDirectSound3DBuffer *cached3D = sParkedStaticBuffers[m_channelID].buffer3D;
        if (PortAudioReuseStaticBuffer(cachedBuf, &desc, cached3D != NULL))
        {
            sParkedStaticBuffers[m_channelID].buffer = NULL;
            sParkedStaticBuffers[m_channelID].buffer3D = NULL;
            m_pDirectSoundBuffer = cachedBuf;
            m_pDirectSound3DBuffer = cached3D;
            reused = true;
        }
        else
        {
            ReleaseParkedBuffer(m_channelID);
        }
    }
    if (!reused)
    {
        if (m_pDirectSound->CreateSoundBuffer(&desc, &m_pDirectSoundBuffer, NULL) < 0)
        {
            // Evict idle parked buffers across channels if slot or PCM limits were reached.
            EvictAllParkedBuffers();
            if (m_pDirectSound->CreateSoundBuffer(&desc, &m_pDirectSoundBuffer, NULL) < 0)
                return false;
        }
    }
#else
    if (m_pDirectSound->CreateSoundBuffer(&desc, &m_pDirectSoundBuffer, NULL) < 0)
        return false;
#endif

    IncrementSoundChannelsUsed();

    if (m_pDirectSoundBuffer->Lock(0, m_dwBufSize, &pAudioPtr, &dwAudioBytes, NULL, NULL, DSBLOCK_ENTIREBUFFER) < 0)
    {
        if (m_pDirectSoundBuffer)
            m_pDirectSoundBuffer->Release();
        m_pDirectSoundBuffer = NULL;
        if (m_pDirectSound3DBuffer)
            m_pDirectSound3DBuffer->Release();
        m_pDirectSound3DBuffer = NULL;

        return false;
    }

    if (!m_dwLoopStart)
    {
        memcpy(pAudioPtr, m_pAudioData, numBytes);
        if (numBytes < m_dwBufSize)
            memset((void *)((u_native)pAudioPtr + numBytes), 0, m_dwBufSize - numBytes);
        m_bNeedData = false;
    }
    else
    {
        offset = m_dwTotalBufferBytes - m_dwLoopStart;

        memcpy((void *)((u_native)pAudioPtr + offset), m_pAudioData, m_dwLoopStart);

        m_preLoopSlots = m_dwLoopStart / m_dwLoopLength + 1;
        m_plOffset = m_dwTotalBufferBytes - m_preLoopSlots * m_dwLoopLength;
#ifdef PLATFORM_3DS
        // Zero the pre-loop gap before the head that Service populates later.
        memset((void *)((u_native)pAudioPtr + m_plOffset), 0, offset - m_plOffset);
#endif

        for (UInt16 c = 0; c < m_dwLoopSlots - m_preLoopSlots; c++)
            memcpy((void *)((u_native)pAudioPtr + c * m_dwLoopLength), (void *)((u_native)m_pAudioData + m_dwLoopStart),
                   m_dwLoopLength);

        m_dwPreLoopTime = ConvertFromBytesToMS(m_dwLoopStart);
        m_bNeedData = true;
    }

    m_pDirectSoundBuffer->Unlock(pAudioPtr, dwAudioBytes, NULL, 0);
    m_pDirectSoundBuffer->SetCurrentPosition(offset);
    if (!m_pDirectSound3DBuffer)
        m_pDirectSoundBuffer->QueryInterface(IID_IDirectSound3DBuffer, (void **)&m_pDirectSound3DBuffer);

    m_fVol = -100.0f;
    m_pDirectSoundBuffer->SetVolume(DSBVOLUME_MIN);

    return true;
}

Bool8 CAEStaticChannel::IsSoundPlaying()
{
    if (!m_pDirectSoundBuffer)
        return false;

    if (m_bPaused || m_bShouldPlay)
        return true;

    return m_dwBufferStatus & DSBSTATUS_PLAYING;
}

long int CAEStaticChannel::GetPlayTime()
{
    if (!IsSoundPlaying())
        return -1;

    return ConvertFromBytesToMS(GetCurrentPlaybackPosition());
}

long int CAEStaticChannel::GetLength()
{
    return ConvertFromBytesToMS(m_dwBufSize);
}

void CAEStaticChannel::Stop()
{
#ifdef PLATFORM_3DS
    bool handedToFade = false;
    if (m_pDirectSoundBuffer && (m_dwBufferStatus & DSBSTATUS_PLAYING))
    {
        if (AESmoothFadeThread.RequestFade(m_pDirectSoundBuffer, -100.0f, -1, true))
            handedToFade = true;
        else
            m_pDirectSoundBuffer->Stop();
    }

    if (m_pDirectSoundBuffer)
        DecrementSoundChannelsUsed();

    ParkOrReleaseBuffer(m_channelID, m_pDirectSoundBuffer, m_pDirectSound3DBuffer, !handedToFade);
#else
    if (m_pDirectSoundBuffer && (m_dwBufferStatus & DSBSTATUS_PLAYING))
    {
        if (!AESmoothFadeThread.RequestFade(m_pDirectSoundBuffer, -100.0f, -1, true))
            m_pDirectSoundBuffer->Stop();
    }

    if (m_pDirectSoundBuffer)
        g_numSoundChannelsUsed--;

    if (m_pDirectSoundBuffer)
        m_pDirectSoundBuffer->Release();
    m_pDirectSoundBuffer = NULL;

    if (m_pDirectSound3DBuffer)
        m_pDirectSound3DBuffer->Release();
    m_pDirectSound3DBuffer = NULL;
#endif

    m_bPaused = false;
}

void CAEStaticChannel::SynchPlayback()
{
    if (m_pDirectSoundBuffer && m_bShouldPlay && !m_bPaused)
    {
        if (m_bNeedFade)
        {
            m_pDirectSoundBuffer->SetVolume(DSBVOLUME_MIN);
            if (!AESmoothFadeThread.RequestFade(m_pDirectSoundBuffer, m_fVol, -2, false))
                m_pDirectSoundBuffer->SetVolume((LONG)(m_fVol * 100.0f));
        }

        m_pDirectSoundBuffer->Play(0, 0, m_bLooping != 0);
        m_dwPlayStartTime = CTimer::GetTimeInMilliseconds();
        m_bShouldPlay = false;
    }
}

void CAEStaticChannel::Service()
{
    void *pAudioPtr;
    DWORD dwAudioBytes;

    if (m_pDirectSoundBuffer)
    {
        if (m_bNeedData)
        {
            if (CTimer::GetTimeInMilliseconds() - m_dwPlayStartTime > m_dwPreLoopTime)
            {
                m_pDirectSoundBuffer->Lock(m_plOffset, m_dwLoopLength, &pAudioPtr, &dwAudioBytes, NULL, NULL, 0);

                for (int c = 0; c < m_preLoopSlots; c++)
                    memcpy((void *)((u_native)pAudioPtr + c * m_dwLoopLength),
                           (void *)((u_native)m_pAudioData + m_dwLoopStart), m_dwLoopLength);

                m_pDirectSoundBuffer->Unlock(pAudioPtr, dwAudioBytes, NULL, 0);
                m_bNeedData = false;
            }
        }

        UpdateStatus();

        if (!m_bPaused && !(m_dwBufferStatus & DSBSTATUS_PLAYING))
        {
            if (m_pDirectSoundBuffer)
                DecrementSoundChannelsUsed();

#ifdef PLATFORM_3DS
            ParkOrReleaseBuffer(m_channelID, m_pDirectSoundBuffer, m_pDirectSound3DBuffer, true);
#else
            if (m_pDirectSoundBuffer)
                m_pDirectSoundBuffer->Release();
            m_pDirectSoundBuffer = NULL;
#endif
        }
    }
    else
        m_dwBufferStatus = 0;
}
