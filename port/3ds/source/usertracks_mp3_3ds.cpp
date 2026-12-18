#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef GTASA_3DS_HOST_TEST
#define PORT_OPEN_MP3_FILE(path) fopen((path), "rb")
#else
#include "memory_3ds.h"
#include "paths_3ds.h"
#define PORT_OPEN_MP3_FILE(path) PortOpenPath((path), "rb")
#endif

#include "Audio/AEDataStream.h"
#include "Audio/AEStreamingDecoder.h"
#include "Audio/AEWMADecoder.h"
#include "Audio/AudioFileQT.h"
#include "dr_mp3.h"

namespace {

const size_t MP3_IO_BUFFER_BYTES = 16 * 1024;
const drmp3_uint32 MP3_SEEK_POINT_COUNT = 128;
const unsigned long STEREO_FRAME_BYTES = 4;

#ifdef GTASA_3DS_HOST_TEST
struct DecoderMemoryScope {
    DecoderMemoryScope() {}
};
#else
typedef PortMemoryDecoderScope DecoderMemoryScope;
#endif

}  // namespace

struct tPortAudioFile {
    FILE *file;
    long fileSize;
    bool mp3Init;
    bool seekTableBuilt;
    drmp3_uint32 seekPointCount;
    drmp3_uint64 totalFrames;
    long sampleRate;
    long lengthMs;
    drmp3 mp3;
    drmp3_seek_point seekPoints[MP3_SEEK_POINT_COUNT];
    char ioBuffer[MP3_IO_BUFFER_BYTES];

    tPortAudioFile()
        : file(NULL),
          fileSize(0),
          mp3Init(false),
          seekTableBuilt(false),
          seekPointCount(0),
          totalFrames(0),
          sampleRate(0),
          lengthMs(-1)
    {
    }

    ~tPortAudioFile()
    {
        DecoderMemoryScope memoryScope;
        if (mp3Init) {
            drmp3_uninit(&mp3);
            mp3Init = false;
        }
        if (file) {
            fclose(file);
            file = NULL;
        }
    }

    static size_t ReadCb(void *userData, void *bufferOut, size_t bytesToRead)
    {
        tPortAudioFile *self = static_cast<tPortAudioFile *>(userData);
        if (!self || !self->file || !bufferOut || bytesToRead == 0)
            return 0;
        return fread(bufferOut, 1, bytesToRead, self->file);
    }

    static drmp3_bool32 SeekCb(void *userData, int offset, drmp3_seek_origin origin)
    {
        tPortAudioFile *self = static_cast<tPortAudioFile *>(userData);
        if (!self || !self->file)
            return DRMP3_FALSE;
        long long base = 0;
        if (origin == DRMP3_SEEK_CUR) {
            long cur = ftell(self->file);
            if (cur < 0)
                return DRMP3_FALSE;
            base = cur;
        } else if (origin == DRMP3_SEEK_END) {
            base = self->fileSize;
        }
        long long target = base + (long long)offset;
        if (target < 0 || target > (long long)self->fileSize)
            return DRMP3_FALSE;
        return fseek(self->file, (long)target, SEEK_SET) == 0 ? DRMP3_TRUE : DRMP3_FALSE;
    }

    static drmp3_bool32 TellCb(void *userData, drmp3_int64 *cursor)
    {
        tPortAudioFile *self = static_cast<tPortAudioFile *>(userData);
        if (!self || !self->file || !cursor)
            return DRMP3_FALSE;
        long cur = ftell(self->file);
        if (cur < 0)
            return DRMP3_FALSE;
        *cursor = (drmp3_int64)cur;
        return DRMP3_TRUE;
    }

    bool Open(const char *path)
    {
        if (!path || !path[0])
            return false;
        DecoderMemoryScope memoryScope;
        file = PORT_OPEN_MP3_FILE(path);
        if (!file)
            return false;
        // Bind an inline read buffer to avoid heap pinning during mid-session opens.
        setvbuf(file, ioBuffer, _IOFBF, sizeof(ioBuffer));
        if (fseek(file, 0, SEEK_END) != 0)
            return false;
        long size = ftell(file);
        if (size <= 0 || fseek(file, 0, SEEK_SET) != 0)
            return false;
        fileSize = size;

        if (!drmp3_init(&mp3, ReadCb, SeekCb, TellCb, NULL, this, NULL))
            return false;
        mp3Init = true;

        if (mp3.channels < 1 || mp3.channels > 2 || mp3.sampleRate == 0)
            return false;
        sampleRate = (long)mp3.sampleRate;

        totalFrames = drmp3_get_pcm_frame_count(&mp3);
        if (totalFrames == 0)
            return false;
        lengthMs = (long)((totalFrames * 1000ull) / (drmp3_uint64)sampleRate);
        return lengthMs >= MIN_STREAM_LENGTH_MS;
    }

    long Fill(void *buffer, unsigned long size)
    {
        if (!mp3Init || !buffer || size < STEREO_FRAME_BYTES)
            return 0;
        DecoderMemoryScope memoryScope;
        const unsigned long framesWanted = size / STEREO_FRAME_BYTES;
        drmp3_int16 *out = static_cast<drmp3_int16 *>(buffer);
        drmp3_uint64 framesRead = drmp3_read_pcm_frames_s16(&mp3, framesWanted, out);
        if (mp3.channels == 1 && framesRead > 0) {
            // Expand mono samples into interleaved stereo pairs without allocating a scratch buffer.
            for (drmp3_uint64 i = framesRead; i > 0; i--) {
                drmp3_int16 sample = out[i - 1];
                out[(i - 1) * 2] = sample;
                out[(i - 1) * 2 + 1] = sample;
            }
        }
        return (long)(framesRead * STEREO_FRAME_BYTES);
    }

    long PlayTimeMs() const
    {
        if (!mp3Init || sampleRate <= 0)
            return -1;
        drmp3_uint64 cursor =
            mp3.currentPCMFrame > mp3.delayInPCMFrames ? (mp3.currentPCMFrame - mp3.delayInPCMFrames) : 0;
        if (cursor > totalFrames)
            cursor = totalFrames;
        return (long)((cursor * 1000ull) / (drmp3_uint64)sampleRate);
    }

    void Seek(unsigned long ms)
    {
        if (!mp3Init || sampleRate <= 0)
            return;
        DecoderMemoryScope memoryScope;
        if (ms <= 1) {
            drmp3_seek_to_pcm_frame(&mp3, 0);
            return;
        }
        drmp3_uint64 target = ((drmp3_uint64)ms * (drmp3_uint64)sampleRate) / 1000ull;
        if (target > totalFrames)
            target = totalFrames;
        if (!seekTableBuilt) {
            // Build header-only seek points lazily so sequential starts pay zero scan overhead.
            seekTableBuilt = true;
            drmp3_seek_to_pcm_frame(&mp3, 0);
            drmp3_uint32 count = MP3_SEEK_POINT_COUNT;
            if (drmp3_calculate_seek_points(&mp3, &count, seekPoints) && count > 0) {
                seekPointCount = count;
                drmp3_bind_seek_table(&mp3, seekPointCount, seekPoints);
            }
        }
        drmp3_seek_to_pcm_frame(&mp3, target);
    }
};

// Back the QuickTime user-track slot with dr_mp3 for MP3 playback on New 3DS.
bool loadQuickTime()
{
    return true;
}

void unloadQuickTime() {}

CAudioFileQT::CAudioFileQT(char *pPath, int TrackID)
    : CAEStreamingDecoder(NULL),
      m_pPath(pPath),
      m_bInitialised(false),
      m_pFile(NULL),
      m_nTrackID(TrackID),
      m_nLengthMs(-1),
      m_nSampleRate(-1),
      m_fSamplesPerMs(0.0f)
{
}

int CAudioFileQT::GetStreamID()
{
    return m_nTrackID;
}

CAudioFileQT::~CAudioFileQT()
{
    delete[] m_pPath;
    if (m_pFile) {
        DecoderMemoryScope memoryScope;
        delete m_pFile;
        m_pFile = NULL;
    }
}

bool CAudioFileQT::Initialise()
{
    if (!m_pPath)
        return false;
    DecoderMemoryScope memoryScope;
    m_pFile = new tPortAudioFile;
    if (!m_pFile->Open(m_pPath)) {
        delete m_pFile;
        m_pFile = NULL;
        m_bInitialised = false;
        return false;
    }
    m_nSampleRate = m_pFile->sampleRate;
    m_fSamplesPerMs = (float)m_nSampleRate / 1000.0f;
    m_nLengthMs = m_pFile->lengthMs;
    m_bInitialised = true;
    return true;
}

long CAudioFileQT::FillBuffer(void *pBuffer, unsigned long size)
{
    if (!m_bInitialised || !m_pFile)
        return -1;
    return m_pFile->Fill(pBuffer, size);
}

long CAudioFileQT::GetSampleRate()
{
    return m_bInitialised ? m_nSampleRate : -1;
}

void CAudioFileQT::SetCursor(unsigned long ms)
{
    if (m_bInitialised && m_pFile)
        m_pFile->Seek(ms);
}

long CAudioFileQT::GetStreamLengthMs()
{
    return m_bInitialised ? m_nLengthMs : -1;
}

long CAudioFileQT::GetStreamPlayTimeMs()
{
    return (m_bInitialised && m_pFile) ? m_pFile->PlayTimeMs() : -1;
}

// Windows Media streams are unsupported on New 3DS.
bool loadWmvcore()
{
    return false;
}

void unloadWmvcore() {}

CAEWMADecoder::CAEWMADecoder(CAEDataStream *dataStream)
    : CAEStreamingDecoder(dataStream), m_bInitialised(false), m_pFile(NULL)
{
}

CAEWMADecoder::~CAEWMADecoder() {}
bool CAEWMADecoder::Initialise() { return false; }
long CAEWMADecoder::FillBuffer(void *, unsigned long) { return 0; }
long CAEWMADecoder::GetStreamLengthMs() { return -1; }
long CAEWMADecoder::GetStreamPlayTimeMs() { return -1; }
void CAEWMADecoder::SetCursor(unsigned long) {}
long CAEWMADecoder::GetSampleRate() { return -1; }
int CAEWMADecoder::GetStreamID() { return m_pStream ? m_pStream->m_ID : -1; }
