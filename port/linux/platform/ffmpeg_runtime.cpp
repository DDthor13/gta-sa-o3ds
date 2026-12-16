// FFmpeg loaded at run time (ffmpeg_runtime.h, #5663): the libraries of the major version this build's headers are
// for, each at least the headers' version, and every function the units call. Anything missing leaves FFmpeg off for
// the whole run, said once in the log.
#include "ffmpeg_runtime.h"

#include <dlfcn.h>
#include <stdio.h>

PortFFmpegFunctions portFFmpeg;

namespace {

#define PORT_FFMPEG_STRING_(x) #x
#define PORT_FFMPEG_STRING(x) PORT_FFMPEG_STRING_(x)

struct Library
{
    const char *name;  // libavformat.so.<major>
    unsigned built;  // the headers' version (AV_VERSION_INT)
    void *handle;
};

// in the order they depend on each other
Library avutil = {"libavutil.so." PORT_FFMPEG_STRING(LIBAVUTIL_VERSION_MAJOR), LIBAVUTIL_VERSION_INT, NULL};
Library swresample = {"libswresample.so." PORT_FFMPEG_STRING(LIBSWRESAMPLE_VERSION_MAJOR), LIBSWRESAMPLE_VERSION_INT,
                      NULL};
#if defined(GTASA_PORT_FFMPEG_SWSCALE)
Library swscale = {"libswscale.so." PORT_FFMPEG_STRING(LIBSWSCALE_VERSION_MAJOR), LIBSWSCALE_VERSION_INT, NULL};
#endif
Library avcodec = {"libavcodec.so." PORT_FFMPEG_STRING(LIBAVCODEC_VERSION_MAJOR), LIBAVCODEC_VERSION_INT, NULL};
Library avformat = {"libavformat.so." PORT_FFMPEG_STRING(LIBAVFORMAT_VERSION_MAJOR), LIBAVFORMAT_VERSION_INT, NULL};

Library *const libraries[] = {
    &avutil, &swresample,
#if defined(GTASA_PORT_FFMPEG_SWSCALE)
    &swscale,
#endif
    &avcodec, &avformat};

const char *const off = "the movies are skipped and the user tracks' MP3, AAC and WMA files left out";

bool Load()
{
    for (Library *library : libraries)
    {
        if (!(library->handle = dlopen(library->name, RTLD_NOW | RTLD_LOCAL)))
        {
            fprintf(stderr, "FFmpeg: no %s (FFmpeg's libraries of the major version this build was made with): %s\n",
                    library->name, off);
            return false;
        }
    }
    struct Symbol
    {
        Library *library;
        const char *name;
        void **to;
    };
    const Symbol symbols[] = {
// (name, unstringified, is the header's macro for portFFmpeg's member)
#define PORT_FFMPEG_SYMBOL(library, name) {&library, #name, (void **)&name},
        PORT_FFMPEG_FUNCTIONS(PORT_FFMPEG_SYMBOL)
#undef PORT_FFMPEG_SYMBOL
    };
    for (const Symbol &symbol : symbols)
    {
        if (!(*symbol.to = dlsym(symbol.library->handle, symbol.name)))
        {
            fprintf(stderr, "FFmpeg: %s has no %s: %s\n", symbol.library->name, symbol.name, off);
            return false;
        }
    }
    // a structure may have grown within a major version: the libraries must be at least as new as the headers
    struct Version
    {
        Library *library;
        unsigned found;
    };
    const Version versions[] = {
        {&avutil, avutil_version()},
        {&swresample, swresample_version()},
#if defined(GTASA_PORT_FFMPEG_SWSCALE)
        {&swscale, swscale_version()},
#endif
        {&avcodec, avcodec_version()},
        {&avformat, avformat_version()}};
    for (const Version &version : versions)
    {
        if (version.found < version.library->built)
        {
            fprintf(stderr, "FFmpeg: %s is version %u.%u.%u, older than this build's %u.%u.%u: %s\n",
                    version.library->name, version.found >> 16, (version.found >> 8) & 0xff, version.found & 0xff,
                    version.library->built >> 16, (version.library->built >> 8) & 0xff, version.library->built & 0xff,
                    off);
            return false;
        }
    }
    return true;
}

}  // namespace

bool PortFFmpegLoad()
{
    static const bool loaded = Load();  // C++11: made once, whichever thread asks first
    return loaded;
}
