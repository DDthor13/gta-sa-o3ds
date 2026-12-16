// The DirectShow subset osw.cpp's movie player calls (include/prerelease/dshow.h), on FFmpeg, so that its code runs as
// PC's in osw_linux.cpp: CreateVideoPlayer's graph, WinMain's and MainWndProc's movie states, the pause and resume on
// focus, and the end of a movie as the graph's EC_COMPLETE through the notify window's message (WM_USER + 13).
//
// The filter graph manager (CLSID_FilterGraph) is one object with the interfaces the game asks for. RenderFile opens
// the file with libavformat and its MPEG-1 video and MP2 audio with libavcodec, as DirectShow's graph would build a
// splitter, the two decoders and the two renderers. What DirectShow does on its own threads is done in
// PortDirectShowPump, which the port's message loop calls:
//
// - the sound renderer: DirectShow's plays through DirectSound, so this one does too, on the port's DirectSound
//   (audio/dsound_openal.cpp, OpenAL): a two-second 16-bit buffer looping, refilled behind its play cursor. Its play
//   cursor is the graph's clock, as DirectShow's sound renderer is its graph's reference clock;
// - the video renderer: a frame whose time has come is drawn in the owner window, stretched over the client area as
//   DirectShow's video window is (videoPlayerShow's SetWindowPosition): a 32-bit texture raster with RenderWare's
//   Im2D, on the game's camera, and shown (the renderer's swap);
// - the end: once the last frame and the last sound have played, EC_COMPLETE is queued and the notify window gets its
//   message.
//
// Without a sound device (the null audio build, no OpenAL device, or no audio stream) the clock is the system's
// monotonic one.
//
// FFmpeg is loaded at run time (platform/ffmpeg_runtime.h, #5663): without it, CoCreateInstance makes no graph, as
// stubs/movie_null.cpp's, and the movies are skipped.
#include "../platform/platform.h"

#include <windows.h>
#include <prerelease/dsound.h>
#include <prerelease/dshow.h>

#include <rwcore.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#include "../platform/ffmpeg_runtime.h"  // after FFmpeg's: its functions are loaded at run time

#include <deque>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>
#include <unistd.h>
#include <vector>

// Draw.cpp's (dma.h): the HUD's widescreen scale, more than 1 when the screen is wider than 4:3
float HudWideScreenScale();

extern "C" {
extern const CLSID CLSID_FilterGraph = {0xe436ebb3, 0x524f, 0x11ce, {0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}};
extern const IID IID_IGraphBuilder = {0x56a868a9, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}};
extern const IID IID_IMediaSeeking = {0x36b73880, 0xc2c8, 0x11cf, {0x8b, 0x46, 0x00, 0x80, 0x5f, 0x6c, 0xef, 0x60}};
extern const IID IID_IMediaControl = {0x56a868b1, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}};
extern const IID IID_IMediaEventEx = {0x56a868c0, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}};
extern const IID IID_IVideoWindow = {0x56a868b4, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}};
}

#define E_ABORT_ ((HRESULT)0x80004004L)

namespace {

bool traceMovie;

double MonotonicSeconds()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec / 1e9;
}

class Graph;
Graph *running;  // the graph PortDirectShowPump advances: the last one made (the game has one at a time)

class Graph : public IGraphBuilder, public IMediaControl, public IMediaEventEx, public IVideoWindow, public IMediaSeeking
{
    LONG refs;
    OAFilterState state;

    // the notify window (SetNotifyWindow) and the events for it
    OAHWND notifyWindow;
    long notifyMessage;
    bool notifyPending;
    std::deque<long> events;
    bool completed;

    // the splitter and the decoders
    AVFormatContext *format;
    AVCodecContext *videoDecoder, *audioDecoder;
    int videoStream, audioStream;
    std::deque<AVPacket *> videoPackets;
    bool demuxEnded, videoFlushed, videoEnded;
    AVFrame *decoded;  // the next frame, not yet due
    AVFrame *shown;    // the frame being shown
    bool haveDecoded;
    double startTime;  // the movie's first time stamp (the clock starts there)
    double lastFrameEnd;

    // the video renderer
    OAHWND owner;
    SwsContext *scaler;
    RwRaster *raster;
    bool frameToDraw;

    // the sound renderer: decoded sound waiting for the buffer, 16-bit stereo at the stream's rate
    SwrContext *resampler;
    std::vector<unsigned char> pcm;
    size_t pcmRead;
    int sampleRate;
    LPDIRECTSOUND8 sound;
    LPDIRECTSOUNDBUFFER buffer;
    DWORD bufferSize;
    unsigned long long written, played, soundEnd;  // bytes given to the buffer, played from it, of the movie's sound
    DWORD lastCursor;

    // the clock without sound
    double wallStart, wallPausedAt, wallPaused;

public:
    Graph()
        : refs(1), state(State_Stopped), notifyWindow(0), notifyMessage(0), notifyPending(false), completed(false),
          format(NULL), videoDecoder(NULL), audioDecoder(NULL), videoStream(-1), audioStream(-1), demuxEnded(false),
          videoFlushed(false), videoEnded(false), decoded(av_frame_alloc()), shown(av_frame_alloc()),
          haveDecoded(false), startTime(0.0), lastFrameEnd(0.0), owner(0), scaler(NULL), raster(NULL),
          frameToDraw(false), resampler(NULL), pcmRead(0), sampleRate(0), sound(NULL), buffer(NULL), bufferSize(0),
          written(0), played(0), soundEnd(0), lastCursor(0), wallStart(0.0), wallPausedAt(0.0), wallPaused(0.0)
    {
        running = this;
    }

    ~Graph()
    {
        if (running == this)
            running = NULL;
        if (buffer) {
            buffer->Stop();
            buffer->Release();
        }
        if (sound)
            sound->Release();
        if (raster)
            RwRasterDestroy(raster);
        while (!videoPackets.empty()) {
            av_packet_free(&videoPackets.front());
            videoPackets.pop_front();
        }
        av_frame_free(&decoded);
        av_frame_free(&shown);
        sws_freeContext(scaler);
        swr_free(&resampler);
        avcodec_free_context(&videoDecoder);
        avcodec_free_context(&audioDecoder);
        if (format)
            avformat_close_input(&format);
    }

    // ---- IUnknown: one object for all the interfaces ----

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object)
    {
        if (iid == IID_IUnknown || iid == IID_IGraphBuilder)
            *object = static_cast<IGraphBuilder *>(this);
        else if (iid == IID_IMediaControl)
            *object = static_cast<IMediaControl *>(this);
        else if (iid == IID_IMediaEventEx)
            *object = static_cast<IMediaEventEx *>(this);
        else if (iid == IID_IVideoWindow)
            *object = static_cast<IVideoWindow *>(this);
        else if (iid == IID_IMediaSeeking)
            *object = static_cast<IMediaSeeking *>(this);
        else {
            *object = NULL;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return ++refs; }
    ULONG STDMETHODCALLTYPE Release()
    {
        ULONG left = --refs;
        if (!left)
            delete this;
        return left;
    }

    // ---- IGraphBuilder ----

    HRESULT STDMETHODCALLTYPE RenderFile(LPCWSTR wideFile, LPCWSTR)
    {
        if (format)
            return E_FAIL;
        std::string name;
        for (const WCHAR *c = wideFile; *c; c++)
            name += (char)*c;
        std::string path = ResolvePath(name.c_str());
        if (avformat_open_input(&format, path.c_str(), NULL, NULL) < 0) {
            fprintf(stderr, "gta_sa: movie %s: can't open %s\n", name.c_str(), path.c_str());
            format = NULL;
            return VFW_E_NOT_FOUND;
        }
        if (avformat_find_stream_info(format, NULL) < 0)
            return E_FAIL;
        videoStream = OpenDecoder(AVMEDIA_TYPE_VIDEO, &videoDecoder);
        audioStream = OpenDecoder(AVMEDIA_TYPE_AUDIO, &audioDecoder);
        if (videoStream < 0)
            return E_FAIL;
        startTime = format->start_time != AV_NOPTS_VALUE ? format->start_time / (double)AV_TIME_BASE : 0.0;

        if (audioStream >= 0) {
            sampleRate = audioDecoder->sample_rate;
            AVChannelLayout stereo;
            av_channel_layout_default(&stereo, 2);
            if (swr_alloc_set_opts2(&resampler, &stereo, AV_SAMPLE_FMT_S16, sampleRate, &audioDecoder->ch_layout,
                                    audioDecoder->sample_fmt, sampleRate, 0, NULL) < 0 ||
                swr_init(resampler) < 0) {
                swr_free(&resampler);
                audioStream = -1;
            }
        }
        if (traceMovie)
            fprintf(stderr, "gta_sa: movie %s: %dx%d, %s, sound %d Hz\n", name.c_str(), videoDecoder->width,
                    videoDecoder->height, avcodec_get_name(videoDecoder->codec_id), audioStream >= 0 ? sampleRate : 0);
        return S_OK;
    }

    // ---- IMediaControl ----

    HRESULT STDMETHODCALLTYPE Run()
    {
        if (!format)
            return E_FAIL;
        if (state == State_Running)
            return S_OK;
        if (state == State_Stopped && !sound && audioStream >= 0)
            OpenSoundRenderer();
        if (buffer) {
            if (!written)
                FillSoundBuffer();
            buffer->Play(0, 0, DSBPLAY_LOOPING);
        } else if (state == State_Stopped && wallStart == 0.0)
            wallStart = MonotonicSeconds();
        else
            wallPaused += MonotonicSeconds() - wallPausedAt;
        state = State_Running;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Pause()
    {
        if (state == State_Running) {
            if (buffer)
                buffer->Stop();
            else
                wallPausedAt = MonotonicSeconds();
        }
        state = State_Paused;
        return S_OK;
    }
    // stops where it is (the game releases the graph next)
    HRESULT STDMETHODCALLTYPE Stop()
    {
        Pause();
        state = State_Stopped;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetState(LONG, OAFilterState *out)
    {
        *out = state;
        return S_OK;
    }

    // ---- IMediaEventEx ----

    HRESULT STDMETHODCALLTYPE GetEvent(long *code, LONG_PTR *param1, LONG_PTR *param2, long)
    {
        if (events.empty())
            return E_ABORT_;
        *code = events.front();
        events.pop_front();
        *param1 = 0;
        *param2 = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE FreeEventParams(long, LONG_PTR, LONG_PTR) { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetNotifyWindow(OAHWND window, long message, LONG_PTR)
    {
        notifyWindow = window;
        notifyMessage = message;
        notifyPending = window && !events.empty();
        return S_OK;
    }

    // ---- IVideoWindow: the frames go to the owner's client area, whatever its size ----

    HRESULT STDMETHODCALLTYPE put_WindowStyle(long) { return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Owner(OAHWND window)
    {
        owner = window;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_MessageDrain(OAHWND) { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetWindowPosition(long, long, long, long) { return S_OK; }

    // ---- what DirectShow's threads do ----

    UINT Pump()
    {
        bool idle = true;
        if (state == State_Running && !completed) {
            if (buffer)
                FillSoundBuffer();
            idle = !AdvanceVideo();
            if (frameToDraw && owner) {
                DrawFrame();
                frameToDraw = false;
            }
            if (videoEnded && !haveDecoded && Clock() >= lastFrameEnd && (!buffer || played >= soundEnd)) {
                completed = true;
                if (buffer)
                    buffer->Stop();
                if (traceMovie)
                    fprintf(stderr, "gta_sa: movie complete at %.2f s\n", Clock() - startTime);
                events.push_back(EC_COMPLETE);
                notifyPending = notifyWindow != 0;
            }
        }
        if (notifyPending) {
            notifyPending = false;
            return (UINT)notifyMessage;
        }
        // what the graph's threads would wait for: the next frame's time
        if (idle && state == State_Running && !completed)
            usleep(2000);
        return 0;
    }

private:
    int OpenDecoder(AVMediaType type, AVCodecContext **out)
    {
        const AVCodec *codec = NULL;
        int stream = av_find_best_stream(format, type, -1, -1, &codec, 0);
        if (stream < 0 || !codec)
            return -1;
        AVCodecContext *context = avcodec_alloc_context3(codec);
        if (!context || avcodec_parameters_to_context(context, format->streams[stream]->codecpar) < 0 ||
            avcodec_open2(context, codec, NULL) < 0) {
            avcodec_free_context(&context);
            return -1;
        }
        *out = context;
        return stream;
    }

    // ---- the splitter: one packet, the sound's decoded at once, the video's kept for when a frame is wanted ----

    bool ReadPacket()
    {
        if (demuxEnded)
            return false;
        AVPacket *packet = av_packet_alloc();
        if (av_read_frame(format, packet) < 0) {
            av_packet_free(&packet);
            demuxEnded = true;
            if (audioDecoder && audioStream >= 0) {
                avcodec_send_packet(audioDecoder, NULL);
                ReceiveSound();
            }
            return false;
        }
        if (packet->stream_index == videoStream) {
            videoPackets.push_back(packet);
            return true;
        }
        if (packet->stream_index == audioStream && avcodec_send_packet(audioDecoder, packet) >= 0)
            ReceiveSound();
        av_packet_free(&packet);
        return true;
    }

    void ReceiveSound()
    {
        AVFrame *frame = av_frame_alloc();
        while (avcodec_receive_frame(audioDecoder, frame) >= 0) {
            int samples = swr_get_out_samples(resampler, frame->nb_samples);
            size_t at = pcm.size();
            pcm.resize(at + samples * 4);
            uint8_t *out = &pcm[at];
            int got = swr_convert(resampler, &out, samples, (const uint8_t **)frame->extended_data, frame->nb_samples);
            pcm.resize(at + (got > 0 ? got * 4 : 0));
            av_frame_unref(frame);
        }
        av_frame_free(&frame);
    }

    // the next frame in presentation order into `decoded`: false once there are no more
    bool DecodeFrame()
    {
        for (;;) {
            int result = avcodec_receive_frame(videoDecoder, decoded);
            if (result >= 0)
                return true;
            if (result != AVERROR(EAGAIN))
                return false;
            while (videoPackets.empty() && ReadPacket()) {
            }
            if (videoPackets.empty()) {
                if (videoFlushed)
                    return false;
                avcodec_send_packet(videoDecoder, NULL);
                videoFlushed = true;
                continue;
            }
            AVPacket *packet = videoPackets.front();
            videoPackets.pop_front();
            avcodec_send_packet(videoDecoder, packet);
            av_packet_free(&packet);
        }
    }

    double FrameTime(const AVFrame *frame)
    {
        int64_t stamp = frame->best_effort_timestamp;
        if (stamp == AV_NOPTS_VALUE)
            stamp = frame->pts;
        return stamp == AV_NOPTS_VALUE ? lastFrameEnd : stamp * av_q2d(format->streams[videoStream]->time_base);
    }

    // takes the frames whose time has come, keeping the last of them to draw: true if there was one
    bool AdvanceVideo()
    {
        bool any = false;
        double now = Clock();
        for (;;) {
            if (!haveDecoded) {
                if (videoEnded || !DecodeFrame()) {
                    videoEnded = true;
                    break;
                }
                haveDecoded = true;
            }
            double time = FrameTime(decoded);
            if (time > now)
                break;
            AVRational rate = av_guess_frame_rate(format, format->streams[videoStream], NULL);
            lastFrameEnd = time + (rate.num ? av_q2d(av_inv_q(rate)) : 1.0 / 30.0);
            av_frame_unref(shown);
            av_frame_move_ref(shown, decoded);
            haveDecoded = false;
            frameToDraw = true;
            any = true;
        }
        return any;
    }

    // ---- the clock ----

    double Clock()
    {
        if (buffer)
            return startTime + (double)played / (sampleRate * 4);
        if (state == State_Running)
            return startTime + MonotonicSeconds() - wallStart - wallPaused;
        return startTime + wallPausedAt - wallStart - wallPaused;
    }

    // ---- the sound renderer ----

    void OpenSoundRenderer()
    {
#ifdef GTASA_PORT_MOVIE_SOUND
        if (FAILED(DirectSoundCreate8(NULL, &sound, NULL))) {
            sound = NULL;
            return;
        }
#else
        return;  // the null audio device: no DirectSound
#endif
        WAVEFORMATEX wave;
        memset(&wave, 0, sizeof(wave));
        wave.wFormatTag = WAVE_FORMAT_PCM;
        wave.nChannels = 2;
        wave.nSamplesPerSec = sampleRate;
        wave.wBitsPerSample = 16;
        wave.nBlockAlign = 4;
        wave.nAvgBytesPerSec = sampleRate * 4;
        DSBUFFERDESC desc;
        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_GLOBALFOCUS;
        desc.dwBufferBytes = bufferSize = sampleRate * 4 * 2;
        desc.lpwfxFormat = &wave;
        if (FAILED(sound->CreateSoundBuffer(&desc, &buffer, NULL))) {
            buffer = NULL;
            sound->Release();
            sound = NULL;
        }
    }

    // what has played since the last look, then the buffer filled up to a little behind its play cursor: the movie's
    // sound while there is some, then silence
    void FillSoundBuffer()
    {
        DWORD cursor;
        buffer->GetCurrentPosition(&cursor, NULL);
        played += (cursor + bufferSize - lastCursor) % bufferSize;
        lastCursor = cursor;
        if (played > written)  // it caught up with what it was given (the decoder was late): go on from there
            written = played;

        unsigned long long room = bufferSize - 4096 - (written - played);
        while (room >= 4) {
            size_t have = pcm.size() - pcmRead;
            if (!have && ReadPacket())
                continue;
            DWORD at = (DWORD)(written % bufferSize);
            DWORD bytes = (DWORD)(room < bufferSize - at ? room : bufferSize - at);
            LPVOID audio1, audio2;
            DWORD bytes1, bytes2;
            if (FAILED(buffer->Lock(at, bytes, &audio1, &bytes1, &audio2, &bytes2, 0)))
                break;
            if (have) {
                if (bytes1 > have)
                    bytes1 = (DWORD)have;
                memcpy(audio1, &pcm[pcmRead], bytes1);
                pcmRead += bytes1;
                soundEnd = written + bytes1;
                if (pcmRead == pcm.size()) {
                    pcm.clear();
                    pcmRead = 0;
                }
            } else
                memset(audio1, 0, bytes1);
            buffer->Unlock(audio1, bytes1, NULL, 0);
            written += bytes1;
            room -= bytes1;
        }
    }

    // ---- the video renderer ----

    void DrawFrame()
    {
        RwCamera *camera = PortMainCamera();
        if (!camera)
            return;
        int width = shown->width, height = shown->height;
        if (!raster) {
            raster = RwRasterCreate(width, height, 32, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
            if (!raster)
                return;
        }
        RwUInt8 *pixels = RwRasterLock(raster, 0, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
        if (pixels) {
            // a locked 8888 raster is D3D9's A8R8G8B8, a 32-bit word that is B, G, R, A in memory, as
            // _rwD3D9RasterLock gives it and RWMBR's unlock reads it (OpenGLRasterPixelsToRGBA, #4579), so FFmpeg's
            // BGRA, alpha opaque. Written R, G, B, A, as before #4579's raster layout, the movies had red and blue
            // swapped on every renderer
            scaler = sws_getCachedContext(scaler, width, height, (AVPixelFormat)shown->format, width, height,
                                          AV_PIX_FMT_BGRA, SWS_BILINEAR, NULL, NULL, NULL);
            uint8_t *planes[4] = {pixels, NULL, NULL, NULL};
            int strides[4] = {RwRasterGetStride(raster), 0, 0, 0};
            sws_scale(scaler, shown->data, shown->linesize, 0, height, planes, strides);
            RwRasterUnlock(raster);
        }

        RwRaster *target = RwCameraGetRaster(camera);
        float left = 0.0f, right = (float)RwRasterGetWidth(target), bottom = (float)RwRasterGetHeight(target);
        // Widescreen (#5554): a movie keeps its own shape, black at the sides (osw.cpp's videoPlayerShow
        // does the same for DirectShow's window), where PC stretched it over the screen
        if (HudWideScreenScale() > 1.0f) {
            const AVRational sar = shown->sample_aspect_ratio;
            const float aspect = (float)width * (sar.num > 0 && sar.den > 0 ? (float)sar.num / sar.den : 1.0f) / height;
            const float fitted = bottom * aspect;
            if (fitted < right) {
                left = (right - fitted) * 0.5f;
                right = left + fitted;
            }
        }
        RwRGBA black = {0, 0, 0, 255};
        RwCameraClear(camera, &black, rwCAMERACLEARIMAGE | rwCAMERACLEARZ);
        if (!RwCameraBeginUpdate(camera))
            return;
        RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)FALSE);
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)FALSE);
        RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)FALSE);
        RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void *)FALSE);
        RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
        RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void *)rwFILTERLINEAR);
        RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void *)rwTEXTUREADDRESSCLAMP);
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER, raster);

        float z = RwIm2DGetNearScreenZ(), recipZ = 1.0f / RwCameraGetNearClipPlane(camera);
        RwIm2DVertex quad[4];
        const float corners[4][4] = {{left, 0, 0, 0}, {left, bottom, 0, 1}, {right, bottom, 1, 1}, {right, 0, 1, 0}};
        for (int i = 0; i < 4; i++) {
            RwIm2DVertexSetScreenX(&quad[i], corners[i][0]);
            RwIm2DVertexSetScreenY(&quad[i], corners[i][1]);
            RwIm2DVertexSetScreenZ(&quad[i], z);
            RwIm2DVertexSetCameraZ(&quad[i], RwCameraGetNearClipPlane(camera));
            RwIm2DVertexSetRecipCameraZ(&quad[i], recipZ);
            RwIm2DVertexSetU(&quad[i], corners[i][2], recipZ);
            RwIm2DVertexSetV(&quad[i], corners[i][3], recipZ);
            RwIm2DVertexSetIntRGBA(&quad[i], 255, 255, 255, 255);
        }
        RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, quad, 4);
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER, NULL);
        RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void *)TRUE);
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void *)TRUE);
        RwCameraEndUpdate(camera);
        // at the refresh, as the game's own frames (osw_linux.cpp's PlayFlipFlags): never torn. A movie's 25 or 30
        // frames a second are below any display's refresh, so the flip doesn't hold the next frame back
        RwCameraShowRaster(camera, (void *)owner, rwRASTERFLIPWAITVSYNC);
    }
};

}  // namespace

// COM's object creation: the filter graph manager is the one class there is
extern "C" HRESULT WINAPI CoCreateInstance(REFCLSID clsid, IUnknown *, DWORD, REFIID iid, LPVOID *object)
{
    *object = NULL;
    if (clsid != CLSID_FilterGraph || !PortFFmpegLoad())
        return REGDB_E_CLASSNOTREG;
    traceMovie = getenv("GTASA_PORT_TRACE") != NULL;
    Graph *graph = new Graph;
    HRESULT result = graph->QueryInterface(iid, object);
    graph->Release();
    return result;
}

UINT PortDirectShowPump() { return running ? running->Pump() : 0; }
