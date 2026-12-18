#include "updater_core_3ds.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

bool IsHexDigit(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

unsigned HexValue(char c)
{
    if (c >= '0' && c <= '9')
        return (unsigned)(c - '0');
    if (c >= 'a' && c <= 'f')
        return (unsigned)(c - 'a' + 10);
    return (unsigned)(c - 'A' + 10);
}

bool EndsWithIgnoreCase(const char *text, const char *suffix)
{
    size_t textLen = strlen(text);
    size_t suffixLen = strlen(suffix);
    if (suffixLen > textLen)
        return false;
    return strcasecmp(text + textLen - suffixLen, suffix) == 0;
}

const char *BaseNameOf(const char *path)
{
    const char *slash = strrchr(path, '/');
    const char *back = strrchr(path, '\\');
    const char *cut = slash > back ? slash : back;
    return cut ? cut + 1 : path;
}

bool ParseUint32Part(const char **cursor, uint32_t *out)
{
    const char *p = *cursor;
    if (!p || *p < '0' || *p > '9')
        return false;
    if (*p == '0' && p[1] >= '0' && p[1] <= '9')
        return false;
    uint64_t value = 0;
    while (*p >= '0' && *p <= '9') {
        value = value * 10 + (uint64_t)(*p - '0');
        if (value > 0xffffffffULL)
            return false;
        p++;
    }
    *cursor = p;
    *out = (uint32_t)value;
    return true;
}

bool AllDigits(const char *s, size_t len)
{
    if (!len)
        return false;
    for (size_t i = 0; i < len; i++)
        if (s[i] < '0' || s[i] > '9')
            return false;
    return true;
}

int ComparePrerelease(const char *a, const char *b)
{
    bool aEmpty = !a || !a[0];
    bool bEmpty = !b || !b[0];
    if (aEmpty && bEmpty)
        return 0;
    if (aEmpty)
        return 1;
    if (bEmpty)
        return -1;

    while (*a && *b) {
        const char *aEnd = strchr(a, '.');
        const char *bEnd = strchr(b, '.');
        size_t aLen = aEnd ? (size_t)(aEnd - a) : strlen(a);
        size_t bLen = bEnd ? (size_t)(bEnd - b) : strlen(b);
        bool aNum = AllDigits(a, aLen);
        bool bNum = AllDigits(b, bLen);
        if (aNum && bNum) {
            if (aLen != bLen)
                return aLen < bLen ? -1 : 1;
            int cmp = strncmp(a, b, aLen);
            if (cmp != 0)
                return cmp < 0 ? -1 : 1;
        } else if (aNum != bNum) {
            return aNum ? -1 : 1;
        } else {
            size_t minLen = aLen < bLen ? aLen : bLen;
            int cmp = strncmp(a, b, minLen);
            if (cmp != 0)
                return cmp < 0 ? -1 : 1;
            if (aLen != bLen)
                return aLen < bLen ? -1 : 1;
        }
        if (!aEnd && !bEnd)
            return 0;
        if (!aEnd)
            return -1;
        if (!bEnd)
            return 1;
        a = aEnd + 1;
        b = bEnd + 1;
    }
    return 0;
}

// Bounded JSON scanner for GitHub Releases API
struct JsonCursor {
    const char *data;
    size_t length;
    size_t pos;
};

void JsonSkipSpace(JsonCursor *c)
{
    while (c->pos < c->length) {
        char ch = c->data[c->pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
            c->pos++;
        else
            break;
    }
}

bool JsonParseString(JsonCursor *c, char *out, size_t outSize)
{
    JsonSkipSpace(c);
    if (c->pos >= c->length || c->data[c->pos] != '"')
        return false;
    c->pos++;
    size_t written = 0;
    while (c->pos < c->length) {
        char ch = c->data[c->pos++];
        if (ch == '"') {
            if (out && outSize)
                out[written] = '\0';
            return true;
        }
        if (ch == '\\') {
            if (c->pos >= c->length)
                return false;
            char esc = c->data[c->pos++];
            switch (esc) {
            case '"': ch = '"'; break;
            case '\\': ch = '\\'; break;
            case '/': ch = '/'; break;
            case 'b': ch = '\b'; break;
            case 'f': ch = '\f'; break;
            case 'n': ch = '\n'; break;
            case 'r': ch = '\r'; break;
            case 't': ch = '\t'; break;
            case 'u': {
                if (c->pos + 4 > c->length)
                    return false;
                unsigned code = 0;
                for (int i = 0; i < 4; i++) {
                    if (!IsHexDigit(c->data[c->pos + i]))
                        return false;
                    code = (code << 4) | HexValue(c->data[c->pos + i]);
                }
                c->pos += 4;
                if (code >= 0x20 && code <= 0x7e)
                    ch = (char)code;
                else if (code == 0x2013 || code == 0x2014)
                    ch = '-';
                else if (code == 0x2018 || code == 0x2019)
                    ch = '\'';
                else if (code == 0x201c || code == 0x201d)
                    ch = '"';
                else if (code == 0x00a0)
                    ch = ' ';
                else
                    ch = '?';
                break;
            }
            default:
                return false;
            }
        }
        if (out && outSize && written + 1 < outSize)
            out[written++] = ch;
    }
    return false;
}

bool JsonParseBool(JsonCursor *c, bool *out)
{
    JsonSkipSpace(c);
    if (c->pos + 4 <= c->length && strncmp(c->data + c->pos, "true", 4) == 0) {
        c->pos += 4;
        *out = true;
        return true;
    }
    if (c->pos + 5 <= c->length && strncmp(c->data + c->pos, "false", 5) == 0) {
        c->pos += 5;
        *out = false;
        return true;
    }
    return false;
}

bool JsonParseUint32(JsonCursor *c, uint32_t *out)
{
    JsonSkipSpace(c);
    if (c->pos >= c->length || c->data[c->pos] < '0' || c->data[c->pos] > '9')
        return false;
    uint64_t val = 0;
    while (c->pos < c->length && c->data[c->pos] >= '0' && c->data[c->pos] <= '9') {
        val = val * 10 + (uint64_t)(c->data[c->pos++] - '0');
        if (val > 0xffffffffULL)
            val = 0xffffffffULL;
    }
    *out = (uint32_t)val;
    return true;
}

bool JsonSkipValue(JsonCursor *c, int depth);

bool JsonSkipContainer(JsonCursor *c, char openChar, char closeChar, int depth)
{
    if (depth > 24 || c->pos >= c->length || c->data[c->pos] != openChar)
        return false;
    c->pos++;
    JsonSkipSpace(c);
    if (c->pos < c->length && c->data[c->pos] == closeChar) {
        c->pos++;
        return true;
    }
    while (c->pos < c->length) {
        if (openChar == '{') {
            if (!JsonParseString(c, NULL, 0))
                return false;
            JsonSkipSpace(c);
            if (c->pos >= c->length || c->data[c->pos] != ':')
                return false;
            c->pos++;
        }
        if (!JsonSkipValue(c, depth + 1))
            return false;
        JsonSkipSpace(c);
        if (c->pos >= c->length)
            return false;
        if (c->data[c->pos] == ',') {
            c->pos++;
            continue;
        }
        if (c->data[c->pos] == closeChar) {
            c->pos++;
            return true;
        }
        return false;
    }
    return false;
}

bool JsonSkipValue(JsonCursor *c, int depth)
{
    JsonSkipSpace(c);
    if (c->pos >= c->length)
        return false;
    char ch = c->data[c->pos];
    if (ch == '"')
        return JsonParseString(c, NULL, 0);
    if (ch == '{')
        return JsonSkipContainer(c, '{', '}', depth);
    if (ch == '[')
        return JsonSkipContainer(c, '[', ']', depth);
    if (ch == 't' && c->pos + 4 <= c->length && strncmp(c->data + c->pos, "true", 4) == 0) {
        c->pos += 4;
        return true;
    }
    if (ch == 'f' && c->pos + 5 <= c->length && strncmp(c->data + c->pos, "false", 5) == 0) {
        c->pos += 5;
        return true;
    }
    if (ch == 'n' && c->pos + 4 <= c->length && strncmp(c->data + c->pos, "null", 4) == 0) {
        c->pos += 4;
        return true;
    }
    if (ch == '-' || (ch >= '0' && ch <= '9')) {
        c->pos++;
        while (c->pos < c->length) {
            char n = c->data[c->pos];
            if ((n >= '0' && n <= '9') || n == '.' || n == 'e' || n == 'E' || n == '+' || n == '-')
                c->pos++;
            else
                break;
        }
        return true;
    }
    return false;
}

bool IsChecksumManifest(const char *name)
{
    return strcasecmp(name, "SHA256SUMS") == 0 || strcasecmp(name, "sha256sums.txt") == 0 ||
           strcasecmp(name, "checksums.sha256") == 0;
}

int ChecksumAssetRank(const char *name, const char *assetName)
{
    if (assetName[0]) {
        char exact[112];
        snprintf(exact, sizeof(exact), "%s.sha256", assetName);
        if (strcasecmp(name, exact) == 0)
            return 4;
    }
    if (EndsWithIgnoreCase(name, ".cia.sha256"))
        return 3;
    if (IsChecksumManifest(name))
        return 2;
    if (EndsWithIgnoreCase(name, ".sha256")) {
        size_t baseLen = strlen(name) - 7;
        // Skip per-file digests for non-CIA assets such as release archives.
        if (baseLen > 0 && memchr(name, '.', baseLen) == NULL)
            return 1;
        return 0;
    }
    return 0;
}

bool JsonParseAssets(JsonCursor *c, PortUpdateReleaseInfo *out)
{
    JsonSkipSpace(c);
    if (c->pos >= c->length || c->data[c->pos] != '[')
        return false;
    c->pos++;
    JsonSkipSpace(c);
    if (c->pos < c->length && c->data[c->pos] == ']') {
        c->pos++;
        return true;
    }

    int checksumRank = 0;

    while (c->pos < c->length) {
        JsonSkipSpace(c);
        if (c->pos >= c->length || c->data[c->pos] != '{')
            return false;
        c->pos++;
        JsonSkipSpace(c);

        char name[96];
        char url[2048];
        uint32_t size = 0;
        name[0] = '\0';
        url[0] = '\0';

        if (c->pos < c->length && c->data[c->pos] == '}') {
            c->pos++;
        } else {
            while (c->pos < c->length) {
                char key[64];
                if (!JsonParseString(c, key, sizeof(key)))
                    return false;
                JsonSkipSpace(c);
                if (c->pos >= c->length || c->data[c->pos] != ':')
                    return false;
                c->pos++;

                if (strcmp(key, "name") == 0) {
                    if (!JsonParseString(c, name, sizeof(name)))
                        return false;
                } else if (strcmp(key, "browser_download_url") == 0) {
                    if (!JsonParseString(c, url, sizeof(url)))
                        return false;
                } else if (strcmp(key, "size") == 0) {
                    if (!JsonParseUint32(c, &size))
                        return false;
                } else {
                    if (!JsonSkipValue(c, 1))
                        return false;
                }

                JsonSkipSpace(c);
                if (c->pos >= c->length)
                    return false;
                if (c->data[c->pos] == ',') {
                    c->pos++;
                    continue;
                }
                if (c->data[c->pos] == '}') {
                    c->pos++;
                    break;
                }
                return false;
            }
        }

        if (name[0] && url[0]) {
            if (!out->assetUrl[0] && EndsWithIgnoreCase(name, ".cia")) {
                snprintf(out->assetName, sizeof(out->assetName), "%s", name);
                snprintf(out->assetUrl, sizeof(out->assetUrl), "%s", url);
                out->assetSize = size;
            } else {
                int rank = ChecksumAssetRank(name, out->assetName);
                if (rank > checksumRank) {
                    snprintf(out->checksumName, sizeof(out->checksumName), "%s", name);
                    snprintf(out->checksumUrl, sizeof(out->checksumUrl), "%s", url);
                    checksumRank = rank;
                }
            }
        }

        JsonSkipSpace(c);
        if (c->pos >= c->length)
            return false;
        if (c->data[c->pos] == ',') {
            c->pos++;
            continue;
        }
        if (c->data[c->pos] == ']') {
            c->pos++;
            if (!out->assetUrl[0]) {
                out->checksumName[0] = '\0';
                out->checksumUrl[0] = '\0';
            }
            return true;
        }
        return false;
    }
    return false;
}

// FIPS 180-4 SHA-256 constants and compression
const uint32_t SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

uint32_t Rotr32(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

void Sha256Transform(PortUpdateSha256 *ctx, const uint8_t block[64])
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = Rotr32(w[i - 15], 7) ^ Rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = Rotr32(w[i - 2], 17) ^ Rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx->state[0];
    uint32_t b = ctx->state[1];
    uint32_t c = ctx->state[2];
    uint32_t d = ctx->state[3];
    uint32_t e = ctx->state[4];
    uint32_t f = ctx->state[5];
    uint32_t g = ctx->state[6];
    uint32_t h = ctx->state[7];

    for (int i = 0; i < 64; i++) {
        uint32_t S1 = Rotr32(e, 6) ^ Rotr32(e, 11) ^ Rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + SHA256_K[i] + w[i];
        uint32_t S0 = Rotr32(a, 2) ^ Rotr32(a, 13) ^ Rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

enum ChunkState {
    CHUNK_SIZE,
    CHUNK_EXT,
    CHUNK_SIZE_LF,
    CHUNK_DATA,
    CHUNK_DATA_CR,
    CHUNK_DATA_LF,
    CHUNK_TRAILERS
};

}  // namespace

bool PortUpdateParseVersion(const char *text, PortUpdateVersion *out)
{
    if (!text || !out)
        return false;
    memset(out, 0, sizeof(*out));
    const char *p = text;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == 'v' || *p == 'V')
        p++;
    if (!ParseUint32Part(&p, &out->major) || *p != '.')
        return false;
    p++;
    if (!ParseUint32Part(&p, &out->minor) || *p != '.')
        return false;
    p++;
    if (!ParseUint32Part(&p, &out->patch))
        return false;

    if (*p == '-') {
        p++;
        const char *start = p;
        if (!*p)
            return false;
        while (*p && *p != '+' && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
            char ch = *p;
            if (!(isalnum((unsigned char)ch) || ch == '.' || ch == '-'))
                return false;
            p++;
        }
        size_t len = (size_t)(p - start);
        if (!len || len >= sizeof(out->prerelease))
            return false;
        memcpy(out->prerelease, start, len);
        out->prerelease[len] = '\0';
    }
    if (*p == '+') {
        p++;
        if (!*p)
            return false;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
            p++;
    }
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return *p == '\0';
}

int PortUpdateCompareVersion(const PortUpdateVersion *left, const PortUpdateVersion *right)
{
    if (left->major != right->major)
        return left->major < right->major ? -1 : 1;
    if (left->minor != right->minor)
        return left->minor < right->minor ? -1 : 1;
    if (left->patch != right->patch)
        return left->patch < right->patch ? -1 : 1;
    return ComparePrerelease(left->prerelease, right->prerelease);
}

bool PortUpdateIsNewer(const char *currentText, const char *candidateText)
{
    PortUpdateVersion current;
    PortUpdateVersion candidate;
    if (!PortUpdateParseVersion(currentText, &current) || !PortUpdateParseVersion(candidateText, &candidate))
        return false;
    return PortUpdateCompareVersion(&current, &candidate) < 0;
}

bool PortUpdateParseReleaseJson(const char *json, size_t length, PortUpdateReleaseInfo *out)
{
    if (!json || !out)
        return false;
    memset(out, 0, sizeof(*out));
    JsonCursor c;
    c.data = json;
    c.length = length;
    c.pos = 0;

    JsonSkipSpace(&c);
    if (c.pos >= c.length || c.data[c.pos] != '{')
        return false;
    c.pos++;
    JsonSkipSpace(&c);
    if (c.pos < c.length && c.data[c.pos] == '}')
        return false;

    while (c.pos < c.length) {
        char key[64];
        if (!JsonParseString(&c, key, sizeof(key)))
            return false;
        JsonSkipSpace(&c);
        if (c.pos >= c.length || c.data[c.pos] != ':')
            return false;
        c.pos++;

        if (strcmp(key, "tag_name") == 0) {
            if (!JsonParseString(&c, out->tag, sizeof(out->tag)))
                return false;
        } else if (strcmp(key, "draft") == 0) {
            if (!JsonParseBool(&c, &out->draft))
                return false;
        } else if (strcmp(key, "prerelease") == 0) {
            if (!JsonParseBool(&c, &out->prerelease))
                return false;
        } else if (strcmp(key, "assets") == 0) {
            if (!JsonParseAssets(&c, out))
                return false;
        } else if (strcmp(key, "body") == 0) {
            JsonSkipSpace(&c);
            if (c.pos + 4 <= c.length && strncmp(c.data + c.pos, "null", 4) == 0) {
                c.pos += 4;
                out->releaseNotes[0] = '\0';
            } else {
                char rawBody[4096];
                if (!JsonParseString(&c, rawBody, sizeof(rawBody)))
                    return false;
                PortUpdateFormatReleaseNotes(rawBody, out->releaseNotes, sizeof(out->releaseNotes));
            }
        } else {
            if (!JsonSkipValue(&c, 0))
                return false;
        }

        JsonSkipSpace(&c);
        if (c.pos >= c.length)
            return false;
        if (c.data[c.pos] == ',') {
            c.pos++;
            continue;
        }
        if (c.data[c.pos] == '}')
            break;
        return false;
    }

    PortUpdateVersion parsed;
    if (!out->tag[0] || !PortUpdateParseVersion(out->tag, &parsed))
        return false;
    if (parsed.prerelease[0]) {
        snprintf(out->version, sizeof(out->version), "%u.%u.%u-%s",
                 parsed.major, parsed.minor, parsed.patch, parsed.prerelease);
    } else {
        snprintf(out->version, sizeof(out->version), "%u.%u.%u", parsed.major, parsed.minor, parsed.patch);
    }
    return true;
}

static bool StartsWithIgnoreCase(const char *text, const char *prefix)
{
    size_t len = strlen(prefix);
    return strncasecmp(text, prefix, len) == 0;
}

static bool IsReleaseNotesStopLine(const char *line)
{
    if (!line || !line[0])
        return false;
    if (StartsWithIgnoreCase(line, "<details") || StartsWithIgnoreCase(line, "full diff:") ||
        strncmp(line, "![", 2) == 0)
        return true;
    const char *p = line;
    while (*p == '#')
        p++;
    while (*p == ' ' || *p == '\t')
        p++;
    if (p != line) {
        if (StartsWithIgnoreCase(p, "install via fbi") || StartsWithIgnoreCase(p, "quick how-to") ||
            StartsWithIgnoreCase(p, "requirements") || StartsWithIgnoreCase(p, "release assets") ||
            StartsWithIgnoreCase(p, "assets") || StartsWithIgnoreCase(p, "sha-256") ||
            StartsWithIgnoreCase(p, "checksums"))
            return true;
    }
    return false;
}

static void CleanMarkdownLine(const char *src, size_t len, char *dst, size_t dstSize)
{
    if (!dst || dstSize == 0)
        return;
    size_t pos = 0;
    while (pos < len && (src[pos] == ' ' || src[pos] == '\t'))
        pos++;
    while (len > pos && (src[len - 1] == ' ' || src[len - 1] == '\t' || src[len - 1] == '\r'))
        len--;
    if (pos >= len) {
        dst[0] = '\0';
        return;
    }

    // Skip standalone horizontal rules, HTML tags, and fenced code markers.
    if (src[pos] == '<' || (len - pos >= 3 && strncmp(src + pos, "---", 3) == 0) ||
        (len - pos >= 3 && strncmp(src + pos, "```", 3) == 0)) {
        dst[0] = '\0';
        return;
    }

    size_t out = 0;
    if (src[pos] == '#') {
        while (pos < len && src[pos] == '#')
            pos++;
        while (pos < len && (src[pos] == ' ' || src[pos] == '\t'))
            pos++;
    } else if ((src[pos] == '-' || src[pos] == '*') && pos + 1 < len && src[pos + 1] == ' ') {
        if (out + 2 < dstSize) {
            dst[out++] = '-';
            dst[out++] = ' ';
        }
        pos += 2;
        while (pos < len && (src[pos] == ' ' || src[pos] == '\t'))
            pos++;
    }

    bool lastSpace = (out > 0 && dst[out - 1] == ' ');
    while (pos < len && out + 1 < dstSize) {
        unsigned char c = (unsigned char)src[pos];
        if (c == '[' ) {
            // Convert Markdown links [label](url) to plain label text.
            size_t closeBracket = pos + 1;
            while (closeBracket < len && src[closeBracket] != ']' && src[closeBracket] != '\n')
                closeBracket++;
            if (closeBracket < len && closeBracket + 1 < len && src[closeBracket] == ']' &&
                src[closeBracket + 1] == '(') {
                size_t closeParen = closeBracket + 2;
                while (closeParen < len && src[closeParen] != ')' && src[closeParen] != '\n')
                    closeParen++;
                if (closeParen < len && src[closeParen] == ')') {
                    for (size_t k = pos + 1; k < closeBracket && out + 1 < dstSize; k++) {
                        unsigned char lc = (unsigned char)src[k];
                        if (lc == '`' || lc == '*' || lc == '_')
                            continue;
                        if (lc >= 0x20 && lc <= 0x7e) {
                            dst[out++] = (char)lc;
                            lastSpace = (lc == ' ');
                        }
                    }
                    pos = closeParen + 1;
                    continue;
                }
            }
        }
        if ((c == '*' && pos + 1 < len && src[pos + 1] == '*') ||
            (c == '_' && pos + 1 < len && src[pos + 1] == '_')) {
            pos += 2;
            continue;
        }
        if (c == '`' || c == '*') {
            pos++;
            continue;
        }
        if (c == '_' && (pos == 0 || src[pos - 1] == ' ' || pos + 1 >= len || src[pos + 1] == ' ' ||
                         src[pos + 1] == ',' || src[pos + 1] == '.')) {
            pos++;
            continue;
        }
        if (c == 0xe2 && pos + 2 < len) {
            unsigned char c1 = (unsigned char)src[pos + 1];
            unsigned char c2 = (unsigned char)src[pos + 2];
            if (c1 == 0x80 && (c2 == 0x93 || c2 == 0x94)) {
                dst[out++] = '-';
                lastSpace = false;
                pos += 3;
                continue;
            }
            if (c1 == 0x80 && (c2 == 0x98 || c2 == 0x99)) {
                dst[out++] = '\'';
                lastSpace = false;
                pos += 3;
                continue;
            }
            if (c1 == 0x80 && (c2 == 0x9c || c2 == 0x9d)) {
                dst[out++] = '"';
                lastSpace = false;
                pos += 3;
                continue;
            }
            if (c1 == 0x80 && c2 == 0xa6) {
                for (int d = 0; d < 3 && out + 1 < dstSize; d++)
                    dst[out++] = '.';
                lastSpace = false;
                pos += 3;
                continue;
            }
            if (c1 == 0x86 && c2 == 0x92) {
                if (out + 2 < dstSize) {
                    dst[out++] = '-';
                    dst[out++] = '>';
                }
                lastSpace = false;
                pos += 3;
                continue;
            }
            pos += 3;
            continue;
        }
        if (c == 0xc2 && pos + 1 < len && (unsigned char)src[pos + 1] == 0xa0) {
            if (!lastSpace && out > 0) {
                dst[out++] = ' ';
                lastSpace = true;
            }
            pos += 2;
            continue;
        }
        if (c >= 0x80) {
            pos++;
            continue;
        }
        if (c == ' ' || c == '\t') {
            if (!lastSpace && out > 0) {
                dst[out++] = ' ';
                lastSpace = true;
            }
            pos++;
            continue;
        }
        if (c >= 0x20 && c <= 0x7e) {
            dst[out++] = (char)c;
            lastSpace = false;
        }
        pos++;
    }
    while (out > 0 && dst[out - 1] == ' ')
        out--;
    dst[out] = '\0';
}

bool PortUpdateFormatReleaseNotes(const char *rawBody, char *out, size_t outSize)
{
    if (!out || outSize == 0)
        return false;
    out[0] = '\0';
    if (!rawBody || !rawBody[0])
        return false;

    size_t written = 0;
    const char *p = rawBody;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t rawLen = nl ? (size_t)(nl - p) : strlen(p);
        const char *trim = p;
        size_t trimLen = rawLen;
        while (trimLen > 0 && (*trim == ' ' || *trim == '\t')) {
            trim++;
            trimLen--;
        }
        while (trimLen > 0 && (trim[trimLen - 1] == ' ' || trim[trimLen - 1] == '\t' || trim[trimLen - 1] == '\r'))
            trimLen--;

        if (trimLen > 0) {
            char probe[96];
            size_t probeLen = trimLen < sizeof(probe) - 1 ? trimLen : sizeof(probe) - 1;
            memcpy(probe, trim, probeLen);
            probe[probeLen] = '\0';
            if (IsReleaseNotesStopLine(probe))
                break;

            char cleaned[512];
            CleanMarkdownLine(trim, trimLen, cleaned, sizeof(cleaned));
            if (cleaned[0]) {
                size_t cleanLen = strlen(cleaned);
                size_t sep = written > 0 ? 1 : 0;
                if (written + sep + cleanLen < outSize) {
                    if (sep)
                        out[written++] = '\n';
                    memcpy(out + written, cleaned, cleanLen);
                    written += cleanLen;
                    out[written] = '\0';
                } else {
                    size_t avail = outSize > written + sep + 4 ? outSize - written - sep - 4 : 0;
                    if (avail >= 16) {
                        if (sep)
                            out[written++] = '\n';
                        size_t cut = avail;
                        while (cut > 12 && cleaned[cut] != ' ')
                            cut--;
                        if (cut <= 12)
                            cut = avail;
                        memcpy(out + written, cleaned, cut);
                        written += cut;
                        while (written > 0 && out[written - 1] == ' ')
                            written--;
                        memcpy(out + written, "...", 3);
                        written += 3;
                        out[written] = '\0';
                    } else if (written > 0 && written + 3 < outSize) {
                        memcpy(out + written, "...", 3);
                        written += 3;
                        out[written] = '\0';
                    }
                    break;
                }
            }
        }
        if (!nl)
            break;
        p = nl + 1;
    }
    return out[0] != '\0';
}

bool PortUpdateParseUrl(const char *url, PortUpdateUrl *out)
{
    if (!url || !out)
        return false;
    memset(out, 0, sizeof(*out));
    const char prefix[] = "https://";
    if (strncasecmp(url, prefix, sizeof(prefix) - 1) != 0)
        return false;
    const char *p = url + sizeof(prefix) - 1;
    const char *slash = strchr(p, '/');
    const char *hostEnd = slash ? slash : p + strlen(p);
    const char *colon = NULL;
    for (const char *q = p; q < hostEnd; q++) {
        if (*q == ':') {
            colon = q;
            break;
        }
    }
    const char *nameEnd = colon ? colon : hostEnd;
    size_t hostLen = (size_t)(nameEnd - p);
    if (!hostLen || hostLen >= sizeof(out->host))
        return false;
    memcpy(out->host, p, hostLen);
    out->host[hostLen] = '\0';

    if (colon) {
        const char *portStr = colon + 1;
        uint32_t port = 0;
        if (!ParseUint32Part(&portStr, &port) || portStr != hostEnd || !port || port > 65535)
            return false;
        out->port = (uint16_t)port;
    } else {
        out->port = 443;
    }

    if (slash) {
        size_t pathLen = strlen(slash);
        if (pathLen >= sizeof(out->path))
            return false;
        memcpy(out->path, slash, pathLen + 1);
    } else {
        strcpy(out->path, "/");
    }
    return true;
}

bool PortUpdateParseHttpHeader(const char *header, size_t length, PortUpdateHttpHeader *out)
{
    if (!header || !length || !out)
        return false;
    memset(out, 0, sizeof(*out));

    const char *end = header + length;
    const char *lineEnd = (const char *)memchr(header, '\n', length);
    if (!lineEnd)
        lineEnd = end;
    const char *statusEnd = lineEnd;
    if (statusEnd > header && statusEnd[-1] == '\r')
        statusEnd--;
    if (statusEnd - header < 9 || strncasecmp(header, "HTTP/", 5) != 0)
        return false;
    const char *sp = (const char *)memchr(header, ' ', (size_t)(statusEnd - header));
    if (!sp)
        return false;
    while (sp < statusEnd && *sp == ' ')
        sp++;
    if (sp + 3 > statusEnd || !isdigit((unsigned char)sp[0]) || !isdigit((unsigned char)sp[1]) ||
        !isdigit((unsigned char)sp[2]))
        return false;
    if (sp + 3 < statusEnd && sp[3] != ' ' && sp[3] != '\t')
        return false;
    out->statusCode = (sp[0] - '0') * 100 + (sp[1] - '0') * 10 + (sp[2] - '0');

    const char *p = lineEnd < end ? lineEnd + 1 : end;
    while (p < end) {
        const char *next = (const char *)memchr(p, '\n', (size_t)(end - p));
        const char *nl = next ? next : end;
        const char *trimEnd = nl;
        while (trimEnd > p && (trimEnd[-1] == '\r' || trimEnd[-1] == ' ' || trimEnd[-1] == '\t'))
            trimEnd--;
        if (trimEnd == p)
            break;

        const char *colon = (const char *)memchr(p, ':', (size_t)(trimEnd - p));
        if (colon) {
            size_t keyLen = (size_t)(colon - p);
            const char *val = colon + 1;
            while (val < trimEnd && (*val == ' ' || *val == '\t'))
                val++;
            size_t valLen = (size_t)(trimEnd - val);

            if (keyLen == 8 && strncasecmp(p, "Location", 8) == 0 && valLen < sizeof(out->location)) {
                memcpy(out->location, val, valLen);
                out->location[valLen] = '\0';
            } else if (keyLen == 14 && strncasecmp(p, "Content-Length", 14) == 0 && valLen > 0) {
                uint64_t total = 0;
                bool ok = true;
                for (size_t i = 0; i < valLen; i++) {
                    if (!isdigit((unsigned char)val[i])) {
                        ok = false;
                        break;
                    }
                    uint64_t digit = (uint64_t)(val[i] - '0');
                    if (total > (~(uint64_t)0 - digit) / 10) {
                        ok = false;
                        break;
                    }
                    total = total * 10 + digit;
                }
                if (ok) {
                    out->hasContentLength = true;
                    out->contentLength = total;
                }
            } else if (keyLen == 17 && strncasecmp(p, "Transfer-Encoding", 17) == 0) {
                for (size_t i = 0; i + 7 <= valLen; i++) {
                    if (strncasecmp(val + i, "chunked", 7) == 0) {
                        out->chunked = true;
                        break;
                    }
                }
            }
        }
        p = next ? next + 1 : end;
    }
    return true;
}

void PortUpdateChunkInit(PortUpdateChunkDecoder *decoder)
{
    memset(decoder, 0, sizeof(*decoder));
    decoder->state = CHUNK_SIZE;
}

bool PortUpdateChunkFeed(PortUpdateChunkDecoder *decoder, const uint8_t *data, size_t size,
                         PortUpdateChunkSink sink, void *user)
{
    size_t i = 0;
    while (i < size && !decoder->done && !decoder->error) {
        if (decoder->state == CHUNK_DATA) {
            size_t take = size - i;
            if (take > decoder->remaining)
                take = decoder->remaining;
            if (sink && take > 0 && !sink(data + i, take, user)) {
                decoder->error = true;
                return false;
            }
            i += take;
            decoder->remaining -= (uint32_t)take;
            if (decoder->remaining == 0)
                decoder->state = CHUNK_DATA_CR;
            continue;
        }

        char ch = (char)data[i++];
        switch (decoder->state) {
        case CHUNK_SIZE:
            if (IsHexDigit(ch)) {
                if (decoder->sizeAccum > 0x0fffffffu) {
                    decoder->error = true;
                    return false;
                }
                decoder->sizeAccum = (decoder->sizeAccum << 4) | HexValue(ch);
                decoder->hasDigits = true;
            } else if (ch == ';') {
                if (!decoder->hasDigits) {
                    decoder->error = true;
                    return false;
                }
                decoder->state = CHUNK_EXT;
            } else if (ch == '\r') {
                if (!decoder->hasDigits) {
                    decoder->error = true;
                    return false;
                }
                decoder->state = CHUNK_SIZE_LF;
            } else if (ch == '\n' && decoder->hasDigits) {
                decoder->remaining = decoder->sizeAccum;
                decoder->sizeAccum = 0;
                decoder->hasDigits = false;
                decoder->state = decoder->remaining ? CHUNK_DATA : CHUNK_TRAILERS;
                if (decoder->state == CHUNK_TRAILERS)
                    decoder->done = true;
            } else if (ch == ' ' || ch == '\t') {
                if (decoder->hasDigits)
                    decoder->state = CHUNK_EXT;
            } else {
                decoder->error = true;
                return false;
            }
            break;
        case CHUNK_EXT:
            if (ch == '\r')
                decoder->state = CHUNK_SIZE_LF;
            else if (ch == '\n') {
                decoder->remaining = decoder->sizeAccum;
                decoder->sizeAccum = 0;
                decoder->hasDigits = false;
                decoder->state = decoder->remaining ? CHUNK_DATA : CHUNK_TRAILERS;
                if (decoder->state == CHUNK_TRAILERS)
                    decoder->done = true;
            }
            break;
        case CHUNK_SIZE_LF:
            if (ch != '\n') {
                decoder->error = true;
                return false;
            }
            decoder->remaining = decoder->sizeAccum;
            decoder->sizeAccum = 0;
            decoder->hasDigits = false;
            if (decoder->remaining == 0) {
                decoder->state = CHUNK_TRAILERS;
                decoder->done = true;
            } else {
                decoder->state = CHUNK_DATA;
            }
            break;
        case CHUNK_DATA_CR:
            if (ch == '\r')
                decoder->state = CHUNK_DATA_LF;
            else if (ch == '\n')
                decoder->state = CHUNK_SIZE;
            else {
                decoder->error = true;
                return false;
            }
            break;
        case CHUNK_DATA_LF:
            if (ch != '\n') {
                decoder->error = true;
                return false;
            }
            decoder->state = CHUNK_SIZE;
            break;
        case CHUNK_TRAILERS:
            decoder->done = true;
            break;
        }
    }
    return !decoder->error;
}

void PortUpdateSha256Init(PortUpdateSha256 *ctx)
{
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
    ctx->bitCount = 0;
    ctx->buffered = 0;
}

void PortUpdateSha256Update(PortUpdateSha256 *ctx, const uint8_t *data, size_t size)
{
    ctx->bitCount += (uint64_t)size * 8;
    size_t offset = 0;
    if (ctx->buffered > 0) {
        size_t fill = 64 - ctx->buffered;
        if (fill > size)
            fill = size;
        memcpy(ctx->buffer + ctx->buffered, data, fill);
        ctx->buffered += fill;
        offset += fill;
        if (ctx->buffered == 64) {
            Sha256Transform(ctx, ctx->buffer);
            ctx->buffered = 0;
        }
    }
    while (offset + 64 <= size) {
        Sha256Transform(ctx, data + offset);
        offset += 64;
    }
    if (offset < size) {
        ctx->buffered = size - offset;
        memcpy(ctx->buffer, data + offset, ctx->buffered);
    }
}

void PortUpdateSha256Final(PortUpdateSha256 *ctx, uint8_t digest[32])
{
    uint64_t bits = ctx->bitCount;
    ctx->buffer[ctx->buffered++] = 0x80;
    if (ctx->buffered > 56) {
        memset(ctx->buffer + ctx->buffered, 0, 64 - ctx->buffered);
        Sha256Transform(ctx, ctx->buffer);
        ctx->buffered = 0;
    }
    memset(ctx->buffer + ctx->buffered, 0, 56 - ctx->buffered);
    for (int i = 0; i < 8; i++)
        ctx->buffer[56 + i] = (uint8_t)(bits >> (56 - i * 8));
    Sha256Transform(ctx, ctx->buffer);

    for (int i = 0; i < 8; i++) {
        digest[i * 4] = (uint8_t)(ctx->state[i] >> 24);
        digest[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        digest[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        digest[i * 4 + 3] = (uint8_t)(ctx->state[i]);
    }
}

void PortUpdateSha256Hex(const uint8_t digest[32], char hex[65])
{
    static const char HEX[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        hex[i * 2] = HEX[(digest[i] >> 4) & 0xf];
        hex[i * 2 + 1] = HEX[digest[i] & 0xf];
    }
    hex[64] = '\0';
}

bool PortUpdateFindSha256(const char *text, const char *assetName, char outHex[65])
{
    if (!text || !assetName || !assetName[0] || !outHex)
        return false;
    const char *wantBase = BaseNameOf(assetName);
    char bareHash[65];
    int bareCount = 0;
    bareHash[0] = '\0';

    const char *p = text;
    while (*p) {
        const char *lineEnd = strchr(p, '\n');
        const char *end = lineEnd ? lineEnd : p + strlen(p);
        while (end > p && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t'))
            end--;
        while (p < end && (*p == ' ' || *p == '\t'))
            p++;
        if (end - p >= 64) {
            bool allHex = true;
            for (int i = 0; i < 64; i++) {
                if (!IsHexDigit(p[i])) {
                    allHex = false;
                    break;
                }
            }
            if (allHex) {
                char hex[65];
                for (int i = 0; i < 64; i++)
                    hex[i] = (char)tolower((unsigned char)p[i]);
                hex[64] = '\0';
                if (p + 64 == end) {
                    strcpy(bareHash, hex);
                    bareCount++;
                } else if (p[64] == ' ' || p[64] == '\t') {
                    const char *name = p + 64;
                    while (name < end && (*name == ' ' || *name == '\t'))
                        name++;
                    if (name < end && *name == '*')
                        name++;
                    char entryName[256];
                    size_t nLen = (size_t)(end - name);
                    if (nLen < sizeof(entryName)) {
                        memcpy(entryName, name, nLen);
                        entryName[nLen] = '\0';
                        if (strcasecmp(BaseNameOf(entryName), wantBase) == 0) {
                            strcpy(outHex, hex);
                            return true;
                        }
                    }
                }
            }
        }
        p = lineEnd ? lineEnd + 1 : end;
    }

    if (bareCount == 1) {
        strcpy(outHex, bareHash);
        return true;
    }
    return false;
}

bool PortUpdateAutoRestartElapsed(uint64_t readyAtMs, uint64_t nowMs, uint64_t delayMs)
{
    if (readyAtMs == 0 || nowMs < readyAtMs)
        return false;
    return (nowMs - readyAtMs) >= delayMs;
}

static bool FormatRestartSkipMarkerPath(const char *userDir, char *out, size_t outSize)
{
    if (!userDir || !userDir[0] || !out || outSize == 0)
        return false;
    size_t dirLen = strlen(userDir);
    while (dirLen > 1 && (userDir[dirLen - 1] == '/' || userDir[dirLen - 1] == '\\'))
        dirLen--;
    int written = snprintf(out, outSize, "%.*s/update-restart.flag", (int)dirLen, userDir);
    return written > 0 && (size_t)written < outSize;
}

bool PortUpdateWriteRestartSkipMarker(const char *userDir)
{
    char path[320];
    if (!FormatRestartSkipMarkerPath(userDir, path, sizeof(path)))
        return false;
    mkdir(userDir, 0755);
    FILE *file = fopen(path, "wb");
    if (!file)
        return false;
    bool ok = fwrite("1\n", 1, 2, file) == 2;
    return fclose(file) == 0 && ok;
}

bool PortUpdateConsumeRestartSkipMarker(const char *userDir)
{
    char path[320];
    if (!FormatRestartSkipMarkerPath(userDir, path, sizeof(path)))
        return false;
    struct stat st;
    if (stat(path, &st) != 0)
        return false;
    unlink(path);
    return true;
}
