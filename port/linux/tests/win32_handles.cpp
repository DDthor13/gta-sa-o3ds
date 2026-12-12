// The Win32 shim's file calls given a handle that isn't an open file (#4758): INVALID_HANDLE_VALUE (a failed
// CreateFileA's), NULL, a closed handle, another kind of handle. Each fails with ERROR_INVALID_HANDLE as on Windows,
// where it used to crash (CAETrackLoader::ReadTrackHeader reads from a stream whose open failed). And the threads'
// handles (CheckThreads). Run by ctest.
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int failures;

// the hang watchdog's notes (platform/hang_watchdog.cpp, not linked here)
void PortWaitNote(const char *, const void *) {}

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static const DWORD invalidHandle = 6;  // ERROR_INVALID_HANDLE

static void CheckBadHandle(HANDLE handle)
{
    char buffer[16];
    DWORD done = 1234;

    SetLastError(0);
    CHECK(!ReadFile(handle, buffer, sizeof(buffer), &done, NULL));
    CHECK(done == 0);  // Windows zeroes the count before any check
    CHECK(GetLastError() == invalidHandle);

    done = 1234;
    SetLastError(0);
    CHECK(!WriteFile(handle, buffer, sizeof(buffer), &done, NULL));
    CHECK(done == 0);
    CHECK(GetLastError() == invalidHandle);

    SetLastError(0);
    CHECK(SetFilePointer(handle, 0, NULL, FILE_CURRENT) == INVALID_FILE_SIZE);
    CHECK(GetLastError() == invalidHandle);

    SetLastError(0);
    CHECK(GetFileSize(handle, NULL) == INVALID_FILE_SIZE);
    CHECK(GetLastError() == invalidHandle);

    SetLastError(0);
    CHECK(!CloseHandle(handle));
    CHECK(GetLastError() == invalidHandle);
}

// The values the test's threads share are read and written atomically. Two ShortThreads run at once (CheckThreads'
// `early` and `late`), and their count was a plain `+= 1`, one unlocked `incl` on i386, which lost one of the two when
// both came at the same moment: the check that both ran failed now and then (#4427, flkA)
static int Load(volatile int *value) { return __atomic_load_n(value, __ATOMIC_SEQ_CST); }

static DWORD WINAPI ShortThread(LPVOID parameter)
{
    Sleep(1);
    __atomic_fetch_add((volatile int *)parameter, 1, __ATOMIC_SEQ_CST);
    return 0;
}

// runs until *parameter is set
static DWORD WINAPI WaitingThread(LPVOID parameter)
{
    while (!Load((volatile int *)parameter))
        Sleep(1);
    return 0;
}

// the process's mapped size in KB (/proc/self/status VmSize)
static long MappedKb()
{
    long kb = -1;
    char line[128];
    FILE *status = fopen("/proc/self/status", "r");
    while (status && fgets(line, sizeof(line), status))
        if (sscanf(line, "VmSize: %ld", &kb) == 1)
            break;
    if (status)
        fclose(status);
    return kb;
}

// threads (#4427, audA): a thread's stack is freed when it ends, whether or not its handle is ever closed, as on
// Windows; the user track scan never closes its thread's handle (CUserTracksStuff::startUtraxThread), and each scan's
// 8 MB stack stayed mapped. A handle closed before or after its thread ends, and waited on, works as Windows' does
static void CheckThreads()
{
    volatile int ran = 0;
    long before = MappedKb();
    for (int i = 0; i < 64; i++) {
        // never waited on or closed, as the scan's
        HANDLE thread = CreateThread(NULL, 0, ShortThread, (LPVOID)&ran, 0, NULL);
        CHECK(thread != NULL);
        while (Load(&ran) < i + 1)
            Sleep(1);
    }
    // each has returned: let them end. A kept stack never goes, so waiting longer on a loaded runner hides no leak
    long grown = MappedKb() - before;
    for (int i = 0; i < 1000 && grown >= 64 * 1024; i++) {
        Sleep(10);
        grown = MappedKb() - before;
    }
    CHECK(Load(&ran) == 64);
    // 64 kept stacks were 512 MB; glibc keeps a few ended threads' stacks for reuse
    CHECK(grown < 64 * 1024);
    if (grown >= 64 * 1024)
        fprintf(stderr, "win32_handles: 64 ended threads left %ld KB mapped\n", grown);

    // closed while it runs, then it ends; closed once it has ended; a closed handle is no longer one
    HANDLE early = CreateThread(NULL, 0, ShortThread, (LPVOID)&ran, CREATE_SUSPENDED, NULL);
    CHECK(early != NULL);
    CHECK(ResumeThread(early) == 1);
    CHECK(CloseHandle(early));
    HANDLE late = CreateThread(NULL, 0, ShortThread, (LPVOID)&ran, 0, NULL);
    CHECK(WaitForSingleObject(late, INFINITE) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(late, INFINITE) == WAIT_OBJECT_0);  // an ended thread stays signalled
    CHECK(CloseHandle(late));
    SetLastError(0);
    CHECK(!CloseHandle(late) && GetLastError() == invalidHandle);
    // up to 10 seconds: long for a loaded runner, and a thread that never ends still fails
    for (int i = 0; i < 1000 && Load(&ran) < 66; i++)
        Sleep(10);
    CHECK(Load(&ran) == 66);

    // a wait with a time limit (#4427, lifeB: the game's end waiting for a stopped user track scan) ends after it
    // while the thread runs, and at once when it has ended
    volatile int go = 0;
    HANDLE waiting = CreateThread(NULL, 0, WaitingThread, (LPVOID)&go, 0, NULL);
    CHECK(WaitForSingleObject(waiting, 50) == WAIT_TIMEOUT);
    __atomic_store_n(&go, 1, __ATOMIC_SEQ_CST);
    CHECK(WaitForSingleObject(waiting, 5000) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(waiting, 0) == WAIT_OBJECT_0);
    CHECK(CloseHandle(waiting));
}

int main()
{
    char folder[] = "/tmp/win32-handles-XXXXXX";
    if (!mkdtemp(folder) || chdir(folder) != 0) {
        perror("win32_handles: a scratch folder");
        return 1;
    }

    // a failed open: what CAEDataStream::Initialise leaves in m_File
    HANDLE missing = CreateFileA("AUDIO\\STREAMS\\NOFILE", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(missing == INVALID_HANDLE_VALUE);
    CHECK(GetLastError() == 2);  // ERROR_FILE_NOT_FOUND
    CheckBadHandle(INVALID_HANDLE_VALUE);
    CheckBadHandle(NULL);

    // a real file works, and fails as the others once closed
    HANDLE file = CreateFileA("Test.DAT", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(file != INVALID_HANDLE_VALUE);
    DWORD done = 0;
    CHECK(WriteFile(file, "abcdef", 6, &done, NULL) && done == 6);
    CHECK(GetFileSize(file, NULL) == 6);
    CHECK(SetFilePointer(file, 2, NULL, FILE_BEGIN) == 2);
    char buffer[8] = {0};
    CHECK(ReadFile(file, buffer, sizeof(buffer), &done, NULL) && done == 4 && buffer[0] == 'c');
    CHECK(CloseHandle(file));
    CheckBadHandle(file);

    // another kind of handle isn't a file, and stays open
    HANDLE semaphore = CreateSemaphoreA(NULL, 0, 1, NULL);
    DWORD read = 1234;
    SetLastError(0);
    CHECK(!ReadFile(semaphore, buffer, 1, &read, NULL) && read == 0 && GetLastError() == invalidHandle);
    CHECK(GetFileSize(semaphore, NULL) == INVALID_FILE_SIZE);
    CHECK(CloseHandle(semaphore));

    // a search's handle: FindNextFileA and FindClose on a bad one fail too
    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA("*.dat", &data);
    CHECK(find != INVALID_HANDLE_VALUE);
    CHECK(!FindNextFileA(find, &data) && GetLastError() == 18);  // ERROR_NO_MORE_FILES: one file
    CHECK(FindClose(find));
    SetLastError(0);
    CHECK(!FindClose(find) && GetLastError() == invalidHandle);
    CHECK(!FindNextFileA(INVALID_HANDLE_VALUE, &data) && GetLastError() == invalidHandle);

    CheckThreads();

    CHECK(DeleteFileA("test.dat"));
    chdir("/");
    rmdir(folder);

    if (failures) {
        fprintf(stderr, "win32_handles: %d failed\n", failures);
        return 1;
    }
    printf("win32_handles: ok\n");
    return 0;
}
