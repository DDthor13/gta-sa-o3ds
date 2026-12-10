// Console texture cache generation (task-6.12)
// - before the game: plan, keep finished entries, fill the rest
// - two workers: core 2, and core 0 below the main thread
// - the main thread draws progress and watches for exit
// - specification: port/3ds/texture-cache.md, Console generation

#include "texcache_generate.h"

#include <3ds.h>

#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "diagnostics_3ds.h"
#include "diagnostics_screen_3ds.h"
#include "memory_3ds.h"
#include "texcache_generate_3ds.h"

bool PortTestTexCacheRequested();

extern "C" {
// 8x8 font, one byte per row
extern const u8 default_font_bin[];
}

namespace {

const char DATA_DIRECTORY[] = "sdmc:/3ds/gtasa";
const char CACHE_DIRECTORY[] = "sdmc:/3ds/gtasa/texcache";
const char CACHE_PATH[] = "sdmc:/3ds/gtasa/texcache/textures.cache";
const char TEMPORARY_PATH[] = "sdmc:/3ds/gtasa/texcache/textures.cache.tmp";
// task-6.12: test cache, apart from the shared one
const char TEST_CACHE_PATH[] = "sdmc:/3ds/gtasa/user/textures.cache";
const char TEST_TEMPORARY_PATH[] = "sdmc:/3ds/gtasa/user/textures.cache.tmp";
// The console's ETC1 setting (task-6.86: fast)
const int ENCODER = TexCache::ENCODER_LOW;
const int WORKERS = 2;
// Measured use: see texture-cache.md
const size_t WORKER_STACK_BYTES = 32 * 1024;
const u64 DRAW_MS = 500;
const u64 LOG_MS = 10000;
const s64 POLL_NS = 100 * 1000 * 1000LL;
const int TOP_WIDTH = 400;
const int BOTTOM_WIDTH = 320;
const int FRAME_HEIGHT = 240;
const int BYTES_PER_PIXEL = 3;
const int ROW_PIXELS = 16;

struct Progress {
    unsigned dictionaries;
    unsigned textures;
    unsigned unsupported;
    uint64_t pixels;
    uint64_t sourceBytes;
    uint64_t convertedSourceBytes;
    uint64_t cacheBytes;
    u64 convertTicks[WORKERS];
};

struct Worker {
    Thread thread;
    int core;
    int index;
    volatile bool finished;
    size_t stackUsed;
    PortWorkerStackWatermark watermark;
    TexCache::GenerateWork work;
};

TexCache::CacheGenerator *generator;
LightLock ioLock;
LightLock progressLock;
volatile bool stopRequested;
volatile int failure;
Progress progress;
Worker workers[WORKERS];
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

void WorkerMain(void *argument)
{
    Worker &worker = *(Worker *)argument;
    TexCache::GenerateWork &work = worker.work;
    for (;;) {
        LightLock_Lock(&ioLock);
        uint32_t index = 0;
        bool more = !stopRequested && !failure && generator->Next(&index);
        int status = TexCache::OK;
        if (more) {
            work.index = index;
            status = generator->Read(&work);
        }
        LightLock_Unlock(&ioLock);
        if (!more)
            break;
        if (status != TexCache::OK) {
            failure = status;
            break;
        }
        uint64_t sourceBytes = work.input.Size();
        u64 start = svcGetSystemTick();
        generator->Convert(&work);
        u64 ticks = svcGetSystemTick() - start;
        const TexCache::GenerateItem &item = generator->Item(index);
        bool converted = item.action == TexCache::GENERATE_CONVERT;
        LightLock_Lock(&ioLock);
        if (!stopRequested)
            status = generator->Commit(&work);
        LightLock_Unlock(&ioLock);
        if (stopRequested)
            break;
        if (status != TexCache::OK) {
            failure = status;
            break;
        }
        LightLock_Lock(&progressLock);
        progress.dictionaries++;
        progress.textures += work.textures;
        progress.unsupported += work.status != TexCache::OK;
        progress.pixels += work.stats.pixels;
        progress.sourceBytes += sourceBytes;
        progress.convertedSourceBytes += converted ? (uint64_t)item.slot.sourceSectors * TexCache::SECTOR_BYTES : 0;
        progress.cacheBytes += (uint64_t)item.slot.nativeSectors * TexCache::SECTOR_BYTES;
        progress.convertTicks[worker.index] += ticks;
        LightLock_Unlock(&progressLock);
    }
    worker.work.input.Release();
    worker.work.native.Release();
    worker.stackUsed = PortMemoryWorkerStackLeave(&worker.watermark);
    worker.finished = true;
}

// Text in an 8x16 cell grid, white on black
void DrawText(u8 *frame, int width, int row, const char *text)
{
    int columns = width / 8;
    for (int column = 0; text[column] && column < columns; column++) {
        const u8 *glyph = default_font_bin + 8 * (u8)text[column];
        for (int y = 0; y < ROW_PIXELS; y++) {
            u8 bits = glyph[y / 2];
            for (int x = 0; x < 8; x++) {
                if (!(bits & (0x80 >> x)))
                    continue;
                int px = column * 8 + x;
                int py = row * ROW_PIXELS + y;
                // Column-major, origin bottom-left, BGR8
                u8 *pixel = frame + (px * FRAME_HEIGHT + (FRAME_HEIGHT - 1 - py)) * BYTES_PER_PIXEL;
                pixel[0] = pixel[1] = pixel[2] = 0xff;
            }
        }
    }
}

void Present(gfxScreen_t screen, int width, const char *const *lines, int count)
{
    u16 frameWidth = 0, frameHeight = 0;
    u8 *frame = gfxGetFramebuffer(screen, GFX_LEFT, &frameWidth, &frameHeight);
    if (!frame || frameWidth != FRAME_HEIGHT || frameHeight != width)
        return;
    size_t bytes = (size_t)width * FRAME_HEIGHT * BYTES_PER_PIXEL;
    memset(frame, 0, bytes);
    for (int row = 0; row < count; row++)
        DrawText(frame, width, row, lines[row]);
    GSPGPU_FlushDataCache(frame, bytes);
    gfxScreenSwapBuffers(screen, false);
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
};

Rates ComputeRates(const Progress &now, const Totals &totals, u64 startMs)
{
    Rates rates;
    memset(&rates, 0, sizeof(rates));
    rates.seconds = (osGetTime() - startMs) / 1000.0;
    if (rates.seconds <= 0)
        return rates;
    rates.texturesPerSecond = now.textures / rates.seconds;
    rates.megapixelsPerSecond = now.pixels / 1e6 / rates.seconds;
    rates.readPerSecond = now.sourceBytes / rates.seconds;
    rates.writtenPerSecond = now.cacheBytes / rates.seconds;
    // From the source bytes still to convert
    double perSecond = now.convertedSourceBytes / rates.seconds;
    rates.remainingSeconds = -1;
    if (rates.seconds >= 10 && now.convertedSourceBytes >= 1024 * 1024 && perSecond > 0)
        rates.remainingSeconds = (totals.sourceBytes - now.convertedSourceBytes) / perSecond;
    return rates;
}

void Draw(const Progress &now, const Totals &totals, const Rates &rates, const char *cores, bool counting)
{
    char textures[48], dictionaries[48], rate[48], disk[48], elapsed[48], left[48], encoder[48];
    snprintf(textures, sizeof(textures), "Textures      %u / %u", now.textures, totals.textures);
    snprintf(dictionaries, sizeof(dictionaries), "Dictionaries  %u / %u", now.dictionaries, totals.dictionaries);
    snprintf(rate, sizeof(rate), "Rate     %.2f Mpx/s, %.1f tex/s", rates.megapixelsPerSecond, rates.texturesPerSecond);
    snprintf(disk, sizeof(disk), "Card     %.2f MB/s in, %.2f out", rates.readPerSecond / 1e6,
             rates.writtenPerSecond / 1e6);
    char duration[24];
    FormatDuration(duration, sizeof(duration), (u64)rates.seconds);
    snprintf(elapsed, sizeof(elapsed), "Elapsed  %s", duration);
    if (counting) {
        snprintf(left, sizeof(left), "Left     counting textures");
    } else if (rates.remainingSeconds < 0) {
        snprintf(left, sizeof(left), "Left     estimating");
    } else {
        FormatDuration(duration, sizeof(duration), (u64)rates.remainingSeconds);
        snprintf(left, sizeof(left), "Left     about %s", duration);
    }
    snprintf(encoder, sizeof(encoder), "rg_etc1 %s, %s", TexCache::EncoderName(ENCODER), cores);
    const char *bottom[] = {
        "Preparing textures (first start)",
        "",
        "Converting the PC textures for the",
        "3DS. Keep the console on the charger.",
        "It is safe to close the game: done",
        "work is kept, and the next start",
        "continues from there.",
        "",
        textures,
        dictionaries,
        rate,
        disk,
        elapsed,
        left,
        encoder,
    };
    Present(GFX_BOTTOM, BOTTOM_WIDTH, bottom, sizeof(bottom) / sizeof(bottom[0]));
    const char *top[] = {"", "", "", "", "", "",
                         "          Preparing textures", "",
                         "      Progress is on the lower screen."};
    Present(GFX_TOP, TOP_WIDTH, top, sizeof(top) / sizeof(top[0]));
}

void Summary(char *text, size_t size, const char *state, const Progress &now, const Rates &rates, const char *cores,
             size_t peakHeap)
{
    u64 convertMs[WORKERS];
    for (int i = 0; i < WORKERS; i++)
        convertMs[i] = TicksToMs(now.convertTicks[i]);
    snprintf(text, size,
             "%s dictionaries=%u textures=%u unsupported=%u px=%llu source=%llu cache=%llu seconds=%.1f "
             "tex/s=%.2f Mpx/s=%.3f in=%.3fMB/s out=%.3fMB/s encoder=%s workers=%s convertMs=%llu,%llu "
             "stack=%u,%u peakHeap=%u",
             state, now.dictionaries, now.textures, now.unsupported, (unsigned long long)now.pixels,
             (unsigned long long)now.sourceBytes, (unsigned long long)now.cacheBytes, rates.seconds,
             rates.texturesPerSecond, rates.megapixelsPerSecond, rates.readPerSecond / 1e6,
             rates.writtenPerSecond / 1e6, TexCache::EncoderName(ENCODER), cores, (unsigned long long)convertMs[0],
             (unsigned long long)convertMs[1], (unsigned)workers[0].stackUsed, (unsigned)workers[1].stackUsed,
             (unsigned)peakHeap);
}

size_t HeapInUse()
{
    struct mallinfo info = mallinfo();
    return (size_t)info.uordblks;
}

bool StartWorkers(char *cores, size_t size)
{
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    int started = 0;
    cores[0] = '\0';
    // Core 2 at the main priority; core 0 below it
    const int wanted[WORKERS] = {2, 0};
    for (int i = 0; i < WORKERS; i++) {
        Worker &worker = workers[i];
        worker.index = i;
        worker.core = wanted[i];
        worker.finished = false;
        worker.stackUsed = 0;
        int threadPriority = wanted[i] == 0 ? priority + 1 : priority;
        PortMemoryWorkerStackPrepare(&worker.watermark, WORKER_STACK_BYTES);
        worker.thread = threadCreate(WorkerMain, &worker, WORKER_STACK_BYTES, threadPriority, wanted[i], false);
        if (!worker.thread) {
            PortMemoryWorkerStackCancel(&worker.watermark);
            worker.finished = true;
            continue;
        }
        size_t used = strlen(cores);
        snprintf(cores + used, size - used, "%score %d", started ? " and " : "", wanted[i]);
        started++;
    }
    if (!started)
        snprintf(cores, size, "no worker");
    return started > 0;
}

void JoinWorkers(bool wait)
{
    for (int i = 0; i < WORKERS; i++) {
        Worker &worker = workers[i];
        if (!worker.thread)
            continue;
        if (wait || worker.finished) {
            threadJoin(worker.thread, U64_MAX);
            threadFree(worker.thread);
            worker.thread = NULL;
        }
    }
}

bool WorkersFinished()
{
    for (int i = 0; i < WORKERS; i++)
        if (!workers[i].finished)
            return false;
    return true;
}

}  // namespace

const char *PortTexCachePath()
{
    return TestMode() ? TEST_CACHE_PATH : CACHE_PATH;
}

bool PortTexCacheGenerate()
{
    u64 planStart = osGetTime();
    bool test = TestMode();
    if (test)
        PortDiagEvent("test switch", "texcache test, user/textures.cache");
    else
        mkdir(CACHE_DIRECTORY, 0777);
    TexCache::Initialise();
    // Kept on exit: workers may still hold it
    generator = new TexCache::CacheGenerator(ENCODER, TexCache::GENERATOR_CONSOLE);
    TexCache::CacheGenerator &plan = *generator;
    char detail[400];
    if (!plan.Plan(DATA_DIRECTORY)) {
        PortDiagEvent("texcache generate", "sources unreadable; the game decodes textures");
        delete generator;
        generator = NULL;
        return true;
    }
    int status = plan.Open(test ? TEST_CACHE_PATH : CACHE_PATH, test ? TEST_TEMPORARY_PATH : TEMPORARY_PATH);
    u64 planMs = osGetTime() - planStart;
    if (status != TexCache::OK) {
        snprintf(detail, sizeof(detail), "cache unwritable: %s; the game decodes textures",
                 TexCache::StatusText(status));
        PortDiagEvent("texcache generate", detail);
        delete generator;
        generator = NULL;
        return true;
    }
    snprintf(detail, sizeof(detail), "%u sources, %u dictionaries, %u pending (%llu source bytes), %s: %s, %llu ms",
             (unsigned)plan.SourceCount(), (unsigned)plan.ItemCount(), (unsigned)plan.PendingCount(),
             (unsigned long long)plan.PendingSourceBytes(),
             plan.Target() == TexCache::TARGET_COMPLETE ? "complete"
             : plan.Target() == TexCache::TARGET_IN_PLACE ? "fill in place"
                                                          : "new file",
             plan.TargetReason(), (unsigned long long)planMs);
    PortDiagEvent("texcache plan", detail);
    if (!plan.PendingCount()) {
        if (plan.Finish() != TexCache::OK)
            PortDiagEvent("texcache generate", "rename failed");
        delete generator;
        generator = NULL;
        return true;
    }

    gfxInitDefault();
    LightLock_Init(&ioLock);
    LightLock_Init(&progressLock);
    stopRequested = false;
    failure = TexCache::OK;
    memset(&progress, 0, sizeof(progress));
    size_t baseHeap = HeapInUse(), peakHeap = 0;
    u64 startMs = osGetTime();

    // Totals: every planned dictionary and texture
    Totals totals;
    memset(&totals, 0, sizeof(totals));
    totals.dictionaries = plan.PendingCount();
    totals.sourceBytes = plan.PendingSourceBytes();
    char cores[32] = "counting";
    Rates rates;
    memset(&rates, 0, sizeof(rates));
    u64 drawnMs = 0;
    bool exitRequested = false;
    for (uint32_t i = 0; i < plan.ItemCount() && !exitRequested; i++) {
        if (plan.Item(i).action != TexCache::GENERATE_KEEP)
            totals.textures += plan.CountTextures(i);
        if (osGetTime() - drawnMs >= DRAW_MS) {
            exitRequested = !aptMainLoop();
            Draw(progress, totals, rates, cores, true);
            drawnMs = osGetTime();
        }
    }
    u64 countMs = osGetTime() - startMs;
    snprintf(detail, sizeof(detail), "%u dictionaries, %u textures to convert or copy; counted in %llu ms",
             totals.dictionaries, totals.textures, (unsigned long long)countMs);
    PortDiagEvent("texcache generate", detail);

    startMs = osGetTime();
    if (!exitRequested && !StartWorkers(cores, sizeof(cores)))
        failure = TexCache::ERR_MEMORY;
    snprintf(detail, sizeof(detail), "workers on %s, stacks %u bytes, encoder %s", cores,
             (unsigned)WORKER_STACK_BYTES, TexCache::EncoderName(ENCODER));
    PortDiagEvent("texcache generate", detail);
    u64 loggedMs = startMs;
    Progress now = progress;
    while (!exitRequested && !failure && !WorkersFinished()) {
        if (!aptMainLoop()) {
            exitRequested = true;
            break;
        }
        LightLock_Lock(&progressLock);
        now = progress;
        LightLock_Unlock(&progressLock);
        rates = ComputeRates(now, totals, startMs);
        size_t heap = HeapInUse();
        if (heap > baseHeap && heap - baseHeap > peakHeap)
            peakHeap = heap - baseHeap;
        if (osGetTime() - drawnMs >= DRAW_MS) {
            Draw(now, totals, rates, cores, false);
            drawnMs = osGetTime();
        }
        if (osGetTime() - loggedMs >= LOG_MS) {
            Summary(detail, sizeof(detail), "progress", now, rates, cores, peakHeap);
            PortDiagEvent("texcache generate", detail);
            loggedMs = osGetTime();
        }
        svcSleepThread(POLL_NS);
    }
    stopRequested = true;
    if (exitRequested) {
        // No worker starts I/O after this
        // - one still converting ends at process exit
        LightLock_Lock(&ioLock);
        LightLock_Unlock(&ioLock);
    } else {
        JoinWorkers(true);
    }
    LightLock_Lock(&progressLock);
    now = progress;
    LightLock_Unlock(&progressLock);
    rates = ComputeRates(now, totals, startMs);
    if (!exitRequested)
        status = plan.Finish();
    const char *state = exitRequested ? "stopped, exit requested"
                        : failure     ? "stopped, failure"
                        : status != TexCache::OK ? "finished, rename failed"
                                                 : "finished";
    Summary(detail, sizeof(detail), state, now, rates, cores, peakHeap);
    // The first run's rate goes to measure.log
    PortDiagMeasureBegin("texcache=1");
    PortDiagEvent("texcache generate", detail);
    if (failure) {
        snprintf(detail, sizeof(detail), "stopped: %s; the rest decodes", TexCache::StatusText(failure));
        PortDiagEvent("texcache generate", detail);
    }
    if (exitRequested) {
        PortDiagEvent("exit requested", "Home");
        return false;
    }
    delete generator;
    generator = NULL;
    // The startup screen again, until the renderer's reset
    PortDiagScreenReset();
    return true;
}
