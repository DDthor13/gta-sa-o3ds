#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "startup_3ds.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#undef fopen

// task-6.91: opens without an existence check
FILE *PortOpenPath(const char *path, const char *mode);

namespace {

struct TextReader {
    FILE *file;
};

#ifdef __3DS__
typedef size_t TextBufferSize;
#else
typedef int TextBufferSize;
#endif

int TextRead(void *cookie, char *buffer, TextBufferSize size)
{
    FILE *file = static_cast<TextReader *>(cookie)->file;
    TextBufferSize out = 0;
    while (out < size) {
        int c = getc(file);
        if (c == EOF)
            break;
        if (c == '\r') {
            int next = getc(file);
            if (next == '\n')
                c = '\n';
            else if (next != EOF)
                ungetc(next, file);
        }
        buffer[out++] = (char)c;
        if (c == '\n')
            break;
    }
    return out;
}

fpos_t TextSeek(void *cookie, fpos_t position, int whence)
{
    FILE *file = static_cast<TextReader *>(cookie)->file;
    if (fseek(file, (long)position, whence) != 0)
        return -1;
    return (fpos_t)ftell(file);
}

int TextClose(void *cookie)
{
    TextReader *reader = static_cast<TextReader *>(cookie);
    int result = fclose(reader->file);
    // task-6.91: the buffer outlives the close
    PortReadBufferedEnd(reader->file);
    delete reader;
    return result;
}

}  // namespace

extern "C" FILE *gtasa_fopen(const char *name, const char *mode)
{
    // task-6.91: superseded, existence check before the open
    // FILE *file = fopen(ResolvePath(name).c_str(), mode);
    FILE *file = PortOpenPath(name, mode);
    if (!file) {
        int error = errno;
        PortDiagFailure("file open", name, error);
        return NULL;
    }
    if (strchr(mode, 'b') || strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+'))
        return file;
    // task-6.91: 32 KiB card reads, not 1 KiB
    PortReadBuffered(file);
    TextReader *reader = new TextReader;
    reader->file = file;
    FILE *text = funopen(reader, TextRead, NULL, TextSeek, TextClose);
    if (!text) {
        fclose(file);
        PortReadBufferedEnd(file);
        delete reader;
    }
    return text;
}
