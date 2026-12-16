// FFmpeg for the movies (movie/dshow_ffmpeg.cpp) and the user tracks' QuickTime and Windows Media decoders
// (audio/usertracks_ffmpeg.cpp), loaded at run time on Linux (#5663), so that a system without FFmpeg, or with another
// major version of it, still starts the game: the movies are skipped and the user tracks' MP3, AAC and WMA files are
// left out (PC's own .ogg and .wav decoders stay), as on a PC without QuickTime or Windows Media, and the log says so
// once.
//
// FFmpeg's structures change between its major versions, so only the major this build's headers are for is loaded
// (libavformat.so.<LIBAVFORMAT_VERSION_MAJOR> and the others, at least the headers' minor version): never another
// major through these headers. Include it after the unit's FFmpeg headers: each function the units call is a macro for
// its pointer in portFFmpeg, so their calls are written as FFmpeg's own. Without GTASA_PORT_FFMPEG_RUNTIME (Windows,
// which ships FFmpeg's DLLs beside the exe; macOS) the calls are FFmpeg's, linked, and PortFFmpegLoad is always true.
#pragma once

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
#if defined(GTASA_PORT_FFMPEG_SWSCALE)
#include <libswscale/swscale.h>
#endif
}

#if defined(GTASA_PORT_FFMPEG_RUNTIME)

// the functions, each with its library
#define PORT_FFMPEG_COMMON(X)                                                                                          \
    X(avutil, avutil_version)                                                                                          \
    X(avutil, av_frame_alloc)                                                                                          \
    X(avutil, av_frame_free)                                                                                           \
    X(avutil, av_frame_unref)                                                                                          \
    X(avutil, av_frame_move_ref)                                                                                       \
    X(avutil, av_channel_layout_default)                                                                               \
    X(avutil, av_rescale_q)                                                                                            \
    X(avutil, av_strerror)                                                                                             \
    X(avutil, av_malloc)                                                                                               \
    X(avutil, av_free)                                                                                                 \
    X(avutil, av_freep)                                                                                                \
    X(swresample, swresample_version)                                                                                  \
    X(swresample, swr_alloc_set_opts2)                                                                                 \
    X(swresample, swr_init)                                                                                            \
    X(swresample, swr_get_out_samples)                                                                                 \
    X(swresample, swr_convert)                                                                                         \
    X(swresample, swr_close)                                                                                           \
    X(swresample, swr_free)                                                                                            \
    X(avcodec, avcodec_version)                                                                                        \
    X(avcodec, avcodec_alloc_context3)                                                                                 \
    X(avcodec, avcodec_parameters_to_context)                                                                          \
    X(avcodec, avcodec_open2)                                                                                          \
    X(avcodec, avcodec_send_packet)                                                                                    \
    X(avcodec, avcodec_receive_frame)                                                                                  \
    X(avcodec, avcodec_flush_buffers)                                                                                  \
    X(avcodec, avcodec_free_context)                                                                                   \
    X(avcodec, avcodec_get_name)                                                                                       \
    X(avcodec, av_packet_alloc)                                                                                        \
    X(avcodec, av_packet_unref)                                                                                        \
    X(avcodec, av_packet_free)                                                                                         \
    X(avformat, avformat_version)                                                                                      \
    X(avformat, avformat_alloc_context)                                                                                \
    X(avformat, avformat_open_input)                                                                                   \
    X(avformat, avformat_find_stream_info)                                                                             \
    X(avformat, avformat_close_input)                                                                                  \
    X(avformat, av_find_best_stream)                                                                                   \
    X(avformat, av_read_frame)                                                                                         \
    X(avformat, av_seek_frame)                                                                                         \
    X(avformat, av_guess_frame_rate)                                                                                   \
    X(avformat, avio_alloc_context)                                                                                    \
    X(avformat, avio_context_free)
#if defined(GTASA_PORT_FFMPEG_SWSCALE)
#define PORT_FFMPEG_SWSCALE(X)                                                                                         \
    X(swscale, swscale_version)                                                                                        \
    X(swscale, sws_getCachedContext)                                                                                   \
    X(swscale, sws_scale)                                                                                              \
    X(swscale, sws_freeContext)
#else
#define PORT_FFMPEG_SWSCALE(X)
#endif
#define PORT_FFMPEG_FUNCTIONS(X) PORT_FFMPEG_COMMON(X) PORT_FFMPEG_SWSCALE(X)

struct PortFFmpegFunctions
{
#define PORT_FFMPEG_POINTER(library, name) decltype(&::name) name;
    PORT_FFMPEG_FUNCTIONS(PORT_FFMPEG_POINTER)
#undef PORT_FFMPEG_POINTER
};
extern PortFFmpegFunctions portFFmpeg;

// whether FFmpeg is there (loaded at the first call, which says in the log what's missing; any thread)
bool PortFFmpegLoad();

#define avutil_version portFFmpeg.avutil_version
#define av_frame_alloc portFFmpeg.av_frame_alloc
#define av_frame_free portFFmpeg.av_frame_free
#define av_frame_unref portFFmpeg.av_frame_unref
#define av_frame_move_ref portFFmpeg.av_frame_move_ref
#define av_channel_layout_default portFFmpeg.av_channel_layout_default
#define av_rescale_q portFFmpeg.av_rescale_q
#define av_strerror portFFmpeg.av_strerror
#define av_malloc portFFmpeg.av_malloc
#define av_free portFFmpeg.av_free
#define av_freep portFFmpeg.av_freep
#define swresample_version portFFmpeg.swresample_version
#define swr_alloc_set_opts2 portFFmpeg.swr_alloc_set_opts2
#define swr_init portFFmpeg.swr_init
#define swr_get_out_samples portFFmpeg.swr_get_out_samples
#define swr_convert portFFmpeg.swr_convert
#define swr_close portFFmpeg.swr_close
#define swr_free portFFmpeg.swr_free
#define avcodec_version portFFmpeg.avcodec_version
#define avcodec_alloc_context3 portFFmpeg.avcodec_alloc_context3
#define avcodec_parameters_to_context portFFmpeg.avcodec_parameters_to_context
#define avcodec_open2 portFFmpeg.avcodec_open2
#define avcodec_send_packet portFFmpeg.avcodec_send_packet
#define avcodec_receive_frame portFFmpeg.avcodec_receive_frame
#define avcodec_flush_buffers portFFmpeg.avcodec_flush_buffers
#define avcodec_free_context portFFmpeg.avcodec_free_context
#define avcodec_get_name portFFmpeg.avcodec_get_name
#define av_packet_alloc portFFmpeg.av_packet_alloc
#define av_packet_unref portFFmpeg.av_packet_unref
#define av_packet_free portFFmpeg.av_packet_free
#define avformat_version portFFmpeg.avformat_version
#define avformat_alloc_context portFFmpeg.avformat_alloc_context
#define avformat_open_input portFFmpeg.avformat_open_input
#define avformat_find_stream_info portFFmpeg.avformat_find_stream_info
#define avformat_close_input portFFmpeg.avformat_close_input
#define av_find_best_stream portFFmpeg.av_find_best_stream
#define av_read_frame portFFmpeg.av_read_frame
#define av_seek_frame portFFmpeg.av_seek_frame
#define av_guess_frame_rate portFFmpeg.av_guess_frame_rate
#define avio_alloc_context portFFmpeg.avio_alloc_context
#define avio_context_free portFFmpeg.avio_context_free
#if defined(GTASA_PORT_FFMPEG_SWSCALE)
#define swscale_version portFFmpeg.swscale_version
#define sws_getCachedContext portFFmpeg.sws_getCachedContext
#define sws_scale portFFmpeg.sws_scale
#define sws_freeContext portFFmpeg.sws_freeContext
#endif

#else

inline bool PortFFmpegLoad() { return true; }

#endif
