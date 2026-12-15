#include "updater_3ds.h"

#include <3ds.h>

#include "build_id_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "persistence_3ds.h"
#include "suspend_3ds.h"
#include "threads_3ds.h"
#include "updater_core_3ds.h"
#include "updater_net_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#undef fopen
#undef mkdir

#ifndef GTASA_3DS_CUSTOM_BRANDING
#define GTASA_3DS_CUSTOM_BRANDING 0
#endif

int PortReadTestUpdateMock(char *text, unsigned size);

extern "C" void PortUpdateNetDiag(const char *event, const char *detail)
{
    PortDiagEvent(event, detail);
}

namespace {

const char RELEASES_LATEST_URL[] = "https://api.github.com/repos/haritos90/gta-sa-3ds/releases/latest";
const char EXTRA_CA_PATH[] = "sdmc:/3ds/gtasa/user/cacert.pem";
const char STAGED_CIA_DIR[] = "sdmc:/cias";
const size_t UPDATER_STACK_SIZE = 96 * 1024;
const size_t MAX_JSON_BYTES = 256 * 1024;
const size_t MAX_CHECKSUM_BYTES = 32 * 1024;
const int MAX_REDIRECTS = 5;

enum WorkerAction {
    ACTION_NONE,
    ACTION_CHECK_BG,
    ACTION_CHECK_MANUAL,
    ACTION_INSTALL
};

LightLock stateLock;
bool stateInitialized;
PortUpdateStatus currentStatus;
PortUpdateReleaseInfo currentRelease;
char target3dsxPath[256];
bool backgroundCheckStarted;
bool mockActive;
bool autoOpenPending;
bool restartPending;

Thread workerThread;
Handle workerHandle;
bool workerStackReserved;
PortWorkerStackWatermark workerWatermark;
WorkerAction activeAction;
volatile int workerRunning;
volatile int workerDone;
volatile int cancelFlag;

void LockState()
{
    LightLock_Lock(&stateLock);
}

void UnlockState()
{
    LightLock_Unlock(&stateLock);
}

void SetState(PortUpdateState state, const char *detail)
{
    LockState();
    currentStatus.state = state;
    snprintf(currentStatus.detail, sizeof(currentStatus.detail), "%s", detail ? detail : "");
    UnlockState();
}

void SetProgress(uint32_t done, uint32_t total)
{
    LockState();
    currentStatus.bytesDone = done;
    if (total > 0)
        currentStatus.bytesTotal = total;
    UnlockState();
}

void ReapWorkerIfDone()
{
    if (!workerThread || !__atomic_load_n(&workerDone, __ATOMIC_ACQUIRE))
        return;
    PortThreadFreeEnded(workerThread, workerHandle);
    workerThread = NULL;
    workerHandle = 0;
    if (workerStackReserved) {
        PortMemoryWorkerStackLeave(&workerWatermark);
        PortMemoryWorkerStackFree(UPDATER_STACK_SIZE);
        workerStackReserved = false;
    }
    __atomic_store_n(&workerDone, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&workerRunning, 0, __ATOMIC_RELEASE);
}

int CheckCancelled(void *)
{
    return __atomic_load_n(&cancelFlag, __ATOMIC_RELAXED) != 0 ? 1 : 0;
}

struct MemorySink {
    char *buffer;
    size_t size;
    size_t limit;
    bool overflow;
};

bool WriteMemoryChunk(const uint8_t *data, size_t size, void *user)
{
    MemorySink *sink = (MemorySink *)user;
    if (sink->size + size + 1 > sink->limit) {
        sink->overflow = true;
        return false;
    }
    memcpy(sink->buffer + sink->size, data, size);
    sink->size += size;
    sink->buffer[sink->size] = '\0';
    return true;
}

struct FileSink {
    FILE *file;
    PortUpdateSha256 sha;
    uint32_t written;
    uint32_t expectedTotal;
    bool ioError;
};

bool WriteFileChunk(const uint8_t *data, size_t size, void *user)
{
    FileSink *sink = (FileSink *)user;
    if (CheckCancelled(NULL))
        return false;
    if (fwrite(data, 1, size, sink->file) != size) {
        sink->ioError = true;
        return false;
    }
    PortUpdateSha256Update(&sink->sha, data, size);
    sink->written += (uint32_t)size;
    SetProgress(sink->written, sink->expectedTotal);
    return true;
}

struct RequestContext {
    PortUpdateHttpHeader header;
    bool headerParsed;
    bool redirect;
    uint64_t bodyReceived;
    PortUpdateChunkDecoder chunkDecoder;
    PortUpdateChunkSink sink;
    void *sinkUser;
    FileSink *fileSink;
};

int OnHttpHeader(const char *raw, size_t len, void *user)
{
    RequestContext *ctx = (RequestContext *)user;
    if (!PortUpdateParseHttpHeader(raw, len, &ctx->header))
        return -1;
    ctx->headerParsed = true;
    int code = ctx->header.statusCode;
    if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) && ctx->header.location[0]) {
        ctx->redirect = true;
        return 0;
    }
    if (code != 200)
        return 0;
    if (ctx->header.chunked)
        PortUpdateChunkInit(&ctx->chunkDecoder);
    if (ctx->fileSink && ctx->header.hasContentLength && ctx->header.contentLength <= 0xffffffffULL) {
        ctx->fileSink->expectedTotal = (uint32_t)ctx->header.contentLength;
        SetProgress(0, ctx->fileSink->expectedTotal);
    }
    if (!ctx->header.chunked && ctx->header.hasContentLength && ctx->header.contentLength == 0)
        return 0;
    return 1;
}

int OnHttpBody(const uint8_t *data, size_t size, void *user)
{
    RequestContext *ctx = (RequestContext *)user;
    if (ctx->header.chunked) {
        if (!PortUpdateChunkFeed(&ctx->chunkDecoder, data, size, ctx->sink, ctx->sinkUser))
            return 0;
        return ctx->chunkDecoder.done ? 2 : 1;
    }
    size_t take = size;
    if (ctx->header.hasContentLength) {
        if (ctx->bodyReceived >= ctx->header.contentLength)
            return 2;
        uint64_t remaining = ctx->header.contentLength - ctx->bodyReceived;
        if ((uint64_t)take > remaining)
            take = (size_t)remaining;
    }
    if (take > 0 && !ctx->sink(data, take, ctx->sinkUser))
        return 0;
    ctx->bodyReceived += (uint64_t)take;
    if (ctx->header.hasContentLength && ctx->bodyReceived >= ctx->header.contentLength)
        return 2;
    return 1;
}

bool FetchHttps(const char *startUrl, const char *accept, PortUpdateChunkSink sink, void *sinkUser,
                FileSink *fileSink, int *statusOut, char *errorOut, size_t errorSize)
{
    char url[2048];
    snprintf(url, sizeof(url), "%s", startUrl);
    char userAgent[64];
    snprintf(userAgent, sizeof(userAgent), "gta-sa-3ds/%s", GTASA_3DS_VERSION);

    for (int hop = 0; hop <= MAX_REDIRECTS; hop++) {
        PortUpdateUrl parsed;
        if (!PortUpdateParseUrl(url, &parsed)) {
            snprintf(errorOut, errorSize, "INVALID HTTPS URL");
            return false;
        }
        RequestContext ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.sink = sink;
        ctx.sinkUser = sinkUser;
        ctx.fileSink = fileSink;

        int rc = PortUpdateNetHttpsRequest(parsed.host, parsed.port, parsed.path, userAgent, accept,
                                           EXTRA_CA_PATH, OnHttpHeader, OnHttpBody, CheckCancelled, &ctx,
                                           errorOut, errorSize);
        if (rc != 0)
            return false;
        if (!ctx.headerParsed) {
            snprintf(errorOut, errorSize, "INVALID HTTP RESPONSE");
            return false;
        }
        if (ctx.redirect) {
            if (hop == MAX_REDIRECTS) {
                snprintf(errorOut, errorSize, "TOO MANY REDIRECTS");
                return false;
            }
            snprintf(url, sizeof(url), "%s", ctx.header.location);
            continue;
        }
        if (statusOut)
            *statusOut = ctx.header.statusCode;
        if (ctx.header.statusCode != 200) {
            snprintf(errorOut, errorSize, "GITHUB HTTP %d", ctx.header.statusCode);
            return false;
        }
        if (ctx.header.chunked && !ctx.chunkDecoder.done) {
            snprintf(errorOut, errorSize, "TRUNCATED CHUNKED STREAM");
            return false;
        }
        if (!ctx.header.chunked && ctx.header.hasContentLength && ctx.bodyReceived < ctx.header.contentLength) {
            snprintf(errorOut, errorSize, "TRUNCATED RESPONSE");
            return false;
        }
        return true;
    }
    snprintf(errorOut, errorSize, "REDIRECT LOOP");
    return false;
}

void RunCheck(bool silentOffline)
{
    if (!PortUpdateNetWifiReady()) {
        if (silentOffline)
            SetState(PORT_UPDATE_IDLE, "OFFLINE");
        else
            SetState(PORT_UPDATE_ERROR, "NO WI-FI CONNECTION");
        return;
    }

    SetState(PORT_UPDATE_CHECKING, "CONTACTING GITHUB...");
    MemorySink sink;
    sink.buffer = (char *)malloc(MAX_JSON_BYTES);
    sink.size = 0;
    sink.limit = MAX_JSON_BYTES;
    sink.overflow = false;
    if (!sink.buffer) {
        SetState(PORT_UPDATE_ERROR, "OUT OF MEMORY");
        return;
    }
    sink.buffer[0] = '\0';

    char error[128];
    error[0] = '\0';
    int statusCode = 0;
    bool ok = FetchHttps(RELEASES_LATEST_URL, "application/vnd.github+json",
                         WriteMemoryChunk, &sink, NULL, &statusCode, error, sizeof(error));
    if (!ok) {
        free(sink.buffer);
        if (CheckCancelled(NULL)) {
            SetState(PORT_UPDATE_IDLE, "CANCELLED");
            return;
        }
        if (silentOffline) {
            PortDiagEvent("updater bg check", error);
            SetState(PORT_UPDATE_IDLE, "");
            return;
        }
        if (statusCode == 404) {
            PortDiagEvent("updater check", "no releases published");
            SetState(PORT_UPDATE_UP_TO_DATE, "NO RELEASES PUBLISHED");
        } else {
            PortDiagEvent("updater check failed", error);
            SetState(PORT_UPDATE_ERROR, error);
        }
        return;
    }

    LockState();
    bool wantCia = currentStatus.isCia;
    UnlockState();

    PortUpdateReleaseInfo rel;
    bool parsed = PortUpdateParseReleaseJson(sink.buffer, sink.size, wantCia, &rel);
    free(sink.buffer);
    if (!parsed) {
        PortDiagEvent("updater check failed", "invalid release json");
        SetState(silentOffline ? PORT_UPDATE_IDLE : PORT_UPDATE_ERROR,
                 silentOffline ? "" : "INVALID RELEASE METADATA");
        return;
    }
    if (rel.draft || rel.prerelease || !PortUpdateIsNewer(GTASA_3DS_VERSION, rel.version)) {
        LockState();
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", rel.version);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "%s", rel.tag);
        currentStatus.state = PORT_UPDATE_UP_TO_DATE;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "ALREADY ON LATEST VERSION");
        UnlockState();
        PortDiagEvent("updater up to date", rel.tag);
        return;
    }
    if (!rel.assetUrl[0]) {
        SetState(silentOffline ? PORT_UPDATE_IDLE : PORT_UPDATE_ERROR,
                 wantCia ? "RELEASE HAS NO CIA ASSET" : "RELEASE HAS NO 3DSX ASSET");
        return;
    }

    LockState();
    currentRelease = rel;
    snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", rel.version);
    snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "%s", rel.tag);
    snprintf(currentStatus.assetName, sizeof(currentStatus.assetName), "%s", rel.assetName);
    currentStatus.bytesDone = 0;
    currentStatus.bytesTotal = rel.assetSize;
    currentStatus.state = PORT_UPDATE_AVAILABLE;
    snprintf(currentStatus.detail, sizeof(currentStatus.detail), "RELEASE V%s READY", rel.version);
    UnlockState();
    PortDiagEvent("updater available", rel.tag);
}

void OnCiaInstallProgress(uint32_t done, uint32_t total, void *)
{
    SetProgress(done, total);
}

void RunInstall()
{
    LockState();
    PortUpdateReleaseInfo rel = currentRelease;
    bool isCia = currentStatus.isCia;
    UnlockState();

    if (!rel.assetUrl[0]) {
        SetState(PORT_UPDATE_ERROR, "NO UPDATE SELECTED");
        return;
    }
    if (!rel.checksumUrl[0]) {
        SetState(PORT_UPDATE_ERROR, "RELEASE MISSING SHA256 ASSET");
        return;
    }
    if (!PortUpdateNetWifiReady()) {
        SetState(PORT_UPDATE_ERROR, "NO WI-FI CONNECTION");
        return;
    }

    // Fetch expected SHA-256 checksum before downloading payload
    SetState(PORT_UPDATE_DOWNLOADING, "FETCHING SHA256 CHECKSUM...");
    MemorySink sumSink;
    sumSink.buffer = (char *)malloc(MAX_CHECKSUM_BYTES);
    sumSink.size = 0;
    sumSink.limit = MAX_CHECKSUM_BYTES;
    sumSink.overflow = false;
    if (!sumSink.buffer) {
        SetState(PORT_UPDATE_ERROR, "OUT OF MEMORY");
        return;
    }
    sumSink.buffer[0] = '\0';

    char error[128];
    error[0] = '\0';
    int statusCode = 0;
    bool sumOk = FetchHttps(rel.checksumUrl, "application/octet-stream",
                            WriteMemoryChunk, &sumSink, NULL, &statusCode, error, sizeof(error));
    char expectedHex[65];
    bool foundHash = sumOk && PortUpdateFindSha256(sumSink.buffer, rel.assetName, expectedHex);
    free(sumSink.buffer);
    if (!sumOk) {
        if (!CheckCancelled(NULL))
            PortDiagEvent("updater checksum failed", error);
        SetState(CheckCancelled(NULL) ? PORT_UPDATE_AVAILABLE : PORT_UPDATE_ERROR,
                 CheckCancelled(NULL) ? "DOWNLOAD CANCELLED" : error);
        return;
    }
    if (!foundHash) {
        SetState(PORT_UPDATE_ERROR, "ASSET HASH NOT IN SHA256");
        return;
    }

    char finalPath[288];
    char tmpPath[304];
    if (isCia) {
        mkdir(STAGED_CIA_DIR, 0755);
        snprintf(finalPath, sizeof(finalPath), "%s/gtasa-3ds-%s.cia", STAGED_CIA_DIR, rel.version);
    } else {
        snprintf(finalPath, sizeof(finalPath), "%s", target3dsxPath);
    }
    snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", finalPath);

    FILE *file = fopen(tmpPath, "wb");
    if (!file) {
        SetState(PORT_UPDATE_ERROR, "CANNOT CREATE TEMP FILE");
        return;
    }

    char dlMsg[128];
    snprintf(dlMsg, sizeof(dlMsg), "DOWNLOADING %s", rel.assetName);
    SetProgress(0, rel.assetSize);
    SetState(PORT_UPDATE_DOWNLOADING, dlMsg);

    FileSink fileSink;
    fileSink.file = file;
    PortUpdateSha256Init(&fileSink.sha);
    fileSink.written = 0;
    fileSink.expectedTotal = rel.assetSize;
    fileSink.ioError = false;

    bool dlOk = FetchHttps(rel.assetUrl, "application/octet-stream",
                           WriteFileChunk, &fileSink, &fileSink, &statusCode, error, sizeof(error));
    int closeErr = fclose(file);
    if (!dlOk || closeErr != 0 || fileSink.ioError) {
        unlink(tmpPath);
        if (CheckCancelled(NULL)) {
            SetState(PORT_UPDATE_AVAILABLE, "DOWNLOAD CANCELLED");
        } else {
            const char *msg = error[0] ? error : "DOWNLOAD WRITE FAILED";
            PortDiagEvent("updater download failed", msg);
            SetState(PORT_UPDATE_ERROR, msg);
        }
        return;
    }

    SetState(PORT_UPDATE_VERIFYING, "VERIFYING SHA256...");
    uint8_t digest[32];
    char actualHex[65];
    PortUpdateSha256Final(&fileSink.sha, digest);
    PortUpdateSha256Hex(digest, actualHex);
    if (strcasecmp(actualHex, expectedHex) != 0) {
        unlink(tmpPath);
        PortDiagEvent("updater sha256 mismatch", actualHex);
        SetState(PORT_UPDATE_ERROR, "SHA256 VERIFICATION FAILED");
        return;
    }
    if (CheckCancelled(NULL)) {
        unlink(tmpPath);
        SetState(PORT_UPDATE_AVAILABLE, "DOWNLOAD CANCELLED");
        return;
    }

    SetState(PORT_UPDATE_INSTALLING, isCia ? "INSTALLING CIA..." : "REPLACING 3DSX...");
    if (!isCia) {
        if (!PortPersistReplace(tmpPath, finalPath, true)) {
            unlink(tmpPath);
            SetState(PORT_UPDATE_ERROR, "3DSX REPLACE FAILED");
            return;
        }
        PortDiagEvent("updater installed", finalPath);
        SetState(PORT_UPDATE_READY_RESTART, "UPDATED - RESTART TO APPLY");
        return;
    }

    if (!PortPersistReplace(tmpPath, finalPath, true)) {
        unlink(tmpPath);
        SetState(PORT_UPDATE_ERROR, "CIA STAGE SAVE FAILED");
        return;
    }
    SetProgress(0, fileSink.written);
    if (PortUpdateNetInstallCia(finalPath, OnCiaInstallProgress, CheckCancelled, NULL, error, sizeof(error)) == 0) {
        unlink(finalPath);
        PortDiagEvent("updater installed cia", rel.tag);
        SetState(PORT_UPDATE_READY_RESTART, "CIA INSTALLED - RESTART NOW");
        return;
    }
    if (CheckCancelled(NULL)) {
        unlink(finalPath);
        SetState(PORT_UPDATE_AVAILABLE, "INSTALL CANCELLED");
        return;
    }
    PortDiagEvent("updater cia staged", finalPath);
    SetState(PORT_UPDATE_STAGED_CIA, "SAVED CIA IN SDMC:/CIAS");
}

void WorkerEntry(void *)
{
    if (activeAction == ACTION_CHECK_BG)
        RunCheck(true);
    else if (activeAction == ACTION_CHECK_MANUAL)
        RunCheck(false);
    else if (activeAction == ACTION_INSTALL)
        RunInstall();
    __atomic_store_n(&workerDone, 1, __ATOMIC_RELEASE);
}

bool StartWorker(WorkerAction action)
{
    ReapWorkerIfDone();
    if (__atomic_load_n(&workerRunning, __ATOMIC_ACQUIRE))
        return false;
    if (!PortMemoryWorkerStackAlloc(UPDATER_STACK_SIZE)) {
        SetState(PORT_UPDATE_ERROR, "WORKER STACK BUDGET FULL");
        return false;
    }
    workerStackReserved = true;
    activeAction = action;
    __atomic_store_n(&cancelFlag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&workerDone, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&workerRunning, 1, __ATOMIC_RELEASE);

    PortMemoryWorkerStackPrepare(&workerWatermark, UPDATER_STACK_SIZE);
    workerThread = threadCreate(WorkerEntry, NULL, UPDATER_STACK_SIZE, 0x32, 0, false);
    if (!workerThread) {
        PortMemoryWorkerStackCancel(&workerWatermark);
        PortMemoryWorkerStackFree(UPDATER_STACK_SIZE);
        workerStackReserved = false;
        __atomic_store_n(&workerRunning, 0, __ATOMIC_RELEASE);
        SetState(PORT_UPDATE_ERROR, "CANNOT START WORKER");
        return false;
    }
    workerHandle = threadGetHandle(workerThread);
    return true;
}

void LoadTestMock()
{
    char text[160];
    if (PortReadTestUpdateMock(text, sizeof(text)) <= 0)
        return;

    char mode[32];
    char ver[32];
    char arg3[32];
    char arg4[32];
    mode[0] = ver[0] = arg3[0] = arg4[0] = '\0';
    int count = sscanf(text, "%31s %31s %31s %31s", mode, ver, arg3, arg4);
    if (count < 1)
        return;

    mockActive = true;
    bool mockBranded = false;
    const char *args[3] = { ver, arg3, arg4 };
    for (int i = 0; i < count - 1 && i < 3; i++) {
        if (strcasecmp(args[i], "open") == 0)
            autoOpenPending = true;
        else if (strcasecmp(args[i], "branded") == 0)
            mockBranded = true;
    }

    LockState();
    currentStatus.customBranding = (GTASA_3DS_CUSTOM_BRANDING != 0) || mockBranded;
    const char *pkg = currentStatus.isCia ? "gtasa-3ds-link.cia" : "gtasa-3ds-link.3dsx";
    if (strcasecmp(mode, "available") == 0) {
        const char *v = (count >= 2 && strcasecmp(ver, "open") != 0 && strcasecmp(ver, "branded") != 0) ? ver : "0.2.0";
        currentStatus.state = PORT_UPDATE_AVAILABLE;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", v);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "v%s", v);
        snprintf(currentStatus.assetName, sizeof(currentStatus.assetName), "%s", pkg);
        currentStatus.bytesDone = 0;
        currentStatus.bytesTotal = 6186598;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "RELEASE V%s READY", v);
    } else if (strcasecmp(mode, "downloading") == 0) {
        const char *v = (count >= 2 && strcasecmp(ver, "open") != 0 && strcasecmp(ver, "branded") != 0) ? ver : "0.2.0";
        unsigned pct = (count >= 3 && strcasecmp(arg3, "open") != 0 && strcasecmp(arg3, "branded") != 0)
                           ? (unsigned)strtoul(arg3, NULL, 10)
                           : 64u;
        if (pct > 100)
            pct = 100;
        currentStatus.state = PORT_UPDATE_DOWNLOADING;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", v);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "v%s", v);
        snprintf(currentStatus.assetName, sizeof(currentStatus.assetName), "%s", pkg);
        currentStatus.bytesTotal = 6186598;
        currentStatus.bytesDone = (uint32_t)((uint64_t)currentStatus.bytesTotal * pct / 100u);
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "DOWNLOADING %s", pkg);
    } else if (strcasecmp(mode, "ready") == 0) {
        const char *v = (count >= 2 && strcasecmp(ver, "open") != 0 && strcasecmp(ver, "branded") != 0) ? ver : "0.2.0";
        currentStatus.state = PORT_UPDATE_READY_RESTART;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", v);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "v%s", v);
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "UPDATED - RESTART TO APPLY");
    } else if (strcasecmp(mode, "uptodate") == 0) {
        currentStatus.state = PORT_UPDATE_UP_TO_DATE;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", GTASA_3DS_VERSION);
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "ALREADY ON LATEST VERSION");
    } else if (strcasecmp(mode, "error") == 0) {
        currentStatus.state = PORT_UPDATE_ERROR;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "NO WI-FI CONNECTION");
    }
    UnlockState();
    PortDiagEvent("test switch", "update mock");
}

}  // namespace

extern "C" void PortUpdateInit(int argc, char **argv, bool installedCia)
{
    if (!stateInitialized) {
        LightLock_Init(&stateLock);
        stateInitialized = true;
    }
    LockState();
    memset(&currentStatus, 0, sizeof(currentStatus));
    memset(&currentRelease, 0, sizeof(currentRelease));
    currentStatus.state = PORT_UPDATE_IDLE;
    currentStatus.isCia = installedCia;
    currentStatus.customBranding = (GTASA_3DS_CUSTOM_BRANDING != 0);
    snprintf(currentStatus.currentVersion, sizeof(currentStatus.currentVersion), "%s", GTASA_3DS_VERSION);
    UnlockState();

    PortUpdateResolve3dsxPath(argc > 0 && argv ? argv[0] : NULL, target3dsxPath, sizeof(target3dsxPath));
    backgroundCheckStarted = false;
    mockActive = false;
    autoOpenPending = false;
    restartPending = false;
    LoadTestMock();
}

extern "C" void PortUpdateStartBackgroundCheck()
{
    if (!stateInitialized || backgroundCheckStarted || mockActive)
        return;
    backgroundCheckStarted = true;
    StartWorker(ACTION_CHECK_BG);
}

extern "C" void PortUpdateCheckNow()
{
    if (!stateInitialized || mockActive)
        return;
    backgroundCheckStarted = true;
    StartWorker(ACTION_CHECK_MANUAL);
}

extern "C" void PortUpdateStartInstall()
{
    if (!stateInitialized || mockActive)
        return;
    StartWorker(ACTION_INSTALL);
}

extern "C" void PortUpdateCancel()
{
    if (!stateInitialized)
        return;
    __atomic_store_n(&cancelFlag, 1, __ATOMIC_RELEASE);
}

extern "C" void PortUpdateShutdown()
{
    if (!stateInitialized)
        return;
    __atomic_store_n(&cancelFlag, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&workerRunning, __ATOMIC_ACQUIRE) && !__atomic_load_n(&workerDone, __ATOMIC_ACQUIRE))
        svcSleepThread(5000000ULL);
    ReapWorkerIfDone();
}

// Cancel and join any active updater worker before suspend or sleep.
void PortUpdateSuspend()
{
    if (!stateInitialized)
        return;
    if (!workerThread && !__atomic_load_n(&workerRunning, __ATOMIC_ACQUIRE))
        return;
    PortUpdateShutdown();
}

extern "C" void PortUpdateGetStatus(PortUpdateStatus *out)
{
    if (!out)
        return;
    if (!stateInitialized) {
        memset(out, 0, sizeof(*out));
        out->customBranding = (GTASA_3DS_CUSTOM_BRANDING != 0);
        return;
    }
    ReapWorkerIfDone();
    LockState();
    *out = currentStatus;
    UnlockState();
}

extern "C" bool PortUpdateHasAvailable()
{
    if (!stateInitialized)
        return false;
    ReapWorkerIfDone();
    LockState();
    bool avail = currentStatus.state == PORT_UPDATE_AVAILABLE;
    UnlockState();
    return avail;
}

extern "C" bool PortUpdateConsumeAutoOpen()
{
    if (!autoOpenPending)
        return false;
    autoOpenPending = false;
    return true;
}

extern "C" void PortUpdateRequestRestart()
{
    restartPending = true;
}

extern "C" bool PortUpdateRestartPending()
{
    return restartPending;
}

extern "C" void PortUpdateFinishRestart(uint64_t titleId)
{
    if (!restartPending)
        return;
    LockState();
    bool isCia = currentStatus.isCia;
    UnlockState();
    if (isCia)
        PortUpdateNetRelaunchCia(titleId);
}
