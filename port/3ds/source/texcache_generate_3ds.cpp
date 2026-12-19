// Console texture cache generation driver with background I/O and workers:
// - before the game: plan, keep finished entries, fill the rest
// - one I/O thread reads and commits; workers only encode
// - the main thread draws progress and watches for exit

#include "texcache_generate.h"

#include <3ds.h>

#include <dirent.h>
#include <errno.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "paths_3ds.h"
#include "progress_screen_3ds.h"
#include "suspend_3ds.h"
#include "texcache_generate_3ds.h"
#include "threads_3ds.h"

namespace {

const char DATA_DIRECTORY[] = "sdmc:/3ds/gtasa";
const char CACHE_DIRECTORY[] = "sdmc:/3ds/gtasa/texcache";
const char CACHE_PATH[] = "sdmc:/3ds/gtasa/texcache/textures.cache";
const char TEMPORARY_PATH[] = "sdmc:/3ds/gtasa/texcache/textures.cache.tmp";
// Test switch: cache in user/, sources listed inside
const char TEST_MARKER[] = "sdmc:/3ds/gtasa/user/texcache-test";
const char TEST_CACHE_PATH[] = "sdmc:/3ds/gtasa/user/textures.cache";
const char TEST_TEMPORARY_PATH[] = "sdmc:/3ds/gtasa/user/textures.cache.tmp";
// Appended, never rotated: the rate after a session
const char CARD_LOG[] = "sdmc:/3ds/gtasa/user/texcache.log";
// ETC1 encoder preset used during console cache generation.
const int ENCODER = TexCache::ENCODER_MEDIUM;
// Core 2, core 0, and core 1 behind a switch
const int WORKERS = 3;
const int WORKER_CORES[WORKERS] = {2, 0, 1};
// Entries in flight: one per worker, two read ahead
const int WORK_SLOTS = WORKERS + 2;
// Measured use is logged
const size_t STACK_BYTES = 32 * 1024;
// Core 0: I/O above main, worker below
const s32 IO_PRIORITY = 0x2f;
// Application share of core 1 for its worker
const u32 CORE1_LIMIT = 80;
const u64 DRAW_MS = 300;
// A message about a file left as is
const u64 FOREIGN_MESSAGE_MS = 10000;
const u64 LOG_MS = 60000;
const s64 POLL_NS = 100 * 1000 * 1000LL;
// Free space: native output against source, and margin
const uint64_t OUTPUT_PER_SOURCE_NUM = 5;
const uint64_t OUTPUT_PER_SOURCE_DEN = 4;
const uint64_t SPACE_MARGIN = 16 * 1024 * 1024;

enum WorkState {
    WORK_FREE,
    WORK_READING,
    WORK_READY,
    WORK_CONVERTING,
    WORK_CONVERTED,
    WORK_COMMITTING,
};

struct WorkSlot {
    int state;
    uint64_t sourceBytes;
    TexCache::GenerateWork work;
};

struct Progress {
    unsigned dictionaries;
    unsigned textures;
    unsigned unsupported;
    uint64_t pixels;
    uint64_t sourceBytes;
    uint64_t convertedSourceBytes;
    uint64_t cacheBytes;
    // Stage times, for the limiting stage
    u64 readTicks;
    u64 writeTicks;
    u64 ioWaitTicks;
    u64 convertTicks[WORKERS];
    u64 waitTicks[WORKERS];
};

struct Runner {
    Thread thread;
    Handle handle;
    int core;
    s32 priority;
    volatile bool finished;
    size_t stackUsed;
    PortWorkerStackWatermark watermark;
};

TexCache::CacheGenerator *generator;
// Guards the slots, progress and flags below
LightLock lock;
CondVar changed;
CondVar idle;
WorkSlot slots[WORK_SLOTS];
bool readDone;
volatile bool stopRequested;
bool suspendRequested;
bool ioBusy;
int workersBusy;
volatile bool generationActive;
int failure;
Progress progress;
Runner ioThread;
Runner workers[WORKERS];
int testMode = -1;

void ResetSlots()
{
    for (int i = 0; i < WORK_SLOTS; i++) {
        slots[i].state = WORK_FREE;
        slots[i].sourceBytes = 0;
        slots[i].work.index = 0;
        slots[i].work.input.Release();
        slots[i].work.native.Release();
        slots[i].work.sourceHash = 0;
        slots[i].work.status = TexCache::OK;
        slots[i].work.textures = 0;
        memset(&slots[i].work.stats, 0, sizeof(slots[i].work.stats));
    }
}

bool TestMode()
{
    if (testMode < 0)
        testMode = PortTestTexCacheRequested() ? 1 : 0;
    return testMode == 1;
}

u64 TicksToMs(u64 ticks)
{
    return ticks / (SYSCLOCK_ARM11 / 1000);
}

// headless.log, and the card log with the date
void Report(const char *event, const char *detail)
{
    PortDiagEvent(event, detail);
    FILE *file = fopen(CARD_LOG, "a");
    if (!file)
        return;
    time_t now = time(NULL);
    struct tm *local = gmtime(&now);
    char stamp[24] = "";
    if (local)
        strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", local);
    fprintf(file, "%s %s: %s\n", stamp, event, detail);
    fclose(file);
}

int FindSlot(int state)
{
    for (int i = 0; i < WORK_SLOTS; i++)
        if (slots[i].state == state)
            return i;
    return -1;
}

bool InFlight()
{
    for (int i = 0; i < WORK_SLOTS; i++)
        if (slots[i].state != WORK_FREE)
            return true;
    return false;
}

// Under the lock: one committed entry's counts
void Account(const WorkSlot &slot)
{
    const TexCache::GenerateItem &item = generator->Item(slot.work.index);
    bool converted = item.action == TexCache::GENERATE_CONVERT;
    progress.dictionaries++;
    progress.textures += slot.work.textures;
    progress.unsupported += slot.work.status != TexCache::OK;
    progress.pixels += slot.work.stats.pixels;
    progress.sourceBytes += slot.sourceBytes;
    if (converted)
        progress.convertedSourceBytes += (uint64_t)item.slot.sourceSectors * TexCache::SECTOR_BYTES;
    progress.cacheBytes += (uint64_t)item.slot.nativeSectors * TexCache::SECTOR_BYTES;
}

// Reads ahead and commits; the only caller of Next, Read, Commit
void IoMain(void *)
{
    LightLock_Lock(&lock);
    while (!__atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE) && !failure) {
        if (suspendRequested) {
            CondVar_Wait(&changed, &lock);
            continue;
        }
        // Commits first: they free a slot
        int i = FindSlot(WORK_CONVERTED);
        if (i >= 0) {
            WorkSlot &slot = slots[i];
            slot.state = WORK_COMMITTING;
            ioBusy = true;
            LightLock_Unlock(&lock);
            u64 start = svcGetSystemTick();
            int status = generator->Commit(&slot.work);
            u64 ticks = svcGetSystemTick() - start;
            slot.work.input.Release();
            slot.work.native.Release();
            LightLock_Lock(&lock);
            ioBusy = false;
            progress.writeTicks += ticks;
            if (status != TexCache::OK)
                failure = status;
            else if (slot.work.status == TexCache::STATUS_RETRY)
                readDone = false;
            else
                Account(slot);
            slot.state = WORK_FREE;
            CondVar_Broadcast(&changed);
            CondVar_Broadcast(&idle);
            continue;
        }
        i = readDone ? -1 : FindSlot(WORK_FREE);
        if (i >= 0) {
            WorkSlot &slot = slots[i];
            uint32_t index = 0;
            if (!generator->Next(&index)) {
                readDone = true;
                continue;
            }
            slot.state = WORK_READING;
            slot.work.index = index;
            memset(&slot.work.stats, 0, sizeof(slot.work.stats));
            ioBusy = true;
            LightLock_Unlock(&lock);
            u64 start = svcGetSystemTick();
            int status = generator->Read(&slot.work);
            u64 ticks = svcGetSystemTick() - start;
            LightLock_Lock(&lock);
            ioBusy = false;
            progress.readTicks += ticks;
            slot.sourceBytes = slot.work.input.Size();
            slot.state = status == TexCache::OK ? WORK_READY : WORK_FREE;
            if (status != TexCache::OK)
                failure = status;
            CondVar_Broadcast(&changed);
            CondVar_Broadcast(&idle);
            continue;
        }
        if (readDone && !InFlight())
            break;
        u64 start = svcGetSystemTick();
        CondVar_Wait(&changed, &lock);
        progress.ioWaitTicks += svcGetSystemTick() - start;
    }
    ioThread.stackUsed = PortMemoryWorkerStackLeave(&ioThread.watermark);
    __atomic_store_n(&ioThread.finished, true, __ATOMIC_RELEASE);
    CondVar_Broadcast(&changed);
    CondVar_Broadcast(&idle);
    LightLock_Unlock(&lock);
}

// Converts read entries; no file access
void WorkerMain(void *argument)
{
    int index = (int)(intptr_t)argument;
    Runner &self = workers[index];
    LightLock_Lock(&lock);
    // The I/O thread may requeue until it ends
    while (!__atomic_load_n(&stopRequested, __ATOMIC_ACQUIRE) && !failure &&
           !__atomic_load_n(&ioThread.finished, __ATOMIC_ACQUIRE)) {
        if (suspendRequested) {
            CondVar_Wait(&changed, &lock);
            continue;
        }
        int i = FindSlot(WORK_READY);
        if (i < 0) {
            u64 start = svcGetSystemTick();
            CondVar_Wait(&changed, &lock);
            progress.waitTicks[index] += svcGetSystemTick() - start;
            continue;
        }
        WorkSlot &slot = slots[i];
        slot.state = WORK_CONVERTING;
        workersBusy++;
        LightLock_Unlock(&lock);
        u64 start = svcGetSystemTick();
        generator->Convert(&slot.work);
        u64 ticks = svcGetSystemTick() - start;
        LightLock_Lock(&lock);
        workersBusy--;
        progress.convertTicks[index] += ticks;
        slot.state = WORK_CONVERTED;
        CondVar_Broadcast(&changed);
        if (workersBusy == 0)
            CondVar_Broadcast(&idle);
    }
    LightLock_Unlock(&lock);
    self.stackUsed = PortMemoryWorkerStackLeave(&self.watermark);
    __atomic_store_n(&self.finished, true, __ATOMIC_RELEASE);
}

void FormatDuration(char *text, size_t size, u64 seconds)
{
    if (seconds >= 3600)
        snprintf(text, size, "%lu h %02lu min", (unsigned long)(seconds / 3600), (unsigned long)(seconds / 60 % 60));
    else
        snprintf(text, size, "%lu min %02lu s", (unsigned long)(seconds / 60), (unsigned long)(seconds % 60));
}

struct Totals {
    unsigned dictionaries;
    unsigned textures;
    uint64_t sourceBytes;
};

struct Rates {
    double seconds;
    double texturesPerSecond;
    double megapixelsPerSecond;
    double readPerSecond;
    double writtenPerSecond;
    double remainingSeconds;
    double fraction;
};

Rates ComputeRates(const Progress &now, const Totals &totals, u64 startMs)
{
    Rates rates;
    memset(&rates, 0, sizeof(rates));
    rates.remainingSeconds = -1;
    rates.fraction = totals.sourceBytes ? (double)now.convertedSourceBytes / totals.sourceBytes
                     : totals.dictionaries ? (double)now.dictionaries / totals.dictionaries
                                           : 0;
    rates.seconds = (osGetTime() - startMs) / 1000.0;
    if (rates.seconds <= 0)
        return rates;
    rates.texturesPerSecond = now.textures / rates.seconds;
    rates.megapixelsPerSecond = now.pixels / 1e6 / rates.seconds;
    rates.readPerSecond = now.sourceBytes / rates.seconds;
    rates.writtenPerSecond = now.cacheBytes / rates.seconds;
    // From the source bytes still to convert
    double perSecond = now.convertedSourceBytes / rates.seconds;
    if (rates.seconds >= 10 && now.convertedSourceBytes >= 1024 * 1024 && perSecond > 0 &&
        totals.sourceBytes >= now.convertedSourceBytes)
        rates.remainingSeconds = (totals.sourceBytes - now.convertedSourceBytes) / perSecond;
    return rates;
}

struct Stages {
    u64 readMs, writeMs, ioIdleMs;
    unsigned ioBusy, encoderBusy, workersWaiting;
    const char *limit;
};

// Workers waiting for reads: the card limits
Stages ComputeStages(const Progress &now, double seconds)
{
    Stages stages;
    u64 elapsedMs = (u64)(seconds * 1000);
    u64 convertMs = 0, waitMs = 0;
    int running = 0;
    for (int i = 0; i < WORKERS; i++) {
        if (workers[i].core < 0)
            continue;
        convertMs += TicksToMs(now.convertTicks[i]);
        waitMs += TicksToMs(now.waitTicks[i]);
        running++;
    }
    stages.readMs = TicksToMs(now.readTicks);
    stages.writeMs = TicksToMs(now.writeTicks);
    stages.ioIdleMs = TicksToMs(now.ioWaitTicks);
    stages.ioBusy = elapsedMs ? (unsigned)((stages.readMs + stages.writeMs) * 100 / elapsedMs) : 0;
    stages.encoderBusy = elapsedMs && running ? (unsigned)(convertMs * 100 / (elapsedMs * running)) : 0;
    stages.workersWaiting = elapsedMs && running ? (unsigned)(waitMs * 100 / (elapsedMs * running)) : 0;
    stages.limit = stages.workersWaiting > 10 ? "card" : "encoder";
    return stages;
}

void Draw(const Progress &now, const Totals &totals, const Rates &rates, bool counting)
{
    char textures[48], dictionaries[48], elapsed[48], eta[48], duration[24];
    if (counting)
        snprintf(textures, sizeof(textures), "%u found", totals.textures);
    else
        snprintf(textures, sizeof(textures), "%u / %u", now.textures, totals.textures);
    snprintf(dictionaries, sizeof(dictionaries), "%u / %u", now.dictionaries, totals.dictionaries);
    FormatDuration(duration, sizeof(duration), (u64)rates.seconds);
    snprintf(elapsed, sizeof(elapsed), "%s", duration);
    if (counting) {
        snprintf(eta, sizeof(eta), "Counting...");
    } else if (rates.remainingSeconds < 0) {
        snprintf(eta, sizeof(eta), "Estimating...");
    } else {
        FormatDuration(duration, sizeof(duration), (u64)rates.remainingSeconds);
        snprintf(eta, sizeof(eta), "About %s", duration);
    }

    const PortProgressRow rows[] = {
        {"TEXTURES:", textures},
        {"DICTS:", dictionaries},
        {"ELAPSED:", elapsed},
        {"ETA:", eta},
    };

    // Populate top-screen progress card with texture conversion status.
    PortProgressState state;
    memset(&state, 0, sizeof(state));
    state.title = "Preparing Textures";
    state.subtitle = "Converting PC textures for 3DS (first launch only).";
    state.fraction = counting ? -1.0f : (float)rates.fraction;
    state.rows = rows;
    state.rowCount = (int)(sizeof(rows) / sizeof(rows[0]));
    state.footer = "Keep console charged. Progress resumes on next launch.";
    PortProgressScreenRender(state);
}

// Rates, for the screen's figures and measure.log
void RateLine(char *text, size_t size, const char *state, const Progress &now, const Rates &rates, const char *cores,
              size_t peakHeap)
{
    snprintf(text, size,
             "%s dictionaries=%u textures=%u unsupported=%u Mpx=%.1f inMB=%.1f outMB=%.1f s=%.1f tex/s=%.2f "
             "Mpx/s=%.3f inMB/s=%.3f outMB/s=%.3f encoder=%s cores=%s peakHeapKB=%u",
             state, now.dictionaries, now.textures, now.unsupported, now.pixels / 1e6, now.sourceBytes / 1e6,
             now.cacheBytes / 1e6, rates.seconds, rates.texturesPerSecond, rates.megapixelsPerSecond,
             rates.readPerSecond / 1e6, rates.writtenPerSecond / 1e6, TexCache::EncoderName(ENCODER), cores,
             (unsigned)(peakHeap / 1024));
}

// Painted stack scanned; the end value once ended
unsigned StackUsed(Runner &runner)
{
    if (runner.core < 0 && &runner != &ioThread)
        return 0;
    return (unsigned)(__atomic_load_n(&runner.finished, __ATOMIC_ACQUIRE)
                          ? runner.stackUsed
                          : PortMemoryWorkerStackLeave(&runner.watermark));
}

// Stage times and shares, worker by worker
void StageLine(char *text, size_t size, const Progress &now, double seconds)
{
    Stages stages = ComputeStages(now, seconds);
    snprintf(text, size,
             "readMs=%llu writeMs=%llu ioIdleMs=%llu convertMs=%llu,%llu,%llu waitMs=%llu,%llu,%llu ioBusy=%u%% "
             "encoderBusy=%u%% workersWaiting=%u%% limit=%s stackB=%u,%u,%u,%u",
             (unsigned long long)stages.readMs, (unsigned long long)stages.writeMs,
             (unsigned long long)stages.ioIdleMs, (unsigned long long)TicksToMs(now.convertTicks[0]),
             (unsigned long long)TicksToMs(now.convertTicks[1]), (unsigned long long)TicksToMs(now.convertTicks[2]),
             (unsigned long long)TicksToMs(now.waitTicks[0]), (unsigned long long)TicksToMs(now.waitTicks[1]),
             (unsigned long long)TicksToMs(now.waitTicks[2]), stages.ioBusy, stages.encoderBusy,
             stages.workersWaiting, stages.limit, StackUsed(ioThread), StackUsed(workers[0]), StackUsed(workers[1]),
             StackUsed(workers[2]));
}

size_t HeapInUse()
{
    struct mallinfo info = mallinfo();
    return (size_t)info.uordblks;
}

bool StartRunner(Runner *runner, ThreadFunc entry, void *argument, int core, s32 priority)
{
    runner->thread = NULL;
    runner->handle = 0;
    runner->core = -1;
    runner->priority = priority;
    __atomic_store_n(&runner->finished, false, __ATOMIC_RELEASE);
    runner->stackUsed = 0;
    PortMemoryWorkerStackPrepare(&runner->watermark, STACK_BYTES);
    runner->thread = threadCreate(entry, argument, STACK_BYTES, priority, core, false);
    if (!runner->thread) {
        PortMemoryWorkerStackCancel(&runner->watermark);
        __atomic_store_n(&runner->finished, true, __ATOMIC_RELEASE);
        return false;
    }
    // Stored by the creator; the lock holds the thread
    runner->handle = threadGetHandle(runner->thread);
    runner->core = core;
    return true;
}

// Under the lock, so no thread passes its first wait
// - core 2 on a New 3DS, unless core0-only
// - core 1 only with texcache-core1, under a time limit
bool StartThreads(char *cores, size_t size, u32 *core1Limit, bool *core1LimitSet)
{
    s32 mainPriority = 0x30;
    svcGetThreadPriority(&mainPriority, CUR_THREAD_HANDLE);
    if (!StartRunner(&ioThread, IoMain, NULL, 0, IO_PRIORITY))
        return false;
    bool new3ds = false;
    bool core0Only = PortTestCore0Requested();
    bool allowed[WORKERS] = {R_SUCCEEDED(APT_CheckNew3DS(&new3ds)) && new3ds && !core0Only, true,
                             !core0Only && PortTestTexCacheCore1Requested()};
    *core1Limit = 0;
    *core1LimitSet = false;
    if (allowed[2]) {
        APT_GetAppCpuTimeLimit(core1Limit);
        allowed[2] = R_SUCCEEDED(APT_SetAppCpuTimeLimit(CORE1_LIMIT));
        *core1LimitSet = allowed[2];
    }
    int started = 0;
    size_t used = 0;
    cores[0] = '\0';
    for (int i = 0; i < WORKERS; i++) {
        s32 priority = WORKER_CORES[i] == 0 ? mainPriority + 1 : mainPriority;
        workers[i].core = -1;
        workers[i].priority = priority;
        __atomic_store_n(&workers[i].finished, true, __ATOMIC_RELEASE);
        if (!allowed[i] || !StartRunner(&workers[i], WorkerMain, (void *)(intptr_t)i, WORKER_CORES[i], priority))
            continue;
        used += snprintf(cores + used, size - used, "%s%d", started ? "," : "", WORKER_CORES[i]);
        if (used >= size)
            used = size - 1;
        started++;
    }
    return started > 0;
}

// After the stop or the end: the kernel's end, then the free
void FreeRunner(Runner *runner)
{
    if (!runner->thread)
        return;
    if (PortThreadFreeEnded(runner->thread, runner->handle)) {
        runner->thread = NULL;
        runner->handle = 0;
    } else {
        PortDiagEvent("texcache generate", "thread block kept");
    }
}

bool ThreadsFinished()
{
    if (!__atomic_load_n(&ioThread.finished, __ATOMIC_ACQUIRE))
        return false;
    for (int i = 0; i < WORKERS; i++)
        if (!__atomic_load_n(&workers[i].finished, __ATOMIC_ACQUIRE))
            return false;
    return true;
}

// SD archive handle kept open during initial cache planning.
FS_Archive listArchive;
bool listArchiveOpen;
// One directory read: up to this many entries
const u32 LIST_BATCH = 32;

// List SD directory entries with sizes to avoid per-file stat:
// - readdir drops the size; stat opens the file
// - false: unlisted, the plan uses readdir
bool ListWithSizes(const char *path, TexCache::ListAdd add, void *context)
{
    static const char DEVICE[] = "sdmc:";
    if (strncmp(path, DEVICE, sizeof(DEVICE) - 1) != 0)
        return false;
    // An ASCII path, or readdir
    for (const char *c = path; *c; c++)
        if ((unsigned char)*c >= 0x80)
            return false;
    if (!listArchiveOpen)
        return false;
    Handle directory;
    bool ok = R_SUCCEEDED(
        FSUSER_OpenDirectory(&directory, listArchive, fsMakePath(PATH_ASCII, path + sizeof(DEVICE) - 1)));
    bool opened = ok;
    static FS_DirectoryEntry entries[LIST_BATCH];
    while (ok) {
        u32 count = 0;
        ok = R_SUCCEEDED(FSDIR_Read(directory, &count, LIST_BATCH, entries));
        if (!ok || !count)
            break;
        for (u32 i = 0; ok && i < count; i++) {
            uint8_t name[256 * 3 + 1];
            ssize_t units = utf16_to_utf8(name, entries[i].name, sizeof(name) - 1);
            ok = units > 0 && (size_t)units < sizeof(name) - 1;
            if (!ok)
                break;
            name[units] = '\0';
            bool folder = (entries[i].attributes & FS_ATTRIBUTE_DIRECTORY) != 0;
            ok = add(context, (const char *)name, folder, entries[i].fileSize);
        }
    }
    if (opened)
        FSDIR_Close(directory);
    return ok;
}

// Test switch content: one source path a line
void ReadTestSources(TexCache::CacheGenerator *plan)
{
    FILE *file = fopen(TEST_MARKER, "rb");
    char line[128], detail[160];
    while (file && fgets(line, sizeof(line), file)) {
        size_t length = strlen(line);
        while (length && (line[length - 1] == '\n' || line[length - 1] == '\r' || line[length - 1] == ' '))
            line[--length] = '\0';
        if (!length)
            continue;
        snprintf(detail, sizeof(detail), "texcache test source %s%s", line, plan->Only(line) ? "" : " not kept");
        PortDiagEvent("test switch", detail);
    }
    if (file)
        fclose(file);
}

// Bytes the pending entries may append
uint64_t NeededBytes(const TexCache::CacheGenerator &plan)
{
    uint64_t bytes = SPACE_MARGIN;
    for (uint32_t i = 0; i < plan.ItemCount(); i++) {
        const TexCache::GenerateItem &item = plan.Item(i);
        if (item.action == TexCache::GENERATE_CONVERT)
            bytes += (uint64_t)item.slot.sourceSectors * TexCache::SECTOR_BYTES * OUTPUT_PER_SOURCE_NUM /
                     OUTPUT_PER_SOURCE_DEN;
        else if (item.action == TexCache::GENERATE_COPY)
            bytes += (uint64_t)item.copy.nativeSectors * TexCache::SECTOR_BYTES;
    }
    return bytes;
}

// Modal notice on top screen; false: exit requested
bool ShowNoSpace(uint64_t needed, uint64_t available)
{
    char line1[64], line2[64];
    snprintf(line1, sizeof(line1), "Needed: about %llu MB", (unsigned long long)(needed / 1000000));
    snprintf(line2, sizeof(line2), "Free:   %llu MB", (unsigned long long)(available / 1000000));
    const char *lines[] = {"Not enough free space on the SD card for the texture cache.",
                           "",
                           line1,
                           line2,
                           "",
                           "You can still play with slower texture loading, or free up space and relaunch."};
    return PortProgressScreenShowNotice("Not Enough Free Space", lines, (int)(sizeof(lines) / sizeof(lines[0])),
                                        "Press any button to continue", 0);
}

// A file of another maker the game cannot use
bool ShowForeign(const char *path, const char *reason)
{
    char line1[96], line2[96];
    const char *shown = strncmp(path, "sdmc:", 5) == 0 ? path + 5 : path;
    snprintf(line1, sizeof(line1), "%s", shown);
    snprintf(line2, sizeof(line2), "(%s)", reason);
    const char *lines[] = {"This texture cache was not made on this console "
                           "and was left untouched:",
                           "",
                           line1,
                           line2,
                           "",
                           "Copy it again, or delete it so this console creates its own."};
    return PortProgressScreenShowNotice("Texture Cache Notice", lines, (int)(sizeof(lines) / sizeof(lines[0])),
                                        "Press any button to start now", FOREIGN_MESSAGE_MS);
}

}  // namespace

const char *PortTexCachePath()
{
    return TestMode() ? TEST_CACHE_PATH : CACHE_PATH;
}

PortTexCachePlanResult PortTexCachePlan()
{
    u64 planStart = osGetTime();
    // Skip cache planning and generation when texcache-off switch is set.
    if (PortTestTexCacheOffRequested()) {
        PortDiagEvent("texcache generate", "texcache-off switch; not run");
        return PORT_TEXCACHE_DONE;
    }
    bool test = TestMode();
    if (test)
        PortDiagEvent("test switch", "texcache test, user/textures.cache");
    else {
        // An open costs less than a failed mkdir
        DIR *existing = opendir(CACHE_DIRECTORY);
        if (existing)
            closedir(existing);
        else
            mkdir(CACHE_DIRECTORY, 0777);
    }
    // Kept on exit: workers may still hold it
    generator = new TexCache::CacheGenerator(ENCODER, TexCache::GENERATOR_CONSOLE);
    TexCache::CacheGenerator &plan = *generator;
    if (test)
        ReadTestSources(&plan);
    plan.SetLister(ListWithSizes);
    char detail[360];
    listArchiveOpen = R_SUCCEEDED(FSUSER_OpenArchive(&listArchive, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, "")));
    bool planned = plan.Plan(DATA_DIRECTORY);
    if (listArchiveOpen)
        FSUSER_CloseArchive(listArchive);
    listArchiveOpen = false;
    u64 openStart = osGetTime();
    if (!planned) {
        Report("texcache generate", "sources unreadable; the game decodes textures");
        delete generator;
        generator = NULL;
        return PORT_TEXCACHE_DONE;
    }
    int status = plan.Open(test ? TEST_CACHE_PATH : CACHE_PATH, test ? TEST_TEMPORARY_PATH : TEMPORARY_PATH);
    u64 planMs = openStart - planStart, openMs = osGetTime() - openStart;
    if (status != TexCache::OK) {
        snprintf(detail, sizeof(detail), "cache unwritable: %s; the game decodes textures",
                 TexCache::StatusText(status));
        Report("texcache generate", detail);
        delete generator;
        generator = NULL;
        return PORT_TEXCACHE_DONE;
    }
    static const char *const targets[] = {"complete", "fill in place", "new file", "left as is"};
    snprintf(detail, sizeof(detail),
             "%u sources, %u dictionaries, %u pending (%llu source bytes), %s: %s; plan %llu ms, open %llu ms",
             (unsigned)plan.SourceCount(), (unsigned)plan.ItemCount(), (unsigned)plan.PendingCount(),
             (unsigned long long)plan.PendingSourceBytes(), targets[plan.Target()], plan.TargetReason(),
             (unsigned long long)planMs, (unsigned long long)openMs);
    // Another maker's file: never written or removed
    if (plan.Target() == TexCache::TARGET_FOREIGN) {
        if (plan.CacheUsable()) {
            // The reader uses its current entries
            PortDiagEvent("texcache plan", detail);
            plan.Finish();
            delete generator;
            generator = NULL;
            return PORT_TEXCACHE_DONE;
        }
        Report("texcache plan", detail);
        return PORT_TEXCACHE_NEEDS_UI;
    }
    // A complete cache: one headless line, nothing written
    if (!plan.PendingCount()) {
        PortDiagEvent("texcache plan", detail);
        if (plan.Finish() != TexCache::OK)
            Report("texcache generate", "rename failed");
        // Our leftover temporary file: the complete one wins
        if (plan.RemovedTemporary())
            Report("texcache generate", "removed textures.cache.tmp; the complete cache wins");
        delete generator;
        generator = NULL;
        return PORT_TEXCACHE_DONE;
    }
    Report("texcache plan", detail);
    return PORT_TEXCACHE_NEEDS_UI;
}

bool PortTexCacheRun()
{
    if (!generator)
        return true;
    TexCache::CacheGenerator &plan = *generator;
    char detail[360];

    // Unusable foreign cache: show modal notice and leave file untouched
    if (plan.Target() == TexCache::TARGET_FOREIGN) {
        PortProgressScreenBegin(true);
        bool play = ShowForeign(plan.ForeignPath(), plan.TargetReason());
        PortProgressScreenEnd();
        plan.Finish();
        delete generator;
        generator = NULL;
        if (!play)
            PortDiagEvent("exit requested", "Home");
        return play;
    }

    // Initialize ETC1 encoder lookup tables once pending entries exist.
    TexCache::Initialise();

    // Before any append: room for the output
    uint64_t needed = NeededBytes(plan), available = 0;
    FS_ArchiveResource resource;
    if (R_SUCCEEDED(FSUSER_GetSdmcArchiveResource(&resource)))
        available = (uint64_t)resource.freeClusters * resource.clusterSize;
    else
        available = needed;
    snprintf(detail, sizeof(detail), "space: %llu bytes needed, %llu free", (unsigned long long)needed,
             (unsigned long long)available);
    Report("texcache generate", detail);
    if (available < needed) {
        PortProgressScreenBegin(true);
        bool play = ShowNoSpace(needed, available);
        PortProgressScreenEnd();
        plan.Finish();
        delete generator;
        generator = NULL;
        if (!play)
            PortDiagEvent("exit requested", "Home");
        return play;
    }

    PortProgressScreenBegin(true);

    LightLock_Init(&lock);
    CondVar_Init(&changed);
    CondVar_Init(&idle);
    ResetSlots();
    memset(&progress, 0, sizeof(progress));
    readDone = false;
    __atomic_store_n(&stopRequested, false, __ATOMIC_RELEASE);
    suspendRequested = false;
    ioBusy = false;
    workersBusy = 0;
    __atomic_store_n(&generationActive, false, __ATOMIC_RELEASE);
    failure = TexCache::OK;
    size_t baseHeap = HeapInUse(), peakHeap = 0;
    u64 startMs = osGetTime();

    // Totals from each pending dictionary's head
    Totals totals;
    memset(&totals, 0, sizeof(totals));
    totals.dictionaries = plan.PendingCount();
    totals.sourceBytes = plan.PendingSourceBytes();
    char cores[16] = "-";
    Rates rates;
    memset(&rates, 0, sizeof(rates));
    rates.remainingSeconds = -1;
    // Draw initial counting frame immediately
    Draw(progress, totals, rates, true);
    u64 drawnMs = osGetTime();
    bool exitRequested = false;
    for (uint32_t i = 0; i < plan.ItemCount() && !exitRequested; i++) {
        if (plan.Item(i).action != TexCache::GENERATE_KEEP)
            totals.textures += plan.CountTextures(i);
        if (osGetTime() - drawnMs >= DRAW_MS) {
            if (!PortSuspendPumpApt()) {
                PortSuspendOnExit();
                exitRequested = true;
                break;
            }
            PortSuspendOnResumeFrame();
            Draw(progress, totals, rates, true);
            drawnMs = osGetTime();
        }
    }
    snprintf(detail, sizeof(detail), "%u dictionaries, %u textures to convert or copy; counted in %llu ms",
             totals.dictionaries, totals.textures, (unsigned long long)(osGetTime() - startMs));
    Report("texcache generate", detail);

    startMs = osGetTime();
    bool started = false;
    u32 core1Limit = 0;
    bool core1LimitSet = false;
    if (!exitRequested) {
        LightLock_Lock(&lock);
        suspendRequested = PortSuspendActive() && !PortSuspendExiting();
        started = StartThreads(cores, sizeof(cores), &core1Limit, &core1LimitSet);
        if (!started) {
            __atomic_store_n(&stopRequested, true, __ATOMIC_RELEASE);
            suspendRequested = false;
            CondVar_Broadcast(&changed);
        } else {
            __atomic_store_n(&generationActive, true, __ATOMIC_RELEASE);
        }
        LightLock_Unlock(&lock);
        // I/O thread without a worker: stopped
        if (!started) {
            FreeRunner(&ioThread);
            if (core1LimitSet && core1Limit >= 5) {
                APT_SetAppCpuTimeLimit(core1Limit);
                core1LimitSet = false;
            }
        }
        snprintf(detail, sizeof(detail),
                 "I/O thread core 0 priority 0x%lx; workers on cores %s (core 2 0x%lx, core 0 0x%lx, core 1 0x%lx "
                 "limit %u%% %s); stacks %u; encoder %s",
                 (unsigned long)ioThread.priority, cores, (unsigned long)workers[0].priority,
                 (unsigned long)workers[1].priority, (unsigned long)workers[2].priority,
                 (unsigned)CORE1_LIMIT, workers[2].core >= 0 ? "used" : "unused", (unsigned)STACK_BYTES,
                 TexCache::EncoderName(ENCODER));
        Report("texcache generate", started ? detail : "threads not started; the game decodes textures");
    }
    u64 loggedMs = startMs;
    unsigned minute = 0;
    Progress now = progress;
    if (started && !exitRequested) {
        rates = ComputeRates(now, totals, startMs);
        Draw(now, totals, rates, false);
        drawnMs = osGetTime();
    }
    while (started && !ThreadsFinished()) {
        if (!PortSuspendPumpApt()) {
            PortSuspendOnExit();
            exitRequested = true;
            break;
        }
        PortSuspendOnResumeFrame();
        LightLock_Lock(&lock);
        now = progress;
        LightLock_Unlock(&lock);
        rates = ComputeRates(now, totals, startMs);
        size_t heap = HeapInUse();
        if (heap > baseHeap && heap - baseHeap > peakHeap)
            peakHeap = heap - baseHeap;
        if (osGetTime() - drawnMs >= DRAW_MS) {
            Draw(now, totals, rates, false);
            drawnMs = osGetTime();
        }
        if (osGetTime() - loggedMs >= LOG_MS) {
            char state[24];
            snprintf(state, sizeof(state), "progress minute=%u", ++minute);
            RateLine(detail, sizeof(detail), state, now, rates, cores, peakHeap);
            Report("texcache generate", detail);
            StageLine(detail, sizeof(detail), now, rates.seconds);
            Report("texcache generate", detail);
            loggedMs = osGetTime();
        }
        svcSleepThread(POLL_NS);
    }
    if (started) {
        if (exitRequested) {
            LightLock_Lock(&lock);
            __atomic_store_n(&stopRequested, true, __ATOMIC_RELEASE);
            suspendRequested = false;
            CondVar_Broadcast(&changed);
            LightLock_Unlock(&lock);
        }
        FreeRunner(&ioThread);
        for (int i = 0; i < WORKERS; i++)
            FreeRunner(&workers[i]);
        __atomic_store_n(&generationActive, false, __ATOMIC_RELEASE);
        // Restore core 1 application share on both completion and exit.
        if (core1LimitSet && core1Limit >= 5)
            APT_SetAppCpuTimeLimit(core1Limit);
    }
    ResetSlots();
    LightLock_Lock(&lock);
    now = progress;
    LightLock_Unlock(&lock);
    rates = ComputeRates(now, totals, startMs);
    if (!exitRequested && started && !failure) {
        rates.fraction = 1.0;
        Draw(now, totals, rates, false);
    }
    int status = plan.Finish();
    const char *state = exitRequested           ? "stopped, exit requested"
                        : !started || failure   ? "stopped, failure"
                        : status != TexCache::OK ? "finished, rename failed"
                                                 : "finished";
    // The run's rate starts measure.log
    PortDiagMeasureBegin("texcache=1");
    RateLine(detail, sizeof(detail), state, now, rates, cores, peakHeap);
    Report("texcache rate", detail);
    StageLine(detail, sizeof(detail), now, rates.seconds);
    Report("texcache stages", detail);
    if (failure) {
        snprintf(detail, sizeof(detail), "stopped: %s; the rest decodes", TexCache::StatusText(failure));
        Report("texcache generate", detail);
    }
    PortProgressScreenEnd();
    delete generator;
    generator = NULL;
    if (exitRequested) {
        PortDiagEvent("exit requested", "Home");
        return false;
    }
    return true;
}

// Quiesce texture cache I/O and worker threads within a bounded deadline before suspend.
void PortTexCacheGenerateSuspend()
{
    if (!__atomic_load_n(&generationActive, __ATOMIC_ACQUIRE))
        return;
    LightLock_Lock(&lock);
    suspendRequested = true;
    CondVar_Broadcast(&changed);
    const u64 startedMs = osGetTime();
    while (ioBusy || workersBusy > 0) {
        u64 elapsedMs = osGetTime() - startedMs;
        if (elapsedMs >= 1500u)
            break;
        s64 remainingNs = (s64)((1500u - elapsedMs) * 1000000ULL);
        if (CondVar_WaitTimeout(&idle, &lock, remainingNs) != 0)
            break;
    }
    LightLock_Unlock(&lock);
}

// Wake paused texture cache threads on resume, or stop them immediately on exit.
void PortTexCacheGenerateResume()
{
    if (!__atomic_load_n(&generationActive, __ATOMIC_ACQUIRE))
        return;
    LightLock_Lock(&lock);
    if (PortSuspendExiting())
        __atomic_store_n(&stopRequested, true, __ATOMIC_RELEASE);
    suspendRequested = false;
    CondVar_Broadcast(&changed);
    LightLock_Unlock(&lock);
}
