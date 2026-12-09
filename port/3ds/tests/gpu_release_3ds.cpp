#include "gpu_release_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const int FRAMES = 1000;
const int TEXTURES_PER_FRAME = 4;
const size_t TEXTURE_BYTES = 4096;
const unsigned char LIVE = 0x5a;
const unsigned char FREED = 0xdd;

int failures;
size_t accountedBytes;
size_t liveBytes;
unsigned long freedCount;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

struct Texture {
    unsigned char *storage;
    bool freed;
};

// GPU work recorded for one frame
struct GpuFrame {
    Texture *reads[TEXTURES_PER_FRAME * 2];
    int count;
};

Texture *CreateTexture()
{
    Texture *texture = new Texture;
    texture->storage = (unsigned char *)malloc(TEXTURE_BYTES);
    memset(texture->storage, LIVE, TEXTURE_BYTES);
    texture->freed = false;
    accountedBytes += TEXTURE_BYTES;
    liveBytes += TEXTURE_BYTES;
    return texture;
}

// Release callback: poison, then free
void FreeTexture(void *storage, size_t bytes)
{
    Texture *texture = (Texture *)storage;
    memset(texture->storage, FREED, TEXTURE_BYTES);
    texture->freed = true;
    accountedBytes -= bytes;
    freedCount++;
}

void DestroyTexture(Texture *texture)
{
    liveBytes -= TEXTURE_BYTES;
    CHECK(PortGpuReleaseDefer(FreeTexture, texture, TEXTURE_BYTES));
}

// The GPU reads every texture a frame bound
void ExecuteGpuFrame(GpuFrame *frame)
{
    for (int i = 0; i < frame->count; i++) {
        Texture *texture = frame->reads[i];
        CHECK(!texture->freed);
        CHECK(texture->storage[0] == LIVE && texture->storage[TEXTURE_BYTES - 1] == LIVE);
    }
    frame->count = 0;
}

void TestBoundTexturesDestroyedEveryFrame()
{
    GpuFrame gpu;
    gpu.count = 0;
    Texture *all[FRAMES * TEXTURES_PER_FRAME * 2];
    int created = 0;
    for (int frame = 0; frame < FRAMES; frame++) {
        // C3D_FrameBegin waits for the previous frame
        ExecuteGpuFrame(&gpu);
        PortGpuReleaseFrameBegin();
        PortGpuReleaseStats stats;
        PortGpuReleaseStatsGet(&stats);
        CHECK(stats.pending == 0 && stats.pendingBytes == 0);
        CHECK(accountedBytes == liveBytes);

        // Bound, drawn, then destroyed inside the frame
        for (int i = 0; i < TEXTURES_PER_FRAME; i++) {
            Texture *texture = CreateTexture();
            all[created++] = texture;
            gpu.reads[gpu.count++] = texture;
            DestroyTexture(texture);
            CHECK(!texture->freed);
        }
        // Frame submitted; destroyed after it, before the next
        Texture *late = CreateTexture();
        all[created++] = late;
        gpu.reads[gpu.count++] = late;
        DestroyTexture(late);

        PortGpuReleaseStatsGet(&stats);
        CHECK(stats.pending == TEXTURES_PER_FRAME + 1);
        CHECK(stats.pendingBytes == (TEXTURES_PER_FRAME + 1) * TEXTURE_BYTES);
        CHECK(accountedBytes == liveBytes + stats.pendingBytes);
    }
    ExecuteGpuFrame(&gpu);
    PortGpuReleaseFrameBegin();

    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0);
    CHECK(stats.peak == TEXTURES_PER_FRAME + 1);
    CHECK(stats.peakBytes == (TEXTURES_PER_FRAME + 1) * TEXTURE_BYTES);
    CHECK(stats.released == (unsigned long)created);
    CHECK(freedCount == (unsigned long)created);
    CHECK(accountedBytes == 0 && liveBytes == 0);
    for (int i = 0; i < created; i++) {
        free(all[i]->storage);
        delete all[i];
    }
}

void TestBurstGrowsQueue()
{
    const int BURST = 1000;
    Texture *burst[BURST];
    for (int i = 0; i < BURST; i++) {
        burst[i] = CreateTexture();
        DestroyTexture(burst[i]);
    }
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == (size_t)BURST);
    CHECK(stats.peak == (size_t)BURST);
    for (int i = 0; i < BURST; i++)
        CHECK(!burst[i]->freed);
    PortGpuReleaseFrameBegin();
    for (int i = 0; i < BURST; i++) {
        CHECK(burst[i]->freed);
        free(burst[i]->storage);
        delete burst[i];
    }
    PortGpuReleaseStatsGet(&stats);
    CHECK(stats.pending == 0 && stats.pendingBytes == 0);
    CHECK(accountedBytes == 0);
}

}  // namespace

int main()
{
    TestBoundTexturesDestroyedEveryFrame();
    TestBurstGrowsQueue();
    if (failures)
        return 1;
    printf("gpu_release_3ds: ok\n");
    return 0;
}
