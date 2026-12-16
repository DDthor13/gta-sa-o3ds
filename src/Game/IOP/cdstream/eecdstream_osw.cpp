// The CD image streaming layer. Android's is built on its OS wrapper; PC's uses Win32 directly: a reader thread and
// semaphores, and overlapped file reads that CdStreamInit turns off when a test read fails.
// MemoryMgr.h before windows.h, whose MoveMemory macro would rename CMemoryMgr::MoveMemory
#include "../../Core/dma.h"
#include "../../RwStuff/MemoryMgr.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "CdStream.h"
#include "../../skeleton/platform.h"  // psFatalErrorMessage (#5711)


typedef struct
{
    unsigned int posn;
    unsigned int size;
    void *pBuffer;
    char dmaToEE;
    char sync;
    char loading;
    int error;
    HANDLE semaphore;
    HANDLE hImgFile;
    OVERLAPPED field_1c;  // PC's own: the overlapped read's position and state
} CdStreamReadInfo;

// A ring buffer of channel ids waiting for the stream thread; one slot more than the channels, so first == last
// always means empty
typedef struct
{
    int *pMem;
    int first;
    int last;
    int size;
} Queue;

// Android's definitions in Android's order, with PC's own (named after the asm's labels) among them. The original's
// .bss is the plain ones reversed, from streamCreateFlags (8e3fe0) to gCdImageNames (8e4098), then lastPosnRead
// (8e4898). lastPosnRead's `= 0` stands for that: under /Yu, a zero-initialised global comes after the plain ones
// (docs/symptoms/2026-11-20-1342-*). Android's has no initialiser (K, #3296).
// The numbers left bare in this file (#4452): an image name's 64 bytes, the semaphore's most count 5 and the streaming
// thread's 64 KB stack (0x10000)
char gCdImageNames[MAX_CDIMAGES][64];
int openStreamCount;
static int gNumChannels;
static HANDLE gImgHandleArray[MAX_CDIMAGES];
static HANDLE cdThread;
HANDLE cdSemaphore;
DWORD streamingThreadId;
static CdStreamReadInfo *gpReadInfo;
static Queue gChannelRequestQ;
BOOL overlappedIO;  // without the thread, reads are overlapped
BOOL streamingInitialized;  // the reader thread runs the reads
DWORD streamCreateFlags;  // CreateFileA's flags for the images, besides FILE_FLAG_RANDOM_ACCESS and read-only
static int lastPosnRead = 0;

// Fix from SilentPatch (MIT, by Silent): CdStreamSync and the stream thread under one lock. PC's CdStreamSync tests the
// channel's size and then sets sync and waits on its semaphore, while the thread clears the size and then posts only if
// sync is set: a read that ends between the test and the set is never posted, and the wait never ends (the black screen
// entering or leaving an interior that setting the game to one CPU core used to hide; the Linux port's cdstream
// waits on a condition under a mutex instead). Held, the test and the set and the thread's clear and test can't
// interleave.
static CRITICAL_SECTION cdStreamSyncLock;

int32 GetGTA3ImgSize()
{
    return GetFileSize(gImgHandleArray[0], NULL);
}

void CdStreamShutdown()
{
    if (streamingInitialized)
    {
        LocalFree(gChannelRequestQ.pMem);
        CloseHandle(cdSemaphore);
        CloseHandle(cdThread);
        DeleteCriticalSection(&cdStreamSyncLock);

        {
            int32 i;

            for (i = 0; i < gNumChannels; i++)
                CloseHandle(gpReadInfo[i].semaphore);
        }
    }

    LocalFree(gpReadInfo);
}

// Equivalent (try-func.py --equivalent): the crack moved this function, and put it back with WaitForSingleObjectEx's
// TRUE pushed as `68 01 00 00 00`, the long form of `push 1`, where cl gives `6a 01`; everything else is cl's.
// CDSTREAM_STATUS_READING while the thread is reading, CDSTREAM_STATUS_QUEUED while queued, else the last read's
// error once (CDSTREAM_STATUS_READ_ERROR for a failed read), 0 when idle
int CdStreamGetStatus(int cid)
{
    volatile CdStreamReadInfo *pReadInfo = &gpReadInfo[cid];
    int error;

    if (streamingInitialized)
    {
        if (pReadInfo->loading)
            return CDSTREAM_STATUS_READING;

        if (pReadInfo->size)
            return CDSTREAM_STATUS_QUEUED;

        if (pReadInfo->error)
        {
            error = pReadInfo->error;
            pReadInfo->error = 0;
            return error;
        }
    }
    else if (overlappedIO)
    {
        return WaitForSingleObjectEx(pReadInfo->hImgFile, 0, TRUE) != WAIT_OBJECT_0 ? CDSTREAM_STATUS_READING : 0;
    }

    return 0;
}

int CdStreamGetLastPosn()
{
    return lastPosnRead;
}

// Equivalent: three differences: the original pushes GetOverlappedResult's TRUE as `68 01 00 00 00` (cl gives `6a 01`), its last
// `xor eax, eax` is `31 c0` (cl gives `33 c0`, and it's the only `31 c0` in the binary), and it computes the channel's
// address as `lea esi, [ecx + eax]` (base first) where this gives `lea esi, [eax + ecx]`. The first two look like a
// site patched in the binary, which cl can't reproduce.
// Wait for the channel's read to finish (the stream thread posts its semaphore when sync is set) and return its
// error
int CdStreamSync(int cid)
{
    volatile CdStreamReadInfo *pReadInfo = &gpReadInfo[cid];

    if (streamingInitialized)
    {
        // Fix from SilentPatch (MIT, by Silent): the size's test and sync's set under the thread's lock (above)
        EnterCriticalSection(&cdStreamSyncLock);
        if (pReadInfo->size)
        {
            pReadInfo->sync = true;
            LeaveCriticalSection(&cdStreamSyncLock);
            WaitForSingleObject(pReadInfo->semaphore, INFINITE);
            EnterCriticalSection(&cdStreamSyncLock);
        }

        pReadInfo->loading = false;
        LeaveCriticalSection(&cdStreamSyncLock);
        return pReadInfo->error;
    }

    if (overlappedIO && pReadInfo->hImgFile)
    {
        DWORD BytesRead;

        return GetOverlappedResult(pReadInfo->hImgFile, &gpReadInfo[cid].field_1c, &BytesRead, TRUE) == TRUE
                   ? 0
                   : CDSTREAM_STATUS_READ_ERROR;
    }

    return 0;
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002  // Windows 10 1803's flag, for an older SDK's headers
#endif

// The streaming loop's bounded wait (#5706, CdStream.h): not PC's. It waits as CdStreamSync does, on the channel's
// semaphore with sync set under cdStreamSyncLock, and also on a timer, so it ends when the read does or when the time
// is up. The stream thread never waits for the main thread, so this can't deadlock with it, and the time limit holds
// however slow the disk is: the read goes on, and a later CdStreamGetStatus or CdStreamSync takes it. A wait that
// times out clears sync under the lock, so the thread won't post for it later; if the thread posted between the timer
// and the lock, that post is taken here, so the semaphore stays at 0 for the next CdStreamSync. The timer is a
// high-resolution one (Windows 10 1803 and later), since WaitForSingleObject's own timeout goes by the scheduler's
// tick, up to 15.6 ms; without one, the wait polls the channel, yielding the processor, until the time is up
int CdStreamWait(int cid, unsigned int microseconds)
{
    static HANDLE timer;
    static bool timerTried;
    volatile CdStreamReadInfo *pReadInfo = &gpReadInfo[cid];
    LARGE_INTEGER due;
    HANDLE handles[2];
    DWORD result;

    if (!streamingInitialized)
        return 1;  // no stream thread (only while CdStreamInit tests the drive): nothing to wait on

    if (!timerTried)
    {
        timerTried = true;
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }

    due.QuadPart = -(LONGLONG)microseconds * 10;  // relative, in 100 ns
    if (timer == NULL || !SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE))
    {
        LARGE_INTEGER frequency, start, now;

        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&start);
        while (pReadInfo->size)
        {
            QueryPerformanceCounter(&now);
            if ((now.QuadPart - start.QuadPart) * 1000000 / frequency.QuadPart >= microseconds)
                return 0;
            SwitchToThread();
        }
        return 1;
    }

    EnterCriticalSection(&cdStreamSyncLock);
    if (pReadInfo->size == 0)
    {
        LeaveCriticalSection(&cdStreamSyncLock);
        CancelWaitableTimer(timer);
        return 1;
    }
    pReadInfo->sync = true;
    LeaveCriticalSection(&cdStreamSyncLock);

    handles[0] = pReadInfo->semaphore;
    handles[1] = timer;
    // the timeout is only a guard should the timer never fire: the timer ends the wait
    result = WaitForMultipleObjects(2, handles, FALSE, microseconds / 1000 + 20);

    EnterCriticalSection(&cdStreamSyncLock);
    if (result != WAIT_OBJECT_0)
    {
        if (pReadInfo->size)
        {
            pReadInfo->sync = false;
            LeaveCriticalSection(&cdStreamSyncLock);
            CancelWaitableTimer(timer);
            return 0;
        }
        WaitForSingleObject(pReadInfo->semaphore, 0);
    }
    LeaveCriticalSection(&cdStreamSyncLock);
    CancelWaitableTimer(timer);
    return 1;
}

void AddToQueue(Queue *pQ, int value)
{
    pQ->pMem[pQ->last] = value;
    pQ->last = (pQ->last + 1) % pQ->size;
}

int GetFirstInQueue(Queue *pQ)
{
    int value;

    if (pQ->first == pQ->last)
        return -1;

    value = pQ->pMem[pQ->first];
    return value;
}

// not in Android's source: the last value queued
// real name unknown: named from what it does, after Android's GetFirstInQueue (was sub_406520)
int GetLastInQueue(Queue *pQ)
{
    int i;

    if (pQ->first == pQ->last)
        return -1;

    i = pQ->last - 1;
    if (i == -1)
        i = pQ->size - 1;

    return pQ->pMem[i];
}

void RemoveFirstInQueue(Queue *pQ)
{
    if (pQ->first == pQ->last)
        return;

    pQ->first = (pQ->first + 1) % pQ->size;
}

// Ours (#5711): whether a read of `wanted` bytes that read `got` is whole. One that ends inside its last sector is: a
// tool may not pad an image's last file to a whole sector, which PC read; the rest of that sector is zeroed. Shorter
// is an error (the Linux port's cdstream checks the same)
static BOOL FullRead(void *pBuffer, DWORD got, DWORD wanted)
{
    if (got >= wanted)
        return TRUE;
    if (wanted - got >= CDSTREAM_SECTOR_SIZE)
        return FALSE;
    memset((char *)pBuffer + got, 0, wanted - got);
    return TRUE;
}

DWORD WINAPI CdStreamThread(LPVOID data)
{
    volatile CdStreamReadInfo *pReadInfo;
    DWORD BytesRead;
    DWORD BytesTransferred;
    int32 i;

    while (true)
    {
        WaitForSingleObject(cdSemaphore, INFINITE);

        i = GetFirstInQueue(&gChannelRequestQ);
        pReadInfo = &gpReadInfo[i];
        // Android writes pReadInfo->loading. The original indexes gpReadInfo[i] a second time before the first call
        // (#675): the commute log shows the address as a common subexpression (tv198) that pReadInfo is copied from,
        // which is what computes the offset in a scratch register before loading gpReadInfo. The second indexing here
        // or in the error test below gives the same code (CdStreamRead also indexes gpReadInfo[cid] directly)
        gpReadInfo[i].loading = true;

        if (pReadInfo->error == 0)
        {
            // Fix (#5713): the offset in 64 bits, so images over 4 GB (overlapped) and 2 GB (SetFilePointer) read the
            // right place. PC's 32-bit `posn * 2048` wrapped at 4 GB, the overlapped OffsetHigh stayed 0, and
            // SetFilePointer took the offset as a signed 32-bit number: zeros or another sector's data, with no error
            ULONGLONG offset = (ULONGLONG)pReadInfo->posn * CDSTREAM_SECTOR_SIZE;
            DWORD bytes = pReadInfo->size * CDSTREAM_SECTOR_SIZE;

            if (overlappedIO)
            {
                pReadInfo->field_1c.Offset = (DWORD)offset;
                pReadInfo->field_1c.OffsetHigh = (DWORD)(offset >> 32);
                // Fix (#5711): a short read (the file ends inside the entry: a truncated image) is an error, as a
                // failed one is (FullRead). PC took it as read, and the conversion was given the buffer's stale data.
                // A read that ended at once has its count from GetOverlappedResult too
                if (ReadFile(pReadInfo->hImgFile, pReadInfo->pBuffer, bytes, NULL,
                             (LPOVERLAPPED)&pReadInfo->field_1c) == TRUE ||
                    GetLastError() == ERROR_IO_PENDING)
                    pReadInfo->error = GetOverlappedResult(pReadInfo->hImgFile, (LPOVERLAPPED)&pReadInfo->field_1c,
                                                           &BytesTransferred, TRUE) == TRUE &&
                                               FullRead(pReadInfo->pBuffer, BytesTransferred, bytes)
                                           ? 0
                                           : CDSTREAM_STATUS_READ_ERROR;
                else
                    pReadInfo->error = CDSTREAM_STATUS_READ_ERROR;
            }
            else
            {
                LARGE_INTEGER position;

                position.QuadPart = (LONGLONG)offset;
                // Fix (#5711, #5713): SetFilePointerEx's 64 bits (above), and a seek that fails or a short read is an
                // error
                pReadInfo->error = SetFilePointerEx(pReadInfo->hImgFile, position, NULL, FILE_BEGIN) &&
                                           ReadFile(pReadInfo->hImgFile, pReadInfo->pBuffer, bytes, &BytesRead, NULL) &&
                                           FullRead(pReadInfo->pBuffer, BytesRead, bytes)
                                       ? 0
                                       : CDSTREAM_STATUS_READ_ERROR;
            }
        }

        RemoveFirstInQueue(&gChannelRequestQ);

        // Fix from SilentPatch (MIT, by Silent): the size's clear and sync's test under CdStreamSync's lock (above)
        EnterCriticalSection(&cdStreamSyncLock);
        pReadInfo->size = 0;
        if (pReadInfo->sync)
            ReleaseSemaphore(pReadInfo->semaphore, 1, NULL);
        pReadInfo->loading = false;
        LeaveCriticalSection(&cdStreamSyncLock);
    }
}

void CdStreamRemoveImages()
{
    {
        int i;

        for (i = 0; i < gNumChannels; i++)
            CdStreamSync(i);
    }

    {
        int i;

        for (i = 0; i < openStreamCount; i++)
        {
            SetLastError(0);
            if (gImgHandleArray[i])
                CloseHandle(gImgHandleArray[i]);
            gImgHandleArray[i] = NULL;
            gCdImageNames[i][0] = '\0';
        }
    }

    openStreamCount = 0;
}

void CdStreamSuspend()
{
    int i;

    for (i = 0; i < openStreamCount; i++)
    {
        SetLastError(0);
        if (gImgHandleArray[i])
            CloseHandle(gImgHandleArray[i]);
    }
}

void CdStreamResume()
{
    int i;

    for (i = 0; i < openStreamCount; i++)
    {
        SetLastError(0);
        if (gCdImageNames[i][0])
            gImgHandleArray[i] = CreateFileA(gCdImageNames[i], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                                             streamCreateFlags | FILE_FLAG_RANDOM_ACCESS | FILE_ATTRIBUTE_READONLY,
                                             NULL);
    }
}

// Equivalent: the original's first `je` out of the unrolled search (to the code after the loop, 0x76 bytes on) is the near form,
// `0f 84`, where cl gives the short `74` it fits in; everything else is the same. The loop written as a for with a
// break, with the test in its condition, as a while, or with a goto all give the short jump, and so do /Os, /Ox, /G5,
// /G6 and /d2inlS100 (/Os changes more).
int CdStreamOpen(const char *pFilename, bool bUseHardDrive)
{
    int i;

    for (i = 0; i < MAX_CDIMAGES; i++)
    {
        if (gImgHandleArray[i] == NULL)
            break;
    }

    // Fix (#5713): with all MAX_CDIMAGES slots in use PC wrote the handle past the end of gImgHandleArray (over
    // cdThread, smeas2's ASan run); now that is a failure. A failure returns -1 (CdStream.h), where PC returned 0, the
    // first image's handle, so the failed image's reads went to another one
    if (i == MAX_CDIMAGES)
        return -1;

    SetLastError(0);
    gImgHandleArray[i] = CreateFileA(pFilename, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                                     streamCreateFlags | FILE_FLAG_RANDOM_ACCESS | FILE_ATTRIBUTE_READONLY, NULL);

    // Fix (#5711): the slot is left free. PC kept INVALID_HANDLE_VALUE in it, which is also the process's own
    // pseudo-handle: CdStreamSync's GetOverlappedResult then waited on the process itself, so a missing gta3.img hung
    // CdStreamInit for good at 0% CPU
    if (gImgHandleArray[i] == INVALID_HANDLE_VALUE)
    {
        gImgHandleArray[i] = NULL;
        return -1;
    }

    strcpy(gCdImageNames[i], pFilename);

    // the handle is the image's index in the top 8 bits of a stream position
    return i << CDSTREAM_IMAGE_SHIFT;
}

bool CdStreamClose(int32 image)
{
    int32 i = image >> CDSTREAM_IMAGE_SHIFT;

    if (gImgHandleArray[i] == NULL)
        return false;

    SetLastError(0);
    CloseHandle(gImgHandleArray[i]);
    gImgHandleArray[i] = NULL;
    gCdImageNames[i][0] = '\0';

    return true;
}

void CdStreamInitThread()
{
    SetLastError(0);
    InitializeCriticalSection(&cdStreamSyncLock);  // CdStreamSync's and the thread's (above)

    {
        int i;

        for (i = 0; i < gNumChannels; i++)
        {
            gpReadInfo[i].semaphore = CreateSemaphoreA(NULL, 0, 2, NULL);
            if (gpReadInfo[i].semaphore == NULL)
            {
                printf("%s: failed to create sync semaphore\n", "cdvd_stream");
                return;
            }
        }
    }

    gChannelRequestQ.pMem = (int *)LocalAlloc(LMEM_ZEROINIT, sizeof(int) * (gNumChannels + 1));
    gChannelRequestQ.first = 0;
    gChannelRequestQ.last = 0;
    gChannelRequestQ.size = gNumChannels + 1;

    // Fix from SilentPatch (MIT, by Silent): the stream semaphore has no name. PC named it "CdStream", as GTA III and
    // Vice City name theirs, and a named semaphore is one object for every process that creates it: with two of the
    // games running, each one's stream thread took the other's posts, and a read that lost its post never started,
    // so the game froze on a load
    cdSemaphore = CreateSemaphoreA(NULL, 0, 5, NULL);
    if (cdSemaphore == NULL)
    {
        printf("%s: failed to create stream semaphore\n", "cdvd_stream");
        return;
    }

    cdThread = CreateThread(NULL, 0x10000, CdStreamThread, NULL, CREATE_SUSPENDED, &streamingThreadId);
    if (cdThread == NULL)
    {
        printf("%s: failed to create streaming thread\n", "cdvd_stream");
        return;
    }

    SetThreadPriority(cdThread, GetThreadPriority(GetCurrentThread()));
    ResumeThread(cdThread);
}

// Equivalent: two `lea`s have their registers the other way round: the original computes the channel's address as
// `lea edi, [ebp + eax]` (offset first, so with a zero byte of displacement) and posn + size as `lea ecx, [ebx + esi]`,
// where this gives `[eax + ebp]` and `[esi + ebx]`, and its overlapped branch's `[ebp + eax + 0x1c]` likewise. The
// byte this saves turns the original's near `je`s into short ones. Swapping the operands, a non-volatile pointer, the
// offset or the parameter in a local, and the statements in another order didn't change them.
// Queue a read on channel cid. posn holds the image (the CdStreamOpen handle) in its top 8 bits and the start
// sector in the low 24; posn and size count CDSTREAM_SECTOR_SIZE-byte sectors. Returns 0 if the channel is still busy
int CdStreamRead(int cid, void *pBuffer, unsigned int posn, unsigned int size)
{
    volatile CdStreamReadInfo *pReadInfo = &gpReadInfo[cid];

    lastPosnRead = posn + size;

    // Ours (#5713): a position whose image isn't a slot (CdStreamOpen's -1 kept as a handle) reads nothing: no handle
    HANDLE hFile = (posn >> CDSTREAM_IMAGE_SHIFT) < MAX_CDIMAGES ? gImgHandleArray[posn >> CDSTREAM_IMAGE_SHIFT] : NULL;
    posn &= CDSTREAM_SECTOR_MASK;

    pReadInfo->hImgFile = hFile;

    SetLastError(0);

    if (streamingInitialized)
    {
        if (pReadInfo->size || pReadInfo->loading)
            return 0;

        pReadInfo->error = 0;
        pReadInfo->posn = posn;
        pReadInfo->size = size;
        pReadInfo->pBuffer = pBuffer;
        pReadInfo->sync = false;

        AddToQueue(&gChannelRequestQ, cid);

        if (!ReleaseSemaphore(cdSemaphore, 1, NULL))
            printf("Signal Sema Error\n");

        return 1;
    }

    if (overlappedIO)
    {
        // Fix (#5713): the offset in 64 bits (CdStreamThread's note)
        gpReadInfo[cid].field_1c.Offset = (DWORD)((ULONGLONG)posn * CDSTREAM_SECTOR_SIZE);
        gpReadInfo[cid].field_1c.OffsetHigh = (DWORD)(((ULONGLONG)posn * CDSTREAM_SECTOR_SIZE) >> 32);
        if (ReadFile(hFile, pBuffer, size * CDSTREAM_SECTOR_SIZE, NULL, &gpReadInfo[cid].field_1c) ||
            GetLastError() == ERROR_IO_PENDING)
            return 1;
        return 0;
    }

    {
        DWORD BytesRead;
        LARGE_INTEGER position;

        // Fix (#5711, #5713): the offset in 64 bits, and a short read fails (CdStreamThread's notes)
        position.QuadPart = (LONGLONG)posn * CDSTREAM_SECTOR_SIZE;
        return SetFilePointerEx(hFile, position, NULL, FILE_BEGIN) &&
               ReadFile(hFile, pBuffer, size * CDSTREAM_SECTOR_SIZE, &BytesRead, NULL) &&
               FullRead(pBuffer, BytesRead, size * CDSTREAM_SECTOR_SIZE);
    }
}

void CdStreamInit(int numChannels)
{
    char *pTempBuffer;
    int rt;
    DWORD SectorsPerCluster, BytesPerSector, NumberOfFreeClusters, TotalNumberOfClusters;

    {
        int i;

        for (i = 0; i < MAX_CDIMAGES; i++)
        {
            gImgHandleArray[i] = NULL;
            gCdImageNames[i][0] = '\0';
        }
    }

    GetDiskFreeSpaceA(NULL, &SectorsPerCluster, &BytesPerSector, &NumberOfFreeClusters, &TotalNumberOfClusters);

    // Fix (#5713, #5705): the images are read through the OS file cache. PC set FILE_FLAG_NO_BUFFERING whenever the
    // disk's sector size was 2048 or less (almost every disk; 4 KB-sector disks already read buffered), so every
    // reload of an evicted model went to the disk even with the file in the cache: in a 5-minute flight 67% of the
    // model reads were such reloads, and a replay of them took about 11 times as long as through the cache (on an
    // SSD; far more on a hard disk). The flag also needs sector-aligned buffers, which the audio bank loader's plain
    // malloc doesn't promise. The reads stay whole sectors at sector offsets, and the ports' pread is cached too.
    streamCreateFlags = 0;

    overlappedIO = TRUE;
    streamCreateFlags |= FILE_FLAG_OVERLAPPED;
    streamingInitialized = FALSE;

    pTempBuffer = (char *)CMemoryMgr::MallocAlign(CDSTREAM_SECTOR_SIZE, BytesPerSector, 0);

    SetLastError(0);

    openStreamCount = 0;
    gNumChannels = numChannels;
    gpReadInfo = (CdStreamReadInfo *)LocalAlloc(LMEM_ZEROINIT, sizeof(CdStreamReadInfo) * numChannels);

    // Fix (#5711): a gta3.img that can't be opened is an error. PC went on with the failure, and hung (CdStreamOpen)
    if (CdStreamOpen("MODELS\\GTA3.IMG", false) == -1)
        psFatalErrorMessage("The game's image file MODELS\\GTA3.IMG can't be opened (is it missing?).\n\nCheck the "
                            "game's files (or copy them again).");
    rt = CdStreamRead(0, pTempBuffer, 0, 1);
    CdStreamRemoveImages();

    // The store in both arms is the original's: the two copies are only joined after register allocation (`merge
    // hoisted`), and the rt == 1 arm is a block pTempBuffer lives through, which gives rt esi and pTempBuffer edi.
    if (rt == 1)
    {
        streamingInitialized = TRUE;
    }
    else
    {
        streamingInitialized = TRUE;
        overlappedIO = FALSE;
        streamCreateFlags &= ~FILE_FLAG_OVERLAPPED;
    }

    CdStreamInitThread();
    CMemoryMgr::FreeAlign(pTempBuffer);
}
