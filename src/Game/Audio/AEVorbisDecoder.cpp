// PC only: the Ogg Vorbis decoder, for the radio's streams and the user's tracks, through vorbisfile. Android has
// CAEMP3Decoder in its place. Written from the asm.
#include "AEDataStream.h"
#include "AEVorbisDecoder.h"
#ifdef PLATFORM_3DS
#include <stdint.h>
#include <new>
#include "memory_3ds.h"
#endif

// PC only, so the original's layout is the evidence for this place: its constructor (5026b0) comes out after every
// other function and `??_G` (502700) right after it, so the constructor was defined first, making the vtable's first
// store, and waited on the four callbacks it takes the addresses of, defined after it
// (docs/symptoms/2026-11-28-0533-cpx-a-g-that-waits-*)
size_t vorbisReadCB(void *ptr, size_t size, size_t nmemb, void *datasource);
int vorbisSeekCB(void *datasource, ogg_int64_t offset, int whence);
int vorbisCloseCB(void *datasource);
long vorbisTellCB(void *datasource);

// The numbers left bare in this file (#4452): the 1000 ms a second of vorbisfile's times

CAEVorbisDecoder::CAEVorbisDecoder(CAEDataStream *dataStream, bool bStream)
    : CAEStreamingDecoder(dataStream), m_bInitialised(false), m_bCheckLength(bStream), m_pDataStream(dataStream),
      m_pInfo(NULL)
{
    m_pOggFile = NULL;
    m_Callbacks.read_func = vorbisReadCB;
    m_Callbacks.close_func = vorbisCloseCB;
    m_Callbacks.seek_func = vorbisSeekCB;
    m_Callbacks.tell_func = vorbisTellCB;
}

CAEVorbisDecoder::~CAEVorbisDecoder()
{
#ifdef PLATFORM_3DS
    PortMemoryDecoderScope memoryScope;
#endif
    if (m_pOggFile)
    {
        ov_clear(m_pOggFile);
        delete m_pOggFile;
    }
}

int CAEVorbisDecoder::GetStreamID()
{
    return m_pDataStream->m_ID;
}

long CAEVorbisDecoder::FillBuffer(void *pBuffer, unsigned long size)
{
#ifdef PLATFORM_3DS
    PortMemoryDecoderScope memoryScope;
    if (m_pInfo && m_pInfo->channels == 1)
    {
        unsigned long monoBytes = (size & ~3ul) / 2;
        int bitstream = -1;
        unsigned long total = 0;

        while (total < monoBytes)
        {
            long read = ov_read(m_pOggFile, (char *)pBuffer + total, monoBytes - total, 0, 2, 1, &bitstream);

            if (read <= 0)
                break;
            total += read;
        }
        unsigned long samples = total / 2;
        int16_t *out = (int16_t *)pBuffer;
        // Expand mono Vorbis samples into stereo pairs for the streaming channel buffer.
        for (unsigned long i = samples; i > 0; i--)
        {
            int16_t sample = out[i - 1];
            out[(i - 1) * 2] = sample;
            out[(i - 1) * 2 + 1] = sample;
        }
        return samples * 4;
    }
#endif
    int bitstream = -1;
    unsigned long total = 0;

    while (total < size)
    {
        long read = ov_read(m_pOggFile, (char *)pBuffer + total, size - total, 0, 2, 1, &bitstream);

        if (read <= 0)
            break;
        total += read;
    }
    return total;
}

bool CAEVorbisDecoder::Initialise()
{
#ifdef PLATFORM_3DS
    PortMemoryDecoderScope memoryScope;
#endif
    bool bResult = false;

#ifdef PLATFORM_3DS
    m_pOggFile = new (std::nothrow) OggVorbis_File;
    if (!m_pOggFile)
        return false;
#else
    m_pOggFile = new OggVorbis_File;
#endif
    if (ov_open_callbacks(m_pDataStream, m_pOggFile, NULL, 0, m_Callbacks) == 0)
    {
        m_pInfo = ov_info(m_pOggFile, -1);
        m_bInitialised = true;
#ifdef PLATFORM_3DS
        if (m_bCheckLength && (!m_pInfo || m_pInfo->rate <= 0 || m_pInfo->channels < 1 || m_pInfo->channels > 2))
        {
            bResult = false;
            m_bInitialised = false;
        }
        else if (m_bCheckLength && GetStreamLengthMs() < MIN_STREAM_LENGTH_MS)
#else
        if (m_bCheckLength && GetStreamLengthMs() < MIN_STREAM_LENGTH_MS)
#endif
        {
            bResult = false;
            m_bInitialised = false;
        }
        else
        {
            bResult = true;
        }
    }
    return bResult;
}

long CAEVorbisDecoder::GetSampleRate()
{
    if (m_bInitialised)
        return m_pInfo->rate;
    return -1;
}

size_t vorbisReadCB(void *ptr, size_t size, size_t nmemb, void *datasource)
{
    if (!datasource)
        return 0;
    return ((CAEDataStream *)datasource)->FillBuffer(ptr, size * nmemb) / size;
}

int vorbisSeekCB(void *datasource, ogg_int64_t offset, int whence)
{
    if (!datasource)
        return -1;
    return ((CAEDataStream *)datasource)->Seek((long)offset, whence);
}

int vorbisCloseCB(void *datasource)
{
    if (!datasource)
        return -1;
    ((CAEDataStream *)datasource)->Close();
    return 0;
}

long vorbisTellCB(void *datasource)
{
    if (!datasource)
        return -1;
    return ((CAEDataStream *)datasource)->GetCurrentPosition();
}

long CAEVorbisDecoder::GetStreamLengthMs()
{
#ifdef PLATFORM_3DS
    PortMemoryDecoderScope memoryScope;
#endif
    if (!m_bInitialised)
        return -1;
    return ov_time_total(m_pOggFile, -1) * 1000.0;
}

long CAEVorbisDecoder::GetStreamPlayTimeMs()
{
#ifdef PLATFORM_3DS
    PortMemoryDecoderScope memoryScope;
#endif
    if (!m_bInitialised)
        return -1;
    return ov_time_tell(m_pOggFile) * 1000.0;
}

void CAEVorbisDecoder::SetCursor(unsigned long ms)
{
#ifdef PLATFORM_3DS
    PortMemoryDecoderScope memoryScope;
#endif
    if (m_bInitialised)
    {
#ifdef PLATFORM_3DS
        if (ms <= 1)
        {
            // Jump directly to stream start without libvorbisfile bisection seeks.
            if (ov_pcm_tell(m_pOggFile) == 0 || ov_raw_seek(m_pOggFile, 0) == 0)
                return;
        }
#endif
        ov_time_seek(m_pOggFile, ms / 1000.0f);
    }
}
