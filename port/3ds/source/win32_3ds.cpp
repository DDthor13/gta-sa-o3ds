#include <3ds.h>
#include <windows.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "persistence_3ds.h"
#include "threads_3ds.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#undef fopen
#undef chdir
#undef mkdir
#undef getcwd

// task-6.91: opens without an existence check
FILE *PortOpenPath(const char *path, const char *mode);

namespace {

enum HandleKind { HANDLE_FILE, HANDLE_THREAD, HANDLE_SEMAPHORE };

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
    explicit NativeHandle(HandleKind kind) : kind(kind), next(NULL)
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

// task-50: 32 KiB read buffer for Win32 stream handles
const size_t FILE_READ_BUFFER_BYTES = 32 * 1024;

struct FileHandle : NativeHandle {
    FILE *file;
    unsigned long long position;
    char *readBuffer;
    bool readOnly;
    FileHandle(FILE *file, char *readBuffer, bool readOnly)
        : NativeHandle(HANDLE_FILE), file(file), position(0), readBuffer(readBuffer), readOnly(readOnly)
    {
    }
    ~FileHandle()
    {
        fclose(file);
        free(readBuffer);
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
    int refs;
    size_t stackSize;
    PortWorkerStackWatermark stackWatermark;
    bool started;
    bool finished;
    bool terminateRequested;
    bool stackMeasured;

    ThreadHandle()
        : NativeHandle(HANDLE_THREAD), thread(NULL), start(NULL), parameter(NULL), suspendCount(0), exitCode(0), refs(2),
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
                found = handle;
                break;
            }
        }
        LightLock_Unlock(&liveLock);
    }
    if (!found || (kind >= 0 && found->kind != kind)) {
        lastError = 6;
        return NULL;
    }
    return found;
}

FileHandle *AsFile(HANDLE object)
{
    return static_cast<FileHandle *>(LiveHandle(object, HANDLE_FILE));
}

FILE *OpenNative(const char *name, const char *mode)
{
    // task-6.91: superseded, callers passed resolved paths
    // FILE *file = fopen(name, mode);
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
    // task-50: single SEEK_SET keeps stdio buffer valid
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

void ReleaseThread(ThreadHandle *thread)
{
    LightLock_Lock(&thread->lock);
    bool last = --thread->refs == 0;
    LightLock_Unlock(&thread->lock);
    if (last)
        delete thread;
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
    ReleaseThread(thread);
    // task-6.63: freed by others once ended
    PortThreadRetire(threadGetCurrent());
    threadExit(exitCode);
}

void ThreadMain(void *parameter)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(parameter);
    currentThread = thread;
    thread->stackMeasured = thread->stackWatermark.bottom != NULL;
    // task-6.63: also the start gate, see CreateThreadAt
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
    ReleaseThread(thread);
    // task-6.63: freed by others once ended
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
    // task-6.91: superseded, resolved before the open
    // FILE *file = OpenNative(ResolvePath(name).c_str(), mode);
    FILE *file = OpenNative(name, mode);
    if (!file)
        return INVALID_HANDLE_VALUE;
    // task-50: buffer read-only handles to slash SD IPCs
    char *readBuffer = NULL;
    if (!write) {
        readBuffer = static_cast<char *>(malloc(FILE_READ_BUFFER_BYTES));
        if (readBuffer) {
            if (setvbuf(file, readBuffer, _IOFBF, FILE_READ_BUFFER_BYTES) == 0) {
#if defined(__3DS__) && defined(__SOPT)
                file->_flags = (file->_flags & ~__SNPT) | __SOPT;
                file->_blksize = FILE_READ_BUFFER_BYTES;
#endif
            } else {
                free(readBuffer);
                readBuffer = NULL;
            }
        }
    }
    return new FileHandle(file, readBuffer, !write);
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
    if (done != size && ferror(handle->file)) {
        lastError = FromErrno(errno);
        return FALSE;
    }
    return TRUE;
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
    if (done != size) {
        lastError = FromErrno(errno);
        return FALSE;
    }
    return TRUE;
}

DWORD WINAPI SetFilePointer(HANDLE object, LONG distance, LONG *distanceHigh, DWORD method)
{
    FileHandle *handle = AsFile(object);
    if (!handle)
        return INVALID_FILE_SIZE;
    long long offset = distanceHigh ? (((long long)*distanceHigh << 32) | (DWORD)distance) : (long long)distance;
    // task-50: tell query needs no seek
    if (method == FILE_CURRENT && offset == 0) {
        if (distanceHigh)
            *distanceHigh = (LONG)(handle->position >> 32);
        return (DWORD)handle->position;
    }
    long long base = method == FILE_CURRENT ? (long long)handle->position : method == FILE_END ? (long long)NativeFileSize(handle->file) : 0;
    long long position = base + offset;
    if (base < 0 || position < 0) {
        lastError = FromErrno(errno);
        return INVALID_FILE_SIZE;
    }
    // task-50: superseded, sought even when already at position
    // if (base < 0 || position < 0 || !SeekFile(handle, (unsigned long long)position)) {
    if ((!handle->readOnly || (unsigned long long)position != handle->position || feof(handle->file)) &&
        !SeekFile(handle, (unsigned long long)position)) {
        lastError = FromErrno(errno);
        return INVALID_FILE_SIZE;
    }
    if (distanceHigh)
        *distanceHigh = (LONG)((unsigned long long)position >> 32);
    return (DWORD)position;
}

DWORD WINAPI GetFileSize(HANDLE object, LPDWORD sizeHigh)
{
    FileHandle *handle = AsFile(object);
    if (!handle)
        return INVALID_FILE_SIZE;
    DWORD size = NativeFileSize(handle->file);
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
    // task-7.3: superseded direct FAT rename.
    // if (rename(source.c_str(), target.c_str()) != 0) {
    //     lastError = FromErrno(errno);
    //     return FALSE;
    // }
    if (!PortPersistReplace(source.c_str(), target.c_str(), (flags & MOVEFILE_WRITE_THROUGH) != 0)) {
        lastError = FromErrno(errno);
        return FALSE;
    }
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
    // task-6.63: free workers that have ended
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
    // task-6.63: held until the handle is stored
    // - a higher-priority worker may run first
    // - it waits in WaitWhileSuspended, before retiring
    LightLock_Lock(&thread->lock);
    // task-8.9: superseded, no core 0 fallback
    // thread->thread = threadCreate(ThreadMain, thread, thread->stackSize, priority, core, true);
    // task-6.63: superseded, a detached exit frees its running stack
    // thread->thread = which >= 0 ? PortThreadCreate((PortThread)which, ThreadMain, thread, thread->stackSize, priority,
    //                                                true, &thread->stackWatermark)
    //                             : threadCreate(ThreadMain, thread, thread->stackSize, priority, core, true);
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
    // task-6.63: superseded, locked only after the create
    // LightLock_Lock(&thread->lock);
    thread->started = true;
    LightLock_Unlock(&thread->lock);
    if (id)
        *id = (DWORD)(uintptr_t)thread;
    return thread;
}

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter,
                           DWORD flags, LPDWORD id)
{
    // task-31: superseded main-thread priority for workers.
    // return CreateThreadAt(stack, start, parameter, flags, id, 0x30, -2);
    return CreateThreadAt(stack, start, parameter, flags, id, WORKER_PRIORITY, -2);
}

extern "C" HANDLE PortCreateThreadOnCore(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags,
                                         LPDWORD id, int priority, int core)
{
    return CreateThreadAt(stack, start, parameter, flags, id, priority, core);
}

// task-8.9: core 2, falling back to core 0
extern "C" HANDLE PortCreateThreadCore2(SIZE_T stack, LPTHREAD_START_ROUTINE start, LPVOID parameter, DWORD flags,
                                        LPDWORD id, int priority, int which)
{
    return CreateThreadAt(stack, start, parameter, flags, id, priority, 2, which);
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
    return result;
}

BOOL WINAPI SetThreadPriority(HANDLE object, int priority)
{
    ThreadHandle *thread = static_cast<ThreadHandle *>(LiveHandle(object, HANDLE_THREAD));
    if (!thread || !thread->thread)
        return FALSE;
    // task-31: superseded mapping of normal to the main priority.
    // int native = priority > THREAD_PRIORITY_NORMAL ? 0x30 - priority : priority < THREAD_PRIORITY_NORMAL ? 0x31 : 0x30;
    int native = priority > THREAD_PRIORITY_NORMAL   ? WORKER_PRIORITY - priority
                 : priority < THREAD_PRIORITY_NORMAL ? MAIN_PRIORITY + 1
                                                     : WORKER_PRIORITY;
    return R_SUCCEEDED(svcSetThreadPriority(threadGetHandle(thread->thread), native));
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
    SemaphoreHandle *semaphore = static_cast<SemaphoreHandle *>(LiveHandle(object, HANDLE_SEMAPHORE));
    if (!semaphore || count <= 0)
        return FALSE;
    LightLock_Lock(&semaphore->lock);
    if (semaphore->count + count > semaphore->maximum) {
        LightLock_Unlock(&semaphore->lock);
        lastError = 298;
        return FALSE;
    }
    if (previous)
        *previous = semaphore->count;
    semaphore->count += count;
    CondVar_WakeUp(&semaphore->available, count);
    LightLock_Unlock(&semaphore->lock);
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
        return taken ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    lastError = 6;
    return WAIT_TIMEOUT;
}

BOOL WINAPI CloseHandle(HANDLE object)
{
    NativeHandle *handle = LiveHandle(object);
    if (!handle)
        return FALSE;
    if (handle->kind == HANDLE_THREAD) {
        LightLock_Lock(&liveLock);
        NativeHandle **link = &liveHandles;
        while (*link && *link != handle)
            link = &(*link)->next;
        if (*link)
            *link = handle->next;
        LightLock_Unlock(&liveLock);
        ReleaseThread(static_cast<ThreadHandle *>(handle));
        // task-6.63: free workers that have ended
        PortThreadReap(NULL);
        return TRUE;
    }
    delete handle;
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
