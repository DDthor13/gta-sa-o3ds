// Console texture cache generation (task-6.12)
// - before the game: plan, keep finished entries, fill the rest
// - one I/O thread reads and commits; workers only encode
// - the main thread draws progress and watches for exit
// - specification: port/3ds/texture-cache.md, Console generation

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
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"
#include "texcache_generate_3ds.h"
#include "threads_3ds.h"

bool PortTestTexCacheRequested();
bool PortTestTexCacheCore1Requested();
bool PortTestCore0Requested();
bool PortTestTexCacheOffRequested();


extern "C" {
// 8x8 font, one byte per row
extern const u8 default_font_bin[];
}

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
// The console's ETC1 setting (task-6.86)
const int ENCODER = TexCache::ENCODER_FAST_WORST;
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
const u64 DRAW_MS = 500;
// A message about a file left as is
const u64 FOREIGN_MESSAGE_MS = 10000;
const u64 LOG_MS = 60000;
const s64 POLL_NS = 100 * 1000 * 1000LL;
// An exit waits this long for the I/O thread
const s64 STOP_WAIT_NS = 5000 * 1000 * 1000LL;
// Free space: native output against source, and margin
const uint64_t OUTPUT_PER_SOURCE_NUM = 5;
const uint64_t OUTPUT_PER_SOURCE_DEN = 4;
const uint64_t SPACE_MARGIN = 16 * 1024 * 1024;
const int TOP_WIDTH = 400;
const int BOTTOM_WIDTH = 320;
const int FRAME_HEIGHT = 240;
const int BYTES_PER_PIXEL = 3;
const int ROW_PIXELS = 16;
// task-6.102: the top screen's bar
const int BAR_ROW = 5;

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
WorkSlot slots[WORK_SLOTS];
bool readDone;
bool stopRequested;
int failure;
Progress progress;
Runner ioThread;
Runner workers[WORKERS];
int testMode = -1;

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
    while (!stopRequested && !failure) {
        // Commits first: they free a slot
        int i = FindSlot(WORK_CONVERTED);
        if (i >= 0) {
            WorkSlot &slot = slots[i];
            slot.state = WORK_COMMITTING;
            LightLock_Unlock(&lock);
            u64 start = svcGetSystemTick();
            int status = generator->Commit(&slot.work);
            u64 ticks = svcGetSystemTick() - start;
            slot.work.input.Release();
            slot.work.native.Release();
            LightLock_Lock(&lock);
            progress.writeTicks += ticks;
            if (status != TexCache::OK)
                failure = status;
            else if (slot.work.status == TexCache::STATUS_RETRY)
                readDone = false;
            else
                Account(slot);
            slot.state = WORK_FREE;
            CondVar_Broadcast(&changed);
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
            LightLock_Unlock(&lock);
            u64 start = svcGetSystemTick();
            int status = generator->Read(&slot.work);
            u64 ticks = svcGetSystemTick() - start;
            LightLock_Lock(&lock);
            progress.readTicks += ticks;
            slot.sourceBytes = slot.work.input.Size();
            slot.state = status == TexCache::OK ? WORK_READY : WORK_FREE;
            if (status != TexCache::OK)
                failure = status;
            CondVar_Broadcast(&changed);
            continue;
        }
        if (readDone && !InFlight())
            break;
        u64 start = svcGetSystemTick();
        CondVar_Wait(&changed, &lock);
        progress.ioWaitTicks += svcGetSystemTick() - start;
    }
    ioThread.finished = true;
    CondVar_Broadcast(&changed);
    LightLock_Unlock(&lock);
    ioThread.stackUsed = PortMemoryWorkerStackLeave(&ioThread.watermark);
}

// Converts read entries; no file access
void WorkerMain(void *argument)
{
    int index = (int)(intptr_t)argument;
    Runner &self = workers[index];
    LightLock_Lock(&lock);
    // The I/O thread may requeue until it ends
    while (!stopRequested && !failure && !ioThread.finished) {
        int i = FindSlot(WORK_READY);
        if (i < 0) {
            u64 start = svcGetSystemTick();
            CondVar_Wait(&changed, &lock);
            progress.waitTicks[index] += svcGetSystemTick() - start;
            continue;
        }
        WorkSlot &slot = slots[i];
        slot.state = WORK_CONVERTING;
        LightLock_Unlock(&lock);
        u64 start = svcGetSystemTick();
        generator->Convert(&slot.work);
        u64 ticks = svcGetSystemTick() - start;
        LightLock_Lock(&lock);
        progress.convertTicks[index] += ticks;
        slot.state = WORK_CONVERTED;
        CondVar_Broadcast(&changed);
    }
    LightLock_Unlock(&lock);
    self.stackUsed = PortMemoryWorkerStackLeave(&self.watermark);
    self.finished = true;
}

// task-5.15: BGR8 from the next present on
// - libctru opened once: a second init shows BGR8
//   under the lower screen's RGB565 picture
// - frames go to the back buffers, then present
void ScreensToBgr8()
{
    if (!gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL))
        gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
}

// The back buffer, cleared; NULL if not BGR8
u8 *BeginFrame(gfxScreen_t screen, int width)
{
    u16 frameWidth = 0, frameHeight = 0;
    u8 *frame = gfxGetFramebuffer(screen, GFX_LEFT, &frameWidth, &frameHeight);
    if (!frame || frameWidth != FRAME_HEIGHT || frameHeight != width || gfxGetScreenFormat(screen) != GSP_BGR8_OES)
        return NULL;
    memset(frame, 0, (size_t)width * FRAME_HEIGHT * BYTES_PER_PIXEL);
    return frame;
}

void EndFrame(gfxScreen_t screen, int width, u8 *frame)
{
    GSPGPU_FlushDataCache(frame, (size_t)width * FRAME_HEIGHT * BYTES_PER_PIXEL);
    gfxScreenSwapBuffers(screen, false);
}

// Column-major, origin bottom-left, BGR8
void Plot(u8 *frame, int px, int py, u8 value)
{
    u8 *pixel = frame + (px * FRAME_HEIGHT + (FRAME_HEIGHT - 1 - py)) * BYTES_PER_PIXEL;
    pixel[0] = pixel[1] = pixel[2] = value;
}

// Text in an 8x16 cell grid, white on black
void DrawText(u8 *frame, int width, int row, const char *text)
{
    int columns = width / 8;
    for (int column = 0; text[column] && column < columns; column++) {
        const u8 *glyph = default_font_bin + 8 * (u8)text[column];
        for (int y = 0; y < ROW_PIXELS; y++) {
            u8 bits = glyph[y / 2];
            for (int x = 0; x < 8; x++)
                if (bits & (0x80 >> x))
                    Plot(frame, column * 8 + x, row * ROW_PIXELS + y, 0xff);
        }
    }
}

// Outline, filled to the fraction
void DrawBar(u8 *frame, int row, int left, int right, double fraction)
{
    int top = row * ROW_PIXELS + 2, bottom = row * ROW_PIXELS + 13;
    int filled = left + 2 + (int)((right - left - 4) * (fraction < 0 ? 0 : fraction > 1 ? 1 : fraction));
    for (int x = left; x <= right; x++)
        for (int y = top; y <= bottom; y++) {
            bool edge = x == left || x == right || y == top || y == bottom;
            bool inside = x >= left + 2 && x < filled && y >= top + 2 && y <= bottom - 2;
            if (edge || inside)
                Plot(frame, x, y, 0xff);
        }
}

void Present(gfxScreen_t screen, int width, const char *const *lines, int count)
{
    u8 *frame = BeginFrame(screen, width);
    if (!frame)
        return;
    for (int row = 0; row < count; row++)
        DrawText(frame, width, row, lines[row]);
    EndFrame(screen, width, frame);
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

void Draw(const Progress &now, const Totals &totals, const Rates &rates, const char *cores, size_t peakHeap,
          bool counting)
{
    char textures[64], dictionaries[64], elapsed[64], left[64], percent[16], duration[24];
    snprintf(textures, sizeof(textures), "  Textures       %u / %u", now.textures, totals.textures);
    snprintf(dictionaries, sizeof(dictionaries), "  Dictionaries   %u / %u", now.dictionaries, totals.dictionaries);
    FormatDuration(duration, sizeof(duration), (u64)rates.seconds);
    snprintf(elapsed, sizeof(elapsed), "  Elapsed        %s", duration);
    if (counting) {
        snprintf(left, sizeof(left), "  Remaining      counting textures");
    } else if (rates.remainingSeconds < 0) {
        snprintf(left, sizeof(left), "  Remaining      estimating");
    } else {
        FormatDuration(duration, sizeof(duration), (u64)rates.remainingSeconds);
        snprintf(left, sizeof(left), "  Remaining      about %s", duration);
    }
    snprintf(percent, sizeof(percent), "%3u%%", (unsigned)(rates.fraction * 100 + 0.5) > 100
                                                     ? 100
                                                     : (unsigned)(rates.fraction * 100 + 0.5));
    // task-6.102: superseded wording
    // "  First start: the PC textures are converted once.",
    // "  Closing the game or switching it off is safe:",
    // "  the next start continues where this one stopped.",
    // 15 rows of 50 columns
    const char *top[] = {
        "",
        "  Preparing textures for the 3DS",
        "  First start: the PC textures are converted",
        "  for 3DS. This activity is done only once.",
        "",
        "",
        "",
        textures,
        dictionaries,
        elapsed,
        left,
        "",
        "  Keep the console on the charger.",
        "  If the game is closed or console is turned off,",
        "  the activity will be resumed on the next launch.",
    };
    u8 *frame = BeginFrame(GFX_TOP, TOP_WIDTH);
    if (frame) {
        for (int row = 0; row < (int)(sizeof(top) / sizeof(top[0])); row++)
            DrawText(frame, TOP_WIDTH, row, top[row]);
        // task-6.102: the bar, one row lower
        DrawBar(frame, BAR_ROW, 16, 340, rates.fraction);
        // Percentage right of the bar
        char line[64];
        snprintf(line, sizeof(line), "%44s%s", "", percent);
        DrawText(frame, TOP_WIDTH, BAR_ROW, line);
        EndFrame(GFX_TOP, TOP_WIDTH, frame);
    }

    Stages stages = ComputeStages(now, rates.seconds);
    // task-6.102: Rate and Stages only
    const int BOTTOM_ROWS = 8;
    char b[BOTTOM_ROWS][48];
    snprintf(b[0], sizeof(b[0]), "Rate");
    snprintf(b[1], sizeof(b[1]), " %.1f tex/s  %.2f Mpx/s", rates.texturesPerSecond, rates.megapixelsPerSecond);
    snprintf(b[2], sizeof(b[2]), " card in %.2f MB/s, out %.2f MB/s", rates.readPerSecond / 1e6,
             rates.writtenPerSecond / 1e6);
    snprintf(b[3], sizeof(b[3]), " %.1f Mpx, %.1f MB in, %.1f MB out", now.pixels / 1e6, now.sourceBytes / 1e6,
             now.cacheBytes / 1e6);
    snprintf(b[4], sizeof(b[4]), "Stages");
    snprintf(b[5], sizeof(b[5]), " read %.1f s, write %.1f s", stages.readMs / 1000.0, stages.writeMs / 1000.0);
    snprintf(b[6], sizeof(b[6]), " I/O busy %u%%, encoder busy %u%%", stages.ioBusy, stages.encoderBusy);
    snprintf(b[7], sizeof(b[7]), " workers waiting %u%%, limit %s", stages.workersWaiting, stages.limit);
    // task-6.102: superseded, the Setup block
    // - the log's rate line keeps these values
    // snprintf(b[8], sizeof(b[8]), "Setup");
    // snprintf(b[9], sizeof(b[9]), " ETC1 %s, workers on cores %s", TexCache::EncoderName(ENCODER), cores);
    // snprintf(b[10], sizeof(b[10]), " heap %u KiB above the start", (unsigned)(peakHeap / 1024));
    // snprintf(b[11], sizeof(b[11]), " %s", left + 2);
    (void)cores;
    (void)peakHeap;
    const char *bottom[BOTTOM_ROWS];
    for (int i = 0; i < BOTTOM_ROWS; i++)
        bottom[i] = b[i];
    Present(GFX_BOTTOM, BOTTOM_WIDTH, bottom, BOTTOM_ROWS);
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
    return (unsigned)(runner.finished ? runner.stackUsed : PortMemoryWorkerStackLeave(&runner.watermark));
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
    runner->finished = false;
    runner->stackUsed = 0;
    PortMemoryWorkerStackPrepare(&runner->watermark, STACK_BYTES);
    runner->thread = threadCreate(entry, argument, STACK_BYTES, priority, core, false);
    if (!runner->thread) {
        PortMemoryWorkerStackCancel(&runner->watermark);
        runner->finished = true;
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
bool StartThreads(char *cores, size_t size, u32 *core1Limit)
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
    if (allowed[2]) {
        APT_GetAppCpuTimeLimit(core1Limit);
        allowed[2] = R_SUCCEEDED(APT_SetAppCpuTimeLimit(CORE1_LIMIT));
    }
    int started = 0;
    size_t used = 0;
    cores[0] = '\0';
    for (int i = 0; i < WORKERS; i++) {
        s32 priority = WORKER_CORES[i] == 0 ? mainPriority + 1 : mainPriority;
        workers[i].core = -1;
        workers[i].priority = priority;
        workers[i].finished = true;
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
    threadJoin(runner->thread, U64_MAX);
    if (!PortThreadFreeEnded(runner->thread, runner->handle))
        PortDiagEvent("texcache generate", "thread block kept");
    runner->thread = NULL;
}

bool ThreadsFinished()
{
    if (!ioThread.finished)
        return false;
    for (int i = 0; i < WORKERS; i++)
        if (!workers[i].finished)
            return false;
    return true;
}

// task-6.94: the SD card, opened once for the plan
FS_Archive listArchive;
bool listArchiveOpen;
// One directory read: up to this many entries
const u32 LIST_BATCH = 32;

// task-6.94: SD card listing with sizes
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

// Top-screen message until a button or the timeout
// - timeoutMs 0: no timeout
// - false: exit requested
bool ShowMessage(const char *const *top, int count, u64 timeoutMs)
{
    for (int i = 0; i < 2; i++)
        Present(GFX_TOP, TOP_WIDTH, top, count);
    const char *none[] = {""};
    for (int i = 0; i < 2; i++)
        Present(GFX_BOTTOM, BOTTOM_WIDTH, none, 1);
    u64 start = osGetTime();
    bool released = false;
    while (aptMainLoop()) {
        hidScanInput();
        // Release the launch button, then wait for a press
        if (released && hidKeysDown())
            return true;
        released = released || !hidKeysHeld();
        if (timeoutMs && osGetTime() - start >= timeoutMs)
            return true;
        gspWaitForVBlank();
    }
    return false;
}

// Plain message, then any button; false: exit requested
bool ShowNoSpace(uint64_t needed, uint64_t available)
{
    char line1[64], line2[64];
    snprintf(line1, sizeof(line1), "  Needed: about %llu MB", (unsigned long long)(needed / 1000000));
    snprintf(line2, sizeof(line2), "  Free:   %llu MB", (unsigned long long)(available / 1000000));
    const char *top[] = {"",
                         "  Not enough free space on the SD card",
                         "  to prepare the textures.",
                         "",
                         line1,
                         line2,
                         "",
                         "  Free up space, then start the game again.",
                         "",
                         "  Press any button to play now with slower",
                         "  texture loading."};
    return ShowMessage(top, sizeof(top) / sizeof(top[0]), 0);
}

// A file of another maker the game cannot use
bool ShowForeign(const char *path, const char *reason)
{
    char line1[64], line2[64];
    const char *shown = strncmp(path, "sdmc:", 5) == 0 ? path + 5 : path;
    snprintf(line1, sizeof(line1), "  %s", shown);
    snprintf(line2, sizeof(line2), "  (%s)", reason);
    const char *top[] = {"",
                         "  A texture cache file on the SD card was",
                         "  not made on this console and cannot be",
                         "  used, so it is left as it is:",
                         "",
                         line1,
                         line2,
                         "",
                         "  Unpack or copy it again, or delete it so",
                         "  that the console prepares its own.",
                         "",
                         "  Starting with slower texture loading in",
                         "  10 s; press any button to start now."};
    return ShowMessage(top, sizeof(top) / sizeof(top[0]), FOREIGN_MESSAGE_MS);
}

}  // namespace

const char *PortTexCachePath()
{
    return TestMode() ? TEST_CACHE_PATH : CACHE_PATH;
}

bool PortTexCacheGenerate()
{
    u64 planStart = osGetTime();
    // task-6.84: as with no cache, nothing generated
    if (PortTestTexCacheOffRequested()) {
        PortDiagEvent("texcache generate", "texcache-off switch; not run");
        return true;
    }
    bool test = TestMode();
    if (test)
        PortDiagEvent("test switch", "texcache test, user/textures.cache");
    else {
        // task-6.94: superseded, a failing mkdir took 50 ms
        // mkdir(CACHE_DIRECTORY, 0777);
        // An open costs less than a failed mkdir
        DIR *existing = opendir(CACHE_DIRECTORY);
        if (existing)
            closedir(existing);
        else
            mkdir(CACHE_DIRECTORY, 0777);
    }
    // task-6.94: superseded, tables only when generating
    // TexCache::Initialise();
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
        return true;
    }
    int status = plan.Open(test ? TEST_CACHE_PATH : CACHE_PATH, test ? TEST_TEMPORARY_PATH : TEMPORARY_PATH);
    u64 planMs = openStart - planStart, openMs = osGetTime() - openStart;
    if (status != TexCache::OK) {
        snprintf(detail, sizeof(detail), "cache unwritable: %s; the game decodes textures",
                 TexCache::StatusText(status));
        Report("texcache generate", detail);
        delete generator;
        generator = NULL;
        return true;
    }
    static const char *const targets[] = {"complete", "fill in place", "new file", "left as is"};
    snprintf(detail, sizeof(detail),
             "%u sources, %u dictionaries, %u pending (%llu source bytes), %s: %s; plan %llu ms, open %llu ms",
             (unsigned)plan.SourceCount(), (unsigned)plan.ItemCount(), (unsigned)plan.PendingCount(),
             (unsigned long long)plan.PendingSourceBytes(), targets[plan.Target()], plan.TargetReason(),
             (unsigned long long)planMs, (unsigned long long)openMs);
    // Another maker's file: never written or removed
    if (plan.Target() == TexCache::TARGET_FOREIGN) {
        bool usable = plan.CacheUsable();
        bool play = true;
        if (usable) {
            // The reader uses its current entries
            PortDiagEvent("texcache plan", detail);
        } else {
            Report("texcache plan", detail);
            // task-5.15: superseded, BGR8 under the console's picture
            // gfxInitDefault();
            // gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
            // gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
            ScreensToBgr8();
            play = ShowForeign(plan.ForeignPath(), plan.TargetReason());
        }
        plan.Finish();
        delete generator;
        generator = NULL;
        if (!usable)
            PortDiagScreenReset();
        if (!play)
            PortDiagEvent("exit requested", "Home");
        return play;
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
        return true;
    }
    Report("texcache plan", detail);
    // task-6.94: encoder tables, now that entries are pending
    TexCache::Initialise();

    // The diagnostics console set RGB565; it skips BGR8
    // task-5.15: superseded, BGR8 under the console's picture
    // gfxInitDefault();
    // gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    // gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    ScreensToBgr8();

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
        bool play = ShowNoSpace(needed, available);
        plan.Finish();
        delete generator;
        generator = NULL;
        PortDiagScreenReset();
        if (!play)
            PortDiagEvent("exit requested", "Home");
        return play;
    }

    LightLock_Init(&lock);
    CondVar_Init(&changed);
    memset(slots, 0, sizeof(slots));
    memset(&progress, 0, sizeof(progress));
    readDone = false;
    stopRequested = false;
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
    u64 drawnMs = 0;
    bool exitRequested = false;
    for (uint32_t i = 0; i < plan.ItemCount() && !exitRequested; i++) {
        if (plan.Item(i).action != TexCache::GENERATE_KEEP)
            totals.textures += plan.CountTextures(i);
        if (osGetTime() - drawnMs >= DRAW_MS) {
            exitRequested = !aptMainLoop();
            Draw(progress, totals, rates, cores, peakHeap, true);
            drawnMs = osGetTime();
        }
    }
    snprintf(detail, sizeof(detail), "%u dictionaries, %u textures to convert or copy; counted in %llu ms",
             totals.dictionaries, totals.textures, (unsigned long long)(osGetTime() - startMs));
    Report("texcache generate", detail);

    startMs = osGetTime();
    bool started = false;
    u32 core1Limit = 0;
    if (!exitRequested) {
        LightLock_Lock(&lock);
        started = StartThreads(cores, sizeof(cores), &core1Limit);
        if (!started) {
            stopRequested = true;
            CondVar_Broadcast(&changed);
        }
        LightLock_Unlock(&lock);
        // I/O thread without a worker: stopped
        if (!started)
            FreeRunner(&ioThread);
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
    while (started && !ThreadsFinished()) {
        if (!aptMainLoop()) {
            exitRequested = true;
            break;
        }
        LightLock_Lock(&lock);
        now = progress;
        LightLock_Unlock(&lock);
        rates = ComputeRates(now, totals, startMs);
        size_t heap = HeapInUse();
        if (heap > baseHeap && heap - baseHeap > peakHeap)
            peakHeap = heap - baseHeap;
        if (osGetTime() - drawnMs >= DRAW_MS) {
            Draw(now, totals, rates, cores, peakHeap, false);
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
    if (exitRequested) {
        LightLock_Lock(&lock);
        stopRequested = true;
        CondVar_Broadcast(&changed);
        LightLock_Unlock(&lock);
        // No read or write after this; workers end with the process
        if (ioThread.thread && ioThread.handle)
            svcWaitSynchronization(ioThread.handle, STOP_WAIT_NS);
    } else if (started) {
        FreeRunner(&ioThread);
        for (int i = 0; i < WORKERS; i++)
            FreeRunner(&workers[i]);
        // Core 1 back to its earlier share
        if (workers[2].core >= 0 && core1Limit >= 5)
            APT_SetAppCpuTimeLimit(core1Limit);
    }
    LightLock_Lock(&lock);
    now = progress;
    LightLock_Unlock(&lock);
    rates = ComputeRates(now, totals, startMs);
    if (!exitRequested)
        status = plan.Finish();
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
    if (exitRequested) {
        PortDiagEvent("exit requested", "Home");
        return false;
    }
    delete generator;
    generator = NULL;
    // Both top buffers black until the renderer's
    const char *none[] = {""};
    Present(GFX_TOP, TOP_WIDTH, none, 1);
    Present(GFX_TOP, TOP_WIDTH, none, 1);
    // The startup screen again, kept by the renderer
    PortDiagScreenReset();
    return true;
}
