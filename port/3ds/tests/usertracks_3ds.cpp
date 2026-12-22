#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "Audio/AEDataStream.h"
#include "Audio/AEStreamingDecoder.h"
#include "Audio/AEWMADecoder.h"
#include "Audio/AEWaveDecoder.h"
#include "Audio/AudioFileQT.h"
#include "usertracks_scan_3ds.h"

extern "C" void PortMp3ResetHostIoStats(void);
extern "C" unsigned long long PortMp3GetHostBytesRead(void);

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

char *DupPath(const std::string &path)
{
    char *copy = new char[path.size() + 1];
    memcpy(copy, path.c_str(), path.size() + 1);
    return copy;
}

void AppendLe16(std::vector<unsigned char> &out, uint16_t v)
{
    out.push_back((unsigned char)(v & 0xff));
    out.push_back((unsigned char)((v >> 8) & 0xff));
}

void AppendLe32(std::vector<unsigned char> &out, uint32_t v)
{
    out.push_back((unsigned char)(v & 0xff));
    out.push_back((unsigned char)((v >> 8) & 0xff));
    out.push_back((unsigned char)((v >> 16) & 0xff));
    out.push_back((unsigned char)((v >> 24) & 0xff));
}

void AppendTag(std::vector<unsigned char> &out, const char tag[4])
{
    for (int i = 0; i < 4; i++)
        out.push_back((unsigned char)tag[i]);
}

// Build a synthetic MPEG-1 Layer III CBR file (44.1 kHz, 128 kbps = 417 bytes per 1152-frame packet).
bool WriteSyntheticMp3(const std::string &path, int framesCount, bool mono, bool withId3v2)
{
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    if (withId3v2) {
        // Minimal ID3v2.3 header with 10 bytes of zero tag payload.
        unsigned char id3[20];
        memset(id3, 0, sizeof(id3));
        id3[0] = 'I';
        id3[1] = 'D';
        id3[2] = '3';
        id3[3] = 3;
        id3[9] = 10;
        fwrite(id3, 1, sizeof(id3), f);
    }
    unsigned char frame[417];
    memset(frame, 0, sizeof(frame));
    frame[0] = 0xFF;
    frame[1] = 0xFB;  // MPEG-1, Layer III, no CRC
    frame[2] = 0x90;  // 128 kbps, 44.1 kHz, no padding
    frame[3] = mono ? 0xC0 : 0x00;  // Mono vs stereo
    for (int i = 0; i < framesCount; i++)
        fwrite(frame, 1, sizeof(frame), f);
    fclose(f);
    return true;
}

// Build a synthetic VBR MPEG-1 Layer III file alternating 128 kbps and 192 kbps frames.
bool WriteSyntheticVbrMp3(const std::string &path, int framesCount)
{
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    unsigned char frame128[417];
    unsigned char frame192[626];
    memset(frame128, 0, sizeof(frame128));
    memset(frame192, 0, sizeof(frame192));
    frame128[0] = 0xFF;
    frame128[1] = 0xFB;  // MPEG-1, Layer III, no CRC
    frame128[2] = 0x90;  // 128 kbps, 44.1 kHz, no padding
    frame128[3] = 0x00;  // Stereo
    frame192[0] = 0xFF;
    frame192[1] = 0xFB;  // MPEG-1, Layer III, no CRC
    frame192[2] = 0xB0;  // 192 kbps, 44.1 kHz, no padding
    frame192[3] = 0x00;  // Stereo
    for (int i = 0; i < framesCount; i++) {
        if ((i & 1) == 0)
            fwrite(frame128, 1, sizeof(frame128), f);
        else
            fwrite(frame192, 1, sizeof(frame192), f);
    }
    fclose(f);
    return true;
}

void PutBe32(unsigned char *out, uint32_t v)
{
    out[0] = (unsigned char)(v >> 24);
    out[1] = (unsigned char)(v >> 16);
    out[2] = (unsigned char)(v >> 8);
    out[3] = (unsigned char)v;
}

// Build a VBR file: a quiet first quarter, then mixed 192 and 320 kbps frames.
// - tag names an optional leading "VBRI" or "Xing" header frame
// - writtenFrames below framesCount cuts the file short of what its header counts
bool WriteLongVbrMp3(const std::string &path, int framesCount, const char *tag, int writtenFrames)
{
    static const unsigned char BITRATE_BYTE[3] = {0x90, 0xB0, 0xE0};  // 128, 192, 320 kbps
    static const size_t FRAME_BYTES[3] = {417, 626, 1044};
    std::vector<int> kinds;
    uint32_t audioBytes = tag ? 626 : 0;
    for (int i = 0; i < framesCount; i++) {
        kinds.push_back(i < framesCount / 4 ? 0 : (i % 3 == 0 ? 2 : 1));
        audioBytes += (uint32_t)FRAME_BYTES[kinds.back()];
    }

    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    unsigned char frame[1044];
    memset(frame, 0, sizeof(frame));
    frame[0] = 0xFF;
    frame[1] = 0xFB;  // MPEG-1, Layer III, no CRC
    if (tag) {
        frame[2] = BITRATE_BYTE[1];
        memcpy(frame + 36, tag, 4);
        if (memcmp(tag, "VBRI", 4) == 0) {
            frame[41] = 1;
            PutBe32(frame + 46, audioBytes);
            PutBe32(frame + 50, (uint32_t)framesCount);
        } else {
            PutBe32(frame + 40, 3);  // Frame and byte counts follow
            PutBe32(frame + 44, (uint32_t)framesCount);
            PutBe32(frame + 48, audioBytes);
        }
        fwrite(frame, 1, FRAME_BYTES[1], f);
        memset(frame + 36, 0, 20);
    }
    for (int i = 0; i < writtenFrames; i++) {
        frame[2] = BITRATE_BYTE[kinds[(size_t)i]];
        fwrite(frame, 1, FRAME_BYTES[kinds[(size_t)i]], f);
    }
    fclose(f);
    return true;
}

std::vector<unsigned char> BuildWav(uint16_t formatTag, uint16_t channels, uint32_t sampleRate, uint16_t bitsPerSample,
                                    int durationMs, bool withExtraChunks)
{
    std::vector<unsigned char> body;
    if (withExtraChunks) {
        AppendTag(body, "JUNK");
        AppendLe32(body, 7);  // Odd size to exercise RIFF word-alignment padding
        for (int i = 0; i < 8; i++)
            body.push_back(0x55);
    }

    const uint32_t fmtSize = withExtraChunks ? 18 : 16;
    AppendTag(body, "fmt ");
    AppendLe32(body, fmtSize);
    AppendLe16(body, formatTag);
    AppendLe16(body, channels);
    AppendLe32(body, sampleRate);
    AppendLe32(body, sampleRate * channels * (bitsPerSample / 8));
    AppendLe16(body, (uint16_t)(channels * (bitsPerSample / 8)));
    AppendLe16(body, bitsPerSample);
    if (withExtraChunks)
        AppendLe16(body, 0);

    if (withExtraChunks) {
        AppendTag(body, "LIST");
        AppendLe32(body, 12);
        AppendTag(body, "INFO");
        AppendTag(body, "INAM");
        AppendLe32(body, 0);
    }

    const uint32_t frameCount = (uint32_t)(((uint64_t)sampleRate * (uint64_t)durationMs) / 1000ull);
    const uint32_t dataBytes = frameCount * channels * (bitsPerSample / 8);
    AppendTag(body, "data");
    AppendLe32(body, dataBytes);
    for (uint32_t i = 0; i < frameCount; i++) {
        if (bitsPerSample == 16) {
            if (channels == 1) {
                int16_t s = (int16_t)((i % 200) * 100 - 10000);
                AppendLe16(body, (uint16_t)s);
            } else {
                int16_t l = (int16_t)((i % 200) * 100 - 10000);
                int16_t r = (int16_t)(10000 - (i % 200) * 100);
                AppendLe16(body, (uint16_t)l);
                AppendLe16(body, (uint16_t)r);
            }
        } else {
            for (uint16_t c = 0; c < channels; c++)
                body.push_back(0x80);
        }
    }

    if (withExtraChunks) {
        // Trailing metadata chunk must never be read as PCM audio.
        AppendTag(body, "LIST");
        AppendLe32(body, 16);
        for (int i = 0; i < 16; i++)
            body.push_back(0xAA);
    }

    std::vector<unsigned char> wav;
    AppendTag(wav, "RIFF");
    AppendLe32(wav, (uint32_t)(4 + body.size()));
    AppendTag(wav, "WAVE");
    wav.insert(wav.end(), body.begin(), body.end());
    return wav;
}

class MemoryDataStream : public CAEDataStream {
public:
    explicit MemoryDataStream(const std::vector<unsigned char> &bytes)
        : CAEDataStream(7, NULL, 0, (int)bytes.size(), false), data_(bytes), pos_(0)
    {
    }

    size_t FillBuffer(void *dest, size_t destSize)
    {
        if (pos_ >= data_.size())
            return 0;
        size_t avail = data_.size() - pos_;
        size_t n = destSize < avail ? destSize : avail;
        memcpy(dest, &data_[pos_], n);
        pos_ += n;
        return n;
    }

    long GetCurrentPosition() { return (long)pos_; }

    int Seek(long pos, int whence)
    {
        long target = 0;
        if (whence == FILE_BEGIN)
            target = pos;
        else if (whence == FILE_CURRENT)
            target = (long)pos_ + pos;
        else if (whence == FILE_END)
            target = (long)data_.size() - pos;
        if (target < 0)
            target = 0;
        if ((size_t)target > data_.size())
            target = (long)data_.size();
        pos_ = (size_t)target;
        return (int)pos_;
    }

private:
    std::vector<unsigned char> data_;
    size_t pos_;
};

}  // namespace

// Minimal CAEDataStream hooks needed by AEWaveDecoder when compiled standalone on host.
CAEDataStream::CAEDataStream(int ID, char *file, int start, int size, bool encrypted)
    : m_bInitialised(false), m_pFileName(file), m_ID(ID), m_start(start), m_size(size), m_cur(0), m_cRefs(1),
      m_bEncrypted(encrypted)
{
}
CAEDataStream::~CAEDataStream() { delete[] m_pFileName; }
size_t CAEDataStream::FillBuffer(void *dest, size_t destSize)
{
    return static_cast<MemoryDataStream *>(this)->FillBuffer(dest, destSize);
}
long CAEDataStream::GetCurrentPosition() { return static_cast<MemoryDataStream *>(this)->GetCurrentPosition(); }
int CAEDataStream::Seek(long pos, int whence) { return static_cast<MemoryDataStream *>(this)->Seek(pos, whence); }
void CAEDataStream::Close() {}
bool CAEDataStream::Initialise() { return true; }
HRESULT CAEDataStream::Read(void *, ULONG, ULONG *) { return E_NOTIMPL; }
HRESULT CAEDataStream::Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) { return E_NOTIMPL; }
HRESULT CAEDataStream::Stat(STATSTG *, DWORD) { return E_NOTIMPL; }
HRESULT CAEDataStream::QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
ULONG CAEDataStream::AddRef() { return ++m_cRefs; }
ULONG CAEDataStream::Release() { return --m_cRefs; }

namespace {

long AbsDiff(long a, long b)
{
    return a > b ? a - b : b - a;
}

// Open, play, and seek a long VBR file while counting the bytes read from the card.
void CheckLongVbr(const char *name, const char *tag, int writtenFrames, long openTolerancePercent)
{
    const int FRAMES = 4000;
    const unsigned long REFILL_BYTES = 0x18000;
    char path[128];
    snprintf(path, sizeof(path), "/tmp/gtasa-3ds-utrax-%ld-%s.mp3", (long)getpid(), name);
    CHECK(WriteLongVbrMp3(path, FRAMES, tag, writtenFrames));

    // The decoder plays the VBRI header frame as silence and leaves out the Xing one.
    const unsigned long long pcmFrames =
        (unsigned long long)(writtenFrames + (tag && strcmp(tag, "VBRI") == 0 ? 1 : 0)) * 1152ull;
    const long realMs = (long)(pcmFrames * 1000ull / 44100ull);

    PortMp3ResetHostIoStats();
    CAudioFileQT dec(DupPath(path), 60);
    CHECK(dec.Initialise());
    const unsigned long long openBytes = PortMp3GetHostBytesRead();
    const long openMs = dec.GetStreamLengthMs();
    CHECK(openBytes < 64ull * 1024ull);
    CHECK(AbsDiff(openMs, realMs) <= realMs * openTolerancePercent / 100 + 30);

    std::vector<unsigned char> pcm(REFILL_BYTES);
    unsigned long long played = 0;
    unsigned long long mostPerRefill = 0;
    long exactAtMs = -1;
    for (;;) {
        PortMp3ResetHostIoStats();
        const long got = dec.FillBuffer(&pcm[0], REFILL_BYTES);
        if (PortMp3GetHostBytesRead() > mostPerRefill)
            mostPerRefill = PortMp3GetHostBytesRead();
        if (got <= 0)
            break;
        played += (unsigned long long)got / 4ull;
        CHECK(AbsDiff(dec.GetStreamPlayTimeMs(), (long)(played * 1000ull / 44100ull)) <= 1);
        if (exactAtMs < 0 && AbsDiff(dec.GetStreamLengthMs(), realMs) <= 30)
            exactAtMs = dec.GetStreamPlayTimeMs();
    }
    printf("%s: open read %llu bytes, length %ld of %ld ms, most per refill %llu bytes, exact at %ld ms\n", name,
           openBytes, openMs, realMs, mostPerRefill, exactAtMs);
    CHECK(played == pcmFrames);
    CHECK(mostPerRefill < 96ull * 1024ull);
    CHECK(exactAtMs >= 0 && exactAtMs < realMs * 3 / 4);
    CHECK(AbsDiff(dec.GetStreamLengthMs(), realMs) <= 30);

    // Restart, then seek straight after opening as a radio start does
    dec.SetCursor(1);
    CHECK(dec.GetStreamPlayTimeMs() == 0);
    CHECK(dec.FillBuffer(&pcm[0], REFILL_BYTES) == (long)REFILL_BYTES);

    CAudioFileQT seeker(DupPath(path), 61);
    CHECK(seeker.Initialise());
    const long targetMs = realMs * 2 / 3;
    seeker.SetCursor((unsigned long)targetMs);
    CHECK(AbsDiff(seeker.GetStreamPlayTimeMs(), targetMs) <= 1);
    CHECK(AbsDiff(seeker.GetStreamLengthMs(), realMs) <= 30);
    unsigned long long rest = 0;
    for (long got; (got = seeker.FillBuffer(&pcm[0], REFILL_BYTES)) > 0;)
        rest += (unsigned long long)got / 4ull;
    CHECK(AbsDiff((long)(rest * 1000ull / 44100ull), realMs - targetMs) <= 30);
    unlink(path);
}

void CheckMp3Decoder()
{
    CHECK(loadQuickTime());
    CHECK(!loadWmvcore());

    char prefix[96];
    snprintf(prefix, sizeof(prefix), "/tmp/gtasa-3ds-utrax-%ld", (long)getpid());
    const std::string stereoPath = std::string(prefix) + "-stereo.mp3";
    const std::string monoPath = std::string(prefix) + "-mono.mp3";
    const std::string id3Path = std::string(prefix) + "-id3.mp3";
    const std::string shortPath = std::string(prefix) + "-short.mp3";
    const std::string badPath = std::string(prefix) + "-bad.mp3";
    const std::string largeCbrPath = std::string(prefix) + "-large-cbr.mp3";
    const std::string vbrPath = std::string(prefix) + "-vbr.mp3";

    // 320 frames * 1152 / 44100 ~= 8359 ms; 120 frames ~= 3134 ms (< 7000 ms).
    CHECK(WriteSyntheticMp3(stereoPath, 320, false, false));
    CHECK(WriteSyntheticMp3(monoPath, 320, true, false));
    CHECK(WriteSyntheticMp3(id3Path, 320, false, true));
    CHECK(WriteSyntheticMp3(shortPath, 120, false, false));
    CHECK(WriteSyntheticMp3(largeCbrPath, 2000, false, false));
    CHECK(WriteSyntheticVbrMp3(vbrPath, 400));
    {
        FILE *f = fopen(badPath.c_str(), "wb");
        CHECK(f != NULL);
        if (f) {
            const char junk[] = "not an mp3 file at all";
            fwrite(junk, 1, sizeof(junk), f);
            fclose(f);
        }
    }

    // 1. Stereo MP3 decodes, seeks via lazy seek table, and reaches clean EOF.
    {
        CAudioFileQT dec(DupPath(stereoPath), 42);
        CHECK(dec.GetStreamID() == 42);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        const long lenMs = dec.GetStreamLengthMs();
        CHECK(lenMs >= 8300 && lenMs <= 8450);

        unsigned char buf[4096];
        long got = dec.FillBuffer(buf, sizeof(buf));
        CHECK(got == (long)sizeof(buf));
        CHECK((got % 4) == 0);
        CHECK(dec.GetStreamPlayTimeMs() > 0);

        dec.SetCursor(4000);
        const long afterSeek = dec.GetStreamPlayTimeMs();
        CHECK(afterSeek >= 3900 && afterSeek <= 4100);
        CHECK(dec.FillBuffer(buf, sizeof(buf)) == (long)sizeof(buf));

        dec.SetCursor(0);
        CHECK(dec.GetStreamPlayTimeMs() <= 50);

        // Drain to EOF and verify total stereo byte count matches stream duration.
        unsigned long long totalBytes = 0;
        for (;;) {
            long n = dec.FillBuffer(buf, sizeof(buf));
            CHECK(n >= 0 && (n % 4) == 0);
            if (n <= 0)
                break;
            totalBytes += (unsigned long long)n;
        }
        const unsigned long long expectedFrames = 320ull * 1152ull;
        CHECK(totalBytes == expectedFrames * 4ull);
    }

    // 2. Mono MP3 upmixes to interleaved 16-bit stereo frames and supports seeking.
    {
        CAudioFileQT dec(DupPath(monoPath), 43);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        CHECK(dec.GetStreamLengthMs() >= 8300);
        int16_t buf[2048];
        long got = dec.FillBuffer(buf, sizeof(buf));
        CHECK(got == (long)sizeof(buf));
        for (int i = 0; i < 1024; i++)
            CHECK(buf[i * 2] == buf[i * 2 + 1]);
        dec.SetCursor(3500);
        const long posMs = dec.GetStreamPlayTimeMs();
        CHECK(posMs >= 3400 && posMs <= 3600);
    }

    // 3. ID3v2-tagged MP3 opens cleanly.
    {
        CAudioFileQT dec(DupPath(id3Path), 44);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        CHECK(dec.GetStreamLengthMs() >= 8300);
    }

    // 4. Short (< 7 s), corrupt, and missing MP3 files are rejected cleanly.
    {
        CAudioFileQT shortDec(DupPath(shortPath), 45);
        CHECK(!shortDec.Initialise());
        CHECK(shortDec.GetSampleRate() == -1);
        CHECK(shortDec.FillBuffer(NULL, 0) == -1);

        CAudioFileQT badDec(DupPath(badPath), 46);
        CHECK(!badDec.Initialise());

        CAudioFileQT missDec(DupPath(std::string(prefix) + "-missing.mp3"), 47);
        CHECK(!missDec.Initialise());
    }

    // 5. WMA decoder stub reports unavailable safely.
    {
        MemoryDataStream *wmaStream = new MemoryDataStream(std::vector<unsigned char>(64, 0));
        CAEWMADecoder wma(wmaStream);
        CHECK(!wma.Initialise());
        CHECK(wma.GetSampleRate() == -1);
        CHECK(wma.GetStreamLengthMs() == -1);
        CHECK(wma.GetStreamPlayTimeMs() == -1);
        CHECK(wma.FillBuffer(NULL, 0) == 0);
        CHECK(wma.GetStreamID() == 7);
    }

    // 6. Large CBR MP3 open and seek must avoid full-file multi-pass reads.
    {
        PortMp3ResetHostIoStats();
        CAudioFileQT dec(DupPath(largeCbrPath), 48);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        const long lenMs = dec.GetStreamLengthMs();
        CHECK(lenMs >= 52000 && lenMs <= 52500);
        CHECK(PortMp3GetHostBytesRead() < 64ull * 1024ull);

        unsigned char buf[4096];
        dec.SetCursor(26000);
        const long midMs = dec.GetStreamPlayTimeMs();
        CHECK(midMs >= 25800 && midMs <= 26200);
        CHECK(dec.FillBuffer(buf, sizeof(buf)) == (long)sizeof(buf));
        CHECK(PortMp3GetHostBytesRead() < 128ull * 1024ull);

        dec.SetCursor(45000);
        const long lateMs = dec.GetStreamPlayTimeMs();
        CHECK(lateMs >= 44800 && lateMs <= 45200);
        CHECK(dec.FillBuffer(buf, sizeof(buf)) == (long)sizeof(buf));
        CHECK(PortMp3GetHostBytesRead() < 192ull * 1024ull);
    }

    // 7. VBR MP3 without Xing computes duration and seek table in one pass.
    {
        PortMp3ResetHostIoStats();
        CAudioFileQT dec(DupPath(vbrPath), 49);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        const long lenMs = dec.GetStreamLengthMs();
        CHECK(lenMs >= 10350 && lenMs <= 10550);

        unsigned char buf[4096];
        dec.SetCursor(5000);
        const long midMs = dec.GetStreamPlayTimeMs();
        CHECK(midMs >= 4900 && midMs <= 5100);
        CHECK(dec.FillBuffer(buf, sizeof(buf)) == (long)sizeof(buf));
        const unsigned long long vbrBytes = 200ull * 417ull + 200ull * 626ull;
        CHECK(PortMp3GetHostBytesRead() < 2ull * vbrBytes);
    }

    unlink(stereoPath.c_str());
    unlink(monoPath.c_str());
    unlink(id3Path.c_str());
    unlink(shortPath.c_str());
    unlink(badPath.c_str());
    unlink(largeCbrPath.c_str());
    unlink(vbrPath.c_str());
}

void CheckWaveDecoder()
{
    // 1. Stereo PCM WAV with JUNK/LIST chunks before data and trailing LIST chunk after data.
    {
        std::vector<unsigned char> wav = BuildWav(1, 2, 44100, 16, 8000, true);
        MemoryDataStream *stream = new MemoryDataStream(wav);
        CAEWaveDecoder dec(stream);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        CHECK(dec.GetStreamLengthMs() == 8000);

        int16_t buf[1024];
        long got = dec.FillBuffer(buf, sizeof(buf));
        CHECK(got == (long)sizeof(buf));
        // Frame 0: L = -10000, R = +10000.
        CHECK(buf[0] == -10000 && buf[1] == 10000);

        dec.SetCursor(4000);
        CHECK(dec.GetStreamPlayTimeMs() == 4000);

        // Seek near the end and confirm trailing LIST bytes (0xAA) never leak into PCM output.
        dec.SetCursor(7990);
        unsigned long long remBytes = 0;
        for (;;) {
            long n = dec.FillBuffer(buf, sizeof(buf));
            CHECK(n >= 0 && (n % 4) == 0);
            if (n == 0)
                break;
            remBytes += (unsigned long long)n;
        }
        const unsigned long long expectedRem = 441ull * 4ull;  // 10 ms at 44100 Hz stereo
        CHECK(remBytes == expectedRem);
    }

    // 2. Mono 22.05 kHz 16-bit PCM WAV upmixes cleanly to stereo and seeks accurately.
    {
        std::vector<unsigned char> wav = BuildWav(1, 1, 22050, 16, 8000, true);
        MemoryDataStream *stream = new MemoryDataStream(wav);
        CAEWaveDecoder dec(stream);
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 22050);
        CHECK(dec.GetStreamLengthMs() == 8000);

        int16_t buf[512];
        long got = dec.FillBuffer(buf, sizeof(buf));
        CHECK(got == (long)sizeof(buf));
        for (int i = 0; i < 256; i++) {
            int16_t expected = (int16_t)((i % 200) * 100 - 10000);
            CHECK(buf[i * 2] == expected);
            CHECK(buf[i * 2 + 1] == expected);
        }

        dec.SetCursor(4000);
        CHECK(dec.GetStreamPlayTimeMs() == 4000);
        got = dec.FillBuffer(buf, 8);
        CHECK(got == 8);
        const uint32_t frameAt4s = 88200;  // 4.0 s * 22050 Hz
        const int16_t expected4s = (int16_t)((frameAt4s % 200) * 100 - 10000);
        CHECK(buf[0] == expected4s && buf[1] == expected4s);
    }

    // 3. Reject < 7 s WAV, non-PCM WAV, and 8-bit WAV cleanly.
    {
        CAEWaveDecoder shortDec(new MemoryDataStream(BuildWav(1, 2, 44100, 16, 3000, false)));
        CHECK(!shortDec.Initialise());

        CAEWaveDecoder adpcmDec(new MemoryDataStream(BuildWav(2, 2, 44100, 16, 8000, false)));
        CHECK(!adpcmDec.Initialise());

        CAEWaveDecoder eightBitDec(new MemoryDataStream(BuildWav(1, 2, 44100, 8, 8000, false)));
        CHECK(!eightBitDec.Initialise());
    }

    // 4. Accept valid 0-byte JUNK chunks before fmt and before data.
    {
        std::vector<unsigned char> base = BuildWav(1, 2, 44100, 16, 8000, false);
        std::vector<unsigned char> body;
        AppendTag(body, "JUNK");
        AppendLe32(body, 0u);
        // Copy fmt chunk (bytes 12..35 of base) then insert a second 0-byte JUNK chunk.
        body.insert(body.end(), base.begin() + 12, base.begin() + 36);
        AppendTag(body, "JUNK");
        AppendLe32(body, 0u);
        body.insert(body.end(), base.begin() + 36, base.end());

        std::vector<unsigned char> wav;
        AppendTag(wav, "RIFF");
        AppendLe32(wav, (uint32_t)(4 + body.size()));
        AppendTag(wav, "WAVE");
        wav.insert(wav.end(), body.begin(), body.end());

        CAEWaveDecoder dec(new MemoryDataStream(wav));
        CHECK(dec.Initialise());
        CHECK(dec.GetSampleRate() == 44100);
        CHECK(dec.GetStreamLengthMs() == 8000);
        int16_t buf[4];
        CHECK(dec.FillBuffer(buf, sizeof(buf)) == (long)sizeof(buf));
        CHECK(buf[0] == -10000 && buf[1] == 10000);
    }

    // 5. Reject malformed 0x7FFFFFFF/0xFFFFFFFF chunk overflows and clamp 0xFFFFFFFF data size.
    {
        std::vector<unsigned char> base = BuildWav(1, 2, 44100, 16, 8000, false);

        const uint32_t badSizes[2] = {0x7FFFFFFFu, 0xFFFFFFFFu};
        for (int i = 0; i < 2; i++) {
            std::vector<unsigned char> badBody;
            AppendTag(badBody, "JUNK");
            AppendLe32(badBody, badSizes[i]);
            badBody.insert(badBody.end(), base.begin() + 12, base.end());

            std::vector<unsigned char> badWav;
            AppendTag(badWav, "RIFF");
            AppendLe32(badWav, (uint32_t)(4 + badBody.size()));
            AppendTag(badWav, "WAVE");
            badWav.insert(badWav.end(), badBody.begin(), badBody.end());

            CAEWaveDecoder badDec(new MemoryDataStream(badWav));
            CHECK(!badDec.Initialise());
        }

        // Corrupt fmt chunk with 0x7FFFFFFF size must be rejected cleanly.
        std::vector<unsigned char> badFmt = base;
        badFmt[16] = 0xFF;
        badFmt[17] = 0xFF;
        badFmt[18] = 0xFF;
        badFmt[19] = 0x7F;
        CAEWaveDecoder badFmtDec(new MemoryDataStream(badFmt));
        CHECK(!badFmtDec.Initialise());

        // Streaming data chunk carrying 0xFFFFFFFF clamps to available PCM bytes cleanly.
        std::vector<unsigned char> streamWav = base;
        streamWav[40] = 0xFF;
        streamWav[41] = 0xFF;
        streamWav[42] = 0xFF;
        streamWav[43] = 0xFF;
        CAEWaveDecoder streamDec(new MemoryDataStream(streamWav));
        CHECK(streamDec.Initialise());
        CHECK(streamDec.GetStreamLengthMs() == 8000);
    }

    // 6. Reject sample rates above 65535 Hz so SetOriginalFrequency(UInt16) never wraps.
    {
        CAEWaveDecoder over65kDec(new MemoryDataStream(BuildWav(1, 2, 65536, 16, 8000, false)));
        CHECK(!over65kDec.Initialise());

        CAEWaveDecoder hiResDec(new MemoryDataStream(BuildWav(1, 2, 96000, 16, 8000, false)));
        CHECK(!hiResDec.Initialise());

        CAEWaveDecoder ok48kDec(new MemoryDataStream(BuildWav(1, 2, 48000, 16, 8000, false)));
        CHECK(ok48kDec.Initialise());
        CHECK(ok48kDec.GetSampleRate() == 48000);
        CHECK(ok48kDec.GetStreamLengthMs() == 8000);
    }
}

void CheckAutoScanIndexComparison()
{
    std::vector<PortUserTrackIndexEntry> emptyEntries;
    std::string emptyFiles;
    std::string emptyTracks;

    // 1. Empty folder with missing or empty index files requires no rescan.
    CHECK(PortUserTracksIndexMatches(emptyFiles, emptyEntries, false, "", false, ""));
    CHECK(PortUserTracksIndexMatches(emptyFiles, emptyEntries, true, "", true, ""));

    // 2. Empty folder with stale non-empty index files must rescan to clear removed tracks.
    CHECK(!PortUserTracksIndexMatches(emptyFiles, emptyEntries, true, "stale", true, "0123456789ab"));
    CHECK(!PortUserTracksIndexMatches(emptyFiles, emptyEntries, false, "", true, "0123456789ab"));

    // 3. Single track serializes as two identical 12-byte records (24 bytes) and skips unchanged rescans.
    const std::string path1 = "sdmc:/3ds/gtasa/user\\User Tracks\\\\Flash FM.ogg";
    std::vector<PortUserTrackIndexEntry> oneTrack;
    PortUserTrackIndexEntry e1;
    e1.pathOffset = 0;
    e1.pathLength = (int32_t)path1.size();
    e1.trackType = 1;
    oneTrack.push_back(e1);

    std::string oneTracksBytes;
    PortUserTracksSerializeIndex(oneTrack, &oneTracksBytes);
    CHECK(oneTracksBytes.size() == 24u);
    CHECK(memcmp(oneTracksBytes.data(), oneTracksBytes.data() + 12, 12) == 0);
    CHECK(PortUserTracksIndexMatches(path1, oneTrack, true, path1, true, oneTracksBytes));

    // Missing either index file forces a scan.
    CHECK(!PortUserTracksIndexMatches(path1, oneTrack, false, "", true, oneTracksBytes));
    CHECK(!PortUserTracksIndexMatches(path1, oneTrack, true, path1, false, ""));

    // 4. Adding a second track, renaming, or changing track type invalidates the index.
    const std::string path2 = "sdmc:/3ds/gtasa/user\\User Tracks\\\\Fever 105.mp3";
    std::string twoFiles = path1 + path2;
    std::vector<PortUserTrackIndexEntry> twoTracks = oneTrack;
    PortUserTrackIndexEntry e2;
    e2.pathOffset = (int32_t)path1.size();
    e2.pathLength = (int32_t)path2.size();
    e2.trackType = 4;
    twoTracks.push_back(e2);

    std::string twoTracksBytes;
    PortUserTracksSerializeIndex(twoTracks, &twoTracksBytes);
    CHECK(twoTracksBytes.size() == 24u);
    CHECK(!PortUserTracksIndexMatches(twoFiles, twoTracks, true, path1, true, oneTracksBytes));
    CHECK(PortUserTracksIndexMatches(twoFiles, twoTracks, true, twoFiles, true, twoTracksBytes));

    // Removing the second track invalidates the 2-track index.
    CHECK(!PortUserTracksIndexMatches(path1, oneTrack, true, twoFiles, true, twoTracksBytes));

    // Renaming a track invalidates the index even if length is identical.
    const std::string renamedPath = "sdmc:/3ds/gtasa/user\\User Tracks\\\\VRock FM.ogg";
    CHECK(renamedPath.size() == path1.size());
    CHECK(!PortUserTracksIndexMatches(renamedPath, oneTrack, true, path1, true, oneTracksBytes));

    // Changing codec type invalidates the index.
    std::vector<PortUserTrackIndexEntry> changedType = oneTrack;
    changedType[0].trackType = 4;
    CHECK(!PortUserTracksIndexMatches(path1, changedType, true, path1, true, oneTracksBytes));

    // Corrupted / truncated disk sa-utrax.dat invalidates the index.
    CHECK(!PortUserTracksIndexMatches(path1, oneTrack, true, path1, true, oneTracksBytes.substr(0, 12)));
}

}  // namespace

int main()
{
    CheckMp3Decoder();
    CheckLongVbr("vbri", "VBRI", 4000, 0);
    CheckLongVbr("vbri-cut-short", "VBRI", 2000, 5);
    CheckLongVbr("no-header", NULL, 4000, 5);
    CheckLongVbr("xing", "Xing", 4000, 0);
    CheckWaveDecoder();
    CheckAutoScanIndexComparison();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("usertracks_3ds: all checks passed\n");
    return 0;
}
