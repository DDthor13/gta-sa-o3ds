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
const size_t MP3_PROBE_BYTES = 4096;
const size_t MP3_MID_PROBE_BYTES = 2048;
const drmp3_uint32 MP3_SEEK_POINT_COUNT = 128;
const unsigned long STEREO_FRAME_BYTES = 4;

#ifdef GTASA_3DS_HOST_TEST
struct DecoderMemoryScope {
    DecoderMemoryScope() {}
};

unsigned long long gHostMp3BytesRead = 0;
#else
typedef PortMemoryDecoderScope DecoderMemoryScope;
#endif

struct Mp3FrameHeader {
    unsigned bitrateKbps;
    unsigned sampleRate;
    unsigned samplesPerFrame;
    unsigned frameBytes;
    unsigned char raw[4];
};

bool ParseMp3Header(const unsigned char h[4], Mp3FrameHeader *out)
{
    if (h[0] != 0xFFu || ((h[1] & 0xF0u) != 0xF0u && (h[1] & 0xFEu) != 0xE2u))
        return false;
    const unsigned layerCode = (unsigned)((h[1] >> 1) & 3u);
    const unsigned bitrateIdx = (unsigned)(h[2] >> 4);
    const unsigned srIdx = (unsigned)((h[2] >> 2) & 3u);
    if (layerCode == 0u || bitrateIdx == 0u || bitrateIdx == 15u || srIdx == 3u)
        return false;

    static const unsigned char kHalfBitrate[2][3][15] = {
        {{0, 4, 8, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 72, 80},
         {0, 4, 8, 12, 16, 20, 24, 28, 32, 40, 48, 56, 64, 72, 80},
         {0, 16, 24, 28, 32, 40, 48, 56, 64, 72, 80, 88, 96, 112, 128}},
        {{0, 16, 20, 24, 28, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160},
         {0, 16, 24, 28, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192},
         {0, 16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 176, 192, 208, 224}},
    };
    static const unsigned kBaseRates[3] = {44100u, 48000u, 32000u};

    const int mpeg1 = (h[1] & 0x08u) != 0u ? 1 : 0;
    const int notMpeg25 = (h[1] & 0x10u) != 0u ? 1 : 0;
    const bool isLayer1 = (h[1] & 0x06u) == 0x06u;
    const bool isFrame576 = (h[1] & 0x0Eu) == 0x02u;

    const unsigned bitrateKbps = 2u * (unsigned)kHalfBitrate[mpeg1][layerCode - 1u][bitrateIdx];
    const unsigned sampleRate = kBaseRates[srIdx] >> (mpeg1 ? 0 : 1) >> (notMpeg25 ? 0 : 1);
    if (bitrateKbps == 0u || sampleRate == 0u)
        return false;

    const unsigned samplesPerFrame = isLayer1 ? 384u : (isFrame576 ? 576u : 1152u);
    unsigned frameBytes = (samplesPerFrame * bitrateKbps * 125u) / sampleRate;
    if (isLayer1)
        frameBytes &= ~3u;
    const unsigned padding = (h[2] & 0x02u) != 0u ? (isLayer1 ? 4u : 1u) : 0u;
    frameBytes += padding;
    if (frameBytes < 4u)
        return false;

    out->bitrateKbps = bitrateKbps;
    out->sampleRate = sampleRate;
    out->samplesPerFrame = samplesPerFrame;
    out->frameBytes = frameBytes;
    memcpy(out->raw, h, 4);
    return true;
}

bool HeadersCompatible(const unsigned char a[4], const unsigned char b[4])
{
    return ((a[1] ^ b[1]) & 0xFEu) == 0u && ((a[2] ^ b[2]) & 0x0Cu) == 0u;
}

bool FindSyncedFrame(const unsigned char *buf, size_t len, size_t start, const unsigned char *refHeader,
                     Mp3FrameHeader *out, size_t *outPos)
{
    for (size_t p = start; p + 4u <= len; p++) {
        Mp3FrameHeader h1;
        if (!ParseMp3Header(buf + p, &h1))
            continue;
        if (refHeader && !HeadersCompatible(refHeader, h1.raw))
            continue;
        if (p + h1.frameBytes + 4u > len)
            continue;
        Mp3FrameHeader h2;
        if (!ParseMp3Header(buf + p + h1.frameBytes, &h2))
            continue;
        if (!HeadersCompatible(h1.raw, h2.raw))
            continue;
        *out = h1;
        *outPos = p;
        return true;
    }
    return false;
}

}  // namespace

#ifdef GTASA_3DS_HOST_TEST
extern "C" void PortMp3ResetHostIoStats(void)
{
    gHostMp3BytesRead = 0;
}

extern "C" unsigned long long PortMp3GetHostBytesRead(void)
{
    return gHostMp3BytesRead;
}
#endif

struct tPortAudioFile {
    FILE *file;
    long fileSize;
    bool mp3Init;
    bool seekTableBuilt;
    bool isCbr;
    drmp3_uint32 seekPointCount;
    drmp3_uint64 totalFrames;
    drmp3_uint64 totalInternalFrames;
    drmp3_uint64 audioStartOffset;
    drmp3_uint64 audioEndOffset;
    drmp3_uint64 cbrBitrateBps;
    unsigned cbrSamplesPerFrame;
    unsigned cbrFrameBytes;
    unsigned char cbrHeader[4];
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
          isCbr(false),
          seekPointCount(0),
          totalFrames(0),
          totalInternalFrames(0),
          audioStartOffset(0),
          audioEndOffset(0),
          cbrBitrateBps(0),
          cbrSamplesPerFrame(0),
          cbrFrameBytes(0),
          sampleRate(0),
          lengthMs(-1)
    {
        memset(cbrHeader, 0, sizeof(cbrHeader));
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

    size_t ReadRaw(void *bufferOut, size_t bytesToRead)
    {
        if (!file || !bufferOut || bytesToRead == 0)
            return 0;
        size_t got = fread(bufferOut, 1, bytesToRead, file);
#ifdef GTASA_3DS_HOST_TEST
        gHostMp3BytesRead += (unsigned long long)got;
#endif
        return got;
    }

    static size_t ReadCb(void *userData, void *bufferOut, size_t bytesToRead)
    {
        tPortAudioFile *self = static_cast<tPortAudioFile *>(userData);
        if (!self)
            return 0;
        return self->ReadRaw(bufferOut, bytesToRead);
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

    // Probe leading and midpoint headers to detect CBR without scanning the whole file.
    void ProbeCbr()
    {
        audioStartOffset = mp3.streamStartOffset;
        audioEndOffset = (mp3.streamLength != DRMP3_UINT64_MAX && mp3.streamLength <= (drmp3_uint64)fileSize)
                             ? mp3.streamLength
                             : (drmp3_uint64)fileSize;
        if (audioEndOffset <= audioStartOffset)
            return;

        long savedPos = ftell(file);
        unsigned char probe[MP3_PROBE_BYTES];
        size_t want = (size_t)((audioEndOffset - audioStartOffset) < MP3_PROBE_BYTES
                                   ? (audioEndOffset - audioStartOffset)
                                   : MP3_PROBE_BYTES);
        if (fseek(file, (long)audioStartOffset, SEEK_SET) != 0)
            return;
        size_t probeLen = ReadRaw(probe, want);

        Mp3FrameHeader firstHdr;
        size_t firstPos = 0;
        if (FindSyncedFrame(probe, probeLen, 0, NULL, &firstHdr, &firstPos) &&
            firstHdr.sampleRate == (unsigned)sampleRate) {
            const bool hasVbri = (firstPos + 40u <= probeLen && firstHdr.frameBytes >= 40u &&
                                  memcmp(probe + firstPos + 36u, "VBRI", 4) == 0);
            if (!mp3.isVBR && !hasVbri) {
                bool allSameBitrate = true;
                unsigned checkedFrames = 0;
                size_t p = firstPos;
                while (checkedFrames < 12u && p + 4u <= probeLen) {
                    Mp3FrameHeader h;
                    if (!ParseMp3Header(probe + p, &h) || !HeadersCompatible(firstHdr.raw, h.raw) ||
                        p + h.frameBytes > probeLen)
                        break;
                    if (h.bitrateKbps != firstHdr.bitrateKbps) {
                        allSameBitrate = false;
                        break;
                    }
                    checkedFrames++;
                    p += h.frameBytes;
                }

                const drmp3_uint64 dataStart = audioStartOffset + firstPos;
                const drmp3_uint64 dataBytes = audioEndOffset > dataStart ? (audioEndOffset - dataStart) : 0;
                if (allSameBitrate && checkedFrames >= 2u && dataBytes > 16384ull) {
                    unsigned char midBuf[MP3_MID_PROBE_BYTES];
                    const drmp3_uint64 midOff = dataStart + dataBytes / 2ull;
                    size_t midWant = (size_t)((audioEndOffset - midOff) < MP3_MID_PROBE_BYTES
                                                  ? (audioEndOffset - midOff)
                                                  : MP3_MID_PROBE_BYTES);
                    if (fseek(file, (long)midOff, SEEK_SET) == 0) {
                        size_t midLen = ReadRaw(midBuf, midWant);
                        Mp3FrameHeader midHdr;
                        size_t midPos = 0;
                        if (FindSyncedFrame(midBuf, midLen, 0, firstHdr.raw, &midHdr, &midPos) &&
                            midHdr.bitrateKbps != firstHdr.bitrateKbps)
                            allSameBitrate = false;
                    }
                }

                if (allSameBitrate && checkedFrames >= 2u) {
                    isCbr = true;
                    audioStartOffset = dataStart;
                    cbrBitrateBps = (drmp3_uint64)firstHdr.bitrateKbps * 1000ull;
                    cbrSamplesPerFrame = firstHdr.samplesPerFrame;
                    cbrFrameBytes = firstHdr.frameBytes;
                    memcpy(cbrHeader, firstHdr.raw, 4);
                }
            }
        }

        if (savedPos >= 0)
            fseek(file, savedPos, SEEK_SET);
    }

    // Walk MPEG frame headers once to compute VBR duration and evenly spaced seek points.
    drmp3_uint64 BuildSeekTableSinglePass()
    {
        seekTableBuilt = true;
        seekPointCount = 0;
        if (audioEndOffset <= audioStartOffset)
            return 0;

        long savedPos = ftell(file);
        if (fseek(file, (long)audioStartOffset, SEEK_SET) != 0)
            return 0;

        unsigned char buf[MP3_PROBE_BYTES];
        drmp3_uint64 scanEnd = audioEndOffset;
        drmp3_uint64 bufFilePos = audioStartOffset;
        size_t bufLen = 0;
        size_t pos = 0;
        bool haveRef = false;
        unsigned char refHeader[4];
        memset(refHeader, 0, sizeof(refHeader));

        drmp3_uint64 mp3Frames = 0;
        drmp3_uint64 pcmFrames = 0;
        drmp3_uint64 recentPos[2] = {0, 0};
        unsigned recentCount = 0;
        drmp3_uint64 stride = 1;

        for (;;) {
            if (bufLen - pos < 2048u && bufFilePos + bufLen < scanEnd) {
                const size_t keep = bufLen - pos;
                if (keep > 0 && pos > 0)
                    memmove(buf, buf + pos, keep);
                bufFilePos += pos;
                bufLen = keep;
                pos = 0;
                const drmp3_uint64 rem = scanEnd - (bufFilePos + bufLen);
                const size_t space = sizeof(buf) - bufLen;
                const size_t toRead = rem < space ? (size_t)rem : space;
                if (toRead > 0) {
                    const size_t got = ReadRaw(buf + bufLen, toRead);
                    bufLen += got;
                    if (got < toRead)
                        scanEnd = bufFilePos + bufLen;
                }
            }

            if (pos + 4u > bufLen)
                break;

            if (!haveRef) {
                Mp3FrameHeader firstHdr;
                size_t foundPos = 0;
                if (!FindSyncedFrame(buf, bufLen, pos, NULL, &firstHdr, &foundPos)) {
                    if (bufFilePos + bufLen >= scanEnd)
                        break;
                    pos = bufLen > 3u ? (bufLen - 3u) : bufLen;
                    continue;
                }
                haveRef = true;
                memcpy(refHeader, firstHdr.raw, 4);
                pos = foundPos;
            }

            Mp3FrameHeader h;
            if (!ParseMp3Header(buf + pos, &h) || !HeadersCompatible(refHeader, h.raw) || pos + h.frameBytes > bufLen) {
                pos++;
                continue;
            }

            const drmp3_uint64 frameBytePos = bufFilePos + pos;
            if (recentCount == 2u && ((mp3Frames - 2u) % stride) == 0u) {
                if (seekPointCount == MP3_SEEK_POINT_COUNT) {
                    for (drmp3_uint32 i = 0; i < MP3_SEEK_POINT_COUNT / 2u; i++)
                        seekPoints[i] = seekPoints[i * 2u];
                    seekPointCount = MP3_SEEK_POINT_COUNT / 2u;
                    stride *= 2u;
                }
                if (((mp3Frames - 2u) % stride) == 0u) {
                    seekPoints[seekPointCount].seekPosInBytes = recentPos[0];
                    seekPoints[seekPointCount].pcmFrameIndex = pcmFrames;
                    seekPoints[seekPointCount].mp3FramesToDiscard = 2u;
                    seekPoints[seekPointCount].pcmFramesToDiscard = 0u;
                    seekPointCount++;
                }
            }

            if (recentCount < 2u) {
                recentPos[recentCount++] = frameBytePos;
            } else {
                recentPos[0] = recentPos[1];
                recentPos[1] = frameBytePos;
            }

            pcmFrames += h.samplesPerFrame;
            mp3Frames++;
            pos += h.frameBytes;
        }

        if (savedPos >= 0)
            fseek(file, savedPos, SEEK_SET);
        if (seekPointCount > 0)
            drmp3_bind_seek_table(&mp3, seekPointCount, seekPoints);
        return pcmFrames;
    }

    // Jump directly to the CBR target byte offset and warm up two leading frames.
    bool SeekCbrFast(drmp3_uint64 target)
    {
        if (!isCbr || cbrBitrateBps == 0 || cbrSamplesPerFrame == 0)
            return false;
        const drmp3_uint64 targetInternal = target + mp3.delayInPCMFrames;
        const drmp3_uint64 targetMp3Frame = targetInternal / cbrSamplesPerFrame;
        if (targetMp3Frame <= 3u) {
            if (!drmp3_seek_to_pcm_frame(&mp3, 0))
                return false;
            return drmp3_seek_to_pcm_frame(&mp3, target) != DRMP3_FALSE;
        }

        const drmp3_uint64 audioBytes = audioEndOffset > audioStartOffset ? (audioEndOffset - audioStartOffset) : 0;
        const drmp3_uint64 denomFrames = totalInternalFrames > 0 ? totalInternalFrames : totalFrames;
        if (audioBytes == 0 || denomFrames == 0)
            return false;

        const drmp3_uint64 leadPcmFrame = (targetMp3Frame - 3u) * cbrSamplesPerFrame;
        drmp3_uint64 estOffset = audioStartOffset + (audioBytes * leadPcmFrame) / denomFrames;
        const drmp3_uint64 tailMargin = (drmp3_uint64)cbrFrameBytes * 4ull + 16ull;
        if (audioBytes > tailMargin && estOffset > audioEndOffset - tailMargin)
            estOffset = audioEndOffset - tailMargin;

        const drmp3_uint64 winStart =
            (estOffset > audioStartOffset + 1024ull) ? (estOffset - 1024ull) : audioStartOffset;
        size_t winWant = MP3_PROBE_BYTES;
        if (audioEndOffset - winStart < winWant)
            winWant = (size_t)(audioEndOffset - winStart);
        if (winWant < 8u)
            return false;

        long savedPos = ftell(file);
        if (fseek(file, (long)winStart, SEEK_SET) != 0)
            return false;
        unsigned char win[MP3_PROBE_BYTES];
        size_t winLen = ReadRaw(win, winWant);

        bool haveBefore = false;
        bool haveAfter = false;
        drmp3_uint64 bestBefore = 0;
        drmp3_uint64 firstAfter = 0;
        size_t p = 0;
        while (p + 4u <= winLen) {
            Mp3FrameHeader h1;
            if (!ParseMp3Header(win + p, &h1) || !HeadersCompatible(cbrHeader, h1.raw) ||
                (drmp3_uint64)h1.bitrateKbps * 1000ull != cbrBitrateBps) {
                p++;
                continue;
            }
            if (p + h1.frameBytes + 4u > winLen)
                break;
            Mp3FrameHeader h2;
            if (!ParseMp3Header(win + p + h1.frameBytes, &h2) || !HeadersCompatible(cbrHeader, h2.raw)) {
                p++;
                continue;
            }
            const drmp3_uint64 candPos = winStart + p;
            if (candPos + h1.frameBytes + h2.frameBytes <= audioEndOffset) {
                if (candPos <= estOffset) {
                    bestBefore = candPos;
                    haveBefore = true;
                } else if (!haveAfter) {
                    firstAfter = candPos;
                    haveAfter = true;
                }
            }
            p += h1.frameBytes;
        }

        if (!haveBefore && !haveAfter) {
            if (savedPos >= 0)
                fseek(file, savedPos, SEEK_SET);
            return false;
        }

        const drmp3_uint64 syncBytePos = haveBefore ? bestBefore : firstAfter;
        const drmp3_uint64 relBytes = syncBytePos - audioStartOffset;
        const drmp3_uint64 estPcm = (relBytes * denomFrames) / audioBytes;
        const drmp3_uint64 syncMp3Frame = (estPcm + cbrSamplesPerFrame / 2u) / cbrSamplesPerFrame;
        drmp3_uint64 ptPcmIndex = (syncMp3Frame + 2u) * cbrSamplesPerFrame;
        if (ptPcmIndex > targetInternal)
            ptPcmIndex = targetInternal;

        drmp3_seek_point pt;
        pt.seekPosInBytes = syncBytePos;
        pt.pcmFrameIndex = ptPcmIndex;
        pt.mp3FramesToDiscard = 2u;
        pt.pcmFramesToDiscard = 0u;
        drmp3_bind_seek_table(&mp3, 1u, &pt);
        const drmp3_bool32 ok = drmp3_seek_to_pcm_frame(&mp3, target);
        drmp3_bind_seek_table(&mp3, 0u, NULL);
        return ok != DRMP3_FALSE;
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

        ProbeCbr();

        if (mp3.totalPCMFrameCount != DRMP3_UINT64_MAX) {
            totalInternalFrames = mp3.totalPCMFrameCount;
            totalFrames = drmp3_get_pcm_frame_count(&mp3);
        } else if (isCbr && cbrBitrateBps > 0 && audioEndOffset > audioStartOffset) {
            const drmp3_uint64 audioBytes = audioEndOffset - audioStartOffset;
            totalFrames = (audioBytes * 8ull * (drmp3_uint64)sampleRate) / cbrBitrateBps;
            totalInternalFrames = totalFrames;
        } else {
            // VBR without Xing header: compute duration and seek points in one pass.
            totalInternalFrames = BuildSeekTableSinglePass();
            totalFrames = totalInternalFrames;
            if (totalFrames == 0)
                totalFrames = drmp3_get_pcm_frame_count(&mp3);
        }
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
        if (isCbr && SeekCbrFast(target))
            return;
        if (!seekTableBuilt)
            BuildSeekTableSinglePass();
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
