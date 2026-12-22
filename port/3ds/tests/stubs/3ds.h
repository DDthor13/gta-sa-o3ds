#ifndef GTASA_3DS_HOST_STUB_3DS_H
#define GTASA_3DS_HOST_STUB_3DS_H

#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t Result;
typedef uint64_t u64;
typedef struct Thread_tag *Thread;
typedef void (*ThreadFunc)(void *);
#define R_FAILED(result) ((Result)(result) < 0)
#define SYSCLOCK_ARM11 268111856
enum MemRegion { MEMREGION_APPLICATION = 1 };
enum { GPU_TRIANGLES = 0 };

// Console font layout read directly for glyph rendering
struct ConsoleFont { u8 *gfx; u16 asciiOffset; u16 numChars; };
struct PrintConsole { ConsoleFont font; };
#define R_SUCCEEDED(result) ((Result)(result) >= 0)
typedef int LightLock;
enum gfxScreen_t { GFX_TOP = 0, GFX_BOTTOM = 1 };
enum gfx3dSide_t { GFX_LEFT = 0, GFX_RIGHT = 1 };
enum GSPGPU_FramebufferFormat { GSP_BGR8_OES = 1, GSP_RGB565_OES = 2 };

extern "C" void LightLock_Init(LightLock *lock);
extern "C" void LightLock_Lock(LightLock *lock);
extern "C" void LightLock_Unlock(LightLock *lock);
extern "C" u32 osGetMemRegionFree(MemRegion region);
extern "C" u32 envGetHeapSize();
extern "C" u32 envGetLinearHeapSize();
extern "C" u32 linearSpaceFree();
extern "C" u32 vramSpaceFree();
extern "C" u64 osGetTime();
extern "C" u64 svcGetSystemTick();
extern "C" void svcSleepThread(int64_t ns);
extern "C" void gfxInitDefault();
extern "C" u8 *gfxGetFramebuffer(gfxScreen_t screen, gfx3dSide_t side, u16 *width, u16 *height);
extern "C" GSPGPU_FramebufferFormat gfxGetScreenFormat(gfxScreen_t screen);
extern "C" void gfxSetDoubleBuffering(gfxScreen_t screen, bool enable);
extern "C" u32 gspGetBytesPerPixel(GSPGPU_FramebufferFormat format);
extern "C" Result GSPGPU_FlushDataCache(const void *address, u32 size);
// GSP GPU performance log events and query API
enum GSPGPU_Event {
    GSPGPU_EVENT_PSC0 = 0,
    GSPGPU_EVENT_PSC1,
    GSPGPU_EVENT_VBlank0,
    GSPGPU_EVENT_VBlank1,
    GSPGPU_EVENT_PPF,
    GSPGPU_EVENT_P3D,
    GSPGPU_EVENT_DMA,
    GSPGPU_EVENT_MAX
};
struct GSPGPU_PerfLogEntry { u32 lastDurationUs; u32 totalDurationUs; };
struct GSPGPU_PerfLog { GSPGPU_PerfLogEntry entries[GSPGPU_EVENT_MAX]; };
extern "C" Result GSPGPU_SetPerfLogMode(bool enabled);
extern "C" Result GSPGPU_GetPerfLog(GSPGPU_PerfLog *outPerfLog);
extern "C" u32 *getThreadCommandBuffer();
extern "C" void gfxScreenSwapBuffers(gfxScreen_t screen, bool hasStereo);
extern "C" PrintConsole *consoleInit(gfxScreen_t screen, PrintConsole *console);
extern "C" int consoleClear();
extern "C" int iprintf(const char *format, ...);
extern "C" Thread threadGetCurrent();
extern "C" Thread threadCreate(ThreadFunc entrypoint, void *arg, size_t stack_size, int prio, int core_id,
                               bool detached);
// Thread exit, handles, synchronization primitives, and time reference stubs
typedef int64_t s64;
typedef int32_t s32;
typedef u32 Handle;
typedef int CondVar;
typedef struct { LightLock lock; u32 thread_tag; u32 counter; } RecursiveLock;
typedef struct { u64 value_ms; u64 value_tick; s64 sysclock_hz; s64 drift_ms; } osTimeRef_s;
extern "C" Handle threadGetHandle(Thread thread);
extern "C" void threadFree(Thread thread);
extern "C" void threadExit(int rc);
extern "C" Result svcWaitSynchronization(Handle handle, s64 nanoseconds);
extern "C" Result svcSetThreadPriority(Handle thread, s32 priority);
extern "C" void CondVar_Init(CondVar *cv);
extern "C" void CondVar_Wait(CondVar *cv, LightLock *lock);
extern "C" int CondVar_WaitTimeout(CondVar *cv, LightLock *lock, s64 timeout_ns);
extern "C" void CondVar_WakeUp(CondVar *cv, s32 num_threads);
extern "C" void CondVar_Broadcast(CondVar *cv);
extern "C" void RecursiveLock_Init(RecursiveLock *lock);
extern "C" void RecursiveLock_Lock(RecursiveLock *lock);
extern "C" void RecursiveLock_Unlock(RecursiveLock *lock);
extern "C" osTimeRef_s osGetTimeRef();
extern "C" Result APT_CheckNew3DS(bool *out);
extern "C" PrintConsole *consoleGetDefault();
extern "C" Result ptmuInit();
extern "C" Result PTMU_GetBatteryLevel(u8 *out);
extern "C" Result PTMU_GetBatteryChargeState(u8 *out);
// One-shot LightEvent synchronization primitives for worker queues
enum ResetType { RESET_ONESHOT = 0, RESET_STICKY = 1, RESET_PULSE = 2 };
struct LightEvent {
    volatile int signaled;
    int resetType;
};
extern "C" void LightEvent_Init(LightEvent *event, ResetType reset_type);
extern "C" void LightEvent_Signal(LightEvent *event);
extern "C" void LightEvent_Wait(LightEvent *event);
// Thread join, process exit, and memory control stubs
#define U64_MAX UINT64_MAX
extern "C" Result threadJoin(Thread thread, u64 timeout_ns);
static inline void CondVar_Signal(CondVar *cv)
{
    CondVar_WakeUp(cv, 1);
}
enum MemOp { MEMOP_FREE = 1 };
enum MemPerm { MEMPERM_NONE = 0 };
extern "C" Result svcControlMemory(u32 *addr_out, u32 addr0, u32 addr1, u32 size, MemOp op, MemPerm perm);
extern "C" void svcExitProcess() __attribute__((noreturn));
// Result bitfield macros and SDMC filesystem archive stubs
#define R_LEVEL(res) (((res) >> 27) & 0x1F)
#define R_SUMMARY(res) (((res) >> 21) & 0x3F)
#define R_MODULE(res) (((res) >> 10) & 0xFF)
#define R_DESCRIPTION(res) ((res) & 0x3FF)
enum { RS_OUTOFRESOURCE = 3, RS_NOTFOUND = 4 };
enum FS_PathType { PATH_INVALID = 0, PATH_EMPTY = 1, PATH_BINARY = 2, PATH_ASCII = 3, PATH_UTF16 = 4 };
enum FS_ArchiveID { ARCHIVE_SDMC = 9 };
enum { FS_OPEN_READ = 1 };
typedef struct { FS_PathType type; u32 size; const void *data; } FS_Path;
typedef u64 FS_Archive;
extern "C" FS_Path fsMakePath(FS_PathType type, const void *path);
extern "C" Result FSUSER_OpenArchive(FS_Archive *archive, FS_ArchiveID id, FS_Path path);
extern "C" Result FSUSER_CloseArchive(FS_Archive archive);
typedef struct { u32 sectorSize; u32 clusterSize; u32 totalClusters; u32 freeClusters; } FS_ArchiveResource;
extern "C" Result FSUSER_GetSdmcArchiveResource(FS_ArchiveResource *resource);
// Applet hooks that hold off HOME and sleep during an install
extern "C" void aptSetHomeAllowed(bool allowed);
extern "C" void aptSetSleepAllowed(bool allowed);
#define CUR_THREAD_HANDLE 0xFFFF8000
extern "C" Result svcGetThreadPriority(s32 *out, Handle handle);
// NDSP audio output and linear buffer stubs for host tests
#define NDSP_SAMPLE_RATE 32728
enum {
    NDSP_WBUF_FREE = 0,
    NDSP_WBUF_QUEUED = 1,
    NDSP_WBUF_PLAYING = 2,
    NDSP_WBUF_DONE = 3
};
enum ndspOutputMode { NDSP_OUTPUT_STEREO = 1 };
enum ndspInterpType { NDSP_INTERP_LINEAR = 1 };
enum { NDSP_FORMAT_STEREO_PCM16 = 1 };
typedef struct tag_ndspWaveBuf {
    union {
        void *data_vaddr;
        short *data_pcm16;
    };
    u32 nsamples;
    u8 status;
} ndspWaveBuf;
typedef void (*ndspAuxCallback)(void *);
extern "C" void ndspUseComponent(const void *binary, u32 size, u16 progMask, u16 dataMask);
extern "C" Result ndspInit();
extern "C" void ndspExit();
extern "C" void ndspSetOutputMode(ndspOutputMode mode);
extern "C" void ndspSetCallback(ndspAuxCallback callback, void *data);
extern "C" void ndspChnSetInterp(int id, ndspInterpType type);
extern "C" void ndspChnSetRate(int id, float rate);
extern "C" void ndspChnSetFormat(int id, u16 format);
extern "C" void ndspChnSetMix(int id, float mix[12]);
extern "C" void ndspChnWaveBufAdd(int id, ndspWaveBuf *buf);
extern "C" void ndspChnWaveBufClear(int id);
extern "C" Result DSP_FlushDataCache(const void *address, u32 size);
extern "C" void *linearAlloc(size_t size);
extern "C" void linearFree(void *mem);
extern "C" int LightEvent_WaitTimeout(LightEvent *event, s64 timeout_ns);

#endif
