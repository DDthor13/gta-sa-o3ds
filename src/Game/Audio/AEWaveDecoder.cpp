#include "AEWaveDecoder.h"
#include <stdio.h>
#ifdef PLATFORM_3DS
#include <stdint.h>
#include <string.h>
#endif

// The numbers left bare in this file (#4452): the 1000 ms a second of the stream's length and position

// real names unknown: named as Android's AEWaveDecoder.h:27-31, which marks them its own, from the format
// CAEWaveDecoder::Initialise accepts (were 16, 2, and the 4 and 2 bytes per frame and sample); its MIN_STREAM_LENGTH_MS
// is in AEStreamingDecoder.h, as the WMA and QuickTime decoders test it too
#define SUPPORTED_BITS_PER_SAMPLE 16
#define SUPPORTED_CHANNELS 2
#define BYTES_PER_SAMPLE (SUPPORTED_BITS_PER_SAMPLE / 8)
#define BYTES_PER_FRAME (BYTES_PER_SAMPLE * SUPPORTED_CHANNELS)

CAEWaveDecoder::CAEWaveDecoder(CAEDataStream *stream) : CAEStreamingDecoder(stream),
    m_bInitialised(false),
    m_pStream(stream)
#ifdef PLATFORM_3DS
    , m_dataOffset(0),
    m_dataSize(0)
#endif
{
}

CAEWaveDecoder::~CAEWaveDecoder()
{
}

long int CAEWaveDecoder::FillBuffer(void *dest, long unsigned int destSize)
{
#ifdef PLATFORM_3DS
    if (!m_bInitialised || !dest || destSize < BYTES_PER_FRAME)
        return 0;
    long pos = m_pStream->GetCurrentPosition();
    if (pos < m_dataOffset || pos >= m_dataOffset + m_dataSize)
        return 0;
    long remaining = (m_dataOffset + m_dataSize) - pos;
    unsigned long inputFrameBytes = (unsigned long)m_header.wChnls * BYTES_PER_SAMPLE;
    unsigned long framesWanted = destSize / BYTES_PER_FRAME;
    unsigned long framesAvailable = (unsigned long)remaining / inputFrameBytes;
    unsigned long framesToRead = framesWanted < framesAvailable ? framesWanted : framesAvailable;
    if (framesToRead == 0)
        return 0;

    size_t gotBytes = m_pStream->FillBuffer(dest, (size_t)(framesToRead * inputFrameBytes));
    unsigned long framesRead = (unsigned long)gotBytes / inputFrameBytes;
    if (m_header.wChnls == 1 && framesRead > 0)
    {
        // Expand mono 16-bit PCM into interleaved stereo pairs in place.
        int16_t *samples = (int16_t *)dest;
        for (unsigned long i = framesRead; i > 0; i--)
        {
            int16_t sample = samples[i - 1];
            samples[(i - 1) * 2] = sample;
            samples[(i - 1) * 2 + 1] = sample;
        }
    }
    return (long int)(framesRead * BYTES_PER_FRAME);
#else
    return (long)m_pStream->FillBuffer(dest, destSize);
#endif
}

bool CAEWaveDecoder::Initialise()
{
    m_bInitialised = false;
#ifdef PLATFORM_3DS
    // Walk standard RIFF/WAVE chunks so metadata blocks before data do not reject valid PCM files.
    m_dataOffset = 0;
    m_dataSize = 0;
    memset(&m_header, 0, sizeof(m_header));

    long fileSize = m_pStream->Seek(0, FILE_END);
    m_pStream->Seek(0, FILE_BEGIN);
    if (fileSize < 44)
        return false;

    unsigned char riff[12];
    if (m_pStream->FillBuffer(riff, sizeof(riff)) != sizeof(riff))
        return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0)
        return false;

    const uint64_t fileSizeU64 = (uint64_t)fileSize;
    bool foundFmt = false;
    bool foundData = false;
    for (int chunk = 0; chunk < 64; chunk++)
    {
        unsigned char chunkHead[8];
        if (m_pStream->FillBuffer(chunkHead, sizeof(chunkHead)) != sizeof(chunkHead))
            break;
        uint32_t chunkSize = (uint32_t)chunkHead[4] | ((uint32_t)chunkHead[5] << 8) | ((uint32_t)chunkHead[6] << 16) |
                             ((uint32_t)chunkHead[7] << 24);
        long payloadStart = m_pStream->GetCurrentPosition();
        if (payloadStart < 0 || (uint64_t)payloadStart > fileSizeU64)
            break;
        const uint64_t payloadStartU64 = (uint64_t)payloadStart;
        const uint64_t avail = fileSizeU64 - payloadStartU64;
        // Use unsigned 64-bit math so malformed huge chunk sizes never wrap signed long.
        const uint64_t paddedSize = (uint64_t)chunkSize + (uint64_t)(chunkSize & 1u);

        if (memcmp(chunkHead, "fmt ", 4) == 0 && chunkSize >= 16u)
        {
            if ((uint64_t)chunkSize > avail)
                return false;
            unsigned char fmt[16];
            if (m_pStream->FillBuffer(fmt, sizeof(fmt)) != sizeof(fmt))
                return false;
            m_header.wCompression = (WORD)(fmt[0] | (fmt[1] << 8));
            m_header.wChnls = (WORD)(fmt[2] | (fmt[3] << 8));
            m_header.dwSRate = (DWORD)fmt[4] | ((DWORD)fmt[5] << 8) | ((DWORD)fmt[6] << 16) | ((DWORD)fmt[7] << 24);
            m_header.BytesPerSec =
                (DWORD)fmt[8] | ((DWORD)fmt[9] << 8) | ((DWORD)fmt[10] << 16) | ((DWORD)fmt[11] << 24);
            m_header.wBlkAlign = (WORD)(fmt[12] | (fmt[13] << 8));
            m_header.BitsPerSample = (WORD)(fmt[14] | (fmt[15] << 8));
            foundFmt = true;
            if (foundData)
                break;
        }
        else if (memcmp(chunkHead, "data", 4) == 0)
        {
            m_dataOffset = payloadStart;
            const uint64_t clamped = (uint64_t)chunkSize < avail ? (uint64_t)chunkSize : avail;
            m_dataSize = (long)clamped;
            foundData = true;
            if (foundFmt)
                break;
        }

        if (paddedSize > avail)
            break;
        if (paddedSize > 0u)
            m_pStream->Seek((long)(payloadStartU64 + paddedSize), FILE_BEGIN);
    }

    // Reject sample rates above 65535 Hz so SetOriginalFrequency(UInt16) never wraps.
    if (!foundFmt || !foundData || m_header.wCompression != 1 || m_header.BitsPerSample != SUPPORTED_BITS_PER_SAMPLE ||
        (m_header.wChnls != 1 && m_header.wChnls != SUPPORTED_CHANNELS) || m_header.dwSRate == 0 ||
        m_header.dwSRate > 65535u || m_dataSize <= 0)
        return false;

    long inputFrameBytes = (long)m_header.wChnls * BYTES_PER_SAMPLE;
    m_dataSize -= m_dataSize % inputFrameBytes;
    if (m_dataSize <= 0)
        return false;
    m_header.dwDataSize = (DWORD)m_dataSize;
    m_pStream->Seek(m_dataOffset, FILE_BEGIN);
    m_bInitialised = true;
    if (GetStreamLengthMs() < MIN_STREAM_LENGTH_MS)
        m_bInitialised = false;
    return m_bInitialised;
#else
    UInt32 read = (UInt32)m_pStream->FillBuffer(&m_header, sizeof(WaveHeader));

    if (read == sizeof(WaveHeader))
    {
        if (m_header.BitsPerSample == SUPPORTED_BITS_PER_SAMPLE && m_header.wChnls == SUPPORTED_CHANNELS)
        {
            m_bInitialised = true;

            if (GetStreamLengthMs() < MIN_STREAM_LENGTH_MS)
                m_bInitialised = false;
        }
    }

    return m_bInitialised;
#endif
}

long int CAEWaveDecoder::GetSampleRate()
{
    if (m_bInitialised)
        return m_header.dwSRate;

    return -1;
}

long int CAEWaveDecoder::GetStreamLengthMs()
{
    if (m_bInitialised)
    {
#ifdef PLATFORM_3DS
        unsigned long long bytesPerSec = (unsigned long long)m_header.dwSRate * m_header.wChnls * BYTES_PER_SAMPLE;
        return bytesPerSec ? (long int)(((unsigned long long)m_dataSize * 1000ull) / bytesPerSec) : -1;
#else
        return (long int)((float)m_header.dwDataSize / (float)(m_header.dwSRate * BYTES_PER_FRAME) * 1000.0f);
#endif
    }

    return -1;
}

long int CAEWaveDecoder::GetStreamPlayTimeMs()
{
    if (m_bInitialised)
    {
#ifdef PLATFORM_3DS
        long played = m_pStream->GetCurrentPosition() - m_dataOffset;
        if (played < 0)
            played = 0;
        if (played > m_dataSize)
            played = m_dataSize;
        unsigned long long bytesPerSec = (unsigned long long)m_header.dwSRate * m_header.wChnls * BYTES_PER_SAMPLE;
        return bytesPerSec ? (long int)(((unsigned long long)played * 1000ull) / bytesPerSec) : -1;
#else
        return (long int)((float)(m_pStream->GetCurrentPosition() - sizeof(WaveHeader)) /
                          (float)(m_header.dwSRate * BYTES_PER_FRAME) * 1000.0f);
#endif
    }

    return -1;
}

void CAEWaveDecoder::SetCursor(long unsigned int ms)
{
    if (!m_bInitialised)
        return;

#ifdef PLATFORM_3DS
    long inputFrameBytes = (long)m_header.wChnls * BYTES_PER_SAMPLE;
    unsigned long long frame = ((unsigned long long)ms * (unsigned long long)m_header.dwSRate) / 1000ull;
    unsigned long long maxFrames = (unsigned long long)(m_dataSize / inputFrameBytes);
    if (frame > maxFrames)
        frame = maxFrames;
    long pos = m_dataOffset + (long)(frame * (unsigned long long)inputFrameBytes);
    m_pStream->Seek(pos, FILE_BEGIN);
#else
    long int pos = (long int)(((float)ms / 1000.0f) * (float)(m_header.dwSRate * BYTES_PER_FRAME) + sizeof(WaveHeader));
    // A fix of PC's own bug (#4702): PC's (5033c0) rounds the position to a whole sample (2 bytes), not a whole frame
    // (a stereo pair, 4), so half the seeks land between a frame's left and right samples: the rest of the track plays
    // with its channels swapped, and its last read ends 2 bytes short of a frame. When the stream concatenates the next
    // track in that read (CAEStreamingChannel::FillBuffer), the next decoder fills whole frames and the read comes up
    // 2 bytes short: in PrepareStream that's taken for the end of the stream (m_bNeedToFinish), and the track stops
    // after one buffer slot. Here the position goes back to the start of its frame
    pos -= (pos - (long int)sizeof(WaveHeader)) % BYTES_PER_FRAME;

    m_pStream->Seek(pos, SEEK_SET);
#endif
}
