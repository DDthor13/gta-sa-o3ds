#include "render_internal_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

#include "decoded_tex_3ds.h"
#include "diagnostics_3ds.h"
#include "dxt_3ds.h"
#include "font_snap_3ds.h"
#include "gpu_release_3ds.h"
#include "pixel_font_3ds.h"
#include "radar_tiles_3ds.h"
#include "radar_upscale_3ds.h"
#include "raster_texels_3ds.h"
#include "render_hooks_3ds.h"
#include "stencil_shadow_3ds.h"
#include "suspend_3ds.h"
#include "texcache.h"
#include "texcache_reader_3ds.h"
#include "vfx_settings_3ds.h"

using namespace Render3ds;

namespace {

// Linear fog amount ramp on texture unit 1
const RwUInt32 FOG_RAMP_WIDTH = 128;
const RwUInt32 FOG_RAMP_HEIGHT = 8;
const RwUInt32 WHITE_TEXTURE_SIZE = 8;
const size_t MAX_TEXTURE_SOURCE_BYTES = GTASA_3DS_TEXTURE_CONVERSION_BUDGET;
// Soft byte threshold held between frames before checking linear headroom
const size_t MAX_DEFERRED_RELEASE_BYTES = 4 * 1024 * 1024;
const RwUInt32 D3DFMT_A8R8G8B8 = 21;
const RwUInt32 D3DFMT_X8R8G8B8 = 22;
const RwUInt32 D3DFMT_R5G6B5 = 23;
const RwUInt32 D3DFMT_A1R5G5B5 = 25;
const RwUInt32 D3DFMT_A4R4G4B4 = 26;
const RwUInt32 D3DFMT_DXT1 = 0x31545844;
const RwUInt32 D3DFMT_DXT3 = 0x33545844;
const RwUInt32 D3DFMT_DXT5 = 0x35545844;

#ifdef GTASA_3DS_TEST_HARNESS
u64 refuseEtcUntilTick;
uint32_t refuseEtcWarpMs;
#endif

// Temporarily overrides texture format during cached ETC1/ETC1A4 raster creation
int pendingEtcFormat = -1;
// Temporarily selects lossless GPU_A8 storage for monochrome font atlases.
bool pendingAlphaOnly = false;
// Re-entrant nesting depth forcing RGBA8 format for new textures
int rgba8TextureDepth = 0;
// Re-entrant nesting depth upgrading alpha-bearing decoded textures to RGBA8 format.
int hqAlphaTextureDepth = 0;
// Carries the decoded texture name across CreateDecodedRaster into CreateGpuTexture.
const char *pendingTextureName = NULL;

bool degradedLogged;

void TextureContentsChanged(RenderContext &c, RasterData *data);

RwUInt16 Read16(const RwUInt8 *data)
{
    return (RwUInt16)data[0] | ((RwUInt16)data[1] << 8);
}

RwUInt32 Read32(const RwUInt8 *data)
{
    return (RwUInt32)data[0] | ((RwUInt32)data[1] << 8) | ((RwUInt32)data[2] << 16) |
           ((RwUInt32)data[3] << 24);
}

RwUInt32 PowerOfTwo(RwUInt32 value)
{
    RwUInt32 result = 8;
    while (result < value && result < MAX_TEXTURE_SIZE)
        result <<= 1;
    return result;
}

// Bound deferred storage between frames
// - only submitted frames can read it then
// - wait for them, then release everything
void ReclaimBetweenFrames()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (frameActive ||
        !PortGpuReleaseShouldReclaim(stats.pendingBytes, linearSpaceFree(), GTASA_3DS_LINEAR_SPARE,
                                     MAX_DEFERRED_RELEASE_BYTES))
        return;
    DrainGxQueueNow();
    PortGpuReleaseFrameBegin();
    releaseWaits++;
}

// Account for deferred texture bytes leaving the queue before freeing linear storage
void FreeQueuedTextureStorage(void *storage, size_t bytes)
{
    PortMemoryTextureDequeued(bytes);
    FreeTextureStorage(storage, bytes);
}

// The GPU may read it until next frame
// - accounting drops only at the real free
void ReleaseTextureStorage(void *storage, size_t bytes)
{
    if (graphicsOpen && PortGpuReleaseDefer(FreeQueuedTextureStorage, storage, bytes)) {
        PortMemoryTextureQueued(bytes);
        ReclaimBetweenFrames();
        return;
    }
    if (graphicsOpen) {
        PortDiagFailure("gpu release queue", NULL, 0);
        DrainGxQueueNow();
    }
    FreeTextureStorage(storage, bytes);
}

void ReleaseVramTextureStorage(void *storage, size_t bytes)
{
    if (graphicsOpen && PortGpuReleaseDefer(FreeVramTextureStorage, storage, bytes)) {
        ReclaimBetweenFrames();
        return;
    }
    if (graphicsOpen) {
        PortDiagFailure("gpu release queue", NULL, 0);
        DrainGxQueueNow();
    }
    FreeVramTextureStorage(storage, bytes);
}

void LinkVramGameTextureTail(RasterData *data)
{
    data->vramPrev = vramListTail;
    data->vramNext = NULL;
    if (vramListTail)
        vramListTail->vramNext = data;
    else
        vramListHead = data;
    vramListTail = data;
    vramGameTexCount++;
    vramGameTexBytes += data->gpuBytes;
}

void UnlinkVramGameTexture(RasterData *data)
{
    if (!data || !data->vramGameTex)
        return;
    if (data->vramPrev)
        data->vramPrev->vramNext = data->vramNext;
    else
        vramListHead = data->vramNext;
    if (data->vramNext)
        data->vramNext->vramPrev = data->vramPrev;
    else
        vramListTail = data->vramPrev;
    data->vramPrev = NULL;
    data->vramNext = NULL;
    data->vramGameTex = false;
    if (vramGameTexCount > 0u)
        vramGameTexCount--;
    if (vramGameTexBytes >= data->gpuBytes)
        vramGameTexBytes -= data->gpuBytes;
    else
        vramGameTexBytes = 0u;
}

void DemoteAllVramGameTextures(bool gpuAlreadyIdle)
{
    bool idle = gpuAlreadyIdle;
    while (vramListHead) {
        RasterData *victim = vramListHead;
        if (!DemoteVramGameTexture(victim, idle, !frameActive))
            break;
        idle = true;
    }
}

struct PendingPromoteFree {
    void *storage;
    size_t bytes;
};

void FlushPendingPromoteFrees(PendingPromoteFree *pendingFrees, uint32_t *pendingFreeCount)
{
    if (*pendingFreeCount == 0u)
        return;
    bool drained = false;
    for (uint32_t i = 0u; i < *pendingFreeCount; i++) {
        if (graphicsOpen &&
            PortGpuReleaseDefer(FreeQueuedTextureStorage, pendingFrees[i].storage, pendingFrees[i].bytes)) {
            PortMemoryTextureQueued(pendingFrees[i].bytes);
            continue;
        }
        if (graphicsOpen && !drained) {
            PortDiagFailure("gpu release queue", NULL, 0);
            DrainGxQueueNow();
            drained = true;
        }
        FreeTextureStorage(pendingFrees[i].storage, pendingFrees[i].bytes);
    }
    *pendingFreeCount = 0u;
    if (!drained)
        ReclaimBetweenFrames();
}

bool VramBankCanAllocContig(size_t bytes, vramAllocPos bank)
{
    if (bytes == 0u)
        return true;
    void *probe = vramAllocAt(bytes, bank);
    if (!probe)
        return false;
    vramFree(probe);
    return true;
}

bool VramHasContigReserve(size_t contigBytes)
{
    if (contigBytes == 0u)
        return true;
    return VramBankCanAllocContig(contigBytes, VRAM_ALLOC_A) || VramBankCanAllocContig(contigBytes, VRAM_ALLOC_B);
}

size_t ActiveContigReserveBytes()
{
    size_t pendingCopy = cameraCopyEnabled ? ModeCameraCopyBytes(activeTop2DMode) : 0u;
    size_t modePlane = PortTop2DTargetBytes(activeTop2DMode) / 2u;
    return PortVramTexRequiredContigBytes(pendingCopy, modePlane);
}

// Allocate texture VRAM preferring Bank B and keeping one contiguous single-bank reserve free.
void *AllocVramForGameTexture(size_t bytes, size_t contigReserve)
{
    void *dst = vramAllocAt(bytes, VRAM_ALLOC_B);
    if (dst) {
        if (((uintptr_t)dst & 15u) == 0u && VramHasContigReserve(contigReserve))
            return dst;
        vramFree(dst);
    }
    dst = vramAllocAt(bytes, VRAM_ALLOC_A);
    if (dst) {
        if (((uintptr_t)dst & 15u) == 0u && VramHasContigReserve(contigReserve))
            return dst;
        vramFree(dst);
    }
    return NULL;
}

RasterData *FindUnusedVramVictim(PortVramBank preferredBank)
{
    if (preferredBank != PORT_VRAM_BANK_NONE) {
        for (RasterData *cur = vramListHead; cur; cur = cur->vramNext) {
            if ((!frameActive || cur->vramLastUsedFrame != frameSerial) &&
                PortVramAddressBank((uintptr_t)cur->texture.data) == preferredBank)
                return cur;
        }
    }
    for (RasterData *cur = vramListHead; cur; cur = cur->vramNext) {
        if (!frameActive || cur->vramLastUsedFrame != frameSerial)
            return cur;
    }
    return NULL;
}

RasterData *FindAnyVramVictim(PortVramBank preferredBank)
{
    if (preferredBank != PORT_VRAM_BANK_NONE) {
        for (RasterData *cur = vramListHead; cur; cur = cur->vramNext) {
            if (PortVramAddressBank((uintptr_t)cur->texture.data) == preferredBank)
                return cur;
        }
    }
    return vramListHead;
}

RasterData *FindStaleVramVictim(PortVramBank preferredBank)
{
    if (preferredBank != PORT_VRAM_BANK_NONE) {
        for (RasterData *cur = vramListHead; cur; cur = cur->vramNext) {
            if (!PortVramTexIsStale(frameSerial, cur->vramLastUsedFrame, PORT_VRAM_TEX_STALE_FRAMES))
                break;
            if (PortVramAddressBank((uintptr_t)cur->texture.data) == preferredBank)
                return cur;
        }
    }
    if (vramListHead && PortVramTexIsStale(frameSerial, vramListHead->vramLastUsedFrame, PORT_VRAM_TEX_STALE_FRAMES))
        return vramListHead;
    return NULL;
}

bool PromoteVramGameTexture(RasterData *data, size_t contigReserve, PendingPromoteFree *outFree)
{
    size_t bytes = data->gpuBytes;
    void *oldLinear = data->texture.data;
    if (!oldLinear || ((uintptr_t)oldLinear & 15u) != 0u)
        return false;
    void *vramDst = AllocVramForGameTexture(bytes, contigReserve);
    if (!vramDst)
        return false;
    GSPGPU_FlushDataCache(oldLinear, bytes);
    EnsureGxQueueRoom(2);
    GX_TextureCopy((u32 *)oldLinear, 0, (u32 *)vramDst, 0, (u32)bytes, GX_TRANSFER_RAW_COPY(1));
    data->texture.data = vramDst;
    data->physAddress = osConvertVirtToPhys(vramDst);
    data->vram = true;
    data->vramGameTex = true;
    data->vramLastUsedFrame = frameSerial;
    LinkVramGameTextureTail(data);
    NoteVramCameraCopyChange(data);
    vramPromotedCount++;
    TextureContentsChanged(mainContext, data);
    PortMemoryTextureAlloc(bytes, 1);
    outFree->storage = oldLinear;
    outFree->bytes = bytes;
    return true;
}

// Sum VRAM bytes of camera copy rasters, walking the raster list only after a change.
size_t VramCameraCopyBytes()
{
    if (vramCameraCopyBytes.known)
        return vramCameraCopyBytes.bytes;
    size_t bytes = 0u;
    unsigned walked = 0u;
    for (RasterData *data = rasterDataHead; data; data = data->allNext) {
        walked++;
        if (HoldsVramCameraCopy(data))
            bytes += data->gpuBytes;
    }
    PortCountersRasterWalk(walked);
    vramCameraCopyBytes.Set(bytes);
    return bytes;
}

// Compute unallocated VRAM bytes still needed for mode-dependent camera copy and bloom targets.
size_t PendingLazyVramTargetBytes()
{
    size_t pending = 0u;
    if (cameraCopyEnabled) {
        size_t needCopy = ModeCameraCopyBytes(activeTop2DMode);
        size_t haveCopy = VramCameraCopyBytes();
        if (haveCopy < needCopy)
            pending += needCopy - haveCopy;
    }
    if (PortVfxGetBloom()) {
        for (int i = 0; i < 2; i++) {
            if (!bloomTargets[i])
                pending += BLOOM_TARGET_BYTES;
        }
    }
    return pending;
}

size_t EffectiveVramFreeForPromote()
{
    size_t freeBytes = vramSpaceFree();
    size_t pending = PendingLazyVramTargetBytes();
    return freeBytes > pending ? freeBytes - pending : 0u;
}

// VRAM room figures of one promotion pass, measured again only after VRAM changed.
struct PromoteRoom {
    size_t contigReserve;
    size_t freeBytes;
    bool bankAContig;
    bool contigOk;
    bool known;
};

void MeasurePromoteRoom(PromoteRoom &room)
{
    if (room.known)
        return;
    room.freeBytes = EffectiveVramFreeForPromote();
    room.bankAContig = VramBankCanAllocContig(room.contigReserve, VRAM_ALLOC_A);
    room.contigOk = room.bankAContig || VramBankCanAllocContig(room.contigReserve, VRAM_ALLOC_B);
    room.known = true;
}

bool RoomToPromote(PromoteRoom &room, const RasterData *data)
{
    MeasurePromoteRoom(room);
    return PortVramTexShouldPromote(vramTexEnabled, true, false, false, false, false, false, data->gpuBytes,
                                    data->vramUseHits, room.freeBytes, vramGameTexBytes, room.contigOk);
}

// Demote one stale VRAM texture, preferring the bank that lacks contiguous room.
bool EvictStaleVramGameTexture(PromoteRoom &room, PendingPromoteFree *pendingFrees, uint32_t *pendingFreeCount)
{
    MeasurePromoteRoom(room);
    RasterData *victim = FindStaleVramVictim(room.bankAContig ? PORT_VRAM_BANK_NONE : PORT_VRAM_BANK_A);
    if (!victim)
        return false;
    // Defer displaced promotion buffers before demoting stale VRAM entries.
    FlushPendingPromoteFrees(pendingFrees, pendingFreeCount);
    room.known = false;
    if (!DemoteVramGameTexture(victim, true, true))
        return false;
    victim->vramUseHits = 0u;
    vramEvictedCount++;
    return true;
}

RwUInt32 TiledOffset(RwUInt32 x, RwUInt32 y, RwUInt32 width)
{
    const RwUInt32 morton = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
                            ((x & 4) << 2) | ((y & 4) << 3);
    return ((y >> 3) * (width >> 3) + (x >> 3)) * 64 + morton;
}

// PICA rows run bottom to top
// - v = 0 samples the last stored row
// - each mip level has its own width
RwUInt32 TexelOffset(const C3D_Tex &texture, RwUInt32 level, RwUInt32 x, RwUInt32 y)
{
    RwUInt32 width = (RwUInt32)texture.width >> level;
    RwUInt32 height = (RwUInt32)texture.height >> level;
    return TiledOffset(x, height - 1 - y, width);
}

void WriteTexel(RasterData *data, RwUInt32 level, RwUInt32 x, RwUInt32 y, RwUInt32 width,
                RwUInt8 red, RwUInt8 green, RwUInt8 blue, RwUInt8 alpha)
{
    u32 size;
    RwUInt8 *pixels = (RwUInt8 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    RwUInt32 offset = TexelOffset(data->texture, level, x, y);
    if (data->texture.fmt == GPU_RGBA8) {
        ((RwUInt32 *)pixels)[offset] = PortPackRgba8(red, green, blue, alpha);
    } else if (data->texture.fmt == GPU_RGB565) {
        ((RwUInt16 *)pixels)[offset] = PortPackRgb565Dither(red, green, blue, x, y);
    } else {
        ((RwUInt16 *)pixels)[offset] = PortPackRgba4Dither(red, green, blue, alpha, x, y);
    }
}

// Rebinding clears the GPU texture cache while keeping bound pointers visible to ForgetBoundRaster
void TextureContentsChanged(RenderContext &c, RasterData *data)
{
    if (c.native.texture == &data->texture) {
        c.native.textureValid = false;
        if (graphicsOpen && !c.direct.active)
            C3D_TexBind(0, &data->texture);
    }
    if (c.passTexture == &data->texture) {
        c.passTextureValid = false;
        if (graphicsOpen && !c.direct.active)
            C3D_TexBind(2, &data->texture);
    }
}

// Morton X and Y bit masks from TiledOffset never overlap, so parts add
RwUInt32 TiledXBits(RwUInt32 x)
{
    return (x & 1) | ((x & 2) << 1) | ((x & 4) << 2);
}

RwUInt32 TiledYBits(RwUInt32 y)
{
    return ((y & 1) << 1) | ((y & 2) << 2) | ((y & 4) << 3);
}

// TexelOffset of a row's first texel, without x
RwUInt32 TiledRowBase(RwUInt32 y, RwUInt32 levelWidth, RwUInt32 levelHeight)
{
    RwUInt32 tiledY = levelHeight - 1 - y;
    return (tiledY >> 3) * (levelWidth >> 3) * 64 + TiledYBits(tiledY);
}

// Tile and convert one BGRA mip level without flushing the CPU data cache
void UploadLevelNoFlush(RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width, RwUInt32 height)
{
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    u32 size;
    void *storage = C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    RwUInt32 levelWidth = (RwUInt32)data->texture.width >> level;
    RwUInt32 levelHeight = (RwUInt32)data->texture.height >> level;
    if (data->texture.fmt == GPU_RGBA8) {
        RwUInt32 *pixels = (RwUInt32 *)storage;
        for (RwUInt32 y = 0; y < levelHeight; y++) {
            RwUInt32 sy = y < height ? y : height - 1;
            const RwUInt8 *row = source + sy * width * 4;
            RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
            for (RwUInt32 x = 0; x < levelWidth; x++) {
                RwUInt32 sx = x < width ? x : width - 1;
                const RwUInt8 *pixel = row + sx * 4;
                RwUInt32 offset = rowBase + (x >> 3) * 64 + TiledXBits(x);
                RwUInt8 alpha = data->alpha ? pixel[3] : 255;
                pixels[offset] = PortPackRgba8(pixel[2], pixel[1], pixel[0], alpha);
            }
        }
        return;
    }
    RwUInt16 *pixels = (RwUInt16 *)storage;
    bool rgb565 = data->texture.fmt == GPU_RGB565;
    for (RwUInt32 y = 0; y < levelHeight; y++) {
        RwUInt32 sy = y < height ? y : height - 1;
        const RwUInt8 *row = source + sy * width * 4;
        RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
        for (RwUInt32 x = 0; x < levelWidth; x++) {
            RwUInt32 sx = x < width ? x : width - 1;
            const RwUInt8 *pixel = row + sx * 4;
            RwUInt32 offset = rowBase + (x >> 3) * 64 + TiledXBits(x);
            RwUInt8 red = pixel[2], green = pixel[1], blue = pixel[0];
            if (rgb565) {
                pixels[offset] = PortPackRgb565Dither(red, green, blue, x, y);
            } else {
                RwUInt8 alpha = data->alpha ? pixel[3] : 255;
                pixels[offset] = PortPackRgba4Dither(red, green, blue, alpha, x, y);
            }
        }
    }
}

void Expand565(RwUInt16 pixel, RwUInt8 *rgba)
{
    RwUInt32 red = (pixel >> 11) & 31;
    RwUInt32 green = (pixel >> 5) & 63;
    RwUInt32 blue = pixel & 31;
    rgba[0] = (RwUInt8)((red << 3) | (red >> 2));
    rgba[1] = (RwUInt8)((green << 2) | (green >> 4));
    rgba[2] = (RwUInt8)((blue << 3) | (blue >> 2));
    rgba[3] = 255;
}

void DecodeColorBlock(const RwUInt8 *block, RwUInt8 rgba[16][4], bool fourColor, bool punchThrough)
{
    RwUInt8 colors[4][4];
    RwUInt16 first = Read16(block);
    RwUInt16 second = Read16(block + 2);
    Expand565(first, colors[0]);
    Expand565(second, colors[1]);
    PortDxtInterpolate(first, second, fourColor, punchThrough, colors);
    RwUInt32 indices = Read32(block + 4);
    for (int pixel = 0; pixel < 16; pixel++) {
        int index = (indices >> (pixel * 2)) & 3;
        memcpy(rgba[pixel], colors[index], 4);
    }
}

void DecodeAlphaBlock(const RwUInt8 *block, RwUInt32 format, RwUInt8 rgba[16][4])
{
    if (format == D3DFMT_DXT3) {
        for (int pixel = 0; pixel < 16; pixel++) {
            RwUInt8 alpha = (block[pixel / 2] >> ((pixel & 1) * 4)) & 15;
            rgba[pixel][3] = alpha | (alpha << 4);
        }
        return;
    }

    RwUInt8 alpha[8];
    alpha[0] = block[0];
    alpha[1] = block[1];
    if (alpha[0] > alpha[1]) {
        for (int i = 1; i < 7; i++)
            alpha[i + 1] = (RwUInt8)(((7 - i) * alpha[0] + i * alpha[1] + 3) / 7);
    } else {
        for (int i = 1; i < 5; i++)
            alpha[i + 1] = (RwUInt8)(((5 - i) * alpha[0] + i * alpha[1] + 2) / 5);
        alpha[6] = 0;
        alpha[7] = 255;
    }
    for (int pixel = 0; pixel < 16; pixel++) {
        RwUInt32 bit = pixel * 3;
        RwUInt32 packed = (RwUInt32)block[2 + bit / 8] | ((RwUInt32)block[3 + bit / 8] << 8) |
                          ((RwUInt32)block[4 + bit / 8] << 16);
        rgba[pixel][3] = alpha[(packed >> (bit & 7)) & 7];
    }
}

void UploadDXT(RenderContext &c, RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width,
               RwUInt32 height, RwUInt32 format)
{
    if (!data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    unsigned long long start = PortCountersNow();
    RwUInt32 blockSize = format == D3DFMT_DXT1 ? 8 : 16;
    for (RwUInt32 by = 0; by < (height + 3) / 4; by++) {
        for (RwUInt32 bx = 0; bx < (width + 3) / 4; bx++) {
            const RwUInt8 *block = source + (by * ((width + 3) / 4) + bx) * blockSize;
            RwUInt8 rgba[16][4];
            if (format == D3DFMT_DXT1) {
                DecodeColorBlock(block, rgba, false, data->alpha);
            } else {
                DecodeColorBlock(block + 8, rgba, true, false);
                DecodeAlphaBlock(block, format, rgba);
            }
            for (RwUInt32 py = 0; py < 4; py++) {
                for (RwUInt32 px = 0; px < 4; px++) {
                    RwUInt32 x = bx * 4 + px;
                    RwUInt32 y = by * 4 + py;
                    if (x < data->texture.width >> level && y < data->texture.height >> level) {
                        RwUInt8 *color = rgba[py * 4 + px];
                        WriteTexel(data, level, x, y, width, color[0], color[1], color[2],
                                   data->alpha ? color[3] : 255);
                    }
                }
            }
        }
    }
    PortCountersAdd(PORT_COST_TEXTURE, start);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(c, data);
}

// Leave an over-budget texture unallocated so it consumes zero GPU memory:
// - binds white texture, returns zeroes on lock, and skips uploads on unlock
bool DegradeTexture(RasterData *data, int maxLevel, bool alpha, size_t bytes)
{
    data->allocated = false;
    data->alpha = alpha;
    data->levels = (RwUInt32)maxLevel + 1;
    data->gpuBytes = 0;
    data->physAddress = 0;
    data->baseParam = 0;
    if (!data->substituted) {
        data->substituted = true;
        substitutedNow++;
        PortMemoryTextureSubstituted(1);
    }
    PortMemoryTextureDegraded(bytes);
    PortTexCacheNotePressure();
    return true;
}

// Ensure texture pool budget and linear spare fit bytes, reclaiming deferred frees when safe:
// - between frames, wait for GPU completion so pending deletions free pool and linear room
// - inside an active frame, deferred storage stays live for in-flight draw commands
bool TexturePoolFits(size_t bytes)
{
    size_t budget = PortMemoryTextureBudget();
    size_t liveLinear = linearSpaceFree();
    bool poolOk = gpuTextureBytes <= budget && bytes <= budget - gpuTextureBytes;
    bool linearOk = liveLinear >= GTASA_3DS_LINEAR_SPARE && bytes <= liveLinear - GTASA_3DS_LINEAR_SPARE;
    if (poolOk && linearOk)
        return true;
    if (bytes > PortMemoryTexturePoolFree() || PortMemoryLinearRoom() < bytes)
        return false;
    if (frameActive)
        return poolOk && PortMemoryLinearRoom() >= bytes;
    if (!ReleaseDeferred())
        return false;
    liveLinear = linearSpaceFree();
    poolOk = gpuTextureBytes <= budget && bytes <= budget - gpuTextureBytes;
    linearOk = liveLinear >= GTASA_3DS_LINEAR_SPARE && bytes <= liveLinear - GTASA_3DS_LINEAR_SPARE;
    return poolOk && linearOk;
}

struct NativeTextureHeader {
    RwUInt32 id;
    RwUInt32 filterAndAddress;
    RwChar name[32];
    RwChar mask[32];
    RwInt32 format;
    RwUInt32 d3dFormat;
    RwUInt16 width;
    RwUInt16 height;
    RwUInt8 depth;
    RwUInt8 numMipLevels;
    RwUInt8 type;
    RwUInt8 flags;
};

bool NativeHasAlpha(const NativeTextureHeader &header)
{
    if (header.d3dFormat == D3DFMT_A8R8G8B8 || header.d3dFormat == D3DFMT_DXT3 ||
        header.d3dFormat == D3DFMT_DXT5 || header.d3dFormat == D3DFMT_A1R5G5B5 ||
        header.d3dFormat == D3DFMT_A4R4G4B4)
        return true;
    return (header.flags & 1) != 0;
}

RwTexDictionary *NewestDictionaryCB(RwTexDictionary *dictionary, void *out)
{
    *(RwTexDictionary **)out = dictionary;
    return NULL;
}

RwTexture *AnyTextureCB(RwTexture *, void *out)
{
    *(bool *)out = true;
    return NULL;
}

// Log at most one degraded-texture notice per texture dictionary:
// - an empty newest dictionary resets degradedLogged because incoming textures load into it
void NoteDictionaryTexture(const NativeTextureHeader &header, const RasterData *data)
{
    RwTexDictionary *dictionary = NULL;
    bool filled = false;
    RwTexDictionaryForAllTexDictionaries(NewestDictionaryCB, &dictionary);
    if (dictionary)
        RwTexDictionaryForAllTextures(dictionary, AnyTextureCB, &filled);
    if (!filled)
        degradedLogged = false;
    if (data->allocated || degradedLogged)
        return;
    degradedLogged = true;
    PortMemoryUsage usage;
    PortMemoryGetUsage(&usage);
    char detail[112];
    snprintf(detail, sizeof(detail), "%s %ux%u; total %u textures, %lu KiB refused", header.name,
             (unsigned)header.width, (unsigned)header.height, usage.degradedTextures,
             (unsigned long)(usage.degradedBytes / 1024));
    PortDiagEvent("texture degraded", detail);
}

bool IsAlphaFontCandidate(const NativeTextureHeader &header, bool alpha)
{
    if (!alpha)
        return false;
    if (strcasecmp(header.name, "font1") != 0 && strcasecmp(header.name, "font2") != 0)
        return false;
    if (header.width < 64 || header.height < 64 || header.width > MAX_TEXTURE_SIZE || header.height > MAX_TEXTURE_SIZE)
        return false;
    if ((header.width & (header.width - 1)) != 0 || (header.height & (header.height - 1)) != 0)
        return false;
    return header.d3dFormat == D3DFMT_DXT3 || header.d3dFormat == D3DFMT_DXT5 || header.d3dFormat == D3DFMT_A8R8G8B8;
}

bool ExtractPureWhiteAlpha(const RwUInt8 *source, RwUInt32 size, RwUInt32 width, RwUInt32 height, RwUInt32 format,
                           uint8_t *alphaOut)
{
    if (format == D3DFMT_DXT3 || format == D3DFMT_DXT5) {
        RwUInt32 blocksX = (width + 3) / 4;
        RwUInt32 blocksY = (height + 3) / 4;
        if (size < blocksX * blocksY * 16)
            return false;
        for (RwUInt32 by = 0; by < blocksY; by++) {
            for (RwUInt32 bx = 0; bx < blocksX; bx++) {
                const RwUInt8 *block = source + (by * blocksX + bx) * 16;
                RwUInt8 rgba[16][4];
                DecodeColorBlock(block + 8, rgba, true, false);
                DecodeAlphaBlock(block, format, rgba);
                for (RwUInt32 py = 0; py < 4; py++) {
                    for (RwUInt32 px = 0; px < 4; px++) {
                        RwUInt32 x = bx * 4 + px;
                        RwUInt32 y = by * 4 + py;
                        if (x < width && y < height) {
                            const RwUInt8 *c = rgba[py * 4 + px];
                            if (c[3] >= 16 && (c[0] < 240 || c[1] < 240 || c[2] < 240))
                                return false;
                            alphaOut[(size_t)y * width + x] = c[3];
                        }
                    }
                }
            }
        }
        return true;
    }
    if (format == D3DFMT_A8R8G8B8) {
        size_t count = (size_t)width * height;
        if (size < count * 4)
            return false;
        for (size_t i = 0; i < count; i++) {
            const RwUInt8 *c = source + i * 4;
            if (c[3] >= 16 && (c[0] < 240 || c[1] < 240 || c[2] < 240))
                return false;
            alphaOut[i] = c[3];
        }
        return true;
    }
    return false;
}

void UploadAlphaLevelNoFlush(RasterData *data, RwUInt32 level, const uint8_t *alpha, RwUInt32 width, RwUInt32 height)
{
    u32 size = 0;
    RwUInt8 *dst = (RwUInt8 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    RwUInt32 levelWidth = (RwUInt32)data->texture.width >> level;
    RwUInt32 levelHeight = (RwUInt32)data->texture.height >> level;
    for (RwUInt32 y = 0; y < levelHeight; y++) {
        RwUInt32 sy = y < height ? y : height - 1;
        const uint8_t *row = alpha + (size_t)sy * width;
        RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
        for (RwUInt32 x = 0; x < levelWidth; x++) {
            RwUInt32 sx = x < width ? x : width - 1;
            dst[rowBase + (x >> 3) * 64 + TiledXBits(x)] = row[sx];
        }
    }
}

RwRaster *CreateAlphaFontRaster(RwUInt32 width, RwUInt32 height, const uint8_t *level0Alpha, RwUInt32 levels,
                                bool nearestOnly)
{
    if (!level0Alpha || width < 8 || height < 8 || width > MAX_TEXTURE_SIZE || height > MAX_TEXTURE_SIZE)
        return NULL;
    if ((width & (width - 1)) != 0 || (height & (height - 1)) != 0)
        return NULL;
    if (levels < 1)
        levels = 1;
    pendingAlphaOnly = true;
    pendingDecodedLevels = levels;
    suppressTextureDegrade = true;
    RwRaster *raster = RwRasterCreate((RwInt32)width, (RwInt32)height, 32,
                                      rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                          (levels > 1 ? rwRASTERFORMATMIPMAP : 0) | rwRASTERFORMAT8888);
    pendingAlphaOnly = false;
    pendingDecodedLevels = 0;
    suppressTextureDegrade = false;
    if (!raster)
        return NULL;
    RasterData *data = GetRasterData(raster);
    if (!data || !data->allocated || data->texture.fmt != GPU_A8) {
        RwRasterDestroy(raster);
        return NULL;
    }
    data->alphaOnly = true;
    data->nearestOnly = nearestOnly;
    UploadAlphaLevelNoFlush(data, 0, level0Alpha, width, height);
    if (data->levels > 1) {
        uint8_t *bufA = (uint8_t *)malloc((size_t)(width >> 1) * (height >> 1));
        uint8_t *bufB = data->levels > 2 ? (uint8_t *)malloc((size_t)(width >> 2) * (height >> 2)) : NULL;
        if (!bufA || (data->levels > 2 && !bufB)) {
            free(bufA);
            free(bufB);
            RwRasterDestroy(raster);
            return NULL;
        }
        const uint8_t *prev = level0Alpha;
        RwUInt32 prevW = width;
        RwUInt32 prevH = height;
        for (RwUInt32 level = 1; level < data->levels; level++) {
            uint8_t *dst = (level & 1u) ? bufA : bufB;
            PortFontDownsampleAlphaMip(prev, prevW, prevH, dst);
            prevW >>= 1;
            prevH >>= 1;
            UploadAlphaLevelNoFlush(data, level, dst, prevW, prevH);
            prev = dst;
        }
        free(bufA);
        free(bufB);
    }
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(mainContext, data);
    return raster;
}

// Allocate a decoded texture raster, dropping top mip levels before degrading.
RwRaster *CreateDecodedRaster(RwUInt32 srcWidth, RwUInt32 srcHeight, RwUInt32 srcLevels, bool alpha, bool isRadar,
                              bool allowSkip, RwUInt32 *outSkip)
{
    *outSkip = 0;
    if (!allowSkip || srcWidth == 0 || srcHeight == 0) {
        return RwRasterCreate(srcWidth, srcHeight, 32,
                              rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                  (srcLevels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                  (alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    }
    RwUInt32 initialSkip = PortDecodedTexInitialSkip(srcWidth, srcHeight, srcLevels, isRadar);
    RwUInt32 skip = initialSkip;
    for (;;) {
        uint32_t allocWidth = 0;
        uint32_t allocHeight = 0;
        PortDecodedTexShiftedDims(srcWidth, srcHeight, skip, &allocWidth, &allocHeight);
        uint32_t allocLevels = PortDecodedTexLevelCount(srcLevels, skip);
        uint32_t nextSkip = PortDecodedTexNextSkip(srcWidth, srcHeight, srcLevels, skip);
        pendingDecodedLevels = allocLevels;
        suppressTextureDegrade = nextSkip > 0;
        RwRaster *raster = RwRasterCreate((RwInt32)allocWidth, (RwInt32)allocHeight, 32,
                                          rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                              (allocLevels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                              (alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
        pendingDecodedLevels = 0;
        suppressTextureDegrade = false;
        if (raster) {
            if (skip > initialSkip)
                decodedMipDropped++;
            else if (skip > 0)
                decodedMipSkipped++;
            *outSkip = skip;
            return raster;
        }
        if (nextSkip == 0)
            return NULL;
        skip = nextSkip;
    }
}

}  // namespace

namespace Render3ds {

size_t gpuTextureBytes;
size_t lockedTextureBytes;
bool vramTexEnabled = true;
RasterData *vramListHead;
RasterData *vramListTail;
PortVramTexPendingRing vramPendingRing;
PortVramTexBackoff vramPromoteBackoff;
PortVramTexByteCount vramCameraCopyBytes;
size_t vramGameTexBytes;
unsigned vramGameTexCount;
unsigned vramPromotedCount;
unsigned vramDemotedCount;
unsigned vramEvictedCount;
C3D_Tex whiteTexture;
u32 whiteTexturePhysAddress;
C3D_Tex fogRamp;
u32 fogRampPhysAddress;
unsigned releaseWaits;
unsigned textureLinearFails;
uint32_t substitutedNow;
size_t largestTexture;
// Overrides mip count and suppresses degradation while testing smaller mip fallbacks
RwUInt32 pendingDecodedLevels = 0;
bool suppressTextureDegrade = false;
unsigned decodedMipSkipped = 0;
unsigned decodedMipDropped = 0;

void ReleasePixels(RasterData &data)
{
    if (data.pixels) {
        lockedTextureBytes -= data.pixelBytes;
        PortMemoryRasterFree(data.pixelBytes);
        free(data.pixels);
        data.pixels = NULL;
        data.pixelBytes = 0;
    }
}

// Free texture storage the GPU finished with
// - raster textures are 2D in linear memory
void FreeTextureStorage(void *storage, size_t bytes)
{
    linearFree(storage);
    gpuTextureBytes -= bytes;
    PortMemoryTextureFree(bytes, false);
}

void FreeVramTextureStorage(void *storage, size_t bytes)
{
    vramFree(storage);
    PortMemoryTextureFree(bytes, 1);
}

// Run and wait until every queued GX command and completion callback finishes
void DrainGxQueueNow()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    unsigned long long waitStart = PortCountersNow();
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    while (queue->lastEntry < queue->numEntries) {
        gxCmdQueueWait(queue, -1);
        if (queue->lastEntry < queue->numEntries)
            gxCmdQueueRun(queue);
    }
    gxCmdQueueWait(queue, -1);
    gxCmdQueueStop(queue);
    gxCmdQueueClear(queue);
    PortCountersRenderWait(waitStart);
}

// Drain queued GX commands within one shared timeout so suspend never stalls.
void DrainGxQueueTimeout(s64 timeoutNs)
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return;
    gxCmdQueue_s *queue = &__C3D_Context.gxQueue;
    const u64 startTick = svcGetSystemTick();
    if (queue->lastEntry < queue->numEntries) {
        if (gxCmdQueueWait(queue, timeoutNs) && queue->lastEntry < queue->numEntries)
            gxCmdQueueRun(queue);
    }
    s64 remainingNs = 0;
    if (timeoutNs < 0) {
        remainingNs = -1;
    } else if (timeoutNs > 0) {
        const u64 elapsedTicks = svcGetSystemTick() - startTick;
        const u64 elapsedNs = (elapsedTicks / (u64)SYSCLOCK_ARM11) * 1000000000ULL +
                              ((elapsedTicks % (u64)SYSCLOCK_ARM11) * 1000000000ULL) / (u64)SYSCLOCK_ARM11;
        if (elapsedNs < (u64)timeoutNs)
            remainingNs = (s64)((u64)timeoutNs - elapsedNs);
    }
    if (remainingNs != 0)
        gxCmdQueueWait(queue, remainingNs);
    gxCmdQueueStop(queue);
    gxCmdQueueClear(queue);
}

void TouchVramGameTextureLru(RasterData *data)
{
    if (!data || !data->vramGameTex || data == vramListTail)
        return;
    if (data->vramPrev)
        data->vramPrev->vramNext = data->vramNext;
    else
        vramListHead = data->vramNext;
    if (data->vramNext)
        data->vramNext->vramPrev = data->vramPrev;
    data->vramPrev = vramListTail;
    data->vramNext = NULL;
    if (vramListTail)
        vramListTail->vramNext = data;
    else
        vramListHead = data;
    vramListTail = data;
}

void ClearVramPendingQueue()
{
    while (vramPendingRing.count > 0u) {
        RasterData *entry = (RasterData *)vramPendingRing.Pop();
        if (entry)
            entry->vramQueued = false;
    }
    vramPromoteBackoff.Clear();
}

bool DemoteVramGameTexture(RasterData *data, bool gpuAlreadyIdle, bool immediateVramFree)
{
    if (!data || !data->allocated || !data->vram || !data->vramGameTex)
        return false;
    if (!gspHasGpuRight() || PortSuspendExiting())
        return false;
    // Stop recording or drain any in-flight far-list job before relocating VRAM storage.
    if (farVerify.recording)
        FarBreak(FAR_BREAK_PART);
    if (farVerify.listPending)
        CollectFarList();
    size_t bytes = data->gpuBytes;
    void *oldVram = data->texture.data;
    if (!oldVram || bytes < 16u || (bytes & 15u) != 0u || ((uintptr_t)oldVram & 15u) != 0u)
        return false;
    void *linearDst = linearAlloc(bytes);
    if (!linearDst && !frameActive && ReleaseDeferred())
        linearDst = linearAlloc(bytes);
    if (!linearDst) {
        PortMemoryLinearShortfall(bytes);
        return false;
    }
    if (((uintptr_t)linearDst & 15u) != 0u) {
        linearFree(linearDst);
        return false;
    }
    if (!gpuAlreadyIdle) {
        if (frameActive && (PortGpuWords(mainContext.writer) > 0 || (__C3D_Context.flags & BIT(1)) != 0))
            FlushAndSplitFrame(4);
        DrainGxQueueNow();
    }
    // Clean dirty D-cache lines before DMA write so eviction cannot overwrite texels.
    GSPGPU_FlushDataCache(linearDst, bytes);
    EnsureGxQueueRoom(2);
    GX_TextureCopy((u32 *)oldVram, 0, (u32 *)linearDst, 0, (u32)bytes, GX_TRANSFER_RAW_COPY(1));
    DrainGxQueueNow();
    GSPGPU_InvalidateDataCache(linearDst, bytes);

    NoteVramCameraCopyChange(data);
    data->texture.data = linearDst;
    data->physAddress = osConvertVirtToPhys(linearDst);
    data->vram = false;
    UnlinkVramGameTexture(data);
    vramDemotedCount++;
    TextureContentsChanged(mainContext, data);
    gpuTextureBytes += bytes;
    PortMemoryTextureAlloc(bytes, 0);

    if (!frameActive || immediateVramFree) {
        vramFree(oldVram);
        PortMemoryTextureFree(bytes, 1);
    } else {
        ReleaseVramTextureStorage(oldVram, bytes);
    }
    return true;
}

bool DemoteOneVramForTargetAlloc()
{
    size_t contigReserve = ActiveContigReserveBytes();
    PortVramBank preferred =
        VramBankCanAllocContig(contigReserve, VRAM_ALLOC_A) ? PORT_VRAM_BANK_B : PORT_VRAM_BANK_A;
    // Prefer unused entries in the bank needing contiguous headroom so VRAM frees immediately.
    RasterData *unused = FindUnusedVramVictim(preferred);
    if (unused)
        return DemoteVramGameTexture(unused, false, true);
    if (!vramListHead)
        return false;
    if (frameActive && stereoOutputActive &&
        ((stereoPhase == STEREO_PHASE_3D && !stereo3dReplayedThisFrame) ||
         (stereoPhase == STEREO_PHASE_2D && (stereo2dSlices.count > 0 || stereo2dSlices.active))))
        return false;
    if (frameActive) {
        FlushAndSplitFrame(4);
        WaitGxQueueIdle();
    }
    RasterData *victim = FindAnyVramVictim(preferred);
    return victim ? DemoteVramGameTexture(victim, true, true) : false;
}

void DemoteVramGameTexturesUntilFree(size_t requiredFreeBytes, bool gpuAlreadyIdle)
{
    bool idle = gpuAlreadyIdle;
    size_t contigReserve = ActiveContigReserveBytes();
    while (vramListHead &&
           PortVramTexNeedDemote(vramSpaceFree(), requiredFreeBytes, VramHasContigReserve(contigReserve))) {
        PortVramBank preferred =
            VramBankCanAllocContig(contigReserve, VRAM_ALLOC_A) ? PORT_VRAM_BANK_NONE : PORT_VRAM_BANK_A;
        RasterData *victim = FindAnyVramVictim(preferred);
        if (!victim || !DemoteVramGameTexture(victim, idle, idle || !frameActive))
            break;
        idle = true;
    }
}

size_t ModeCameraCopyBytes(int mode)
{
    int srcW = PortTop2DTargetHeight(mode);
    int srcH = PortTop2DTargetWidth(mode);
    int texW = PortCameraCopyNextPow2(srcH);
    int texH = PortCameraCopyNextPow2(srcW);
    return (size_t)texW * (size_t)texH * 4u;
}

void PromoteVramGameTextures()
{
    if (!vramTexEnabled || vramPendingRing.count == 0u || !gspHasGpuRight() || PortSuspendExiting())
        return;
    // After a blocked pass the queue is left alone until the retry frame.
    if (!vramPromoteBackoff.Due(frameSerial))
        return;
    PromoteRoom room = {ActiveContigReserveBytes(), 0u, false, false, false};
    PendingPromoteFree pendingFrees[PORT_VRAM_TEX_PROMOTE_PER_FRAME];
    uint32_t pendingFreeCount = 0u;
    uint32_t evictedThisFrame = 0u;
    uint32_t promotedThisFrame = 0u;
    uint32_t inspectedThisFrame = 0u;
    uint32_t refusedThisFrame = 0u;
    bool placementFailed = false;
    size_t inspectCount = vramPendingRing.count;
    for (size_t i = 0u; i < inspectCount && promotedThisFrame < PORT_VRAM_TEX_PROMOTE_PER_FRAME; i++) {
        RasterData *data = (RasterData *)vramPendingRing.Pop();
        if (!data)
            break;
        inspectedThisFrame++;
        data->vramQueued = false;
        if (!data->allocated || data->vram || data->cameraCopy || data->offscreenTarget ||
            data->substituted || data->pixels || data->vramNoPromote)
            continue;
        if (PortVramTexIsStale(frameSerial, data->vramLastUsedFrame, PORT_VRAM_TEX_STALE_FRAMES))
            continue;
        // Evict stale VRAM textures when budget, total reserve, or bank contiguity blocks promotion.
        while (evictedThisFrame < PORT_VRAM_TEX_EVICT_PER_FRAME && !RoomToPromote(room, data)) {
            if (!EvictStaleVramGameTexture(room, pendingFrees, &pendingFreeCount))
                break;
            evictedThisFrame++;
        }
        if (!RoomToPromote(room, data)) {
            refusedThisFrame++;
            continue;
        }
        PendingPromoteFree displaced;
        bool promoted = PromoteVramGameTexture(data, room.contigReserve, &displaced);
        // Retry once after evicting stale VRAM entries if bank contiguity rejected placement.
        while (!promoted && evictedThisFrame < PORT_VRAM_TEX_EVICT_PER_FRAME) {
            if (!EvictStaleVramGameTexture(room, pendingFrees, &pendingFreeCount))
                break;
            evictedThisFrame++;
            if (RoomToPromote(room, data))
                promoted = PromoteVramGameTexture(data, room.contigReserve, &displaced);
        }
        if (!promoted) {
            placementFailed = true;
            break;
        }
        room.known = false;
        pendingFrees[pendingFreeCount++] = displaced;
        promotedThisFrame++;
    }
    FlushPendingPromoteFrees(pendingFrees, &pendingFreeCount);
    vramPromoteBackoff.NotePass(frameSerial, promotedThisFrame, evictedThisFrame, refusedThisFrame, placementFailed);
    PortCountersVramPromote(inspectedThisFrame, promotedThisFrame, evictedThisFrame);
}

void FormatVramTexReport(char *detail, size_t size)
{
    snprintf(detail, size, "vramtex enabled=%d count=%u bytes=%lu promoted=%u demoted=%u evicted=%u",
             vramTexEnabled ? 1 : 0, vramGameTexCount, (unsigned long)vramGameTexBytes, vramPromotedCount,
             vramDemotedCount, vramEvictedCount);
}

void ReleaseRaster(RasterData &data)
{
    if (data.vramQueued) {
        vramPendingRing.Remove(&data);
        data.vramQueued = false;
    }
    if (data.vramGameTex)
        UnlinkVramGameTexture(&data);
    data.vramUseHits = 0;
    data.vramLastUsedFrame = 0;
    data.vramNoPromote = false;
    if (data.radarTile != RADAR_TILE_NONE)
        ForgetRadarTile(&data);
    if (data.offscreenTarget) {
        QueueRenderTargetDelete(data.offscreenTarget, data.allocated ? data.texture.data : NULL, data.offscreenBytes);
        data.offscreenTarget = NULL;
        data.offscreenBytes = 0;
        data.allocated = false;
        data.alphaOnly = false;
        data.nearestOnly = false;
        data.vram = false;
        data.cameraCopy = false;
        data.cameraCleared = false;
        data.gpuBytes = 0;
        data.physAddress = 0;
        data.baseParam = 0;
        memset(&data.texture, 0, sizeof(data.texture));
    } else if (data.allocated) {
        NoteVramCameraCopyChange(&data);
        if (data.vram)
            ReleaseVramTextureStorage(data.texture.data, data.gpuBytes);
        else
            ReleaseTextureStorage(data.texture.data, data.gpuBytes);
        data.allocated = false;
        data.alphaOnly = false;
        data.nearestOnly = false;
        data.vram = false;
        data.cameraCopy = false;
        data.cameraCleared = false;
        data.gpuBytes = 0;
        data.physAddress = 0;
        data.baseParam = 0;
    }
    ReleasePixels(data);
    if (data.palette)
        PortMemoryRasterFree(256 * 4);
    free(data.palette);
    data.palette = NULL;
}

void UploadRGBA(RenderContext &c, RasterData *data, RwUInt32 level, const RwUInt8 *source, RwUInt32 width,
                RwUInt32 height)
{
    // Skip texel upload silently for degraded textures that hold no GPU storage
    if (!data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    unsigned long long start = PortCountersNow();
    UploadLevelNoFlush(data, level, source, width, height);
    PortCountersAdd(PORT_COST_TEXTURE, start);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(c, data);
}

void FillGpuTexture(RasterData *data)
{
    if (!data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    for (RwUInt32 level = 0; level < data->levels; level++)
        for (RwUInt32 y = 0; y < data->texture.height >> level; y++)
            for (RwUInt32 x = 0; x < data->texture.width >> level; x++)
                WriteTexel(data, level, x, y, data->texture.width, 255, 255, 255, 255);
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
}

void ReadbackRGBA(RasterData *data, RwUInt32 level, RwUInt8 *destination, RwUInt32 width, RwUInt32 height)
{
    if (!data || !data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    if (data->vram || data->cameraCopy)
        return;
    u32 size;
    // Compute row-major Morton base once per scanline before stepping across x
    RwUInt32 levelWidth = (RwUInt32)data->texture.width >> level;
    RwUInt32 levelHeight = (RwUInt32)data->texture.height >> level;
    if (data->texture.fmt == GPU_RGBA8) {
        RwUInt32 *source = (RwUInt32 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
        for (RwUInt32 y = 0; y < height; y++) {
            RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
            for (RwUInt32 x = 0; x < width; x++) {
                RwUInt32 pixel = source[rowBase + (x >> 3) * 64 + TiledXBits(x)];
                PortUnpackRgba8Bgra(pixel, data->alpha, destination + (y * width + x) * 4);
            }
        }
        return;
    }
    RwUInt16 *source = (RwUInt16 *)C3D_Tex2DGetImagePtr(&data->texture, (int)level, &size);
    for (RwUInt32 y = 0; y < height; y++) {
        RwUInt32 rowBase = TiledRowBase(y, levelWidth, levelHeight);
        for (RwUInt32 x = 0; x < width; x++) {
            RwUInt16 pixel = source[rowBase + (x >> 3) * 64 + TiledXBits(x)];
            RwUInt8 rgba[4];
            if (data->texture.fmt == GPU_RGB565) {
                Expand565(pixel, rgba);
            } else {
                rgba[0] = (RwUInt8)(((pixel >> 12) & 15) * 17);
                rgba[1] = (RwUInt8)(((pixel >> 8) & 15) * 17);
                rgba[2] = (RwUInt8)(((pixel >> 4) & 15) * 17);
                rgba[3] = (RwUInt8)((pixel & 15) * 17);
            }
            RwUInt8 *output = destination + (y * width + x) * 4;
            output[0] = rgba[2];
            output[1] = rgba[1];
            output[2] = rgba[0];
            output[3] = data->alpha ? rgba[3] : 255;
        }
    }
}

// Wait for GPU and free pending deferred storage; returns false if none pending
bool ReleaseDeferred()
{
    if (!gspHasGpuRight() || PortSuspendExiting())
        return false;
    PortGpuReleaseStats stats;
    PortGpuReleaseStatsGet(&stats);
    if (!stats.pending)
        return false;
    DrainGxQueueNow();
    PortGpuReleaseFrameBegin();
    releaseWaits++;
    return true;
}

bool CreateGpuTexture(RwRaster *raster, RasterData *data, RwUInt32 levels, bool alpha, bool degrade)
{
    RwUInt32 width = PowerOfTwo(raster->width);
    RwUInt32 height = PowerOfTwo(raster->height);
    if (raster->width <= 0 || raster->height <= 0 || width > MAX_TEXTURE_SIZE || height > MAX_TEXTURE_SIZE ||
        (width != (RwUInt32)raster->width && raster->width > 8) ||
        (height != (RwUInt32)raster->height && raster->height > 8))
        return false;

    int maxLevel = C3D_TexCalcMaxLevel(width, height);
    if (maxLevel < 0)
        maxLevel = 0;
    if (levels > 0 && (int)(levels - 1) < maxLevel)
        maxLevel = (int)levels - 1;
    GPU_TEXCOLOR gpuFormat = alpha ? GPU_RGBA4 : GPU_RGB565;
    size_t level0 = width * height * 2;
    if (pendingEtcFormat >= 0) {
        gpuFormat = (GPU_TEXCOLOR)pendingEtcFormat;
        level0 = gpuFormat == GPU_ETC1A4 ? width * height : width * height / 2;
    } else if (pendingAlphaOnly) {
        gpuFormat = GPU_A8;
        level0 = width * height;
    } else {
        PortDecodedTextureFormat decodedFormat =
            PortSelectDecodedTextureFormat(alpha, rgba8TextureDepth, hqAlphaTextureDepth, pendingTextureName);
        if (decodedFormat == PORT_DECODED_TEX_RGBA8) {
            gpuFormat = GPU_RGBA8;
            level0 = width * height * 4;
        } else if (decodedFormat == PORT_DECODED_TEX_RGBA4) {
            gpuFormat = GPU_RGBA4;
            level0 = width * height * 2;
        } else {
            gpuFormat = GPU_RGB565;
            level0 = width * height * 2;
        }
    }
    size_t bytes = C3D_TexCalcTotalSize(level0, maxLevel);
    bool refusingEtc = pendingEtcFormat >= 0 && PortRenderRefusingEtc();
    if (refusingEtc || !TexturePoolFits(bytes)) {
        if (!refusingEtc && PortMemoryLinearRoom() < bytes)
            PortMemoryLinearShortfall(bytes);
        if (degrade)
            return DegradeTexture(data, maxLevel, alpha, bytes);
        if (!suppressTextureDegrade)
            PortDiagFailure("texture gpu cap", NULL, 0);
        return false;
    }
    C3D_TexInitParams params = {(u16)width, (u16)height, (u8)maxLevel, gpuFormat, GPU_TEX_2D, false};
    bool created = C3D_TexInitWithParams(&data->texture, NULL, params);
    // Retry allocation between frames after flushing deferred frees to relieve linear fragmentation
    if (!created && !frameActive && ReleaseDeferred())
        created = C3D_TexInitWithParams(&data->texture, NULL, params);
    if (!created) {
        PortMemoryLinearShortfall(bytes);
        if (suppressTextureDegrade)
            return false;
        // Pool budget allowed allocation, but linear heap fragmentation prevented C3D_TexInitWithParams
        if (!textureLinearFails++)
            PortDiagFailure("texture linear memory", NULL, 0);
        PortTexCacheNotePressure();
        return degrade && DegradeTexture(data, maxLevel, alpha, bytes);
    }
    data->allocated = true;
    data->alpha = alpha;
    data->levels = (RwUInt32)maxLevel + 1;
    data->gpuBytes = bytes;
    if (bytes > largestTexture)
        largestTexture = bytes;
    gpuTextureBytes += bytes;
    PortMemoryTextureAlloc(bytes, false);
    C3D_TexSetWrap(&data->texture, GPU_REPEAT, GPU_REPEAT);
    C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(&data->texture, maxLevel > 0 ? GPU_LINEAR : GPU_NEAREST);
    // Apply negative LOD bias to keep oblique mipmapped textures crisp
    if (maxLevel > 0)
        C3D_TexSetLodBias(&data->texture, -0.5f);
    SyncRasterTexCache(data);
    return true;
}

void ReplaceTextureStorage(RwRaster *raster, RasterData *data, const C3D_Tex &texture, size_t bytes)
{
    if (farVerify.listPending)
        CollectFarList();
    ForgetBoundRaster(mainContext, raster, data);
    ReleaseTextureStorage(data->texture.data, data->gpuBytes);
    data->texture = texture;
    data->levels = (RwUInt32)texture.maxLevel + 1;
    data->gpuBytes = bytes;
    if (bytes > largestTexture)
        largestTexture = bytes;
    C3D_TexSetWrap(&data->texture, GPU_REPEAT, GPU_REPEAT);
    C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(&data->texture, GPU_LINEAR);
    C3D_TexSetLodBias(&data->texture, -0.5f);
    SyncRasterTexCache(data);
}

// Untextured draws sample this white texture
bool CreateWhiteTexture()
{
    if (!C3D_TexInit(&whiteTexture, WHITE_TEXTURE_SIZE, WHITE_TEXTURE_SIZE, GPU_RGBA4))
        return false;
    memset(whiteTexture.data, 0xff, whiteTexture.size);
    C3D_TexFlush(&whiteTexture);
    C3D_TexSetFilter(&whiteTexture, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&whiteTexture, GPU_REPEAT, GPU_REPEAT);
    whiteTexturePhysAddress = osConvertVirtToPhys(whiteTexture.data);
    gpuTextureBytes += whiteTexture.size;
    PortMemoryTextureAlloc(whiteTexture.size, false);
    return true;
}

void DeleteWhiteTexture()
{
    gpuTextureBytes -= whiteTexture.size;
    PortMemoryTextureFree(whiteTexture.size, false);
    whiteTexturePhysAddress = 0;
    C3D_TexDelete(&whiteTexture);
}

// Alpha ramp: u is the fog amount
// - sampled by unit 1 from texcoord1
// - stays bound, so unit 1 is never NULL
bool CreateFogRamp()
{
    if (!C3D_TexInit(&fogRamp, FOG_RAMP_WIDTH, FOG_RAMP_HEIGHT, GPU_A8))
        return false;
    RwUInt8 *texels = (RwUInt8 *)fogRamp.data;
    for (RwUInt32 y = 0; y < FOG_RAMP_HEIGHT; y++)
        for (RwUInt32 x = 0; x < FOG_RAMP_WIDTH; x++)
            texels[TiledOffset(x, y, FOG_RAMP_WIDTH)] = (RwUInt8)(x * 255 / (FOG_RAMP_WIDTH - 1));
    FlushForGpu(fogRamp.data, fogRamp.size);
    C3D_TexSetFilter(&fogRamp, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&fogRamp, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    fogRampPhysAddress = osConvertVirtToPhys(fogRamp.data);
    gpuTextureBytes += fogRamp.size;
    PortMemoryTextureAlloc(fogRamp.size, false);
    return true;
}

void DeleteFogRamp()
{
    gpuTextureBytes -= fogRamp.size;
    PortMemoryTextureFree(fogRamp.size, false);
    fogRampPhysAddress = 0;
    C3D_TexDelete(&fogRamp);
}

RwBool NativeTextureRead(void *streamIn, void *textureOut, RwInt32)
{
    RwStream *stream = (RwStream *)streamIn;
    RwUInt32 length, version;
    NativeTextureHeader header;
    if (!RwStreamFindChunk(stream, rwID_STRUCT, &length, &version) || length < sizeof(header))
        return FALSE;
    if (RwStreamRead(stream, &header, sizeof(header)) != sizeof(header))
        return FALSE;
    // Read pre-encoded ETC textures from cache when available, bypassing DXT/RGBA decoding
    int cached = PortTexCacheReadTexture(stream, length, &header, sizeof(header), (RwTexture **)textureOut);
    if (cached >= 0)
        return cached ? TRUE : FALSE;
    header.name[31] = header.mask[31] = '\0';
    bool alpha = NativeHasAlpha(header);
    RwUInt32 levels = header.numMipLevels ? header.numMipLevels : 1;
    RwUInt8 *preReadLevel0 = NULL;
    RwUInt32 preReadLevel0Size = 0;
    if (IsAlphaFontCandidate(header, alpha)) {
        RwUInt32 size0 = 0;
        if (RwStreamRead(stream, &size0, sizeof(size0)) != sizeof(size0) || size0 > MAX_TEXTURE_SOURCE_BYTES)
            return FALSE;
        RwUInt8 *pixels0 = size0 ? (RwUInt8 *)malloc(size0) : NULL;
        if (pixels0)
            PortMemoryRasterAlloc(size0);
        if (size0 && (!pixels0 || RwStreamRead(stream, pixels0, size0) != size0)) {
            if (pixels0) {
                PortMemoryRasterFree(size0);
                free(pixels0);
            }
            return FALSE;
        }
        uint8_t *alphaBuf = pixels0 ? (uint8_t *)malloc((size_t)header.width * header.height) : NULL;
        RwRaster *fontRaster = NULL;
        if (alphaBuf && ExtractPureWhiteAlpha(pixels0, size0, header.width, header.height, header.d3dFormat, alphaBuf)) {
            PortFontNormalizeAlpha(alphaBuf, (size_t)header.width * header.height);
            if (strcasecmp(header.name, "font1") == 0)
                PortPixelFontCacheSourceAlpha(alphaBuf, (int)header.width, (int)header.height);
            RwUInt32 mipLevels = 1;
            while (mipLevels < 4 && (header.width >> mipLevels) >= 64 && (header.height >> mipLevels) >= 64)
                mipLevels++;
            fontRaster = CreateAlphaFontRaster(header.width, header.height, alphaBuf, mipLevels, false);
        }
        free(alphaBuf);
        if (fontRaster) {
            PortMemoryRasterFree(size0);
            free(pixels0);
            for (RwUInt32 level = 1; level < levels; level++) {
                RwUInt32 skipSize = 0;
                if (RwStreamRead(stream, &skipSize, sizeof(skipSize)) != sizeof(skipSize) ||
                    skipSize > MAX_TEXTURE_SOURCE_BYTES || !RwStreamSkip(stream, skipSize)) {
                    RwRasterDestroy(fontRaster);
                    return FALSE;
                }
            }
            NoteDictionaryTexture(header, GetRasterData(fontRaster));
            RwTexture *fontTexture = RwTextureCreate(fontRaster);
            if (!fontTexture) {
                RwRasterDestroy(fontRaster);
                return FALSE;
            }
            RwTextureSetName(fontTexture, header.name);
            RwTextureSetMaskName(fontTexture, header.mask);
            RwTextureSetFilterMode(fontTexture, (RwTextureFilterMode)(header.filterAndAddress & 0xff));
            RwTextureSetAddressingU(fontTexture, (RwTextureAddressMode)((header.filterAndAddress >> 8) & 0xf));
            RwTextureSetAddressingV(fontTexture, (RwTextureAddressMode)((header.filterAndAddress >> 12) & 0xf));
            *(RwTexture **)textureOut = fontTexture;
            return TRUE;
        }
        preReadLevel0 = pixels0;
        preReadLevel0Size = size0;
    }
    bool mipFallback = !PortTexCacheIsActive();
    bool isRadar = mipFallback && TexCache::IsRadarTextureName(header.name);
    RwUInt32 skip = 0;
    pendingTextureName = header.name;
    RwRaster *raster = CreateDecodedRaster(header.width, header.height, levels, alpha, isRadar, mipFallback, &skip);
    pendingTextureName = NULL;
    if (!raster) {
        if (preReadLevel0) {
            PortMemoryRasterFree(preReadLevel0Size);
            free(preReadLevel0);
        }
        return FALSE;
    }
    RasterData *data = GetRasterData(raster);
    NoteDictionaryTexture(header, data);
    if (data && !data->allocated)
        PortTexCacheNoteUnrefillable();
    RwUInt32 width = header.width;
    RwUInt32 height = header.height;
    const bool radarTile = PortRadarUpscaleEnabled() && data && data->allocated && data->levels == 1 && data->texture.fmt == GPU_RGB565 &&
                           header.d3dFormat == D3DFMT_DXT1 && width == PORT_RADAR_TILE_DIM &&
                           height == PORT_RADAR_TILE_DIM && PortIsRadarTileName(header.name);

    for (RwUInt32 level = 0; level < levels; level++) {
        RwUInt32 size = 0;
        RwUInt8 *pixels = NULL;
        if (level == 0 && preReadLevel0) {
            size = preReadLevel0Size;
            pixels = preReadLevel0;
            preReadLevel0 = NULL;
        } else if (RwStreamRead(stream, &size, sizeof(size)) != sizeof(size) || size > MAX_TEXTURE_SOURCE_BYTES) {
            if (preReadLevel0) {
                PortMemoryRasterFree(preReadLevel0Size);
                free(preReadLevel0);
            }
            RwRasterDestroy(raster);
            return FALSE;
        }
        // Skip decoding and uploading mip levels outside the allocated GPU mip chain.
        if (level >= skip && (level - skip) < data->levels && size && data->allocated) {
            RwUInt32 dstLevel = level - skip;
            if (!pixels) {
                pixels = (RwUInt8 *)malloc(size);
                if (pixels)
                    PortMemoryRasterAlloc(size);
                if (!pixels || RwStreamRead(stream, pixels, size) != size) {
                    if (pixels) {
                        PortMemoryRasterFree(size);
                        free(pixels);
                    }
                    RwRasterDestroy(raster);
                    return FALSE;
                }
            }
            if (radarTile && size >= PORT_RADAR_TILE_DXT1_BYTES) {
                unsigned long long start = PortCountersNow();
                PortRadarDecodeDxt1(pixels, (uint16_t *)data->texture.data);
                PortCountersAdd(PORT_COST_TEXTURE, start);
                FlushForGpu(data->texture.data, data->gpuBytes);
                TextureContentsChanged(mainContext, data);
                // Keep the source in linear memory, where the upscaler copies it.
                data->vramNoPromote = true;
                data->radarTile = RADAR_TILE_DECODED;
            } else if (header.d3dFormat == D3DFMT_DXT1 || header.d3dFormat == D3DFMT_DXT3 ||
                       header.d3dFormat == D3DFMT_DXT5) {
                UploadDXT(mainContext, data, dstLevel, pixels, width, height, header.d3dFormat);
            } else if (header.d3dFormat == D3DFMT_A8R8G8B8 || header.d3dFormat == D3DFMT_X8R8G8B8) {
                if (size < width * height * 4) {
                    PortMemoryRasterFree(size);
                    free(pixels);
                    RwRasterDestroy(raster);
                    return FALSE;
                }
                UploadRGBA(mainContext, data, dstLevel, pixels, width, height);
            } else {
                PortMemoryRasterFree(size);
                free(pixels);
                RwRasterDestroy(raster);
                return FALSE;
            }
            PortMemoryRasterFree(size);
            free(pixels);
        } else if (pixels) {
            PortMemoryRasterFree(size);
            free(pixels);
        } else if (!RwStreamSkip(stream, size)) {
            RwRasterDestroy(raster);
            return FALSE;
        }
        if (width > 1)
            width >>= 1;
        if (height > 1)
            height >>= 1;
    }

    RwTexture *texture = RwTextureCreate(raster);
    if (!texture) {
        RwRasterDestroy(raster);
        return FALSE;
    }
    header.name[31] = header.mask[31] = '\0';
    RwTextureSetName(texture, header.name);
    RwTextureSetMaskName(texture, header.mask);
    RwTextureSetFilterMode(texture, (RwTextureFilterMode)(header.filterAndAddress & 0xff));
    RwTextureSetAddressingU(texture, (RwTextureAddressMode)((header.filterAndAddress >> 8) & 0xf));
    RwTextureSetAddressingV(texture, (RwTextureAddressMode)((header.filterAndAddress >> 12) & 0xf));
    *(RwTexture **)textureOut = texture;
    return TRUE;
}

RwBool NativeTextureGetSize(void *sizeOut, void *, RwInt32)
{
    *(RwUInt32 *)sizeOut = 0;
    return TRUE;
}

}  // namespace Render3ds

void PortRenderSetVramTexEnabled(bool enabled)
{
    PortRenderCollectFarList();
    vramTexEnabled = enabled;
    if (!enabled) {
        ClearVramPendingQueue();
        if (graphicsOpen)
            DemoteAllVramGameTextures(false);
    }
}

bool PortRenderTextureAlpha(RwTexture *texture)
{
    RasterData *data = texture ? GetRasterData(RwTextureGetRaster(texture)) : NULL;
    return data && data->alpha;
}

RwRaster *PortRenderCreateAlphaFontRaster(int width, int height, const uint8_t *alphaPixels, bool nearestOnly)
{
    if (width <= 0 || height <= 0 || !alphaPixels)
        return NULL;
    return CreateAlphaFontRaster((RwUInt32)width, (RwUInt32)height, alphaPixels, 1, nearestOnly);
}

// Expose level 0 tiled RGB565/RGBA4 storage for direct in-place CPU writes
bool PortRasterTexelsGet(RwRaster *raster, PortRasterTexels *out)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (!data || (raster->parent && raster->parent != raster) || raster->cpPixels || !data->allocated)
        return false;
    if (data->texture.fmt != GPU_RGBA4 && data->texture.fmt != GPU_RGB565)
        return false;
    if ((RwUInt32)raster->width != data->texture.width || (RwUInt32)raster->height != data->texture.height)
        return false;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return false;
    if (data->vram || data->cameraCopy)
        return false;
    // Pin CPU-updated dynamic textures in linear RAM so they never thrash VRAM.
    if (data->vramUseHits > 0)
        data->vramNoPromote = true;
    u32 size;
    out->texels = (RwUInt16 *)C3D_Tex2DGetImagePtr(&data->texture, 0, &size);
    out->width = data->texture.width;
    out->height = data->texture.height;
    out->rgb565 = data->texture.fmt == GPU_RGB565;
    out->alpha = data->alpha;
    return out->texels != NULL;
}

// Flush CPU data cache and invalidate texture cache after in-place texel writes
void PortRasterTexelsWritten(RwRaster *raster)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (!data || !data->allocated || data->vram)
        return;
    FlushForGpu(data->texture.data, C3D_TexCalcTotalSize(data->texture.size, data->texture.maxLevel));
    TextureContentsChanged(mainContext, data);
}

// Create an ETC1 or ETC1A4 raster for a cached texture:
// - preserves declared alpha in RenderWare format flags and degrades cleanly over budget
RwRaster *Port3dsCreateEtcRaster(const char *name, int width, int height, int levels, bool declaredAlpha,
                                 bool storedAlpha, void **storage, size_t *bytes)
{
    pendingEtcFormat = storedAlpha ? GPU_ETC1A4 : GPU_ETC1;
    RwRaster *raster = RwRasterCreate(width, height, 32,
                                      rwRASTERTYPETEXTURE | rwRASTERDONTALLOCATE |
                                          (levels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                          (declaredAlpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    pendingEtcFormat = -1;
    *storage = NULL;
    *bytes = 0;
    if (!raster)
        return NULL;
    RasterData *data = GetRasterData(raster);
    NativeTextureHeader note;
    memset(&note, 0, sizeof(note));
    strncpy(note.name, name, sizeof(note.name) - 1);
    note.width = (RwUInt16)width;
    note.height = (RwUInt16)height;
    NoteDictionaryTexture(note, data);
    if (data->allocated && data->levels == (RwUInt32)levels) {
        *storage = data->texture.data;
        *bytes = data->gpuBytes;
    } else if (data->allocated) {
        RwRasterDestroy(raster);
        return NULL;
    }
    return raster;
}

void Port3dsEtcRasterLoaded(RwRaster *raster)
{
    RasterData *data = GetRasterData(raster);
    if (!data || !data->allocated)
        return;
    if (data->vram && data->vramGameTex && !DemoteVramGameTexture(data, false, false))
        return;
    if (data->vram)
        return;
    FlushForGpu(data->texture.data, data->gpuBytes);
    TextureContentsChanged(mainContext, data);
}

void PortRenderSetRasterRefillSlot(RwRaster *raster, int32_t slot)
{
    RasterData *data = FindRasterData(raster);
    if (data)
        data->refillSlot = slot;
}

uint32_t PortRenderSubstitutedNow()
{
    return substitutedNow;
}

#ifdef GTASA_3DS_TEST_HARNESS
void PortRenderRefuseEtcForMs(uint32_t durationMs)
{
    if (!durationMs) {
        refuseEtcUntilTick = 0;
        return;
    }
    refuseEtcUntilTick = svcGetSystemTick() + ((u64)durationMs * SYSCLOCK_ARM11) / 1000ULL;
}

void PortRenderSetRefuseEtcAfterWarpMs(uint32_t durationMs)
{
    refuseEtcWarpMs = durationMs;
}

void PortRenderNotifyWarp()
{
    if (refuseEtcWarpMs)
        PortRenderRefuseEtcForMs(refuseEtcWarpMs);
}

bool PortRenderRefusingEtc()
{
    return refuseEtcUntilTick != 0 && svcGetSystemTick() < refuseEtcUntilTick;
}
#else
bool PortRenderRefusingEtc()
{
    return false;
}
#endif

bool Port3dsRefillEtcRaster(RwRaster *raster, int width, int height, int levels, bool alpha, bool etc1a4,
                            const void *payload, size_t payloadBytes)
{
    if (!graphicsOpen || frameActive || !raster || !payload || !payloadBytes)
        return false;
    RasterData *data = FindRasterData(raster);
    if (!data || data->allocated || !data->substituted || data->vram || data->cameraCopy ||
        data->offscreenTarget || raster->cpPixels)
        return false;
    if (raster->width != width || raster->height != height || levels <= 0 || data->levels != (RwUInt32)levels)
        return false;
    RwUInt32 texWidth = PowerOfTwo((RwUInt32)width);
    RwUInt32 texHeight = PowerOfTwo((RwUInt32)height);
    if (width <= 0 || height <= 0 || texWidth > MAX_TEXTURE_SIZE || texHeight > MAX_TEXTURE_SIZE ||
        (texWidth != (RwUInt32)width && width > 8) || (texHeight != (RwUInt32)height && height > 8))
        return false;
    int maxLevel = C3D_TexCalcMaxLevel(texWidth, texHeight);
    if (maxLevel < 0)
        maxLevel = 0;
    if (levels - 1 < maxLevel)
        maxLevel = levels - 1;
    if (maxLevel + 1 != levels)
        return false;
    GPU_TEXCOLOR gpuFormat = etc1a4 ? GPU_ETC1A4 : GPU_ETC1;
    size_t level0 = gpuFormat == GPU_ETC1A4 ? (size_t)texWidth * texHeight : ((size_t)texWidth * texHeight) / 2;
    if (C3D_TexCalcTotalSize(level0, maxLevel) != payloadBytes)
        return false;
    if (PortMemoryTexturePoolFree() < GTASA_3DS_TEXTURE_POOL_RESERVE + payloadBytes)
        return false;
    if (!TexturePoolFits(payloadBytes + GTASA_3DS_TEXTURE_POOL_RESERVE))
        return false;
    C3D_Tex tex;
    memset(&tex, 0, sizeof(tex));
    C3D_TexInitParams params = {(u16)texWidth, (u16)texHeight, (u8)maxLevel, gpuFormat, GPU_TEX_2D, false};
    bool created = C3D_TexInitWithParams(&tex, NULL, params);
    // Retry between frames after draining deferred frees to relieve linear fragmentation.
    if (!created && ReleaseDeferred())
        created = C3D_TexInitWithParams(&tex, NULL, params);
    if (!created) {
        PortMemoryLinearShortfall(payloadBytes);
        PortTexCacheNotePressure();
        return false;
    }
    if (!tex.data || C3D_TexCalcTotalSize(tex.size, tex.maxLevel) < payloadBytes) {
        C3D_TexDelete(&tex);
        return false;
    }
    memcpy(tex.data, payload, payloadBytes);
    data->texture = tex;
    data->allocated = true;
    data->substituted = false;
    data->refillSlot = -1;
    data->gpuBytes = payloadBytes;
    data->levels = (RwUInt32)levels;
    data->alpha = alpha;
    if (payloadBytes > largestTexture)
        largestTexture = payloadBytes;
    gpuTextureBytes += payloadBytes;
    PortMemoryTextureAlloc(payloadBytes, false);
    substitutedNow--;
    PortMemoryTextureSubstituted(-1);
    C3D_TexSetWrap(&data->texture, GPU_REPEAT, GPU_REPEAT);
    C3D_TexSetFilter(&data->texture, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilterMipmap(&data->texture, maxLevel > 0 ? GPU_LINEAR : GPU_NEAREST);
    if (maxLevel > 0)
        C3D_TexSetLodBias(&data->texture, -0.5f);
    SyncRasterTexCache(data);
    FlushForGpu(data->texture.data, payloadBytes);
    TextureContentsChanged(mainContext, data);
    return true;
}

static void DownsampleMipLevel(const RwUInt8 *source, RwUInt32 width, RwUInt32 height, bool alpha, RwUInt8 *destination)
{
    RwUInt32 outWidth = width >> 1;
    RwUInt32 outHeight = height >> 1;
    for (RwUInt32 y = 0; y < outHeight; y++) {
        for (RwUInt32 x = 0; x < outWidth; x++) {
            const RwUInt8 *p0 = source + ((2 * y) * width + 2 * x) * 4;
            const RwUInt8 *p1 = p0 + 4;
            const RwUInt8 *p2 = p0 + width * 4;
            const RwUInt8 *p3 = p2 + 4;
            RwUInt8 *out = destination + (y * outWidth + x) * 4;
            RwUInt32 alphaSum = (RwUInt32)p0[3] + p1[3] + p2[3] + p3[3];
            for (int c = 0; c < 3; c++) {
                if (alpha && alphaSum) {
                    RwUInt32 sum = (RwUInt32)p0[c] * p0[3] + (RwUInt32)p1[c] * p1[3] +
                                   (RwUInt32)p2[c] * p2[3] + (RwUInt32)p3[c] * p3[3];
                    out[c] = (RwUInt8)((sum + alphaSum / 2) / alphaSum);
                } else {
                    out[c] = (RwUInt8)(((RwUInt32)p0[c] + p1[c] + p2[c] + p3[c] + 2) / 4);
                }
            }
            out[3] = (RwUInt8)((alphaSum + 2) / 4);
        }
    }
}

void Port3dsPushRgba8Textures(bool enable)
{
    if (enable)
        rgba8TextureDepth++;
    else if (rgba8TextureDepth > 0)
        rgba8TextureDepth--;
}

void Port3dsPushHqAlphaTextures(bool enabled)
{
    if (enabled)
        hqAlphaTextureDepth++;
    else if (hqAlphaTextureDepth > 0)
        hqAlphaTextureDepth--;
}

void Port3dsGenerateMipmaps(RwRaster *raster)
{
    RasterData *data = raster ? GetRasterData(raster) : NULL;
    if (data && data->allocated && data->vram && data->vramGameTex)
        DemoteVramGameTexture(data, false, false);
    if (!data || !data->allocated || data->vram || data->cameraCopy)
        return;
    GPU_TEXCOLOR fmt = (GPU_TEXCOLOR)data->texture.fmt;
    if (fmt != GPU_RGBA8 && fmt != GPU_RGB565 && fmt != GPU_RGBA4)
        return;
    RwUInt32 width = data->texture.width;
    RwUInt32 height = data->texture.height;
    int maxLevel = C3D_TexCalcMaxLevel(width, height);
    if (maxLevel <= 0)
        return;
    RwUInt8 *bufA = (RwUInt8 *)malloc((size_t)width * height * 4);
    RwUInt8 *bufB = (RwUInt8 *)malloc((size_t)(width >> 1) * (height >> 1) * 4);
    if (!bufA || !bufB) {
        free(bufA);
        free(bufB);
        return;
    }
    ReadbackRGBA(data, 0, bufA, width, height);
    bool reallocated = false;
    if (data->levels != (RwUInt32)maxLevel + 1) {
        size_t bpp = fmt == GPU_RGBA8 ? 4 : 2;
        size_t newBytes = C3D_TexCalcTotalSize((size_t)width * height * bpp, maxLevel);
        if (!TexturePoolFits(newBytes)) {
            free(bufA);
            free(bufB);
            return;
        }
        C3D_Tex newTex;
        C3D_TexInitParams params = {(u16)width, (u16)height, (u8)maxLevel, fmt, GPU_TEX_2D, false};
        bool created = C3D_TexInitWithParams(&newTex, NULL, params);
        if (!created && !frameActive && ReleaseDeferred())
            created = C3D_TexInitWithParams(&newTex, NULL, params);
        if (!created) {
            free(bufA);
            free(bufB);
            return;
        }
        gpuTextureBytes += newBytes;
        PortMemoryTextureAlloc(newBytes, false);
        ReplaceTextureStorage(raster, data, newTex, newBytes);
        reallocated = true;
    }
    if (reallocated)
        UploadLevelNoFlush(data, 0, bufA, width, height);
    RwUInt8 *src = bufA;
    RwUInt8 *dst = bufB;
    RwUInt32 curW = width;
    RwUInt32 curH = height;
    for (int level = 1; level <= maxLevel; level++) {
        DownsampleMipLevel(src, curW, curH, data->alpha, dst);
        curW >>= 1;
        curH >>= 1;
        UploadLevelNoFlush(data, (RwUInt32)level, dst, curW, curH);
        RwUInt8 *tmp = src;
        src = dst;
        dst = tmp;
    }
    free(bufA);
    free(bufB);
    C3D_TexSetLodBias(&data->texture, -0.5f);
    FlushForGpu(data->texture.data, data->gpuBytes);
    TextureContentsChanged(mainContext, data);
}
