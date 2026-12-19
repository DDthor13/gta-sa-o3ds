#include <3ds.h>
#include <windows.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "paths_3ds.h"
#include "persistence_3ds.h"
#include "stream_counters_3ds.h"
#include "threads_3ds.h"
#include "win32_threads_3ds.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>

#undef fopen
#undef chdir
#undef mkdir
#undef getcwd

namespace {

bool streamLegacy;
// Enabled by default unless cleared by the read-order diagnostic step.
bool streamReadOrder = true;

enum HandleKind { HANDLE_FILE, HANDLE_THREAD, HANDLE_SEMAPHORE, HANDLE_FIND };

// Equal priorities get no time slices
const int MAIN_PRIORITY = 0x30;
const int WORKER_PRIORITY = MAIN_PRIORITY - 1;

struct NativeHandle;
LightLock liveLock;
NativeHandle *liveHandles;
__thread DWORD lastError;
__thread struct ThreadHandle *currentThread;

struct NativeHandle {
    HandleKind kind;
    NativeHandle *next;
    volatile int refCount;
    explicit NativeHandle(HandleKind kind) : kind(kind), next(NULL), refCount(1)
    {
        LightLock_Lock(&liveLock);
        this->next = liveHandles;
        liveHandles = this;
        LightLock_Unlock(&liveLock);
    }
    virtual ~NativeHandle()
    {
        LightLock_Lock(&liveLock);
        NativeHandle **link = &liveHandles;
        while (*link && *link != this)
            link = &(*link)->next;
        if (*link)
            *link = next;
        LightLock_Unlock(&liveLock);
    }
};

// Static pool of 32 KiB read buffers so mid-session opens never pin sbrk.
const size_t FILE_READ_BUFFER_BYTES = 32 * 1024;
const size_t FILE_READ_BUFFER_SLOTS = 6;
char fileReadBufferPool[FILE_READ_BUFFER_SLOTS][FILE_READ_BUFFER_BYTES];
volatile uint32_t fileReadBufferUsedMask;

int AcquireFileReadBuffer()
{
    for (;;) {
        uint32_t mask = __atomic_load_n(&fileReadBufferUsedMask, __ATOMIC_ACQUIRE);
        int slot = -1;
        for (size_t i = 0; i < FILE_READ_BUFFER_SLOTS; i++) {
            if ((mask & (1u << i)) == 0u) {
                slot = (int)i;
                break;
            }
        }
        if (slot < 0)
            return -1;
        uint32_t next = mask | (1u << slot);
        if (__atomic_compare_exchange_n(&fileReadBufferUsedMask, &mask, next, false, __ATOMIC_ACQ_REL,
                                        __ATOMIC_ACQUIRE))
            return slot;
    }
}

void ReleaseFileReadBuffer(int slot)
{
    if (slot < 0 || (size_t)slot >= FILE_READ_BUFFER_SLOTS)
        return;
    __atomic_fetch_and(&fileReadBufferUsedMask, ~(1u << slot), __ATOMIC_RELEASE);
}

struct FileHandle : NativeHandle {
    FILE *file;
    unsigned long long position;
    int readBufferSlot;
    bool readOnly;
    FileHandle(FILE *file, int readBufferSlot, bool readOnly)
        : NativeHandle(HANDLE_FILE), file(file), position(0), readBufferSlot(readBufferSlot), readOnly(readOnly)
    {
    }
    ~FileHandle()
    {
        fclose(file);
        ReleaseFileReadBuffer(readBufferSlot);
    }
};

struct ThreadHandle : NativeHandle {
    Thread thread;
    LPTHREAD_START_ROUTINE start;
    LPVOID parameter;
    LightLock lock;
    CondVar resumed;
    CondVar ended;
    DWORD suspendCount;
    DWORD exitCode;
    size_t stackSize;
    PortWorkerStackWatermark stackWatermark;
    bool started;
    bool finished;
    bool terminateRequested;
    bool stackMeasured;

    ThreadHandle()
        : NativeHandle(HANDLE_THREAD), thread(NULL), start(NULL), parameter(NULL), suspendCount(0), exitCode(0),
          stackSize(GTASA_3DS_WORKER_STACK_SIZE), started(false), finished(false), terminateRequested(false),
          stackMeasured(false)
    {
        LightLock_Init(&lock);
        CondVar_Init(&resumed);
        CondVar_Init(&ended);
    }
};

struct SemaphoreHandle : NativeHandle {
    LightLock lock;
    CondVar available;
    LONG count;
    LONG maximum;

    SemaphoreHandle(LONG initial, LONG maximum) : NativeHandle(HANDLE_SEMAPHORE), count(initial), maximum(maximum)
    {
        LightLock_Init(&lock);
        CondVar_Init(&available);
    }
};

struct FindEntry {
    std::string name;
    unsigned char type;
};

struct FindHandle : NativeHandle {
    std::string folder;
    std::vector<FindEntry> entries;
    size_t next;

    FindHandle() : NativeHandle(HANDLE_FIND), next(0) {}
};

bool NameBefore(const std::string &a, const std::string &b)
{
    int diff = strcasecmp(a.c_str(), b.c_str());
    return diff ? diff < 0 : a < b;
}

void SortEntries(std::vector<FindEntry> &entries)
{
    // Shell sort avoids <algorithm>, which conflicts with the rand macro in gtasa_linux_compat.h.
    for (size_t gap = entries.size() / 2; gap > 0; gap /= 2) {
        for (size_t i = gap; i < entries.size(); i++) {
            FindEntry key = entries[i];
            size_t j = i;
            while (j >= gap && NameBefore(key.name, entries[j - gap].name)) {
                entries[j] = entries[j - gap];
                j -= gap;
            }
            entries[j] = key;
        }
    }
}

bool MatchWildcardNoCase(const char *pattern, const char *name)
{
    const char *star = NULL;
    const char *afterStar = NULL;
    while (*name) {
        if (*pattern == '*') {
            star = pattern++;
            afterStar = name;
        } else if (*pattern == '?' || tolower((unsigned char)*pattern) == tolower((unsigned char)*name)) {
            pattern++;
            name++;
        } else if (star) {
            pattern = star + 1;
            name = ++afterStar;
        } else {
            return false;
        }
    }
    while (*pattern == '*')
        pattern++;
    return *pattern == '\0';
}

DWORD AttributesOf(const std::string &path)
{
    struct stat info;
    if (stat(path.c_str(), &info) != 0)
        return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

void FillFindData(const FindHandle *find, const FindEntry &entry, LPWIN32_FIND_DATAA data)
{
    memset(data, 0, sizeof(*data));
#ifdef DT_DIR
    if (entry.type == DT_DIR) {
        data->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    } else
#endif
    {
        std::string full = find->folder;
        if (!full.empty() && full[full.size() - 1] != '/')
            full += "/";
        full += entry.name;
        struct stat info;
        if (stat(full.c_str(), &info) == 0) {
            data->dwFileAttributes = S_ISDIR(info.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
            data->nFileSizeLow = (DWORD)info.st_size;
        } else {
            data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        }
    }
    size_t len = entry.name.size();
    if (len >= MAX_PATH) {
        len = MAX_PATH - 1;
        // Back up past any split UTF-8 codepoint so filenames stay valid UTF-8.
        if (((unsigned char)entry.name[len] & 0xC0u) == 0x80u) {
            while (len > 0 && ((unsigned char)entry.name[len - 1] & 0xC0u) == 0x80u)
                len--;
            if (len > 0 && ((unsigned char)entry.name[len - 1] & 0xC0u) == 0xC0u)
                len--;
        }
    }
    if (len > 0)
        memcpy(data->cFileName, entry.name.c_str(), len);
    data->cFileName[len] = '\0';
}

DWORD FromErrno(int error)
{
    switch (error) {
    case ENOENT: return 2;
    case EACCES: return 5;
    case EEXIST: return 80;
    case EINVAL: return 87;
    default: return 31;
    }
}

NativeHandle *LiveHandle(HANDLE object, int kind = -1)
{
    NativeHandle *found = NULL;
    if (object && object != INVALID_HANDLE_VALUE) {
        LightLock_Lock(&liveLock);
        for (NativeHandle *handle = liveHandles; handle; handle = handle->next) {
            if (handle == object) {
                if (kind < 0 || handle->kind == kind) {
                    __atomic_add_fetch(&handle->refCount, 1, __ATOMIC_RELAXED);
                    found = handle;
                }
                break;
            }
        }
        LightLock_Unlock(&liveLock);
    }
    if (!found) {
        lastError = 6;
        return NULL;
    }
    return found;
}

void ReleaseHandle(NativeHandle *handle)
{
    if (!handle)
        return;
    if (__atomic_sub_fetch(&handle->refCount, 1, __ATOMIC_ACQ_REL) == 0)
        delete handle;
}

FileHandle *AsFile(HANDLE object)
{
    return static_cast<FileHandle *>(LiveHandle(object, HANDLE_FILE));
}

FILE *OpenNative(const char *name, const char *mode)
{
    FILE *file = PortOpenPath(name, mode);
    if (!file) {
        int error = errno;
        lastError = FromErrno(error);
        PortDiagFailure("file open", name, error);
    }
    return file;
}

bool SeekFile(FileHandle *handle, unsigned long long position)
{
    // Use a single SEEK_SET call so the stdio read buffer remains valid.
    if (position <= 0x7fffffffull) {
        if (fseek(handle->file, (long)position, SEEK_SET) != 0)
            return false;
        handle->position = position;
        return true;
    }
    if (fseek(handle->file, 0, SEEK_SET) != 0)
        return false;
    unsigned long long remaining = position;
    while (remaining) {
        LONG step = remaining > 0x40000000ull ? 0x40000000 : (LONG)remaining;
        if (fseek(handle->file, step, SEEK_CUR) != 0)
            return false;
        remaining -= (unsigned long)step;
    }
    handle->position = position;
    return true;
}

DWORD NativeFileSize(FILE *file)
{
    struct stat info;
    if (fstat(fileno(file), &info) != 0)
        return INVALID_FILE_SIZE;
    return (DWORD)info.st_size;
}

void FinishWorkerStack(ThreadHandle *thread)
{
    if (thread->stackMeasured) {
        PortMemoryWorkerStackLeave(&thread->stackWatermark);
        thread->stackMeasured = false;
    }
    PortMemoryWorkerStackFree(thread->stackSize);
}

void WaitWhileSuspended()
{
    ThreadHandle *thread = currentThread;
    if (!thread)
        return;
    LightLock_Lock(&thread->lock);
    while (thread->suspendCount && !thread->terminateRequested)
        CondVar_Wait(&thread->resumed, &thread->lock);
    LightLock_Unlock(&thread->lock);
}

void ExitTerminatedThread()
{
    ThreadHandle *thread = currentThread;
    if (!thread)
        return;
    LightLock_Lock(&thread->lock);
    bool terminate = thread->terminateRequested;
    int exitCode = thread->exitCode;
    LightLock_Unlock(&thread->lock);
    if (!terminate)
        return;
    FinishWorkerStack(thread);
    LightLock_Lock(&thread->lock);
    thread->finished = true;
    CondVar_Broadcast(&thread->ended);
    LightLock_Unlock(&thread->lock);
    currentThread = NULL;
    ReleaseHandle(thread);
    // Register thread for deferred cleanup once the kernel finishes tearing it down.
    PortThreadRetire(threadGetCurrent());
    threadExit(exitCode);
}

void ThreadMain(void *parameter)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(parameter);
    currentThread = thread;
    thread->stackMeasured = thread->stackWatermark.bottom != NULL;
    // Wait on the creator's lock so the thread handle is stored first.
    WaitWhileSuspended();
    LightLock_Lock(&thread->lock);
    bool terminate = thread->terminateRequested;
    LightLock_Unlock(&thread->lock);
    if (!terminate)
        thread->exitCode = thread->start(thread->parameter);

    FinishWorkerStack(thread);
    LightLock_Lock(&thread->lock);
    thread->finished = true;
    CondVar_Broadcast(&thread->ended);
    LightLock_Unlock(&thread->lock);
    currentThread = NULL;
    ReleaseHandle(thread);
    // Register thread for deferred cleanup after returning from the entry function.
    PortThreadRetire(threadGetCurrent());
}

u64 TimerFrequency()
{
    osTimeRef_s reference = osGetTimeRef();
    return reference.sysclock_hz > 0 ? (u64)reference.sysclock_hz : (u64)SYSCLOCK_ARM11;
}

}  // namespace

extern "C" const IID IID_IUnknown = {0x00000000, 0x0000, 0x0000, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
extern "C" const IID IID_IStream = {0x0000000c, 0x0000, 0x0000, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};

extern "C" {

BOOL WINAPI QueryPerformanceCounter(LARGE_INTEGER *count)
{
    if (!count)
        return FALSE;
    count->QuadPart = (LONGLONG)svcGetSystemTick();
    return TRUE;
}

BOOL WINAPI QueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
    if (!frequency)
        return FALSE;
    frequency->QuadPart = (LONGLONG)TimerFrequency();
    return TRUE;
}

DWORD WINAPI GetTickCount(void)
{
    u64 ticks = svcGetSystemTick();
    u64 frequency = TimerFrequency();
    return (DWORD)((ticks / frequency) * 1000 + ((ticks % frequency) * 1000) / frequency);
}

void WINAPI GetLocalTime(LPSYSTEMTIME result)
{
    if (!result)
        return;
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (!local) {
        memset(result, 0, sizeof(*result));
        return;
    }
    result->wYear = (WORD)(local->tm_year + 1900);
    result->wMonth = (WORD)(local->tm_mon + 1);
    result->wDayOfWeek = (WORD)local->tm_wday;
    result->wDay = (WORD)local->tm_mday;
    result->wHour = (WORD)local->tm_hour;
    result->wMinute = (WORD)local->tm_min;
    result->wSecond = (WORD)local->tm_sec;
    result->wMilliseconds = (WORD)(osGetTime() % 1000);
}

void WINAPI Sleep(DWORD milliseconds)
{
    if (milliseconds)
        svcSleepThread((s64)milliseconds * 1000000);
    WaitWhileSuspended();
    ExitTerminatedThread();
}

DWORD WINAPI GetLastError(void) { return lastError; }
void WINAPI SetLastError(DWORD error) { lastError = error; }

HANDLE WINAPI CreateFileA(LPCSTR name, DWORD access, DWORD, LPSECURITY_ATTRIBUTES, DWORD disposition, DWORD, HANDLE)
{
    bool write = (access & GENERIC_WRITE) != 0;
    bool read = (access & GENERIC_READ) != 0 || !write;
    const char *mode = disposition == CREATE_ALWAYS ? (read ? "w+b" : "wb") : (write ? "r+b" : "rb");
    FILE *file = OpenNative(name, mode);
    if (!file)
        return INVALID_HANDLE_VALUE;
    // Buffer read-only Win32 file handles from a static pool to avoid heap pinning.
    int readBufferSlot = -1;
    if (!write) {
        readBufferSlot = AcquireFileReadBuffer();
        if (readBufferSlot >= 0) {
            if (setvbuf(file, fileReadBufferPool[readBufferSlot], _IOFBF, FILE_READ_BUFFER_BYTES) == 0) {
#if defined(__3DS__) && defined(__SOPT)
                file->_flags = (file->_flags & ~__SNPT) | __SOPT;
                file->_blksize = FILE_READ_BUFFER_BYTES;
#endif
            } else {
                ReleaseFileReadBuffer(readBufferSlot);
                readBufferSlot = -1;
            }
        }
        if (readBufferSlot < 0)
            setvbuf(file, NULL, _IONBF, 0);
    }
    return new FileHandle(file, readBufferSlot, !write);
}

BOOL WINAPI ReadFile(HANDLE object, LPVOID buffer, DWORD size, LPDWORD read, LPOVERLAPPED)
{
    FileHandle *handle = AsFile(object);
    if (!handle) {
        if (read)
            *read = 0;
        return FALSE;
    }
    size_t done = fread(buffer, 1, size, handle->file);
    handle->position += done;
    if (read)
        *read = (DWORD)done;
    BOOL ok = TRUE;
    if (done != size && ferror(handle->file)) {
        lastError = FromErrno(errno);
        ok = FALSE;
    }
    ReleaseHandle(handle);
    return ok;
}

BOOL WINAPI WriteFile(HANDLE object, LPCVOID buffer, DWORD size, LPDWORD written, LPOVERLAPPED)
{
    FileHandle *handle = AsFile(object);
    if (!handle) {
        if (written)
            *written = 0;
        return FALSE;
    }
    size_t done = fwrite(buffer, 1, size, handle->file);
    handle->position += done;
    if (written)
        *written = (DWORD)done;
    BOOL ok = TRUE;
    if (done != size) {
        lastError = FromErrno(errno);
        ok = FALSE;
    }
    ReleaseHandle(handle);
    return ok;
}

DWORD WINAPI SetFilePointer(HANDLE object, LONG distance, LONG *distanceHigh, DWORD method)
{
    FileHandle *handle = AsFile(object);
    if (!handle)
        return INVALID_FILE_SIZE;
    DWORD result = INVALID_FILE_SIZE;
    long long offset = distanceHigh ? (((long long)*distanceHigh << 32) | (DWORD)distance) : (long long)distance;
    // Return cached file position directly for zero-offset relative pointer queries.
    if (method == FILE_CURRENT && offset == 0) {
        if (distanceHigh)
            *distanceHigh = (LONG)(handle->position >> 32);
        result = (DWORD)handle->position;
        ReleaseHandle(handle);
        return result;
    }
    long long base = method == FILE_CURRENT ? (long long)handle->position : method == FILE_END ? (long long)NativeFileSize(handle->file) : 0;
    long long position = base + offset;
    if (base < 0 || position < 0) {
        lastError = FromErrno(errno);
        ReleaseHandle(handle);
        return INVALID_FILE_SIZE;
    }
    if ((!handle->readOnly || (unsigned long long)position != handle->position || feof(handle->file)) &&
        !SeekFile(handle, (unsigned long long)position)) {
        lastError = FromErrno(errno);
        ReleaseHandle(handle);
        return INVALID_FILE_SIZE;
    }
    if (distanceHigh)
        *distanceHigh = (LONG)((unsigned long long)position >> 32);
    result = (DWORD)position;
    ReleaseHandle(handle);
    return result;
}

DWORD WINAPI GetFileSize(HANDLE object, LPDWORD sizeHigh)
{
    FileHandle *handle = AsFile(object);
    if (!handle)
        return INVALID_FILE_SIZE;
    DWORD size = NativeFileSize(handle->file);
    ReleaseHandle(handle);
    if (size == INVALID_FILE_SIZE)
        return size;
    if (sizeHigh)
        *sizeHigh = 0;
    return size;
}

BOOL WINAPI DeleteFileA(LPCSTR name)
{
    if (unlink(ResolvePath(name).c_str()) == 0)
        return TRUE;
    lastError = FromErrno(errno);
    return FALSE;
}

BOOL WINAPI MoveFileExA(LPCSTR from, LPCSTR to, DWORD flags)
{
    std::string source = ResolvePath(from), target = ResolvePath(to);
    struct stat info;
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && stat(target.c_str(), &info) == 0) {
        lastError = FromErrno(EEXIST);
        return FALSE;
    }
    if (!PortPersistReplace(source.c_str(), target.c_str(), (flags & MOVEFILE_WRITE_THROUGH) != 0)) {
        lastError = FromErrno(errno);
        return FALSE;
    }
    return TRUE;
}

DWORD WINAPI GetFileAttributesA(LPCSTR name)
{
    if (!name || !name[0]) {
        lastError = 2;
        return INVALID_FILE_ATTRIBUTES;
    }
    DWORD attributes = AttributesOf(ResolvePath(name));
    if (attributes == INVALID_FILE_ATTRIBUTES)
        lastError = FromErrno(errno);
    return attributes;
}

HANDLE WINAPI FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data)
{
    if (!pattern || !data) {
        lastError = 87;
        return INVALID_HANDLE_VALUE;
    }
    std::string text(pattern);
    size_t slash = text.find_last_of("\\/");
    std::string folder = slash == std::string::npos ? "." : text.substr(0, slash);
    std::string mask = slash == std::string::npos ? text : text.substr(slash + 1);
    while (folder.size() > 1 && (folder[folder.size() - 1] == '\\' || folder[folder.size() - 1] == '/')) {
        // Preserve a device root slash such as sdmc:/.
        if (folder[folder.size() - 2] == ':')
            break;
        folder.erase(folder.size() - 1);
    }
    if (mask == "*.*")
        mask = "*";

    std::string resolvedFolder = folder.empty() ? "/" : ResolvePath(folder.c_str());
    DIR *dir = opendir(resolvedFolder.c_str());
    if (!dir) {
        lastError = FromErrno(errno);
        return INVALID_HANDLE_VALUE;
    }

    FindHandle *find = new FindHandle;
    find->folder = resolvedFolder;
    while (struct dirent *entry = readdir(dir)) {
        if (MatchWildcardNoCase(mask.c_str(), entry->d_name)) {
            FindEntry item;
            item.name = entry->d_name;
#ifdef DT_UNKNOWN
            item.type = entry->d_type;
#else
            item.type = 0;
#endif
            find->entries.push_back(item);
        }
    }
    closedir(dir);

    if (find->entries.empty()) {
        CloseHandle(find);
        lastError = 2;
        return INVALID_HANDLE_VALUE;
    }
    SortEntries(find->entries);
    FillFindData(find, find->entries[find->next++], data);
    return find;
}

BOOL WINAPI FindNextFileA(HANDLE object, LPWIN32_FIND_DATAA data)
{
    if (!data) {
        lastError = 87;
        return FALSE;
    }
    FindHandle *find = static_cast<FindHandle *>(LiveHandle(object, HANDLE_FIND));
    if (!find)
        return FALSE;
    if (find->next >= find->entries.size()) {
        ReleaseHandle(find);
        lastError = 18;
        return FALSE;
    }
    FillFindData(find, find->entries[find->next++], data);
    ReleaseHandle(find);
    return TRUE;
}

BOOL WINAPI FindClose(HANDLE object)
{
    NativeHandle *found = NULL;
    if (object && object != INVALID_HANDLE_VALUE) {
        LightLock_Lock(&liveLock);
        NativeHandle **link = &liveHandles;
        while (*link) {
            if (*link == object && (*link)->kind == HANDLE_FIND) {
                found = *link;
                *link = found->next;
                found->next = NULL;
                break;
            }
            link = &(*link)->next;
        }
        LightLock_Unlock(&liveLock);
    }
    if (!found) {
        lastError = 6;
        return FALSE;
    }
    ReleaseHandle(found);
    return TRUE;
}

// which: a PortThread placed by PortThreadCreate, or -1
static HANDLE CreateThreadAt(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags, LPDWORD id,
                             int priority, int core, int which = -1)
{
    if (!start) {
        lastError = 87;
        return NULL;
    }
    PortThreadReap(NULL);
    ThreadHandle *thread = new ThreadHandle;
    thread->start = start;
    thread->parameter = parameter;
    thread->suspendCount = (flags & CREATE_SUSPENDED) ? 1 : 0;
    thread->stackSize = stack ? stack : GTASA_3DS_WORKER_STACK_SIZE;
    if (!PortMemoryWorkerStackAlloc(thread->stackSize)) {
        delete thread;
        lastError = 31;
        return NULL;
    }
    PortMemoryWorkerStackPrepare(&thread->stackWatermark, thread->stackSize);
    // Hold lock until started is set so higher-priority workers block before retiring.
    LightLock_Lock(&thread->lock);
    thread->thread = which >= 0 ? PortThreadCreate((PortThread)which, ThreadMain, thread, thread->stackSize, priority,
                                                   false, &thread->stackWatermark)
                                : threadCreate(ThreadMain, thread, thread->stackSize, priority, core, false);
    if (!thread->thread) {
        LightLock_Unlock(&thread->lock);
        PortMemoryWorkerStackCancel(&thread->stackWatermark);
        PortMemoryWorkerStackFree(thread->stackSize);
        delete thread;
        lastError = 31;
        return NULL;
    }
    __atomic_add_fetch(&thread->refCount, 1, __ATOMIC_RELAXED);
    thread->started = true;
    LightLock_Unlock(&thread->lock);
    if (id)
        *id = (DWORD)(uintptr_t)thread;
    return thread;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                           DWORD flags, LPDWORD id)
{
    return CreateThreadAt(stack, start, parameter, flags, id, WORKER_PRIORITY, -2);
}

extern "C" HANDLE PortCreateThreadOnCore(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags,
                                         LPDWORD id, int priority, int core)
{
    return CreateThreadAt(stack, start, parameter, flags, id, priority, core);
}

// Create worker thread targeting core 2 with core 0 fallback.
extern "C" HANDLE PortCreateThreadCore2(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags,
                                        LPDWORD id, int priority, int which)
{
    return CreateThreadAt(stack, start, parameter, flags, id, priority, 2, which);
}

// Create worker thread on core 2 when available, falling back to core 0.
extern "C" HANDLE PortCreateThreadCore2Fallback(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                                                DWORD flags, LPDWORD id, int core2Priority, int core0Priority)
{
    bool new3ds = false;
    if (R_SUCCEEDED(APT_CheckNew3DS(&new3ds)) && new3ds && !PortTestCore0Requested()) {
        HANDLE thread = CreateThreadAt(stack, start, parameter, flags, id, core2Priority, 2);
        if (thread)
            return thread;
    }
    return CreateThreadAt(stack, start, parameter, flags, id, core0Priority, 0);
}

DWORD WINAPI ResumeThread(HANDLE object)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(LiveHandle(object, HANDLE_THREAD));
    if (!thread)
        return (DWORD)-1;
    LightLock_Lock(&thread->lock);
    DWORD previous = thread->suspendCount;
    if (thread->suspendCount && --thread->suspendCount == 0)
        CondVar_Broadcast(&thread->resumed);
    LightLock_Unlock(&thread->lock);
    ReleaseHandle(thread);
    return previous;
}

DWORD WINAPI SuspendThread(HANDLE object)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(LiveHandle(object, HANDLE_THREAD));
    if (!thread)
        return (DWORD)-1;
    LightLock_Lock(&thread->lock);
    DWORD previous = thread->suspendCount++;
    LightLock_Unlock(&thread->lock);
    ReleaseHandle(thread);
    return previous;
}

BOOL WINAPI TerminateThread(HANDLE object, DWORD exitCode)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(LiveHandle(object, HANDLE_THREAD));
    if (!thread)
        return FALSE;
    LightLock_Lock(&thread->lock);
    thread->exitCode = exitCode;
    thread->terminateRequested = true;
    thread->suspendCount = 0;
    CondVar_Broadcast(&thread->resumed);
    BOOL result = !thread->finished;
    LightLock_Unlock(&thread->lock);
    ReleaseHandle(thread);
    return result;
}

BOOL WINAPI SetThreadPriority(HANDLE object, int priority)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(LiveHandle(object, HANDLE_THREAD));
    if (!thread)
        return FALSE;
    int native = priority > THREAD_PRIORITY_NORMAL   ? WORKER_PRIORITY - priority
                 : priority < THREAD_PRIORITY_NORMAL ? MAIN_PRIORITY + 1
                                                     : WORKER_PRIORITY;
    BOOL ok = FALSE;
    LightLock_Lock(&thread->lock);
    if (thread->thread && !thread->finished) {
        Handle kernelHandle = threadGetHandle(thread->thread);
        if (kernelHandle != 0 && kernelHandle != ~(Handle)0)
            ok = R_SUCCEEDED(svcSetThreadPriority(kernelHandle, native)) ? TRUE : FALSE;
    }
    LightLock_Unlock(&thread->lock);
    ReleaseHandle(thread);
    return ok;
}

HANDLE WINAPI CreateSemaphoreA(LPSECURITY_ATTRIBUTES, LONG initial, LONG maximum, LPCSTR)
{
    if (initial < 0 || maximum <= 0 || initial > maximum) {
        lastError = 87;
        return NULL;
    }
    return new SemaphoreHandle(initial, maximum);
}

BOOL WINAPI ReleaseSemaphore(HANDLE object, LONG count, LONG *previous)
{
    if (count <= 0) {
        lastError = 87;
        return FALSE;
    }
    SemaphoreHandle *semaphore = static_cast<SemaphoreHandle *>(LiveHandle(object, HANDLE_SEMAPHORE));
    if (!semaphore)
        return FALSE;
    LightLock_Lock(&semaphore->lock);
    if (semaphore->count + count > semaphore->maximum) {
        LightLock_Unlock(&semaphore->lock);
        ReleaseHandle(semaphore);
        lastError = 298;
        return FALSE;
    }
    if (previous)
        *previous = semaphore->count;
    semaphore->count += count;
    CondVar_WakeUp(&semaphore->available, count);
    LightLock_Unlock(&semaphore->lock);
    ReleaseHandle(semaphore);
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE object, DWORD milliseconds)
{
    NativeHandle *handle = LiveHandle(object);
    if (!handle)
        return WAIT_TIMEOUT;
    if (handle->kind == HANDLE_THREAD) {
        ThreadHandle *thread = static_cast<ThreadHandle *>(handle);
        LightLock_Lock(&thread->lock);
        if (!thread->finished && milliseconds == 0) {
            LightLock_Unlock(&thread->lock);
            ReleaseHandle(handle);
            return WAIT_TIMEOUT;
        }
        if (milliseconds == INFINITE) {
            while (!thread->finished)
                CondVar_Wait(&thread->ended, &thread->lock);
        } else {
            u64 deadline = svcGetSystemTick() + (u64)milliseconds * TimerFrequency() / 1000;
            while (!thread->finished) {
                u64 now = svcGetSystemTick();
                if (now >= deadline)
                    break;
                s64 remaining = (s64)((deadline - now) * 1000000000ull / TimerFrequency());
                if (CondVar_WaitTimeout(&thread->ended, &thread->lock, remaining) != 0)
                    break;
            }
        }
        bool finished = thread->finished;
        LightLock_Unlock(&thread->lock);
        ReleaseHandle(handle);
        return finished ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    if (handle->kind == HANDLE_SEMAPHORE) {
        SemaphoreHandle *semaphore = static_cast<SemaphoreHandle *>(handle);
        LightLock_Lock(&semaphore->lock);
        if (milliseconds == INFINITE) {
            while (!semaphore->count)
                CondVar_Wait(&semaphore->available, &semaphore->lock);
        } else {
            u64 deadline = svcGetSystemTick() + (u64)milliseconds * TimerFrequency() / 1000;
            while (!semaphore->count) {
                u64 now = svcGetSystemTick();
                if (now >= deadline)
                    break;
                s64 remaining = (s64)((deadline - now) * 1000000000ull / TimerFrequency());
                if (CondVar_WaitTimeout(&semaphore->available, &semaphore->lock, remaining) != 0)
                    break;
            }
        }
        bool taken = semaphore->count > 0;
        if (taken)
            semaphore->count--;
        LightLock_Unlock(&semaphore->lock);
        ReleaseHandle(handle);
        return taken ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    lastError = 6;
    ReleaseHandle(handle);
    return WAIT_TIMEOUT;
}

BOOL WINAPI CloseHandle(HANDLE object)
{
    NativeHandle *found = NULL;
    if (object && object != INVALID_HANDLE_VALUE) {
        LightLock_Lock(&liveLock);
        NativeHandle **link = &liveHandles;
        while (*link) {
            if (*link == object) {
                found = *link;
                *link = found->next;
                found->next = NULL;
                break;
            }
            link = &(*link)->next;
        }
        LightLock_Unlock(&liveLock);
    }
    if (!found) {
        lastError = 6;
        return FALSE;
    }
    bool isThread = found->kind == HANDLE_THREAD;
    ReleaseHandle(found);
    if (isThread)
        PortThreadReap(NULL);
    return TRUE;
}

void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section)
{
    RecursiveLock *lock = new RecursiveLock;
    RecursiveLock_Init(lock);
    memset(section, 0, sizeof(*section));
    section->DebugInfo = lock;
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION section)
{
    RecursiveLock_Lock(static_cast<RecursiveLock *>(section->DebugInfo));
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION section)
{
    RecursiveLock_Unlock(static_cast<RecursiveLock *>(section->DebugInfo));
}

void WINAPI DeleteCriticalSection(LPCRITICAL_SECTION section)
{
    RecursiveLock *lock = static_cast<RecursiveLock *>(section->DebugInfo);
    delete lock;
    section->DebugInfo = NULL;
}

LONG WINAPI InterlockedIncrement(LONG volatile *value) { return __sync_add_and_fetch(value, 1); }
LONG WINAPI InterlockedDecrement(LONG volatile *value) { return __sync_sub_and_fetch(value, 1); }

LPSTR WINAPI lstrcpyA(LPSTR destination, LPCSTR source) { return strcpy(destination, source); }
LPSTR WINAPI lstrcatA(LPSTR destination, LPCSTR source) { return strcat(destination, source); }
int WINAPI lstrlenA(LPCSTR string) { return string ? (int)strlen(string) : 0; }
void WINAPI OutputDebugStringA(LPCSTR) {}

char *_strdate(char *buffer)
{
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (!local || !strftime(buffer, 9, "%m/%d/%y", local))
        strcpy(buffer, "01/01/70");
    return buffer;
}

}  // extern "C"

unsigned long long PortNanoseconds()
{
    u64 ticks = svcGetSystemTick();
    u64 frequency = TimerFrequency();
    return (ticks / frequency) * 1000000000ull + ((ticks % frequency) * 1000000000ull) / frequency;
}

unsigned int PortStreamMs()
{
    return (unsigned int)osGetTime();
}

unsigned int PortStreamUs()
{
    return (unsigned int)(svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000));
}

void PortStreamSetLegacy(bool legacy)
{
    streamLegacy = legacy;
}

bool PortStreamLegacy()
{
    return streamLegacy;
}

void PortStreamSetReadOrder(bool readOrder)
{
    streamReadOrder = readOrder;
}

bool PortStreamReadOrder()
{
    return streamReadOrder;
}
