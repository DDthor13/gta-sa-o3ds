#ifndef GTASA_3DS_MEMORY_H
#define GTASA_3DS_MEMORY_H

#include <stddef.h>
#include <stdint.h>

#ifndef PORT_MEMORY_USE_HEADER
#if defined(__3DS__) && !defined(GTASA_3DS_COUNTERS) && !defined(GTASA_3DS_TEST_HARNESS)
#define PORT_MEMORY_USE_HEADER 0
#else
#define PORT_MEMORY_USE_HEADER 1
#endif
#endif

#define GTASA_3DS_STATIC_IMAGE_BUDGET (12 * 1024 * 1024)
#define GTASA_3DS_MAIN_STACK_SIZE (256 * 1024)
#define GTASA_3DS_HEAP_BUDGET (48 * 1024 * 1024)
// Unclaimed sbrk headroom below which heap protection pauses capture and trims.
#define GTASA_3DS_HEAP_HEADROOM_LOW (3u * 1024u * 1024u)
// Unclaimed sbrk headroom required to resume geometry cache capture after pressure.
#define GTASA_3DS_HEAP_HEADROOM_RESUME (4u * 1024u * 1024u)
#define GTASA_3DS_LINEAR_HEAP_SIZE (60 * 1024 * 1024)
// Maximum streaming pool budget; smaller memory grants scale this down.
#define GTASA_3DS_STREAMING_MEMORY_BUDGET (22 * 1024 * 1024)
#define GTASA_3DS_STREAMING_BUFFER_SECTORS 1536
#define GTASA_3DS_DECODER_BUDGET (4 * 1024 * 1024)
#define GTASA_3DS_DECODER_STACK_SIZE (128 * 1024)
#define GTASA_3DS_WORKER_STACK_SIZE (64 * 1024)
#define GTASA_3DS_MIXER_STACK_SIZE (16 * 1024)
// Skinning workers only run shallow call stacks.
#define GTASA_3DS_SKIN_STACK_SIZE (16 * 1024)
#define GTASA_3DS_WORKER_STACK_BUDGET (512 * 1024)
#define GTASA_3DS_AUDIO_OUTPUT_FRAMES 512
// Six buffers provide a 93.9 ms NDSP queue at 32728 Hz.
#define GTASA_3DS_AUDIO_OUTPUT_BUFFERS 6
// One stream, 23 static channels, and a stop fade for each of the 24.
#define GTASA_3DS_AUDIO_MAX_BUFFERS 48
#define GTASA_3DS_AUDIO_MAX_BUFFER_BYTES (1024 * 1024)
#define GTASA_3DS_AUDIO_PCM_BUDGET (4 * 1024 * 1024)
// Buffer creation flag skipping zero-fill when the caller writes every byte.
#define GTASA_3DS_DSBCAPS_UNCLEARED 0x80000000u
// Each 96 KiB stream slot holds 512 ms of 48 kHz stereo audio.
#define GTASA_3DS_AUDIO_STREAM_SLOT_SIZE 0x18000
// Maximum texture pool budget; smaller memory grants scale this down.
#define GTASA_3DS_TEXTURE_BUDGET (34 * 1024 * 1024)
// Texture pool headroom reserved for non-streamed textures.
#define GTASA_3DS_TEXTURE_POOL_RESERVE (1024 * 1024)
// Minimum free linear memory kept available outside the texture pool.
#define GTASA_3DS_LINEAR_SPARE (8 * 1024 * 1024)
#define GTASA_3DS_LOCKED_TEXTURE_BUDGET (8 * 1024 * 1024)
#define GTASA_3DS_TEXTURE_CONVERSION_BUDGET (4 * 1024 * 1024)
#define GTASA_3DS_RENDER_TARGET_BUDGET (3 * 1024 * 1024)
// Heap block given back when a caller that cannot go on finds no memory.
#define GTASA_3DS_HEAP_RESCUE_RESERVE (128 * 1024)

// What a caller of PortMemoryMalloc does when the heap has no room.
enum PortMemoryNeed {
    // Uses the block without a check; game code passes 0 by default
    PORT_MEMORY_REQUIRED = 0,
    // Checks for NULL and goes on without the block
    PORT_MEMORY_OPTIONAL = 1,
    // Gives up its load, which streaming requests again
    PORT_MEMORY_RETRIED = 2,
    // operator new, which must not return NULL
    PORT_MEMORY_NEW = 3
};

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
    size_t streamingBudget;
    // Texture pool: in use, awaiting release, limit
    size_t textureUsed;
    size_t textureQueued;
    size_t textureBudget;
    unsigned int failedAllocations;
    unsigned int degradedTextures;
    size_t degradedBytes;
    unsigned int substitutedNow;
};

#ifdef __cplusplus
extern "C" {
#endif

void PortMemoryInit();
void PortMemorySnapshot(const char *stage);
// Batched snapshot logged periodically without scanning the main stack.
void PortMemoryReport(const char *stage);
// Scan the main stack watermark at key lifecycle checkpoints.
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

void PortMemorySetBudgets(size_t texture, size_t streaming);
size_t PortMemoryTextureBudget();
size_t PortMemoryStreamingBudget();
// Texture storage awaiting deferred release
void PortMemoryTextureQueued(size_t bytes);
void PortMemoryTextureDequeued(size_t bytes);
// Remaining texture pool budget treating queued deferred frees as available, capped by linear room.
size_t PortMemoryTexturePoolFree();
// Free linear memory above the spare threshold, including bytes pending deferred GPU release.
size_t PortMemoryLinearRoom();
// Accumulate and drain linear allocation shortfalls within a frame before streaming updates.
void PortMemoryLinearShortfall(size_t bytes);
size_t PortMemoryTakeLinearShortfall();

void PortMemoryTextureAlloc(size_t bytes, int onVram);
void PortMemoryTextureFree(size_t bytes, int onVram);
void PortMemoryTextureDegraded(size_t bytes);
void PortMemoryTextureSubstituted(int delta);
void PortMemoryRasterAlloc(size_t bytes);
void PortMemoryRasterFree(size_t bytes);
void PortMemoryRenderTargetAlloc(size_t bytes);
void PortMemoryRenderTargetFree(size_t bytes);
uint32_t linearSpaceFree(void);

#ifdef __cplusplus
}

// Allocate for a caller of the given PortMemoryNeed; only a failure costs more than malloc.
void *PortMemoryMalloc(size_t size, uint32_t need);
// Take the rescue reserve again when it was given back; main thread only.
void PortMemoryReserveRefill();
// Give the rescue reserve back to the heap; returns false when it is already gone.
bool PortMemoryReserveRelease();
// Return true when the decoder budget, not the heap, refuses this size on this thread.
bool PortMemoryDecoderRefuses(size_t bytes);
// Bytes in live wrapped allocations.
size_t PortMemoryHeapUsed();
// Failed heap allocations since start-up, and the size of the last one.
uint32_t PortMemoryFailedCount(size_t *lastBytes);
#ifdef GTASA_3DS_TEST_HARNESS
// Take all heap except keepBytes; returns the bytes taken by this call.
size_t PortMemoryTestFill(size_t keepBytes);
#endif

// Return true when linear RAM can satisfy a 128-byte-aligned contiguous allocation.
bool PortMemoryLinearCanAlloc(size_t bytes);
// Drain accumulated linear shortfall bytes and return the largest single failed allocation.
size_t PortMemoryDrainLinearShortfall(size_t *largestOut);
// Evict LRU assets and drain deferred frees until room and contiguous probe succeed.
bool PortMemoryRecoverLinearSpace(size_t needBytes, size_t probeBytes, bool (*evictOne)(void *),
                                  bool (*releaseDeferred)(void *), void *user);
// Return unclaimed sbrk heap headroom remaining below the effective process heap ceiling.
size_t PortMemoryHeapUnclaimed();
// Release free top-of-heap arena space back to sbrk; returns true if arena shrank.
bool PortMemoryHeapTrim();
// Trim heap and evict LRU models below low sbrk headroom; returns true if recovery ran.
bool PortMemoryRecoverHeapHeadroom(bool *capturePausedInOut, bool (*evictOne)(void *),
                                   bool (*releaseDeferred)(void *), void *user);
// Reclaim pending deferred GPU releases between frames; returns false if none pending.
bool PortRenderReleaseDeferred();
#ifndef __3DS__
// Install a host-test callback overriding contiguous linear allocation probes.
void PortMemorySetHostLinearCanAlloc(bool (*hook)(size_t bytes));
// Install a host-test callback overriding unclaimed sbrk heap headroom queries.
void PortMemorySetHostHeapUnclaimed(size_t (*hook)());
// Install a host-test callback overriding heap trim reclamation.
void PortMemorySetHostHeapTrim(bool (*hook)());
// Install a host-test callback overriding usable-size queries for headerless accounting.
void PortMemorySetHostUsableSize(size_t (*hook)(void *memory));
// Host-test entry points exercising the production headerless allocator path.
void *PortMemoryHostHeaderlessMalloc(size_t size);
void *PortMemoryHostHeaderlessCalloc(size_t count, size_t size);
void *PortMemoryHostHeaderlessMemalign(size_t alignment, size_t size);
void *PortMemoryHostHeaderlessRealloc(void *memory, size_t size);
void PortMemoryHostHeaderlessFree(void *memory);
void PortMemoryHostHeaderlessFreeR(void *reent, void *memory);
#endif

class PortMemoryDecoderScope
{
public:
    PortMemoryDecoderScope() { PortMemoryDecoderEnter(); }
    ~PortMemoryDecoderScope() { PortMemoryDecoderLeave(); }
};
#endif

#endif
