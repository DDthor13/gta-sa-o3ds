// The user track player's two Windows decoders on FFmpeg (#4460), so that PC's own user track code runs on Linux as it
// is: AEUserRadioTrackManager.cpp's scan of "User Tracks", its sa-ufiles.dat and sa-utrax.dat, the play modes and
// CreateDecoder, with AEVorbisDecoder and AEWaveDecoder for .ogg and .wav as on PC. What PC hands to its system
// decoders comes here instead:
//
// - CAudioFileQT (AudioFileQT.cpp, QuickTime: .mp3, .aac, .m4a, .mov) opens the track by its path, as QuickTime's
//   NewMovieFromFile does, and gives 16-bit stereo at 44100 Hz, the sound converter's output format there;
// - CAEWMADecoder (AEWMADecoder.cpp's, through wmvcore: .wma, .wmv, and .mp3 without QuickTime)
//   reads the track's CAEDataStream, as wmvcore's sync reader reads it through OpenStream, and gives 16-bit stereo at
//   the track's own rate;
// - loadQuickTime and loadWmvcore (InitializeUtrax's) say whether each is there: whether FFmpeg is (on Linux it's
//   loaded at run time, platform/ffmpeg_runtime.h: without it PC's code leaves those files out, as on a PC without
//   QuickTime or Windows Media, #5663; elsewhere it's linked in).
//
// Both keep PC's rules: a track shorter than 7 seconds is refused (Initialise is false), lengths and play times are in
// milliseconds, SetCursor seeks. FFmpeg decodes whatever the file holds, so PC's limits on WMA (stereo 16-bit output
// only) don't apply: a mono track is played as stereo. Without FFmpeg the port keeps stubs/usertracks_null.cpp.
//
// Windows: both halves too, in place of AudioFileQT.cpp and AEWMADecoder.cpp (QuickTime and the Windows Media Format
// SDK), on FFmpeg's DLLs, for x86 and x64.
#if !defined(_WIN32)
#include "../platform/platform.h"
#endif

#include <windows.h>

#include "Audio/AEDataStream.h"
#include "Audio/AEStreamingDecoder.h"
#include "Audio/AudioFileQT.h"
#include "Audio/AEWMADecoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>
}
#include "../platform/ffmpeg_runtime.h"  // after FFmpeg's: on Linux its functions are loaded at run time

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace {

// PC's decoders refuse a track shorter than this (AEWaveDecoder's MIN_STREAM_LENGTH_MS, AEVorbisDecoder's,
// AudioFileQT's and AEWMADecoder's 7000)
const long MIN_TRACK_LENGTH_MS = 7000;
const int IO_BUFFER_SIZE = 0x8000;
const int BYTES_PER_FRAME = 4;  // 16-bit stereo

#if defined(_WIN32)
// the game's paths are in the ANSI code page, FFmpeg's file names in UTF-8
std::string ResolvePath(const char *path)
{
    std::string name;
    int wide = MultiByteToWideChar(CP_ACP, 0, path, -1, NULL, 0);
    if (wide <= 0)
        return path;
    std::vector<wchar_t> buffer(wide);
    MultiByteToWideChar(CP_ACP, 0, path, -1, &buffer[0], wide);
    int bytes = WideCharToMultiByte(CP_UTF8, 0, &buffer[0], -1, NULL, 0, NULL, NULL);
    if (bytes <= 0)
        return path;
    name.resize(bytes);
    WideCharToMultiByte(CP_UTF8, 0, &buffer[0], -1, &name[0], bytes, NULL, NULL);
    name.resize(bytes - 1);
    return name;
}
#endif

bool Trace()
{
    static int trace = -1;
    if (trace < 0)
        trace = getenv("GTASA_PORT_TRACE") != NULL;
    return trace != 0;
}

// FFmpeg's reads and seeks on a CAEDataStream, as wmvcore reads the IStream it's given
int StreamRead(void *opaque, uint8_t *buffer, int size)
{
    CAEDataStream *stream = (CAEDataStream *)opaque;
    size_t read = stream->FillBuffer(buffer, size);
    return read == 0 ? AVERROR_EOF : (int)read;
}

int64_t StreamSeek(void *opaque, int64_t offset, int whence)
{
    CAEDataStream *stream = (CAEDataStream *)opaque;
    long position = stream->GetCurrentPosition();
    switch (whence & ~AVSEEK_FORCE) {
    case AVSEEK_SIZE: {
        // the stream's FILE_END seek is from its end backwards (CAEDataStream::Seek): 0 gives the size
        long size = stream->Seek(0, FILE_END);
        stream->Seek(position, FILE_BEGIN);
        return size;
    }
    case SEEK_SET:
        return stream->Seek((long)offset, FILE_BEGIN);
    case SEEK_CUR:
        return stream->Seek(position + (long)offset, FILE_BEGIN);
    case SEEK_END: {
        long size = stream->Seek(0, FILE_END);
        return stream->Seek(size + (long)offset, FILE_BEGIN);
    }
    }
    return -1;
}

}  // namespace

// One track open in FFmpeg: its first sound stream decoded and converted to 16-bit stereo
struct tPortAudioFile
{
    AVFormatContext *format;
    AVIOContext *io;
    AVCodecContext *decoder;
    SwrContext *resampler;
    AVPacket *packet;
    AVFrame *frame;
    int stream;
    int sampleRate;  // the output's
    long lengthMs;
    bool ended;  // the decoder and the resampler have given everything
    bool flushing;  // the file is read to its end and the decoder is being drained
    std::vector<unsigned char> pcm;  // converted sound not yet given out
    size_t pcmRead;
    long long position;  // the output's frames given out since baseMs
    long baseMs;  // where the last seek went
    long long skipFrames;  // output frames to drop after a seek, to reach its time exactly

    tPortAudioFile()
        : format(NULL), io(NULL), decoder(NULL), resampler(NULL), packet(NULL), frame(NULL), stream(-1), sampleRate(0),
          lengthMs(-1), ended(false), flushing(false), pcmRead(0), position(0), baseMs(0), skipFrames(0)
    {
    }

    ~tPortAudioFile()
    {
        av_frame_free(&frame);
        av_packet_free(&packet);
        swr_free(&resampler);
        avcodec_free_context(&decoder);
        if (format)
            avformat_close_input(&format);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }

    // the file at the path, or the data stream's; outputRate 0 keeps the track's own rate
    bool Open(const char *path, CAEDataStream *dataStream, int outputRate)
    {
        std::string name;
        format = avformat_alloc_context();
        if (!format)
            return false;
        if (dataStream) {
            unsigned char *buffer = (unsigned char *)av_malloc(IO_BUFFER_SIZE);
            io = avio_alloc_context(buffer, IO_BUFFER_SIZE, 0, dataStream, StreamRead, NULL, StreamSeek);
            if (!io) {
                av_free(buffer);
                return false;
            }
            format->pb = io;
            format->flags |= AVFMT_FLAG_CUSTOM_IO;
        } else {
            name = ResolvePath(path);
        }
        int result = avformat_open_input(&format, dataStream ? NULL : name.c_str(), NULL, NULL);
        if (result < 0) {
            format = NULL;  // freed by the failed open
            if (Trace()) {
                char error[AV_ERROR_MAX_STRING_SIZE];
                av_strerror(result, error, sizeof(error));
                fprintf(stderr, "usertracks: %s: can't open it (%s)\n", dataStream ? "stream" : name.c_str(), error);
            }
            return false;
        }
        if (avformat_find_stream_info(format, NULL) < 0)
            return false;
        const AVCodec *codec = NULL;
        stream = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
        if (stream < 0 || !codec)
            return false;
        for (unsigned i = 0; i < format->nb_streams; i++)
            format->streams[i]->discard = (int)i == stream ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
        decoder = avcodec_alloc_context3(codec);
        if (!decoder || avcodec_parameters_to_context(decoder, format->streams[stream]->codecpar) < 0 ||
            avcodec_open2(decoder, codec, NULL) < 0)
            return false;
        sampleRate = outputRate ? outputRate : decoder->sample_rate;
        if (sampleRate <= 0)
            return false;
        AVChannelLayout stereo;
        av_channel_layout_default(&stereo, 2);
        if (swr_alloc_set_opts2(&resampler, &stereo, AV_SAMPLE_FMT_S16, sampleRate, &decoder->ch_layout,
                                decoder->sample_fmt, decoder->sample_rate, 0, NULL) < 0 ||
            swr_init(resampler) < 0)
            return false;
        packet = av_packet_alloc();
        frame = av_frame_alloc();
        if (!packet || !frame)
            return false;

        AVStream *audio = format->streams[stream];
        if (audio->duration != AV_NOPTS_VALUE && audio->duration > 0)
            lengthMs = (long)av_rescale_q(audio->duration, audio->time_base, AVRational{1, 1000});
        else if (format->duration != AV_NOPTS_VALUE && format->duration > 0)
            lengthMs = (long)(format->duration / (AV_TIME_BASE / 1000));
        if (Trace())
            fprintf(stderr, "usertracks: %s: %s, %d Hz, %d channels, %ld ms, out %d Hz\n",
                    dataStream ? "stream" : name.c_str(), codec->name, decoder->sample_rate,
                    decoder->ch_layout.nb_channels, lengthMs, sampleRate);
        return lengthMs >= 0;
    }

    // converts a decoded frame (or, with NULL, what the resampler still holds) onto pcm
    void Convert(AVFrame *decoded)
    {
        int inSamples = decoded ? decoded->nb_samples : 0;
        int outSamples = swr_get_out_samples(resampler, inSamples);
        if (outSamples <= 0)
            return;
        size_t start = pcm.size();
        pcm.resize(start + (size_t)outSamples * BYTES_PER_FRAME);
        uint8_t *out = &pcm[start];
        int got = swr_convert(resampler, &out, outSamples, decoded ? (const uint8_t **)decoded->extended_data : NULL,
                              inSamples);
        pcm.resize(start + (size_t)(got > 0 ? got : 0) * BYTES_PER_FRAME);
        // after a seek, the frames before its time
        if (skipFrames > 0) {
            size_t available = (pcm.size() - pcmRead) / BYTES_PER_FRAME;
            size_t drop = (size_t)skipFrames < available ? (size_t)skipFrames : available;
            pcmRead += drop * BYTES_PER_FRAME;
            skipFrames -= drop;
        }
    }

    // more sound onto pcm: false once there's no more
    bool Decode()
    {
        while (!ended) {
            int result = avcodec_receive_frame(decoder, frame);
            if (result == 0) {
                Convert(frame);
                av_frame_unref(frame);
                return true;
            }
            if (result == AVERROR_EOF) {
                Convert(NULL);
                ended = true;
                return true;
            }
            if (result != AVERROR(EAGAIN))
                return false;
            if (flushing)
                return false;
            result = av_read_frame(format, packet);
            if (result < 0) {
                // the end of the file (or an error in it): drain the decoder
                flushing = true;
                avcodec_send_packet(decoder, NULL);
                continue;
            }
            if (packet->stream_index == stream)
                avcodec_send_packet(decoder, packet);  // a bad packet is skipped, as a player would
            av_packet_unref(packet);
        }
        return false;
    }

    long Fill(void *buffer, unsigned long size)
    {
        unsigned long total = 0;
        while (total < size) {
            if (pcmRead >= pcm.size()) {
                pcm.clear();
                pcmRead = 0;
                if (!Decode())
                    break;
                continue;
            }
            unsigned long count = pcm.size() - pcmRead;
            if (count > size - total)
                count = size - total;
            memcpy((unsigned char *)buffer + total, &pcm[pcmRead], count);
            pcmRead += count;
            total += count;
        }
        // whole frames only: the streaming channel's buffer is 16-bit stereo
        unsigned long whole = total - total % BYTES_PER_FRAME;
        pcmRead -= total - whole;
        position += whole / BYTES_PER_FRAME;
        return (long)whole;
    }

    long PlayTimeMs() { return baseMs + (long)(position * 1000 / sampleRate); }

    void Seek(unsigned long ms)
    {
        AVStream *audio = format->streams[stream];
        int64_t target = av_rescale_q((int64_t)ms, AVRational{1, 1000}, audio->time_base);
        if (audio->start_time != AV_NOPTS_VALUE)
            target += audio->start_time;
        if (av_seek_frame(format, stream, target, AVSEEK_FLAG_BACKWARD) < 0 &&
            av_seek_frame(format, stream, target, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY) < 0)
            return;
        avcodec_flush_buffers(decoder);
        // the resampler's buffered sound is from before the seek
        swr_close(resampler);
        swr_init(resampler);
        pcm.clear();
        pcmRead = 0;
        ended = flushing = false;
        // where the decoder lands is a packet at or before the time: the first frame's time stamp says how much to drop
        long long landedMs = -1;
        while (landedMs < 0) {
            int result = av_read_frame(format, packet);
            if (result < 0)
                break;
            if (packet->stream_index == stream && avcodec_send_packet(decoder, packet) == 0 &&
                avcodec_receive_frame(decoder, frame) == 0) {
                int64_t pts = frame->best_effort_timestamp;
                if (pts != AV_NOPTS_VALUE) {
                    if (audio->start_time != AV_NOPTS_VALUE)
                        pts -= audio->start_time;
                    landedMs = av_rescale_q(pts, audio->time_base, AVRational{1, 1000});
                } else {
                    landedMs = ms;
                }
                if (landedMs > (long long)ms)
                    landedMs = ms;
                skipFrames = ((long long)ms - landedMs) * sampleRate / 1000;
                Convert(frame);
                av_frame_unref(frame);
            }
            av_packet_unref(packet);
        }
        baseMs = (long)ms;
        position = 0;
    }
};

// ---- QuickTime's (AudioFileQT.cpp) ----

bool loadQuickTime()
{
    return PortFFmpegLoad();
}

void unloadQuickTime() {}

CAudioFileQT::CAudioFileQT(char *pPath, int TrackID) : CAEStreamingDecoder(NULL)
{
    m_pPath = pPath;
    m_bInitialised = false;
    m_pFile = NULL;
    m_nTrackID = TrackID;
}

int CAudioFileQT::GetStreamID()
{
    return m_nTrackID;
}

CAudioFileQT::~CAudioFileQT()
{
    // CreateDecoder's new[] copy of the path, which PC deletes with delete
    delete[] m_pPath;
    delete m_pFile;
}

bool CAudioFileQT::Initialise()
{
    m_pFile = new tPortAudioFile;
    // the sound converter's output on PC: 16-bit stereo at 44100 Hz
    if (!m_pFile->Open(m_pPath, NULL, 44100)) {
        delete m_pFile;
        m_pFile = NULL;
        return false;
    }
    m_nSampleRate = 44100;
    m_fSamplesPerMs = 44.1f;
    m_nLengthMs = m_pFile->lengthMs;
    m_bInitialised = true;
    if (GetStreamLengthMs() < MIN_TRACK_LENGTH_MS)
        m_bInitialised = false;
    return m_bInitialised;
}

long CAudioFileQT::FillBuffer(void *pBuffer, unsigned long size)
{
    if (!m_bInitialised)
        return -1;
    return m_pFile->Fill(pBuffer, size);
}

long CAudioFileQT::GetSampleRate()
{
    if (!m_bInitialised)
        return -1;
    return m_nSampleRate;
}

void CAudioFileQT::SetCursor(unsigned long ms)
{
    if (m_bInitialised)
        m_pFile->Seek(ms);
}

long CAudioFileQT::GetStreamLengthMs()
{
    if (m_bInitialised)
        return m_nLengthMs;
    return -1;
}

long CAudioFileQT::GetStreamPlayTimeMs()
{
    if (m_bInitialised)
        return m_pFile->PlayTimeMs();
    return -1;
}

// ---- Windows Media's (AEWMADecoder.cpp) ----

bool loadWmvcore()
{
    return PortFFmpegLoad();
}

void unloadWmvcore() {}

CAEWMADecoder::CAEWMADecoder(CAEDataStream *dataStream) : CAEStreamingDecoder(dataStream)
{
    m_bInitialised = false;
    m_pFile = NULL;
}

int CAEWMADecoder::GetStreamID()
{
    return m_pStream->m_ID;
}

// CAEStreamingDecoder's destructor deletes the data stream
CAEWMADecoder::~CAEWMADecoder()
{
    delete m_pFile;
}

bool CAEWMADecoder::Initialise()
{
    m_pFile = new tPortAudioFile;
    if (!m_pFile->Open(NULL, m_pStream, 0)) {
        delete m_pFile;
        m_pFile = NULL;
        return false;
    }
    m_bInitialised = m_pFile->lengthMs >= MIN_TRACK_LENGTH_MS;
    return m_bInitialised;
}

long CAEWMADecoder::FillBuffer(void *pBuffer, unsigned long size)
{
    if (!m_bInitialised)
        return 0;
    return m_pFile->Fill(pBuffer, size);
}

long CAEWMADecoder::GetSampleRate()
{
    if (m_bInitialised)
        return m_pFile->sampleRate;
    return -1;
}

long CAEWMADecoder::GetStreamLengthMs()
{
    if (m_bInitialised)
        return m_pFile->lengthMs;
    return -1;
}

long CAEWMADecoder::GetStreamPlayTimeMs()
{
    if (m_bInitialised)
        return m_pFile->PlayTimeMs();
    return -1;
}

void CAEWMADecoder::SetCursor(unsigned long ms)
{
    if (m_bInitialised)
        m_pFile->Seek(ms);
}
