#include "startup_3ds.h"

#include <3ds.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diagnostics_3ds.h"
#include "fs_objects_3ds.h"

namespace {

// Override stdio's default 1 KiB read buffer to reduce card IPC calls.
const size_t READ_BUFFER_BYTES = 64 * 1024;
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
    // Current card offset and cached file end discovered after a short read.
    long position;
    long end;
    bool endKnown;
};

// Zero-initialized BSS is an unlocked LightLock in libctru.
LightLock readBuffersLock;
ReadBuffer readBuffers[READ_BUFFERS];

// Saved newlib stdio callbacks shared across all fopen streams.
_READ_WRITE_RETURN_TYPE (*stdioRead)(struct _reent *, void *, char *, _READ_WRITE_BUFSIZE_TYPE);
_fpos_t (*stdioSeek)(struct _reent *, void *, _fpos_t, int);

ReadBuffer *FindReadBuffer(void *file)
{
    for (int i = 0; i < READ_BUFFERS; i++)
        if (readBuffers[i].file == file)
            return &readBuffers[i];
    return NULL;
}

// Avoid redundant card reads past EOF once a verified zero-byte read confirms the end.
_READ_WRITE_RETURN_TYPE BufferedRead(struct _reent *reent, void *cookie, char *data, _READ_WRITE_BUFSIZE_TYPE size)
{
    bool atEnd = false;
    LightLock_Lock(&readBuffersLock);
    ReadBuffer *slot = FindReadBuffer(cookie);
    if (slot && slot->endKnown && slot->position >= slot->end)
        atEnd = true;
    LightLock_Unlock(&readBuffersLock);
    if (atEnd)
        return 0;
    _READ_WRITE_RETURN_TYPE result = stdioRead(reent, cookie, data, size);
    LightLock_Lock(&readBuffersLock);
    slot = FindReadBuffer(cookie);
    if (slot) {
        if (result < 0) {
            slot->endKnown = false;
        } else if (result == 0 && size > 0) {
            slot->end = slot->position;
            slot->endKnown = true;
        } else if (result > 0) {
            slot->position += result;
        }
    }
    LightLock_Unlock(&readBuffersLock);
    return result;
}

_fpos_t BufferedSeek(struct _reent *reent, void *cookie, _fpos_t offset, int whence)
{
    _fpos_t result = stdioSeek(reent, cookie, offset, whence);
    LightLock_Lock(&readBuffersLock);
    if (ReadBuffer *slot = FindReadBuffer(cookie)) {
        if (result >= 0)
            slot->position = result;
        else
            slot->endKnown = false;
    }
    LightLock_Unlock(&readBuffersLock);
    return result;
}

}  // namespace

void PortReadBuffered(void *file)
{
    if (!file || threadGetCurrent() != NULL)
        return;
    char *buffer = static_cast<char *>(malloc(READ_BUFFER_BYTES));
    if (!buffer)
        return;
    LightLock_Lock(&readBuffersLock);
    int freeIndex = -1;
    for (int i = 0; i < READ_BUFFERS; i++) {
        if (readBuffers[i].file == file) {
            LightLock_Unlock(&readBuffersLock);
            free(buffer);
            return;
        }
        if (freeIndex < 0 && !readBuffers[i].file)
            freeIndex = i;
    }
    if (freeIndex < 0) {
        LightLock_Unlock(&readBuffersLock);
        free(buffer);
        return;
    }
    FILE *stream = static_cast<FILE *>(file);
    if (setvbuf(stream, buffer, _IOFBF, READ_BUFFER_BYTES) != 0) {
        LightLock_Unlock(&readBuffersLock);
        free(buffer);
        return;
    }
    // Seeks inside the buffer stay free
    // - setvbuf turns that off for a size not st_blksize
    // - refills start on 64 KiB boundaries
    stream->_flags = (stream->_flags & ~__SNPT) | __SOPT;
    stream->_blksize = READ_BUFFER_BYTES;
    ReadBuffer &slot = readBuffers[freeIndex];
    slot.buffer = buffer;
    slot.file = file;
    // Wrap standard fopen read/seek hooks on unbuffered streams to track EOF.
    slot.position = ftell(stream);
    slot.end = 0;
    slot.endKnown = false;
    if (slot.position >= 0 && stream->_cookie == stream && stream->_read && stream->_seek &&
        (!stdioRead || (stream->_read == stdioRead && stream->_seek == stdioSeek))) {
        stdioRead = stream->_read;
        stdioSeek = stream->_seek;
        stream->_read = BufferedRead;
        stream->_seek = BufferedSeek;
    }
    LightLock_Unlock(&readBuffersLock);
}

void PortReadBufferedEnd(void *file)
{
    if (!file)
        return;
    char *buffer = NULL;
    LightLock_Lock(&readBuffersLock);
    for (int i = 0; i < READ_BUFFERS; i++) {
        ReadBuffer &slot = readBuffers[i];
        if (slot.file != file)
            continue;
        buffer = slot.buffer;
        slot.file = NULL;
        slot.buffer = NULL;
        slot.position = 0;
        slot.end = 0;
        slot.endKnown = false;
        break;
    }
    LightLock_Unlock(&readBuffersLock);
    free(buffer);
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

// Linker-wrapped libctru SDMC filesystem calls timed in counters builds.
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
volatile bool started;
volatile bool closed;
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

bool IsActive()
{
    return __atomic_load_n(&started, __ATOMIC_ACQUIRE) && !__atomic_load_n(&closed, __ATOMIC_ACQUIRE);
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
    stageTick = svcGetSystemTick();
    __atomic_store_n(&started, true, __ATOMIC_RELEASE);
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
    if (IsActive())
        Count(CALL_READ, bytesRead ? *bytesRead : 0, start);
    return result;
}

extern "C" Result __wrap_FSFILE_Write(Handle handle, u32 *bytesWritten, u64 offset, const void *buffer, u32 size,
                                      u32 flags)
{
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSFILE_Write(handle, bytesWritten, offset, buffer, size, flags);
    if (IsActive())
        Count(CALL_WRITE, bytesWritten ? *bytesWritten : 0, start);
    return result;
}

// Timed as card time of a kind
#define TIMED_CALL(kind, call)                                                                                         \
    unsigned long long start = svcGetSystemTick();                                                                     \
    Result result = call;                                                                                              \
    if (IsActive())                                                                                                    \
        Count(kind, 0, start);                                                                                         \
    return result

extern "C" Result __wrap_FSFILE_Close(Handle handle)
{
    // Remove handle from active table before closing because kernel may reuse handles.
    PortFsClosing(PORT_FS_FILE, handle);
    TIMED_CALL(CALL_CLOSE, __real_FSFILE_Close(handle));
}

extern "C" Result __wrap_FSFILE_GetSize(Handle handle, u64 *size)
{
    TIMED_CALL(CALL_SIZE, __real_FSFILE_GetSize(handle, size));
}

extern "C" Result __wrap_FSUSER_OpenDirectory(Handle *out, FS_Archive archive, FS_Path path)
{
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSUSER_OpenDirectory(out, archive, path);
    if (IsActive())
        Count(CALL_DIR, 0, start);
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
    // Remove directory handle before closing so a reused handle never collides.
    PortFsClosing(PORT_FS_DIRECTORY, handle);
    TIMED_CALL(CALL_DIR, __real_FSDIR_Close(handle));
}

extern "C" Result __wrap_FSUSER_OpenFile(Handle *out, FS_Archive archive, FS_Path path, u32 openFlags,
                                         u32 attributes)
{
    unsigned long long start = svcGetSystemTick();
    Result result = __real_FSUSER_OpenFile(out, archive, path, openFlags, attributes);
    if (IsActive())
        Count(CALL_OPEN, 0, start, R_FAILED(result));
    if (R_SUCCEEDED(result))
        PortFsOpened(PORT_FS_FILE, *out, path);
    else
        PortFsRefused(PORT_FS_FILE, result, path);
    return result;
}

void PortStartupMark(const char *stage)
{
    if (__atomic_load_n(&closed, __ATOMIC_ACQUIRE) || !MainThread())
        return;
    unsigned long long now = svcGetSystemTick();
    if (!__atomic_load_n(&started, __ATOMIC_ACQUIRE))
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
    return IsActive();
}

unsigned long long PortStartupNow()
{
    return svcGetSystemTick();
}

void PortStartupWaited(int wait, unsigned long long ticks)
{
    if (!IsActive() || !MainThread() || wait < 0 || wait >= PORT_STARTUP_WAITS)
        return;
    LightLock_Lock(&lock);
    totals.waitCount[wait]++;
    totals.waitTicks[wait] += ticks;
    LightLock_Unlock(&lock);
}

void PortStartupCommand(const char *script, int command, unsigned long long start)
{
    unsigned long long ticks = svcGetSystemTick() - start;
    if (!IsActive() || ticks < SLOW_COMMAND_TICKS)
        return;
    char v[16];
    char detail[128];
    snprintf(detail, sizeof(detail), "script=%.8s command=%d ms=%s stage=%s", script, command, Ms(v, ticks),
             stageName);
    PortDiagReport("startup command", detail);
}

void PortStartupFrame(unsigned long long ticks)
{
    if (!IsActive() || !MainThread())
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
    if (!IsActive() || !MainThread())
        return;
    EndStage(svcGetSystemTick());
    __atomic_store_n(&closed, true, __ATOMIC_RELEASE);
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
    PortFsReport("control");
}

#endif
