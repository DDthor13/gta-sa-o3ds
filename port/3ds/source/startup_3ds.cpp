#include "startup_3ds.h"

#include <3ds.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "fs_objects_3ds.h"

namespace {

// task-6.91: stdio's default reads 1 KiB a call
const size_t READ_BUFFER_BYTES = 32 * 1024;
// Buttons that skip the fades; not the touch screen
const u32 SPLASH_SKIP_KEYS = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R | KEY_ZL | KEY_ZR | KEY_START |
                             KEY_SELECT | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT;

// Files buffered at once; more read as before
const int READ_BUFFERS = 4;

bool splashSkip;

// One buffered file and its buffer
struct ReadBuffer {
    void *file;
    char *buffer;
    // task-6.103: the card offset; the end once a read fell short
    long position;
    long end;
    bool endKnown;
};

ReadBuffer readBuffers[READ_BUFFERS];

// task-6.103: newlib's own calls, the same for every fopen
_READ_WRITE_RETURN_TYPE (*stdioRead)(struct _reent *, void *, char *, _READ_WRITE_BUFSIZE_TYPE);
_fpos_t (*stdioSeek)(struct _reent *, void *, _fpos_t, int);

ReadBuffer *FindReadBuffer(void *file)
{
    for (int i = 0; i < READ_BUFFERS; i++)
        if (readBuffers[i].file == file)
            return &readBuffers[i];
    return NULL;
}

// task-6.103: no card read past a known end
// - a short card read ends the file: the refill after it
//   read nothing, one card call per file
// - seeks move the offset; reads past the end give 0
_READ_WRITE_RETURN_TYPE BufferedRead(struct _reent *reent, void *cookie, char *data, _READ_WRITE_BUFSIZE_TYPE size)
{
    ReadBuffer *slot = FindReadBuffer(cookie);
    if (slot && slot->endKnown && slot->position >= slot->end)
        return 0;
    _READ_WRITE_RETURN_TYPE result = stdioRead(reent, cookie, data, size);
    if (!slot)
        return result;
    if (result < 0) {
        slot->endKnown = false;
        return result;
    }
    slot->position += result;
    if ((_READ_WRITE_BUFSIZE_TYPE)result < size) {
        slot->end = slot->position;
        slot->endKnown = true;
    }
    return result;
}

_fpos_t BufferedSeek(struct _reent *reent, void *cookie, _fpos_t offset, int whence)
{
    _fpos_t result = stdioSeek(reent, cookie, offset, whence);
    if (ReadBuffer *slot = FindReadBuffer(cookie)) {
        if (result >= 0)
            slot->position = result;
        else
            slot->endKnown = false;
    }
    return result;
}

}  // namespace

void PortReadBuffered(void *file)
{
    // Main thread only; the table has no lock
    if (!file || threadGetCurrent() != NULL)
        return;
    for (int i = 0; i < READ_BUFFERS; i++) {
        ReadBuffer &slot = readBuffers[i];
        if (slot.file)
            continue;
        slot.buffer = static_cast<char *>(malloc(READ_BUFFER_BYTES));
        if (!slot.buffer)
            return;
        FILE *stream = static_cast<FILE *>(file);
        if (setvbuf(stream, slot.buffer, _IOFBF, READ_BUFFER_BYTES) != 0) {
            free(slot.buffer);
            slot.buffer = NULL;
            return;
        }
        // Seeks inside the buffer stay free
        // - setvbuf turns that off for a size not st_blksize
        // - refills start on 32 KiB boundaries
        stream->_flags = (stream->_flags & ~__SNPT) | __SOPT;
        stream->_blksize = READ_BUFFER_BYTES;
        slot.file = file;
        // task-6.103: reads and seeks through the end check
        // - only a plain fopen's; nothing buffered yet
        slot.position = ftell(stream);
        slot.endKnown = false;
        if (slot.position >= 0 && stream->_cookie == stream && stream->_read && stream->_seek &&
            (!stdioRead || (stream->_read == stdioRead && stream->_seek == stdioSeek))) {
            stdioRead = stream->_read;
            stdioSeek = stream->_seek;
            stream->_read = BufferedRead;
            stream->_seek = BufferedSeek;
        }
        return;
    }
}

void PortReadBufferedEnd(void *file)
{
    if (threadGetCurrent() != NULL)
        return;
    for (int i = 0; i < READ_BUFFERS; i++) {
        ReadBuffer &slot = readBuffers[i];
        if (!file || slot.file != file)
            continue;
        free(slot.buffer);
        slot.file = NULL;
        slot.buffer = NULL;
        slot.endKnown = false;
    }
}

bool PortSplashSkip()
{
    if (splashSkip)
        return true;
    hidScanInput();
    splashSkip = (hidKeysDown() & SPLASH_SKIP_KEYS) != 0;
    return splashSkip;
}

#ifdef GTASA_3DS_COUNTERS

// task-6.91: card calls timed through the linker
// - counters builds link with --wrap for these
// - libctru's sdmc device makes every card call here
extern "C" {
Result __real_FSFILE_Read(Handle handle, u32 *bytesRead, u64 offset, void *buffer, u32 size);
Result __real_FSFILE_Write(Handle handle, u32 *bytesWritten, u64 offset, const void *buffer, u32 size, u32 flags);
Result __real_FSUSER_OpenFile(Handle *out, FS_Archive archive, FS_Path path, u32 openFlags, u32 attributes);
Result __wrap_FSFILE_Read(Handle handle, u32 *bytesRead, u64 offset, void *buffer, u32 size);
Result __wrap_FSFILE_Write(Handle handle, u32 *bytesWritten, u64 offset, const void *buffer, u32 size, u32 flags);
Result __wrap_FSUSER_OpenFile(Handle *out, FS_Archive archive, FS_Path path, u32 openFlags, u32 attributes);
// Closes, sizes and directory listings
Result __real_FSFILE_Close(Handle handle);
Result __real_FSFILE_GetSize(Handle handle, u64 *size);
Result __real_FSUSER_OpenDirectory(Handle *out, FS_Archive archive, FS_Path path);
Result __real_FSDIR_Read(Handle handle, u32 *entriesRead, u32 entryCount, FS_DirectoryEntry *entries);
Result __real_FSDIR_Close(Handle handle);
Result __wrap_FSFILE_Close(Handle handle);
Result __wrap_FSFILE_GetSize(Handle handle, u64 *size);
Result __wrap_FSUSER_OpenDirectory(Handle *out, FS_Archive archive, FS_Path path);
Result __wrap_FSDIR_Read(Handle handle, u32 *entriesRead, u32 entryCount, FS_DirectoryEntry *entries);
Result __wrap_FSDIR_Close(Handle handle);
}

namespace {

// Main thread, then every other thread
enum Side { SIDE_MAIN, SIDE_OTHER, SIDES };
// Directories: opens, reads and closes
enum Call { CALL_READ, CALL_WRITE, CALL_OPEN, CALL_CLOSE, CALL_SIZE, CALL_DIR, CALLS };

// Running totals since the first stage
struct Totals {
    unsigned long long count[SIDES][CALLS];
    unsigned long long bytes[SIDES][CALLS];
    unsigned long long ticks[SIDES][CALLS];
    // File opens that failed, main thread
    unsigned long long failedOpens;
    unsigned long long waitCount[PORT_STARTUP_WAITS];
    unsigned long long waitTicks[PORT_STARTUP_WAITS];
};

// One finished stage, as differences
struct Stage {
    char name[40];
    unsigned long long ticks;
    Totals spent;
};

const int MAX_STAGES = 192;
// Commands this slow get a line
const unsigned long long SLOW_COMMAND_TICKS = SYSCLOCK_ARM11 / 100;
// Frames this slow get a line
const unsigned long long SLOW_FRAME_TICKS = SYSCLOCK_ARM11 / 1000 * 66;

LightLock lock;
bool started;
bool closed;
Totals totals;
Totals stageStart;
Totals frameStart;
unsigned long long stageTick;
char stageName[40];
Stage stages[MAX_STAGES];
int stageCount;
// Stages past the table's room
int stagesMerged;

bool MainThread()
{
    return threadGetCurrent() == NULL;
}

void Count(Call call, unsigned long long bytes, unsigned long long start, bool failed = false)
{
    unsigned long long ticks = svcGetSystemTick() - start;
    int side = MainThread() ? SIDE_MAIN : SIDE_OTHER;
    LightLock_Lock(&lock);
    totals.count[side][call]++;
    totals.bytes[side][call] += bytes;
    totals.ticks[side][call] += ticks;
    if (failed && side == SIDE_MAIN)
        totals.failedOpens++;
    LightLock_Unlock(&lock);
}

void Subtract(Totals &into, const Totals &now, const Totals &before)
{
    for (int s = 0; s < SIDES; s++)
        for (int c = 0; c < CALLS; c++) {
            into.count[s][c] = now.count[s][c] - before.count[s][c];
            into.bytes[s][c] = now.bytes[s][c] - before.bytes[s][c];
            into.ticks[s][c] = now.ticks[s][c] - before.ticks[s][c];
        }
    into.failedOpens = now.failedOpens - before.failedOpens;
    for (int w = 0; w < PORT_STARTUP_WAITS; w++) {
        into.waitCount[w] = now.waitCount[w] - before.waitCount[w];
        into.waitTicks[w] = now.waitTicks[w] - before.waitTicks[w];
    }
}

void AddTotals(Totals &into, const Totals &from)
{
    for (int s = 0; s < SIDES; s++)
        for (int c = 0; c < CALLS; c++) {
            into.count[s][c] += from.count[s][c];
            into.bytes[s][c] += from.bytes[s][c];
            into.ticks[s][c] += from.ticks[s][c];
        }
    into.failedOpens += from.failedOpens;
    for (int w = 0; w < PORT_STARTUP_WAITS; w++) {
        into.waitCount[w] += from.waitCount[w];
        into.waitTicks[w] += from.waitTicks[w];
    }
}

// Tenths of a millisecond
unsigned long Tenths(unsigned long long ticks)
{
    return (unsigned long)(ticks * 10000ULL / SYSCLOCK_ARM11);
}

const char *Ms(char *buffer, unsigned long long ticks)
{
    unsigned long tenths = Tenths(ticks);
    snprintf(buffer, 16, "%lu.%lu", tenths / 10, tenths % 10);
    return buffer;
}

void Begin()
{
    LightLock_Init(&lock);
    started = true;
    stageTick = svcGetSystemTick();
}

// Closes the running stage into the table
void EndStage(unsigned long long now)
{
    LightLock_Lock(&lock);
    Totals current = totals;
    LightLock_Unlock(&lock);
    Stage spent;
    memset(&spent, 0, sizeof(spent));
    memcpy(spent.name, stageName, sizeof(spent.name));
    spent.ticks = now - stageTick;
    Subtract(spent.spent, current, stageStart);
    if (stageCount < MAX_STAGES)
        stages[stageCount++] = spent;
    else {
        // Full: the last row takes the rest
        Stage &last = stages[MAX_STAGES - 1];
        last.ticks += spent.ticks;
        AddTotals(last.spent, spent.spent);
        stagesMerged++;
    }
    stageStart = current;
    stageTick = now;
}

// One row: a stage, a slow frame or the total
void WriteRow(const char *event, int index, unsigned long long wall, const Totals &t, const char *name)
{
    const unsigned long long *spent = t.ticks[SIDE_MAIN];
    const unsigned long long *count = t.count[SIDE_MAIN];
    unsigned long long card =
        spent[CALL_READ] + spent[CALL_OPEN] + spent[CALL_CLOSE] + spent[CALL_SIZE] + spent[CALL_DIR];
    unsigned long long write = spent[CALL_WRITE];
    unsigned long long reader = t.waitTicks[PORT_STARTUP_WAIT_READER];
    unsigned long long present = t.waitTicks[PORT_STARTUP_WAIT_PRESENT] + t.waitTicks[PORT_STARTUP_WAIT_LATCH];
    unsigned long long named = card + write + reader + present;
    unsigned long long cpu = wall > named ? wall - named : 0;
    char v[12][16];
    char detail[420];
    snprintf(detail, sizeof(detail),
             "%d ms=%s card=%s reads=%llu/%lluK/%s opens=%llu/%s fail=%llu closes=%llu/%s sizes=%llu/%s "
             "dirs=%llu/%s write=%s reader=%s/%llu present=%s/%llu cpu=%s bg=%llu/%lluK/%s %s",
             index, Ms(v[0], wall), Ms(v[1], card), count[CALL_READ], t.bytes[SIDE_MAIN][CALL_READ] / 1024,
             Ms(v[2], spent[CALL_READ]), count[CALL_OPEN], Ms(v[3], spent[CALL_OPEN]), t.failedOpens,
             count[CALL_CLOSE], Ms(v[4], spent[CALL_CLOSE]), count[CALL_SIZE], Ms(v[5], spent[CALL_SIZE]),
             count[CALL_DIR], Ms(v[6], spent[CALL_DIR]), Ms(v[7], write), Ms(v[8], reader),
             t.waitCount[PORT_STARTUP_WAIT_READER], Ms(v[9], present), t.waitCount[PORT_STARTUP_WAIT_PRESENT],
             Ms(v[10], cpu), t.count[SIDE_OTHER][CALL_READ], t.bytes[SIDE_OTHER][CALL_READ] / 1024,
             Ms(v[11], t.ticks[SIDE_OTHER][CALL_READ]), name);
    PortDiagReport(event, detail);
}

void WriteStage(int index, const Stage &stage)
{
    WriteRow(index < 0 ? "startup total" : "startup stage", index, stage.ticks, stage.spent, stage.name);
}

}  // namespace


extern "C" Result __wrap_FSFILE_Read(Handle handle, u32 *bytesRead, u64 offset, void *buffer, u32 size)
{
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSFILE_Read(handle, bytesRead, offset, buffer, size);
    if (started && !closed)
        Count(CALL_READ, bytesRead ? *bytesRead : 0, start);
    return result;
}

extern "C" Result __wrap_FSFILE_Write(Handle handle, u32 *bytesWritten, u64 offset, const void *buffer, u32 size,
                                      u32 flags)
{
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSFILE_Write(handle, bytesWritten, offset, buffer, size, flags);
    if (started && !closed)
        Count(CALL_WRITE, bytesWritten ? *bytesWritten : 0, start);
    return result;
}

// Timed as card time of a kind
#define TIMED_CALL(kind, call)                                                                                         \
    unsigned long long start = svcGetSystemTick();                                                                     \
    Result result = call;                                                                                              \
    if (started && !closed)                                                                                            \
        Count(kind, 0, start);                                                                                         \
    return result

extern "C" Result __wrap_FSFILE_Close(Handle handle)
{
    // task-8.60: out of the table before the close
    PortFsClosing(PORT_FS_FILE, handle);
    TIMED_CALL(CALL_CLOSE, __real_FSFILE_Close(handle));
}

extern "C" Result __wrap_FSFILE_GetSize(Handle handle, u64 *size)
{
    TIMED_CALL(CALL_SIZE, __real_FSFILE_GetSize(handle, size));
}

extern "C" Result __wrap_FSUSER_OpenDirectory(Handle *out, FS_Archive archive, FS_Path path)
{
    // task-8.60: superseded, timed only
    // TIMED_CALL(CALL_DIR, __real_FSUSER_OpenDirectory(out, archive, path));
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSUSER_OpenDirectory(out, archive, path);
    if (started && !closed)
        Count(CALL_DIR, 0, start);
    // task-8.60: held, or the refusal reported
    if (R_SUCCEEDED(result))
        PortFsOpened(PORT_FS_DIRECTORY, *out, path);
    else
        PortFsRefused(PORT_FS_DIRECTORY, result, path);
    return result;
}

extern "C" Result __wrap_FSDIR_Read(Handle handle, u32 *entriesRead, u32 entryCount, FS_DirectoryEntry *entries)
{
    TIMED_CALL(CALL_DIR, __real_FSDIR_Read(handle, entriesRead, entryCount, entries));
}

extern "C" Result __wrap_FSDIR_Close(Handle handle)
{
    // task-8.60: out of the table before the close
    PortFsClosing(PORT_FS_DIRECTORY, handle);
    TIMED_CALL(CALL_DIR, __real_FSDIR_Close(handle));
}

extern "C" Result __wrap_FSUSER_OpenFile(Handle *out, FS_Archive archive, FS_Path path, u32 openFlags,
                                         u32 attributes)
{
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSUSER_OpenFile(out, archive, path, openFlags, attributes);
    if (started && !closed)
        Count(CALL_OPEN, 0, start, R_FAILED(result));
    // task-8.60: held, or the refusal reported
    if (R_SUCCEEDED(result))
        PortFsOpened(PORT_FS_FILE, *out, path);
    else
        PortFsRefused(PORT_FS_FILE, result, path);
    return result;
}

void PortStartupMark(const char *stage)
{
    if (closed || !MainThread())
        return;
    unsigned long long now = svcGetSystemTick();
    if (!started)
        Begin();
    else
        EndStage(now);
    // No name: the last one continued
    if (stage) {
        strncpy(stageName, stage, sizeof(stageName) - 1);
        stageName[sizeof(stageName) - 1] = '\0';
    } else {
        size_t used = strlen(stageName);
        if (used + 1 < sizeof(stageName)) {
            stageName[used] = '+';
            stageName[used + 1] = '\0';
        }
    }
}

bool PortStartupOpen()
{
    return started && !closed;
}

unsigned long long PortStartupNow()
{
    return svcGetSystemTick();
}

void PortStartupWaited(int wait, unsigned long long ticks)
{
    if (!started || closed || !MainThread() || wait < 0 || wait >= PORT_STARTUP_WAITS)
        return;
    LightLock_Lock(&lock);
    totals.waitCount[wait]++;
    totals.waitTicks[wait] += ticks;
    LightLock_Unlock(&lock);
}

void PortStartupCommand(const char *script, int command, unsigned long long start)
{
    unsigned long long ticks = svcGetSystemTick() - start;
    if (!started || closed || ticks < SLOW_COMMAND_TICKS)
        return;
    char v[16];
    char detail[128];
    snprintf(detail, sizeof(detail), "script=%.8s command=%d ms=%s stage=%s", script, command, Ms(v, ticks),
             stageName);
    PortDiagReport("startup command", detail);
}

void PortStartupFrame(unsigned long long ticks)
{
    if (!started || closed || !MainThread())
        return;
    LightLock_Lock(&lock);
    Totals current = totals;
    LightLock_Unlock(&lock);
    if (ticks >= SLOW_FRAME_TICKS) {
        Totals spent;
        Subtract(spent, current, frameStart);
        WriteRow("startup frame", stageCount, ticks, spent, stageName);
    }
    frameStart = current;
}

void PortStartupReport()
{
    if (!started || closed || !MainThread())
        return;
    EndStage(svcGetSystemTick());
    closed = true;
    Stage total;
    memset(&total, 0, sizeof(total));
    strcpy(total.name, "all");
    for (int i = 0; i < stageCount; i++) {
        WriteStage(i, stages[i]);
        total.ticks += stages[i].ticks;
        AddTotals(total.spent, stages[i].spent);
    }
    WriteStage(-1, total);
    if (stagesMerged) {
        char detail[64];
        snprintf(detail, sizeof(detail), "%d stages merged into the last row", stagesMerged);
        PortDiagReport("startup total", detail);
    }
    // task-8.60: objects held at player control
    PortFsReport("control");
}

#endif
