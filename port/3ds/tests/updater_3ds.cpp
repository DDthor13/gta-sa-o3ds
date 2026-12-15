// Host unit tests for GitHub Releases updater and atomic 3dsx replace
#include "persistence_3ds.h"
#include "updater_3ds.h"
#include "updater_core_3ds.h"
#include "updater_roots_3ds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

namespace {

int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

bool AppendChunk(const uint8_t *data, size_t size, void *user)
{
    std::string *out = (std::string *)user;
    out->append((const char *)data, size);
    return true;
}

void TestSemVer()
{
    PortUpdateVersion v;
    CHECK(PortUpdateParseVersion("v0.1.0", &v));
    CHECK(v.major == 0 && v.minor == 1 && v.patch == 0 && v.prerelease[0] == '\0');
    CHECK(PortUpdateParseVersion("1.2.3-rc.2+meta", &v));
    CHECK(v.major == 1 && v.minor == 2 && v.patch == 3 && strcmp(v.prerelease, "rc.2") == 0);

    CHECK(!PortUpdateParseVersion("", &v));
    CHECK(!PortUpdateParseVersion("01.2.3", &v));
    CHECK(!PortUpdateParseVersion("v1.2", &v));
    CHECK(!PortUpdateParseVersion("not-a-ver", &v));

    CHECK(PortUpdateIsNewer("0.1.0", "v0.1.1"));
    CHECK(PortUpdateIsNewer("0.1.0", "v0.2.0"));
    CHECK(PortUpdateIsNewer("0.2.0-rc.2", "0.2.0-rc.10"));
    CHECK(PortUpdateIsNewer("0.2.0-rc.1", "0.2.0"));
    CHECK(!PortUpdateIsNewer("0.2.0", "0.2.0-rc.1"));
    CHECK(!PortUpdateIsNewer("0.2.0", "v0.2.0+abc"));
    CHECK(!PortUpdateIsNewer("0.2.0", "0.1.9"));
}

void TestReleaseJson()
{
    const char *json =
        "{"
        "\"url\":\"https:\\/\\/api.github.com\\/repos\\/haritos90\\/gta-sa-3ds\\/releases\\/1\","
        "\"tag_name\":\"v0.2.0\","
        "\"draft\":false,"
        "\"prerelease\":false,"
        "\"author\":{\"login\":\"haritos90\",\"id\":123},"
        "\"assets\":["
        "  {\"name\":\"gtasa-3ds-link.3dsx\",\"size\":6186598,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.2.0/gtasa-3ds-link.3dsx\"},"
        "  {\"name\":\"gtasa-3ds-link.cia\",\"size\":6200000,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.2.0/gtasa-3ds-link.cia\"},"
        "  {\"name\":\"SHA256SUMS\",\"size\":256,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.2.0/SHA256SUMS\"},"
        "  {\"name\":\"gtasa-3ds-link.3dsx.sha256\",\"size\":90,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.2.0/gtasa-3ds-link.3dsx.sha256\"}"
        "]"
        "}";

    PortUpdateReleaseInfo rel;
    CHECK(PortUpdateParseReleaseJson(json, strlen(json), false, &rel));
    CHECK(strcmp(rel.tag, "v0.2.0") == 0);
    CHECK(strcmp(rel.version, "0.2.0") == 0);
    CHECK(!rel.draft && !rel.prerelease);
    CHECK(strcmp(rel.assetName, "gtasa-3ds-link.3dsx") == 0);
    CHECK(rel.assetSize == 6186598u);
    CHECK(strcmp(rel.checksumName, "gtasa-3ds-link.3dsx.sha256") == 0);

    CHECK(PortUpdateParseReleaseJson(json, strlen(json), true, &rel));
    CHECK(strcmp(rel.assetName, "gtasa-3ds-link.cia") == 0);
    CHECK(rel.assetSize == 6200000u);
    CHECK(strcmp(rel.checksumName, "SHA256SUMS") == 0);

    // Opposite-format checksum listed first must not shadow the manifest for CIA builds
    const char *reordered =
        "{"
        "\"tag_name\":\"v0.3.0\","
        "\"draft\":false,"
        "\"prerelease\":false,"
        "\"assets\":["
        "  {\"name\":\"gtasa-3ds-link.3dsx.sha256\",\"size\":90,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.3.0/gtasa-3ds-link.3dsx.sha256\"},"
        "  {\"name\":\"gtasa-3ds-link.cia\",\"size\":6300000,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.3.0/gtasa-3ds-link.cia\"},"
        "  {\"name\":\"sha256sums.txt\",\"size\":256,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.3.0/sha256sums.txt\"}"
        "]"
        "}";
    CHECK(PortUpdateParseReleaseJson(reordered, strlen(reordered), true, &rel));
    CHECK(strcmp(rel.assetName, "gtasa-3ds-link.cia") == 0);
    CHECK(strcmp(rel.checksumName, "sha256sums.txt") == 0);

    // Exact format checksum listed before the package asset still wins over manifest
    const char *exactFirst =
        "{"
        "\"tag_name\":\"v0.3.1\","
        "\"draft\":false,"
        "\"prerelease\":false,"
        "\"assets\":["
        "  {\"name\":\"gtasa-3ds-link.cia.sha256\",\"size\":90,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.3.1/gtasa-3ds-link.cia.sha256\"},"
        "  {\"name\":\"SHA256SUMS\",\"size\":256,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.3.1/SHA256SUMS\"},"
        "  {\"name\":\"gtasa-3ds-link.cia\",\"size\":6400000,"
        "   \"browser_download_url\":\"https://github.com/haritos90/gta-sa-3ds/releases/download/v0.3.1/gtasa-3ds-link.cia\"}"
        "]"
        "}";
    CHECK(PortUpdateParseReleaseJson(exactFirst, strlen(exactFirst), true, &rel));
    CHECK(strcmp(rel.checksumName, "gtasa-3ds-link.cia.sha256") == 0);

    const char *bad = "{\"tag_name\":\"bad\",\"assets\":[]}";
    CHECK(!PortUpdateParseReleaseJson(bad, strlen(bad), false, &rel));
}

void TestUrlAndHttp()
{
    PortUpdateUrl url;
    CHECK(PortUpdateParseUrl("https://api.github.com/repos/haritos90/gta-sa-3ds/releases/latest", &url));
    CHECK(strcmp(url.host, "api.github.com") == 0);
    CHECK(url.port == 443);
    CHECK(strcmp(url.path, "/repos/haritos90/gta-sa-3ds/releases/latest") == 0);

    CHECK(PortUpdateParseUrl("https://cdn.example.org:8443/pkg?sig=1", &url));
    CHECK(strcmp(url.host, "cdn.example.org") == 0);
    CHECK(url.port == 8443);
    CHECK(strcmp(url.path, "/pkg?sig=1") == 0);

    // Reject plaintext HTTP downgrades
    CHECK(!PortUpdateParseUrl("http://github.com/file.3dsx", &url));
    CHECK(!PortUpdateParseUrl("https://:443/bad", &url));

    const char *redir =
        "HTTP/1.1 302 Found\r\n"
        "Location: https://objects.githubusercontent.com/release/gtasa.3dsx?tok=abc\r\n"
        "Content-Length: 0\r\n\r\n";
    PortUpdateHttpHeader hdr;
    CHECK(PortUpdateParseHttpHeader(redir, strlen(redir), &hdr));
    CHECK(hdr.statusCode == 302);
    CHECK(hdr.hasContentLength && hdr.contentLength == 0);
    CHECK(strcmp(hdr.location, "https://objects.githubusercontent.com/release/gtasa.3dsx?tok=abc") == 0);

    const char *chunkedHdr =
        "HTTP/1.1 200 OK\r\n"
        "Transfer-Encoding: chunked\r\n\r\n";
    CHECK(PortUpdateParseHttpHeader(chunkedHdr, strlen(chunkedHdr), &hdr));
    CHECK(hdr.statusCode == 200 && hdr.chunked && !hdr.hasContentLength);

    // Status lines without reason phrase or using short HTTP version prefix
    const char *noReason404 = "HTTP/1.1 404\r\nContent-Length: 23\r\n\r\n";
    CHECK(PortUpdateParseHttpHeader(noReason404, strlen(noReason404), &hdr));
    CHECK(hdr.statusCode == 404 && hdr.hasContentLength && hdr.contentLength == 23);

    const char *shortHttp200 = "HTTP/2 200\r\n\r\n";
    CHECK(PortUpdateParseHttpHeader(shortHttp200, strlen(shortHttp200), &hdr));
    CHECK(hdr.statusCode == 200);

    const char *badStatus = "HTTP/1.1 2000 OK\r\n\r\n";
    CHECK(!PortUpdateParseHttpHeader(badStatus, strlen(badStatus), &hdr));

    // Byte-by-byte chunked stream decoding
    const char *wire = "5;ext=1\r\nHello\r\n7\r\n, 3DS!\n\r\n0\r\n\r\n";
    PortUpdateChunkDecoder dec;
    PortUpdateChunkInit(&dec);
    std::string body;
    for (size_t i = 0; i < strlen(wire); i++)
        CHECK(PortUpdateChunkFeed(&dec, (const uint8_t *)(wire + i), 1, AppendChunk, &body));
    CHECK(dec.done && !dec.error);
    CHECK(body == "Hello, 3DS!\n");
}

void TestSha256AndReplace()
{
    PortUpdateSha256 sha;
    uint8_t digest[32];
    char hex[65];

    // NIST empty vector
    PortUpdateSha256Init(&sha);
    PortUpdateSha256Final(&sha, digest);
    PortUpdateSha256Hex(digest, hex);
    CHECK(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);

    // NIST "abc" vector
    PortUpdateSha256Init(&sha);
    PortUpdateSha256Update(&sha, (const uint8_t *)"abc", 3);
    PortUpdateSha256Final(&sha, digest);
    PortUpdateSha256Hex(digest, hex);
    CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    // Match named entry in SHA256SUMS
    const char *sums =
        "0000000000000000000000000000000000000000000000000000000000000000  other.cia\n"
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD *dist/gtasa-3ds-link.3dsx\n";
    char found[65];
    CHECK(PortUpdateFindSha256(sums, "gtasa-3ds-link.3dsx", found));
    CHECK(strcmp(found, hex) == 0);
    CHECK(!PortUpdateFindSha256(sums, "missing.3dsx", found));

    // Single bare hash file
    CHECK(PortUpdateFindSha256("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n",
                               "gtasa-3ds-link.3dsx", found));
    CHECK(strcmp(found, hex) == 0);

    // Resolve 3dsx install path
    char path[128];
    PortUpdateResolve3dsxPath("sdmc:/3ds/custom/sa.3dsx", path, sizeof(path));
    CHECK(strcmp(path, "sdmc:/3ds/custom/sa.3dsx") == 0);
    PortUpdateResolve3dsxPath("/3ds/sa.3dsx", path, sizeof(path));
    CHECK(strcmp(path, "sdmc:/3ds/sa.3dsx") == 0);
    PortUpdateResolve3dsxPath(NULL, path, sizeof(path));
    CHECK(strcmp(path, "sdmc:/3ds/gtasa-3ds.3dsx") == 0);

    // Atomic 3dsx replacement via PortPersistReplace
    char tmpl[] = "/tmp/updater_3ds_test_XXXXXX";
    char *dir = mkdtemp(tmpl);
    CHECK(dir != NULL);
    if (!dir)
        return;
    std::string target = std::string(dir) + "/gtasa-3ds.3dsx";
    std::string tmp = target + ".tmp";
    FILE *f = fopen(target.c_str(), "wb");
    CHECK(f != NULL);
    if (f) {
        fwrite("old-binary", 1, 10, f);
        fclose(f);
    }
    f = fopen(tmp.c_str(), "wb");
    CHECK(f != NULL);
    if (f) {
        fwrite("abc", 1, 3, f);
        fclose(f);
    }
    CHECK(PortPersistReplace(tmp.c_str(), target.c_str(), true));

    char readBuf[16];
    memset(readBuf, 0, sizeof(readBuf));
    f = fopen(target.c_str(), "rb");
    CHECK(f != NULL);
    if (f) {
        size_t n = fread(readBuf, 1, sizeof(readBuf) - 1, f);
        fclose(f);
        CHECK(n == 3 && strcmp(readBuf, "abc") == 0);
    }
    struct stat st;
    CHECK(stat(tmp.c_str(), &st) != 0);
    CHECK(stat((target + ".bak").c_str(), &st) != 0);
    unlink(target.c_str());
    rmdir(dir);
}

void TestStatusAndRoots()
{
    PortUpdateStatus status;
    memset(&status, 0, sizeof(status));
    CHECK(!status.customBranding);
    status.customBranding = true;
    CHECK(status.customBranding);

    const char *p = GTASA_3DS_UPDATER_ROOT_CAS;
    int beginCount = 0;
    int endCount = 0;
    while ((p = strstr(p, "-----BEGIN CERTIFICATE-----\n")) != NULL) {
        beginCount++;
        p += 28;
    }
    p = GTASA_3DS_UPDATER_ROOT_CAS;
    while ((p = strstr(p, "-----END CERTIFICATE-----\n")) != NULL) {
        endCount++;
        p += 26;
    }
    CHECK(beginCount == 12 && endCount == 12);
    CHECK(GTASA_3DS_UPDATER_ROOT_CAS[sizeof(GTASA_3DS_UPDATER_ROOT_CAS) - 1] == '\0');
}

}  // namespace

const char *PortGameUserDirectory() { return "/tmp"; }
void PortDiagEvent(const char *, const char *) {}
void PortDiagFailure(const char *, const char *, int) {}
void PortDiagReport(const char *, const char *) {}

int main()
{
    TestSemVer();
    TestReleaseJson();
    TestUrlAndHttp();
    TestSha256AndReplace();
    TestStatusAndRoots();
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    return 0;
}
