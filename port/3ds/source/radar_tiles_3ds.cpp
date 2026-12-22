// Upscale resident radar map tiles off the main thread:
// - the main thread allocates the output texture and copies the source into mip level 1
// - a core 2 worker below every other worker's priority fills level 0
// - the main thread flushes the result and swaps it into the raster between frames

#include "render_internal_3ds.h"

#include <stdio.h>
#include <stdlib.h>

#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "paths_3ds.h"
#include "radar_tiles_3ds.h"
#include "radar_upscale_3ds.h"
#include "threads_3ds.h"

using namespace Render3ds;

namespace {

const size_t WORKER_STACK_BYTES = 8 * 1024;
const int WORKER_PRIORITY = 0x38;

enum JobState { JOB_FREE, JOB_QUEUED, JOB_DONE };

struct TileJob {
    volatile int state;
    C3D_Tex output;
    // Cleared when the raster dies before the worker finishes.
    RwRaster *raster;
    volatile unsigned workerTicks;
};

TileJob job;
// Allocated only while the worker runs.
PortRadarUpscaleWork *work;
bool workerTried;
volatile bool workerQuit;
Thread workerThread;
Handle workerHandle;
LightEvent workerWake;
LightLock workerGate;
PortWorkerStackWatermark workerWatermark;

#ifdef GTASA_3DS_TEST_HARNESS
bool upscaleEnabled = PORT_RADAR_UPSCALE_DEFAULT;
unsigned loggedTiles;
unsigned long long loggedTicks;
unsigned loggedMaxTicks;
#endif

void Worker(void *)
{
    // Wait until the creator has stored the thread handle.
    LightLock_Lock(&workerGate);
    LightLock_Unlock(&workerGate);
    while (!__atomic_load_n(&workerQuit, __ATOMIC_ACQUIRE)) {
        if (__atomic_load_n(&job.state, __ATOMIC_ACQUIRE) != JOB_QUEUED) {
            LightEvent_Wait(&workerWake);
            continue;
        }
        u64 start = svcGetSystemTick();
        uint16_t *texels = (uint16_t *)job.output.data;
        PortRadarUpscaleTile(texels + PORT_RADAR_UPSCALE_TEXELS, texels, work);
        job.workerTicks = (unsigned)(svcGetSystemTick() - start);
        __atomic_store_n(&job.state, JOB_DONE, __ATOMIC_RELEASE);
    }
    PortMemoryWorkerStackLeave(&workerWatermark);
}

bool StartWorker()
{
    if (workerTried)
        return workerThread != NULL;
    workerTried = true;
    if (PortTestCore0Requested())
        return false;
    work = (PortRadarUpscaleWork *)malloc(sizeof(PortRadarUpscaleWork));
    if (!work || !PortMemoryWorkerStackAlloc(WORKER_STACK_BYTES)) {
        free(work);
        work = NULL;
        return false;
    }
    workerQuit = false;
    LightEvent_Init(&workerWake, RESET_ONESHOT);
    LightLock_Init(&workerGate);
    PortMemoryWorkerStackPrepare(&workerWatermark, WORKER_STACK_BYTES);
    LightLock_Lock(&workerGate);
    workerThread = threadCreate(Worker, NULL, WORKER_STACK_BYTES, WORKER_PRIORITY, 2, false);
    workerHandle = workerThread ? threadGetHandle(workerThread) : 0;
    LightLock_Unlock(&workerGate);
    if (!workerThread) {
        PortMemoryWorkerStackCancel(&workerWatermark);
        PortMemoryWorkerStackFree(WORKER_STACK_BYTES);
        free(work);
        work = NULL;
        PortDiagEvent("radar tiles", "core 2 refused; tiles stay 128x128");
        return false;
    }
    return true;
}

void DropOutput()
{
    FreeTextureStorage(job.output.data, PORT_RADAR_UPSCALE_BYTES);
    job.output.data = NULL;
}

#ifdef GTASA_3DS_TEST_HARNESS
void LogTile()
{
    loggedTiles++;
    loggedTicks += job.workerTicks;
    if (job.workerTicks > loggedMaxTicks)
        loggedMaxTicks = job.workerTicks;
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    char detail[176];
    snprintf(detail, sizeof(detail),
             "upscaled total=%u resident=%u bytes=%lu workerUs avg=%lu max=%lu pool=%lu/%lu", loggedTiles,
             radarTilesUpscaled, (unsigned long)(radarTilesUpscaled * PORT_RADAR_UPSCALE_BYTES),
             (unsigned long)(loggedTicks * 1000000ULL / SYSCLOCK_ARM11 / loggedTiles),
             (unsigned long)(loggedMaxTicks * 1000000ULL / SYSCLOCK_ARM11), (unsigned long)usage.textureUsed,
             (unsigned long)usage.textureBudget);
    PortDiagReport("radar tiles", detail);
}
#endif

}  // namespace

namespace Render3ds {

unsigned radarTilesUpscaled;

void ForgetRadarTile(RasterData *data)
{
    if (data->radarTile == RADAR_TILE_UPSCALED)
        radarTilesUpscaled--;
    if (job.raster && job.raster == data->ownerRaster)
        job.raster = NULL;
    data->radarTile = RADAR_TILE_NONE;
}

}  // namespace Render3ds

bool PortRadarUpscaleEnabled()
{
#ifdef GTASA_3DS_TEST_HARNESS
    return upscaleEnabled;
#else
    return PORT_RADAR_UPSCALE_DEFAULT;
#endif
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRadarSetUpscale(bool enabled)
{
    upscaleEnabled = enabled;
    if (!enabled)
        PortRadarTilesShutdown();
}
#endif

bool PortRadarTilesCommit()
{
    if (__atomic_load_n(&job.state, __ATOMIC_ACQUIRE) != JOB_DONE)
        return false;
    RwRaster *raster = job.raster;
    job.raster = NULL;
    RasterData *data = raster ? FindRasterData(raster) : NULL;
    bool swapped = data && data->radarTile == RADAR_TILE_DECODED;
    if (swapped) {
        FlushForGpu(job.output.data, PORT_RADAR_UPSCALE_BYTES);
        ReplaceTextureStorage(raster, data, job.output, PORT_RADAR_UPSCALE_BYTES);
        data->radarTile = RADAR_TILE_UPSCALED;
        radarTilesUpscaled++;
#ifdef GTASA_3DS_TEST_HARNESS
        LogTile();
#endif
    } else {
        DropOutput();
    }
    __atomic_store_n(&job.state, JOB_FREE, __ATOMIC_RELEASE);
    return swapped;
}

bool PortRadarTilesRequest(RwRaster *raster)
{
    RasterData *data = raster ? FindRasterData(raster) : NULL;
    if (!data || data->radarTile != RADAR_TILE_DECODED || data->vram)
        return true;
    if (!graphicsOpen || __atomic_load_n(&job.state, __ATOMIC_ACQUIRE) != JOB_FREE)
        return false;
    if (!PortRadarCanUpscaleTile(radarTilesUpscaled, PortMemoryTexturePoolFree(), GTASA_3DS_TEXTURE_POOL_RESERVE,
                                 linearSpaceFree(), GTASA_3DS_LINEAR_SPARE) ||
        !StartWorker())
        return false;
    C3D_TexInitParams params = {(u16)PORT_RADAR_UPSCALE_DIM, (u16)PORT_RADAR_UPSCALE_DIM, 1, GPU_RGB565, GPU_TEX_2D,
                                false};
    if (!C3D_TexInitWithParams(&job.output, NULL, params))
        return false;
    gpuTextureBytes += PORT_RADAR_UPSCALE_BYTES;
    PortMemoryTextureAlloc(PORT_RADAR_UPSCALE_BYTES, false);
    memcpy((uint16_t *)job.output.data + PORT_RADAR_UPSCALE_TEXELS, data->texture.data, PORT_RADAR_TILE_BYTES);
    job.raster = raster;
    __atomic_store_n(&job.state, JOB_QUEUED, __ATOMIC_RELEASE);
    LightEvent_Signal(&workerWake);
    return true;
}

void PortRadarTilesShutdown()
{
    if (workerThread) {
        __atomic_store_n(&workerQuit, true, __ATOMIC_RELEASE);
        LightEvent_Signal(&workerWake);
        PortThreadFreeEnded(workerThread, workerHandle);
        workerThread = NULL;
        workerHandle = 0;
        PortMemoryWorkerStackFree(WORKER_STACK_BYTES);
        free(work);
        work = NULL;
    }
    workerTried = false;
    if (job.state != JOB_FREE)
        DropOutput();
    job.raster = NULL;
    job.state = JOB_FREE;
}
