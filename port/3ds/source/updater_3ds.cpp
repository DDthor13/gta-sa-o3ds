#include "updater_3ds.h"

#include <3ds.h>

#include "build_id_3ds.h"
#include "diagnostics_3ds.h"
#include "memory_3ds.h"
#include "paths_3ds.h"
#include "persistence_3ds.h"
#include "platform/platform.h"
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

extern "C" void PortUpdateNetDiag(const char *event, const char *detail)
{
    PortDiagEvent(event, detail);
}

namespace {

const char RELEASES_LATEST_URL[] = "https://api.github.com/repos/haritos90/gta-sa-3ds/releases/latest";
const char EXTRA_CA_PATH[] = "sdmc:/3ds/gtasa/user/cacert.pem";
const char STAGED_CIA_DIR[] = "sdmc:/cias";
const size_t UPDATER_STACK_SIZE = 96 * 1024;
const size_t DOWNLOAD_FILE_BUFFER_BYTES = 64 * 1024;
const uint64_t DOWNLOAD_SPACE_MARGIN = 1024 * 1024;
const u64 WORKER_WAIT_MAX_MS = 250;
const uint64_t AUTO_RESTART_DELAY_MS = 1000;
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
bool backgroundCheckStarted;
#ifdef GTASA_3DS_TEST_HARNESS
bool mockActive;
bool autoOpenPending;
#endif
bool restartPending;
bool skipInitialBanner;
uint64_t readyRestartAtMs;

LightLock workerGate;
Thread workerThread;
Handle workerHandle;
bool workerStackReserved;
bool installAptLocked;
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

void ReleaseInstallAptLock()
{
    if (!installAptLocked)
        return;
    aptSetSleepAllowed(true);
    aptSetHomeAllowed(true);
    installAptLocked = false;
}

void ReapWorkerIfDone()
{
    if (!workerThread || !__atomic_load_n(&workerDone, __ATOMIC_ACQUIRE))
        return;
    ReleaseInstallAptLock();
    if (!PortThreadFreeEnded(workerThread, workerHandle))
        return;
    workerThread = NULL;
    workerHandle = 0;
    if (workerStackReserved) {
        PortMemoryWorkerStackFree(UPDATER_STACK_SIZE);
        workerStackReserved = false;
    }
    __atomic_store_n(&workerDone, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&workerRunning, 0, __ATOMIC_RELEASE);
}

bool WritingPackage()
{
    LockState();
    const bool writing = currentStatus.state == PORT_UPDATE_INSTALLING;
    UnlockState();
    return writing;
}

// Cancel the worker and wait a bounded time for it to end:
// - a name lookup cannot be cancelled, so PortUpdatePoll reaps a late worker
// - finishWrite waits longer, because a package cut off mid-write stays half installed
void CancelWorker(bool finishWrite)
{
    __atomic_store_n(&cancelFlag, 1, __ATOMIC_RELEASE);
    const u64 start = osGetTime();
    while (__atomic_load_n(&workerRunning, __ATOMIC_ACQUIRE) && !__atomic_load_n(&workerDone, __ATOMIC_ACQUIRE)) {
        if (osGetTime() - start >= WORKER_WAIT_MAX_MS && !(finishWrite && WritingPackage()))
            break;
        svcSleepThread(5000000ULL);
    }
    ReapWorkerIfDone();
}

bool HasEnoughSdSpace(uint64_t fileBytes)
{
    FS_ArchiveResource resource;
    if (R_FAILED(FSUSER_GetSdmcArchiveResource(&resource)))
        return true;
    uint64_t available = (uint64_t)resource.freeClusters * resource.clusterSize;
    return available >= DOWNLOAD_SPACE_MARGIN && fileBytes <= available - DOWNLOAD_SPACE_MARGIN;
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
    bool noSpace;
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
    if (ctx->fileSink && ctx->header.hasContentLength) {
        if (ctx->header.contentLength > 0 && !HasEnoughSdSpace(ctx->header.contentLength)) {
            ctx->fileSink->noSpace = true;
            return 0;
        }
        if (ctx->header.contentLength <= 0xffffffffULL) {
            ctx->fileSink->expectedTotal = (uint32_t)ctx->header.contentLength;
            SetProgress(0, ctx->fileSink->expectedTotal);
        }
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
            snprintf(errorOut, errorSize, "Invalid HTTPS URL");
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
            snprintf(errorOut, errorSize, "Invalid HTTP response");
            return false;
        }
        if (ctx.redirect) {
            if (hop == MAX_REDIRECTS) {
                snprintf(errorOut, errorSize, "Too many redirects");
                return false;
            }
            snprintf(url, sizeof(url), "%s", ctx.header.location);
            continue;
        }
        if (statusOut)
            *statusOut = ctx.header.statusCode;
        if (ctx.header.statusCode != 200) {
            snprintf(errorOut, errorSize, "GitHub HTTP %d", ctx.header.statusCode);
            return false;
        }
        if (ctx.header.chunked && !ctx.chunkDecoder.done) {
            snprintf(errorOut, errorSize, "Truncated chunked stream");
            return false;
        }
        if (!ctx.header.chunked && ctx.header.hasContentLength && ctx.bodyReceived < ctx.header.contentLength) {
            snprintf(errorOut, errorSize, "Truncated response");
            return false;
        }
        return true;
    }
    snprintf(errorOut, errorSize, "Redirect loop");
    return false;
}

void RunCheck(bool silentOffline)
{
    if (!PortUpdateNetWifiReady()) {
        if (silentOffline)
            SetState(PORT_UPDATE_IDLE, "Offline");
        else
            SetState(PORT_UPDATE_ERROR, "No Wi-Fi connection");
        return;
    }

    SetState(PORT_UPDATE_CHECKING, "Contacting GitHub...");
    MemorySink sink;
    sink.buffer = (char *)malloc(MAX_JSON_BYTES);
    sink.size = 0;
    sink.limit = MAX_JSON_BYTES;
    sink.overflow = false;
    if (!sink.buffer) {
        SetState(PORT_UPDATE_ERROR, "Out of memory");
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
            SetState(PORT_UPDATE_IDLE, "Cancelled");
            return;
        }
        if (silentOffline) {
            PortDiagEvent("updater bg check", error);
            SetState(PORT_UPDATE_IDLE, "");
            return;
        }
        if (statusCode == 404) {
            PortDiagEvent("updater check", "no releases published");
            SetState(PORT_UPDATE_UP_TO_DATE, "No releases published");
        } else {
            PortDiagEvent("updater check failed", error);
            SetState(PORT_UPDATE_ERROR, error);
        }
        return;
    }

    PortUpdateReleaseInfo rel;
    bool parsed = PortUpdateParseReleaseJson(sink.buffer, sink.size, &rel);
    free(sink.buffer);
    if (!parsed) {
        PortDiagEvent("updater check failed", "invalid release json");
        SetState(silentOffline ? PORT_UPDATE_IDLE : PORT_UPDATE_ERROR,
                 silentOffline ? "" : "Invalid release metadata");
        return;
    }
    if (rel.draft || rel.prerelease || !PortUpdateIsNewer(GTASA_3DS_VERSION, rel.version)) {
        LockState();
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", rel.version);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "%s", rel.tag);
        currentStatus.state = PORT_UPDATE_UP_TO_DATE;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "Already on latest version");
        snprintf(currentStatus.releaseNotes, sizeof(currentStatus.releaseNotes), "%s", rel.releaseNotes);
        UnlockState();
        PortDiagEvent("updater up to date", rel.tag);
        return;
    }
    if (!rel.assetUrl[0]) {
        PortDiagEvent("updater check failed", "no cia asset");
        SetState(silentOffline ? PORT_UPDATE_IDLE : PORT_UPDATE_ERROR,
                 silentOffline ? "" : "Release has no CIA asset");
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
    snprintf(currentStatus.detail, sizeof(currentStatus.detail), "Release v%s ready", rel.version);
    snprintf(currentStatus.releaseNotes, sizeof(currentStatus.releaseNotes), "%s", rel.releaseNotes);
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
    UnlockState();

    if (!rel.assetUrl[0]) {
        SetState(PORT_UPDATE_ERROR, "No update selected");
        return;
    }
    if (!rel.checksumUrl[0]) {
        SetState(PORT_UPDATE_ERROR, "Release missing SHA256 asset");
        return;
    }
    if (!PortUpdateNetWifiReady()) {
        SetState(PORT_UPDATE_ERROR, "No Wi-Fi connection");
        return;
    }

    // Fetch expected SHA-256 checksum before downloading payload
    SetState(PORT_UPDATE_DOWNLOADING, "Fetching SHA256 checksum...");
    MemorySink sumSink;
    sumSink.buffer = (char *)malloc(MAX_CHECKSUM_BYTES);
    sumSink.size = 0;
    sumSink.limit = MAX_CHECKSUM_BYTES;
    sumSink.overflow = false;
    if (!sumSink.buffer) {
        SetState(PORT_UPDATE_ERROR, "Out of memory");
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
                 CheckCancelled(NULL) ? "Download cancelled" : error);
        return;
    }
    if (!foundHash) {
        SetState(PORT_UPDATE_ERROR, "Asset hash not in SHA256");
        return;
    }

    char finalPath[288];
    char tmpPath[304];
    mkdir(STAGED_CIA_DIR, 0755);
    snprintf(finalPath, sizeof(finalPath), "%s/gtasa-3ds-%s.cia", STAGED_CIA_DIR, rel.version);
    snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", finalPath);

    if (rel.assetSize > 0 && !HasEnoughSdSpace((uint64_t)rel.assetSize)) {
        PortDiagEvent("updater no space", rel.assetName);
        SetState(PORT_UPDATE_ERROR, "Not enough SD free space");
        return;
    }

    FILE *file = fopen(tmpPath, "wb");
    if (!file) {
        SetState(PORT_UPDATE_ERROR, "Cannot create temp file");
        return;
    }
    char *fileBuf = (char *)malloc(DOWNLOAD_FILE_BUFFER_BYTES);
    if (fileBuf && setvbuf(file, fileBuf, _IOFBF, DOWNLOAD_FILE_BUFFER_BYTES) != 0) {
        free(fileBuf);
        fileBuf = NULL;
    }

    char dlMsg[128];
    snprintf(dlMsg, sizeof(dlMsg), "Downloading %s", rel.assetName);
    SetProgress(0, rel.assetSize);
    SetState(PORT_UPDATE_DOWNLOADING, dlMsg);

    FileSink fileSink;
    fileSink.file = file;
    PortUpdateSha256Init(&fileSink.sha);
    fileSink.written = 0;
    fileSink.expectedTotal = rel.assetSize;
    fileSink.ioError = false;
    fileSink.noSpace = false;

    bool dlOk = FetchHttps(rel.assetUrl, "application/octet-stream",
                           WriteFileChunk, &fileSink, &fileSink, &statusCode, error, sizeof(error));
    int closeErr = fclose(file);
    free(fileBuf);
    if (!dlOk || closeErr != 0 || fileSink.ioError || fileSink.noSpace) {
        unlink(tmpPath);
        if (fileSink.noSpace) {
            PortDiagEvent("updater no space", rel.assetName);
            SetState(PORT_UPDATE_ERROR, "Not enough SD free space");
        } else if (CheckCancelled(NULL)) {
            SetState(PORT_UPDATE_AVAILABLE, "Download cancelled");
        } else {
            const char *msg = error[0] ? error : "Download write failed";
            PortDiagEvent("updater download failed", msg);
            SetState(PORT_UPDATE_ERROR, msg);
        }
        return;
    }

    SetState(PORT_UPDATE_VERIFYING, "Verifying SHA256...");
    uint8_t digest[32];
    char actualHex[65];
    PortUpdateSha256Final(&fileSink.sha, digest);
    PortUpdateSha256Hex(digest, actualHex);
    if (strcasecmp(actualHex, expectedHex) != 0) {
        unlink(tmpPath);
        PortDiagEvent("updater sha256 mismatch", actualHex);
        SetState(PORT_UPDATE_ERROR, "SHA256 verification failed");
        return;
    }
    if (CheckCancelled(NULL)) {
        unlink(tmpPath);
        SetState(PORT_UPDATE_AVAILABLE, "Download cancelled");
        return;
    }

    SetState(PORT_UPDATE_INSTALLING, "Installing CIA...");
    if (!PortPersistReplace(tmpPath, finalPath, true)) {
        unlink(tmpPath);
        SetState(PORT_UPDATE_ERROR, "CIA stage save failed");
        return;
    }
    SetProgress(0, fileSink.written);
    error[0] = '\0';
    if (PortUpdateNetInstallCia(finalPath, OnCiaInstallProgress, CheckCancelled, NULL, error, sizeof(error)) == 0) {
        unlink(finalPath);
        const bool cancelledLate = CheckCancelled(NULL) != 0;
        PortDiagEvent("updater installed cia", rel.tag);
        LockState();
        readyRestartAtMs = cancelledLate ? 0 : osGetTime();
        currentStatus.state = PORT_UPDATE_READY_RESTART;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "%s",
                 cancelledLate ? "Update installed - restart to apply" : "Update installed - restarting...");
        UnlockState();
        return;
    }
    if (CheckCancelled(NULL)) {
        unlink(finalPath);
        SetState(PORT_UPDATE_AVAILABLE, "Install cancelled");
        return;
    }
    PortDiagEvent("updater cia install failed", error[0] ? error : "unknown");
    PortDiagEvent("updater cia staged", finalPath);
    SetState(PORT_UPDATE_STAGED_CIA, "Saved CIA in /cias");
}

void WorkerEntry(void *)
{
    // Wait until the creator captures workerHandle and applies install APT locks.
    LightLock_Lock(&workerGate);
    LightLock_Unlock(&workerGate);
    if (activeAction == ACTION_CHECK_BG)
        RunCheck(true);
    else if (activeAction == ACTION_CHECK_MANUAL)
        RunCheck(false);
    else if (activeAction == ACTION_INSTALL)
        RunInstall();
    PortMemoryWorkerStackLeave(&workerWatermark);
    __atomic_store_n(&workerDone, 1, __ATOMIC_RELEASE);
}

bool StartWorker(WorkerAction action)
{
    ReapWorkerIfDone();
    if (__atomic_load_n(&workerRunning, __ATOMIC_ACQUIRE))
        return false;
    if (!PortMemoryWorkerStackAlloc(UPDATER_STACK_SIZE)) {
        SetState(PORT_UPDATE_ERROR, "Worker stack budget full");
        return false;
    }
    workerStackReserved = true;
    activeAction = action;
    LockState();
    readyRestartAtMs = 0;
    UnlockState();
    __atomic_store_n(&cancelFlag, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&workerDone, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&workerRunning, 1, __ATOMIC_RELEASE);

    LightLock_Lock(&workerGate);
    PortMemoryWorkerStackPrepare(&workerWatermark, UPDATER_STACK_SIZE);
    workerThread = threadCreate(WorkerEntry, NULL, UPDATER_STACK_SIZE, 0x32, 0, false);
    if (workerThread) {
        workerHandle = threadGetHandle(workerThread);
        if (action == ACTION_INSTALL && !installAptLocked) {
            aptSetHomeAllowed(false);
            aptSetSleepAllowed(false);
            installAptLocked = true;
        }
    }
    LightLock_Unlock(&workerGate);
    if (!workerThread) {
        PortMemoryWorkerStackCancel(&workerWatermark);
        PortMemoryWorkerStackFree(UPDATER_STACK_SIZE);
        workerStackReserved = false;
        __atomic_store_n(&workerRunning, 0, __ATOMIC_RELEASE);
        SetState(PORT_UPDATE_ERROR, "Cannot start worker");
        return false;
    }
    return true;
}

#ifdef GTASA_3DS_TEST_HARNESS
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
    const char *pkg = "gtasa-3ds-link.cia";
    if (strcasecmp(mode, "available") == 0) {
        const char *v = (count >= 2 && strcasecmp(ver, "open") != 0 && strcasecmp(ver, "branded") != 0) ? ver : "0.2.0";
        currentStatus.state = PORT_UPDATE_AVAILABLE;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", v);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "v%s", v);
        snprintf(currentStatus.assetName, sizeof(currentStatus.assetName), "%s", pkg);
        currentStatus.bytesDone = 0;
        currentStatus.bytesTotal = 6186598;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "Release v%s ready", v);
        snprintf(currentStatus.releaseNotes, sizeof(currentStatus.releaseNotes),
                 "- Master Shadows toggle in Advanced Effects.\n"
                 "- Skip initial title banner after update restart.\n"
                 "- Granular Circle Pad and C-Stick tuning.");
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
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "Downloading %s", pkg);
    } else if (strcasecmp(mode, "ready") == 0) {
        const char *v = (count >= 2 && strcasecmp(ver, "open") != 0 && strcasecmp(ver, "branded") != 0) ? ver : "0.2.0";
        currentStatus.state = PORT_UPDATE_READY_RESTART;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", v);
        snprintf(currentStatus.releaseTag, sizeof(currentStatus.releaseTag), "v%s", v);
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "CIA installed - restart now");
    } else if (strcasecmp(mode, "uptodate") == 0) {
        currentStatus.state = PORT_UPDATE_UP_TO_DATE;
        snprintf(currentStatus.latestVersion, sizeof(currentStatus.latestVersion), "%s", GTASA_3DS_VERSION);
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "Already on latest version");
    } else if (strcasecmp(mode, "error") == 0) {
        currentStatus.state = PORT_UPDATE_ERROR;
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "No Wi-Fi connection");
    }
    UnlockState();
    PortDiagEvent("test switch", "update mock");
}
#endif

}  // namespace

extern "C" void PortUpdateInit(int argc, char **argv, bool installedCia)
{
    (void)argc;
    (void)argv;
    (void)installedCia;
    if (!stateInitialized) {
        LightLock_Init(&stateLock);
        LightLock_Init(&workerGate);
        stateInitialized = true;
    }
    LockState();
    memset(&currentStatus, 0, sizeof(currentStatus));
    memset(&currentRelease, 0, sizeof(currentRelease));
    currentStatus.state = PORT_UPDATE_IDLE;
    currentStatus.isCia = true;
    currentStatus.customBranding = (GTASA_3DS_CUSTOM_BRANDING != 0);
    snprintf(currentStatus.currentVersion, sizeof(currentStatus.currentVersion), "%s", GTASA_3DS_VERSION);
    UnlockState();

    backgroundCheckStarted = false;
    restartPending = false;
    readyRestartAtMs = 0;
    skipInitialBanner = PortUpdateConsumeRestartSkipMarker(PortGameUserDirectory());
    if (skipInitialBanner)
        PortDiagEvent("updater", "skip initial banner");
#ifdef GTASA_3DS_TEST_HARNESS
    mockActive = false;
    autoOpenPending = false;
    LoadTestMock();
#endif
}

extern "C" void PortUpdateStartBackgroundCheck()
{
    if (!stateInitialized || backgroundCheckStarted)
        return;
#ifdef GTASA_3DS_TEST_HARNESS
    if (mockActive)
        return;
#endif
    backgroundCheckStarted = true;
    StartWorker(ACTION_CHECK_BG);
}

extern "C" void PortUpdateCheckNow()
{
    if (!stateInitialized)
        return;
#ifdef GTASA_3DS_TEST_HARNESS
    if (mockActive)
        return;
#endif
    backgroundCheckStarted = true;
    StartWorker(ACTION_CHECK_MANUAL);
}

extern "C" void PortUpdateStartInstall()
{
    if (!stateInitialized)
        return;
#ifdef GTASA_3DS_TEST_HARNESS
    if (mockActive)
        return;
#endif
    StartWorker(ACTION_INSTALL);
}

extern "C" void PortUpdateCancel()
{
    if (!stateInitialized)
        return;
    __atomic_store_n(&cancelFlag, 1, __ATOMIC_RELEASE);
    LockState();
    readyRestartAtMs = 0;
    if (currentStatus.state == PORT_UPDATE_READY_RESTART)
        snprintf(currentStatus.detail, sizeof(currentStatus.detail), "Update installed - restart to apply");
    UnlockState();
    ReapWorkerIfDone();
}

// Reap finished updater workers so APT locks and worker threads release outside the screen.
extern "C" void PortUpdatePoll()
{
    if (!stateInitialized)
        return;
    ReapWorkerIfDone();
}

extern "C" void PortUpdateShutdown()
{
    if (!stateInitialized)
        return;
    CancelWorker(true);
    ReleaseInstallAptLock();
}

// Cancel any active updater worker with a bounded wait so suspend never stalls.
void PortUpdateSuspend()
{
    if (!stateInitialized)
        return;
    if (!workerThread && !__atomic_load_n(&workerRunning, __ATOMIC_ACQUIRE))
        return;
    CancelWorker(false);
}

extern "C" void PortUpdateGetStatus(PortUpdateStatus *out)
{
    if (!out)
        return;
    if (!stateInitialized) {
        memset(out, 0, sizeof(*out));
        out->isCia = true;
        out->customBranding = (GTASA_3DS_CUSTOM_BRANDING != 0);
        return;
    }
    ReapWorkerIfDone();
    LockState();
    *out = currentStatus;
    UnlockState();
}

extern "C" const char *PortUpdateCurrentVersion()
{
    return GTASA_3DS_VERSION;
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
#ifdef GTASA_3DS_TEST_HARNESS
    if (!autoOpenPending)
        return false;
    autoOpenPending = false;
    return true;
#else
    return false;
#endif
}

extern "C" bool PortUpdateAutoRestartReady()
{
    if (!stateInitialized || restartPending)
        return false;
#ifdef GTASA_3DS_TEST_HARNESS
    if (mockActive)
        return false;
#endif
    ReapWorkerIfDone();
    LockState();
    const bool ready = currentStatus.state == PORT_UPDATE_READY_RESTART &&
                       PortUpdateAutoRestartElapsed(readyRestartAtMs, osGetTime(), AUTO_RESTART_DELAY_MS);
    UnlockState();
    return ready;
}

extern "C" void PortUpdateRequestRestart()
{
    restartPending = true;
    PortUpdateWriteRestartSkipMarker(PortGameUserDirectory());
}

extern "C" bool PortUpdateRestartPending()
{
    return restartPending;
}

extern "C" bool PortUpdateSkipInitialBanner()
{
    return skipInitialBanner;
}

extern "C" void PortUpdateFinishRestart(uint64_t titleId)
{
    if (!restartPending)
        return;
    PortUpdateNetRelaunchCia(titleId);
}
