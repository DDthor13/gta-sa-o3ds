#ifndef GTASA_3DS_UPDATER_CORE_H
#define GTASA_3DS_UPDATER_CORE_H

#include <stddef.h>
#include <stdint.h>

// Portable version comparison, release JSON parsing, HTTP chunking, and SHA-256 helpers.
struct PortUpdateVersion {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
    char prerelease[32];
};

struct PortUpdateReleaseInfo {
    char tag[48];
    char version[32];
    char assetName[96];
    char assetUrl[2048];
    uint32_t assetSize;
    char checksumName[96];
    char checksumUrl[2048];
    char releaseNotes[512];
    bool draft;
    bool prerelease;
};

struct PortUpdateUrl {
    char host[256];
    char path[2048];
    uint16_t port;
};

struct PortUpdateHttpHeader {
    int statusCode;
    bool chunked;
    bool hasContentLength;
    uint64_t contentLength;
    char location[2048];
};

struct PortUpdateChunkDecoder {
    int state;
    uint32_t remaining;
    uint32_t sizeAccum;
    bool hasDigits;
    bool done;
    bool error;
};

struct PortUpdateSha256 {
    uint32_t state[8];
    uint64_t bitCount;
    uint8_t buffer[64];
    size_t buffered;
};

typedef bool (*PortUpdateChunkSink)(const uint8_t *data, size_t size, void *user);

bool PortUpdateParseVersion(const char *text, PortUpdateVersion *out);
int PortUpdateCompareVersion(const PortUpdateVersion *left, const PortUpdateVersion *right);
bool PortUpdateIsNewer(const char *currentText, const char *candidateText);

bool PortUpdateParseReleaseJson(const char *json, size_t length, PortUpdateReleaseInfo *out);
bool PortUpdateFormatReleaseNotes(const char *rawBody, char *out, size_t outSize);
bool PortUpdateParseUrl(const char *url, PortUpdateUrl *out);
bool PortUpdateParseHttpHeader(const char *header, size_t length, PortUpdateHttpHeader *out);

void PortUpdateChunkInit(PortUpdateChunkDecoder *decoder);
bool PortUpdateChunkFeed(PortUpdateChunkDecoder *decoder, const uint8_t *data, size_t size,
                         PortUpdateChunkSink sink, void *user);

void PortUpdateSha256Init(PortUpdateSha256 *ctx);
void PortUpdateSha256Update(PortUpdateSha256 *ctx, const uint8_t *data, size_t size);
void PortUpdateSha256Final(PortUpdateSha256 *ctx, uint8_t digest[32]);
void PortUpdateSha256Hex(const uint8_t digest[32], char hex[65]);
bool PortUpdateFindSha256(const char *text, const char *assetName, char outHex[65]);
bool PortUpdateAutoRestartElapsed(uint64_t readyAtMs, uint64_t nowMs, uint64_t delayMs);
// Manage the one-shot restart marker that skips the title banner after updates.
bool PortUpdateWriteRestartSkipMarker(const char *userDir);
bool PortUpdateConsumeRestartSkipMarker(const char *userDir);

#endif
