#ifndef GTASA_3DS_MEMORY_H
#define GTASA_3DS_MEMORY_H

#include <stddef.h>

#define GTASA_3DS_STATIC_IMAGE_BUDGET (12 * 1024 * 1024)
#define GTASA_3DS_MAIN_STACK_SIZE (1024 * 1024)
#define GTASA_3DS_HEAP_BUDGET (48 * 1024 * 1024)
#define GTASA_3DS_LINEAR_HEAP_SIZE (60 * 1024 * 1024)
#define GTASA_3DS_STREAMING_MEMORY_BUDGET (20 * 1024 * 1024)
#define GTASA_3DS_STREAMING_BUFFER_SECTORS 1536
#define GTASA_3DS_DECODER_BUDGET (4 * 1024 * 1024)
#define GTASA_3DS_DECODER_STACK_SIZE (128 * 1024)
#define GTASA_3DS_WORKER_STACK_SIZE (64 * 1024)
#define GTASA_3DS_MIXER_STACK_SIZE (16 * 1024)
// task-6.43: skinning worker, no deep calls
#define GTASA_3DS_SKIN_STACK_SIZE (16 * 1024)
#define GTASA_3DS_WORKER_STACK_BUDGET (512 * 1024)
#define GTASA_3DS_AUDIO_OUTPUT_FRAMES 512
// task-50: superseded, 62.6 ms NDSP queue
// #define GTASA_3DS_AUDIO_OUTPUT_BUFFERS 4
// task-50: 93.9 ms NDSP queue at 32728 Hz
#define GTASA_3DS_AUDIO_OUTPUT_BUFFERS 6
#define GTASA_3DS_AUDIO_MAX_BUFFERS 32
#define GTASA_3DS_AUDIO_MAX_BUFFER_BYTES (1024 * 1024)
#define GTASA_3DS_AUDIO_PCM_BUDGET (4 * 1024 * 1024)
// task-6.95: buffer flag, creator writes every byte
#define GTASA_3DS_DSBCAPS_UNCLEARED 0x80000000u
// task-7.5: superseded, 128 ms per slot at 48 kHz
// #define GTASA_3DS_AUDIO_STREAM_SLOT_SIZE 0x6000
// task-7.5: 96 KiB per slot, 512 ms at 48 kHz stereo
#define GTASA_3DS_AUDIO_STREAM_SLOT_SIZE 0x18000
// task-6.28: pool cap; smaller grants get less
#define GTASA_3DS_TEXTURE_BUDGET (32 * 1024 * 1024)
// task-6.28: pool room kept for unstreamed textures
#define GTASA_3DS_TEXTURE_POOL_RESERVE (1024 * 1024)
// task-6.62: linear memory the pool leaves free
#define GTASA_3DS_LINEAR_SPARE (4 * 1024 * 1024)
#define GTASA_3DS_LOCKED_TEXTURE_BUDGET (8 * 1024 * 1024)
#define GTASA_3DS_TEXTURE_CONVERSION_BUDGET (4 * 1024 * 1024)
// task-55: superseded, mono render target only
// #define GTASA_3DS_RENDER_TARGET_BUDGET (1024 * 1024)
// task-62: superseded, stereo targets without offscreen bloom/shadow RTs
// #define GTASA_3DS_RENDER_TARGET_BUDGET (2 * 1024 * 1024)
#define GTASA_3DS_RENDER_TARGET_BUDGET (3 * 1024 * 1024)

struct PortWorkerStackWatermark {
    unsigned char *bottom;
    unsigned char *entry;
    size_t measured;
    size_t reserve;
};

struct PortMemoryUsage {
    size_t freeHeap;
    size_t freeLinear;
    size_t freeVram;
    size_t streamingResident;
    size_t streamingBuffers;
    // task-6.28: limits from the heap split
    size_t streamingBudget;
    // Texture pool: in use, awaiting release, limit
    size_t textureUsed;
    size_t textureQueued;
    size_t textureBudget;
    unsigned int failedAllocations;
    unsigned int degradedTextures;
    size_t degradedBytes;
};

#ifdef __cplusplus
extern "C" {
#endif

void PortMemoryInit();
void PortMemorySnapshot(const char *stage);
// Same lines as periodic, batched reports
// - task-6.30: without the main-stack scan
void PortMemoryReport(const char *stage);
// task-6.30: main-stack scan for lifecycle points
void PortMemoryStackCheck();
void PortMemoryGetUsage(PortMemoryUsage *usage);

unsigned int PortMemoryCapStreamingBuffer(unsigned int sectors);
void PortMemoryStreamingBufferAlloc(size_t bytes);
void PortMemoryStreamingBufferFree(size_t bytes);
void PortMemoryStreamingResident(int bytes);

void PortMemoryDecoderEnter();
void PortMemoryDecoderLeave();

int PortMemoryWorkerStackAlloc(size_t bytes);
void PortMemoryWorkerStackFree(size_t bytes);
void PortMemoryWorkerStackPrepare(PortWorkerStackWatermark *watermark, size_t stackBytes);
void PortMemoryWorkerStackCancel(PortWorkerStackWatermark *watermark);
size_t PortMemoryWorkerStackLeave(PortWorkerStackWatermark *watermark);

// task-6.28: budgets from the heap split
void PortMemorySetBudgets(size_t texture, size_t streaming);
size_t PortMemoryTextureBudget();
size_t PortMemoryStreamingBudget();
// Texture storage awaiting deferred release
void PortMemoryTextureQueued(size_t bytes);
void PortMemoryTextureDequeued(size_t bytes);
// Pool room; queued bytes count as free
// - task-6.62: at most the linear room
size_t PortMemoryTexturePoolFree();
// task-6.62: free linear memory above the spare
// - pending GPU releases count as free
size_t PortMemoryLinearRoom();
// task-6.62: linear bytes refused inside a frame
// - taken before the next streaming update
void PortMemoryLinearShortfall(size_t bytes);
size_t PortMemoryTakeLinearShortfall();

void PortMemoryTextureAlloc(size_t bytes, int onVram);
void PortMemoryTextureFree(size_t bytes, int onVram);
void PortMemoryTextureDegraded(size_t bytes);
void PortMemoryRasterAlloc(size_t bytes);
void PortMemoryRasterFree(size_t bytes);
void PortMemoryRenderTargetAlloc(size_t bytes);
void PortMemoryRenderTargetFree(size_t bytes);

#ifdef __cplusplus
}

class PortMemoryDecoderScope
{
public:
    PortMemoryDecoderScope() { PortMemoryDecoderEnter(); }
    ~PortMemoryDecoderScope() { PortMemoryDecoderLeave(); }
};
#endif

#endif
