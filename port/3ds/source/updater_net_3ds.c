/* HTTPS client and CIA installer using Mbed TLS over 3DS system services. */
#include "updater_net_3ds.h"
#include "updater_roots_3ds.h"

#include <3ds.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define SOC_BUFFER_ALIGN 0x1000
#define SOC_BUFFER_SIZE 0x20000
#define NET_TIMEOUT_MS 12000
#define NET_POLL_MS 250
#define HEADER_BUFFER_MAX 8192
#define IO_CHUNK_BYTES 16384

typedef struct {
    int sock;
    PortUpdateCancelFn shouldCancel;
    void *user;
} NetBioContext;

static void SetError(char *out, size_t size, const char *message)
{
    if (out && size)
        snprintf(out, size, "%s", message ? message : "UPDATE FAILED");
}

static int WaitSocket(int sock, int forWrite, int timeoutMs, PortUpdateCancelFn shouldCancel, void *user)
{
    int elapsed = 0;
    while (elapsed < timeoutMs) {
        if (shouldCancel && shouldCancel(user))
            return -2;
        fd_set set;
        struct timeval tv;
        int slice = timeoutMs - elapsed;
        if (slice > NET_POLL_MS)
            slice = NET_POLL_MS;
        FD_ZERO(&set);
        FD_SET(sock, &set);
        tv.tv_sec = slice / 1000;
        tv.tv_usec = (slice % 1000) * 1000;
        int ready = select(sock + 1, forWrite ? NULL : &set, forWrite ? &set : NULL, NULL, &tv);
        if (ready > 0)
            return 1;
        if (ready < 0 && errno != EINTR)
            return -1;
        elapsed += slice;
    }
    return 0;
}

static int BioSend(void *ctx, const unsigned char *buf, size_t len)
{
    NetBioContext *bio = (NetBioContext *)ctx;
    int wait = WaitSocket(bio->sock, 1, NET_TIMEOUT_MS, bio->shouldCancel, bio->user);
    if (wait == -2)
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    if (wait <= 0)
        return MBEDTLS_ERR_SSL_TIMEOUT;
    ssize_t sent = send(bio->sock, buf, len, 0);
    if (sent < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            return MBEDTLS_ERR_SSL_WANT_WRITE;
        return -1;
    }
    return (int)sent;
}

static int BioRecvTimeout(void *ctx, unsigned char *buf, size_t len, uint32_t timeout)
{
    NetBioContext *bio = (NetBioContext *)ctx;
    int limit = timeout ? (int)timeout : NET_TIMEOUT_MS;
    int wait = WaitSocket(bio->sock, 0, limit, bio->shouldCancel, bio->user);
    if (wait == -2)
        return MBEDTLS_ERR_SSL_TIMEOUT;
    if (wait == 0)
        return MBEDTLS_ERR_SSL_TIMEOUT;
    if (wait < 0)
        return -1;
    ssize_t got = recv(bio->sock, buf, len, 0);
    if (got < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            return MBEDTLS_ERR_SSL_WANT_READ;
        return -1;
    }
    return (int)got;
}

static int BioRecv(void *ctx, unsigned char *buf, size_t len)
{
    return BioRecvTimeout(ctx, buf, len, NET_TIMEOUT_MS);
}

static int ConnectTcp(const char *host, uint16_t port, PortUpdateCancelFn shouldCancel, void *user)
{
    struct addrinfo hints;
    struct addrinfo *list = NULL;
    char portStr[16];
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portStr, sizeof(portStr), "%u", (unsigned)port);
    if (getaddrinfo(host, portStr, &hints, &list) != 0 || !list)
        return -1;

    int sock = -1;
    for (struct addrinfo *cur = list; cur; cur = cur->ai_next) {
        if (shouldCancel && shouldCancel(user))
            break;
        sock = socket(cur->ai_family, cur->ai_socktype, cur->ai_protocol);
        if (sock < 0)
            continue;
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags >= 0)
            fcntl(sock, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(sock, cur->ai_addr, cur->ai_addrlen);
        if (rc == 0)
            break;
        if (errno == EINPROGRESS) {
            int ready = WaitSocket(sock, 1, NET_TIMEOUT_MS, shouldCancel, user);
            if (ready > 0) {
                int soErr = 0;
                socklen_t errLen = sizeof(soErr);
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &soErr, &errLen) == 0 && soErr == 0)
                    break;
            }
        }
        close(sock);
        sock = -1;
    }
    freeaddrinfo(list);
    return sock;
}

static void LoadExtraCaFile(mbedtls_x509_crt *chain, const char *path)
{
    if (!path || !path[0])
        return;
    FILE *file = fopen(path, "rb");
    if (!file)
        return;
    if (fseek(file, 0, SEEK_END) == 0) {
        long size = ftell(file);
        if (size > 0 && size <= 512 * 1024 && fseek(file, 0, SEEK_SET) == 0) {
            unsigned char *buf = (unsigned char *)malloc((size_t)size + 1);
            if (buf) {
                size_t got = fread(buf, 1, (size_t)size, file);
                buf[got] = '\0';
                mbedtls_x509_crt_parse(chain, buf, got + 1);
                free(buf);
            }
        }
    }
    fclose(file);
}

int PortUpdateNetWifiReady(void)
{
    if (R_FAILED(acInit()))
        return 0;
    u32 status = 0;
    Result res = ACU_GetWifiStatus(&status);
    acExit();
    return R_SUCCEEDED(res) && status != 0 ? 1 : 0;
}

int PortUpdateNetHttpsRequest(const char *host, uint16_t port, const char *path,
                              const char *userAgent, const char *accept,
                              const char *extraCaPath,
                              PortUpdateHeaderFn onHeader, PortUpdateBodyFn onBody,
                              PortUpdateCancelFn shouldCancel, void *user,
                              char *errorOut, size_t errorSize)
{
    u32 *socBuf = (u32 *)memalign(SOC_BUFFER_ALIGN, SOC_BUFFER_SIZE);
    if (!socBuf) {
        SetError(errorOut, errorSize, "OUT OF MEMORY FOR NETWORK");
        return -1;
    }
    if (R_FAILED(socInit(socBuf, SOC_BUFFER_SIZE))) {
        free(socBuf);
        SetError(errorOut, errorSize, "SOC SERVICE UNAVAILABLE");
        return -1;
    }
    int sslcReady = R_SUCCEEDED(sslcInit(0));
    if (!sslcReady) {
        socExit();
        free(socBuf);
        SetError(errorOut, errorSize, "SSLC ENTROPY UNAVAILABLE");
        return -1;
    }

    int result = -1;
    int sock = -1;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt cacert;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_entropy_context entropy;
    char *headerBuf = NULL;
    uint8_t *ioBuf = NULL;
    char *request = NULL;

    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&cacert);
    mbedtls_ctr_drbg_init(&drbg);
    mbedtls_entropy_init(&entropy);

    const char *pers = "gtasa-3ds-updater";
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                              (const unsigned char *)pers, strlen(pers)) != 0) {
        SetError(errorOut, errorSize, "TLS RNG SEED FAILED");
        goto cleanup;
    }
    if (mbedtls_x509_crt_parse(&cacert, (const unsigned char *)GTASA_3DS_UPDATER_ROOT_CAS,
                               sizeof(GTASA_3DS_UPDATER_ROOT_CAS)) < 0) {
        SetError(errorOut, errorSize, "ROOT CA PARSE FAILED");
        goto cleanup;
    }
    LoadExtraCaFile(&cacert, extraCaPath);

    sock = ConnectTcp(host, port, shouldCancel, user);
    if (sock < 0) {
        SetError(errorOut, errorSize, shouldCancel && shouldCancel(user) ? "CANCELLED" : "CONNECTION FAILED");
        goto cleanup;
    }

    if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
        SetError(errorOut, errorSize, "TLS CONFIG FAILED");
        goto cleanup;
    }
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &cacert, NULL);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_read_timeout(&conf, NET_TIMEOUT_MS);

    if (mbedtls_ssl_setup(&ssl, &conf) != 0 || mbedtls_ssl_set_hostname(&ssl, host) != 0) {
        SetError(errorOut, errorSize, "TLS SETUP FAILED");
        goto cleanup;
    }

    NetBioContext bio;
    bio.sock = sock;
    bio.shouldCancel = shouldCancel;
    bio.user = user;
    mbedtls_ssl_set_bio(&ssl, &bio, BioSend, BioRecv, BioRecvTimeout);

    int rc;
    while ((rc = mbedtls_ssl_handshake(&ssl)) != 0) {
        if (shouldCancel && shouldCancel(user)) {
            SetError(errorOut, errorSize, "CANCELLED");
            goto cleanup;
        }
        if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
            uint32_t flags = mbedtls_ssl_get_verify_result(&ssl);
            if (flags != 0)
                SetError(errorOut, errorSize, "TLS CERT OR CLOCK ERROR");
            else
                SetError(errorOut, errorSize, "TLS HANDSHAKE FAILED");
            goto cleanup;
        }
    }

    request = (char *)malloc(3072);
    headerBuf = (char *)malloc(HEADER_BUFFER_MAX);
    ioBuf = (uint8_t *)malloc(IO_CHUNK_BYTES);
    if (!request || !headerBuf || !ioBuf) {
        SetError(errorOut, errorSize, "OUT OF MEMORY");
        goto cleanup;
    }

    int reqLen = snprintf(request, 3072,
                          "GET %s HTTP/1.1\r\n"
                          "Host: %s\r\n"
                          "User-Agent: %s\r\n"
                          "Accept: %s\r\n"
                          "Connection: close\r\n\r\n",
                          path, host, userAgent, accept);
    if (reqLen <= 0 || reqLen >= 3072) {
        SetError(errorOut, errorSize, "REQUEST URL TOO LONG");
        goto cleanup;
    }

    int written = 0;
    while (written < reqLen) {
        if (shouldCancel && shouldCancel(user)) {
            SetError(errorOut, errorSize, "CANCELLED");
            goto cleanup;
        }
        rc = mbedtls_ssl_write(&ssl, (const unsigned char *)request + written, (size_t)(reqLen - written));
        if (rc > 0) {
            written += rc;
        } else if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
            SetError(errorOut, errorSize, "REQUEST WRITE FAILED");
            goto cleanup;
        }
    }

    size_t headerLen = 0;
    int headerDone = 0;
    for (;;) {
        if (shouldCancel && shouldCancel(user)) {
            SetError(errorOut, errorSize, "CANCELLED");
            goto cleanup;
        }
        rc = mbedtls_ssl_read(&ssl, ioBuf, IO_CHUNK_BYTES);
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        if (rc == 0 || rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
            break;
        if (rc < 0) {
            SetError(errorOut, errorSize, "DOWNLOAD INTERRUPTED");
            goto cleanup;
        }

        size_t got = (size_t)rc;
        if (!headerDone) {
            if (headerLen + got >= HEADER_BUFFER_MAX) {
                SetError(errorOut, errorSize, "HTTP HEADER TOO LARGE");
                goto cleanup;
            }
            memcpy(headerBuf + headerLen, ioBuf, got);
            headerLen += got;
            headerBuf[headerLen] = '\0';
            char *sep = strstr(headerBuf, "\r\n\r\n");
            if (!sep)
                continue;
            size_t headBytes = (size_t)(sep - headerBuf) + 4;
            headerDone = 1;
            int headStatus = onHeader ? onHeader(headerBuf, headBytes, user) : 1;
            if (headStatus == 0) {
                result = 0;
                goto cleanup;
            }
            if (headStatus < 0) {
                SetError(errorOut, errorSize, "INVALID HTTP RESPONSE");
                goto cleanup;
            }
            size_t extra = headerLen - headBytes;
            if (extra > 0 && onBody && !onBody((const uint8_t *)(headerBuf + headBytes), extra, user)) {
                SetError(errorOut, errorSize, shouldCancel && shouldCancel(user) ? "CANCELLED" : "WRITE FAILED");
                goto cleanup;
            }
        } else {
            if (onBody && !onBody(ioBuf, got, user)) {
                SetError(errorOut, errorSize, shouldCancel && shouldCancel(user) ? "CANCELLED" : "WRITE FAILED");
                goto cleanup;
            }
        }
    }

    if (!headerDone) {
        SetError(errorOut, errorSize, "EMPTY HTTP RESPONSE");
        goto cleanup;
    }
    mbedtls_ssl_close_notify(&ssl);
    result = 0;

cleanup:
    free(request);
    free(headerBuf);
    free(ioBuf);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&cacert);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
    if (sock >= 0)
        close(sock);
    sslcExit();
    socExit();
    free(socBuf);
    return result;
}

int PortUpdateNetInstallCia(const char *ciaPath, PortUpdateProgressFn onProgress,
                            PortUpdateCancelFn shouldCancel, void *user,
                            char *errorOut, size_t errorSize)
{
    struct stat info;
    if (!ciaPath || stat(ciaPath, &info) != 0 || info.st_size <= 0) {
        SetError(errorOut, errorSize, "CIA FILE MISSING");
        return -1;
    }
    uint32_t total = (uint32_t)info.st_size;
    FILE *file = fopen(ciaPath, "rb");
    if (!file) {
        SetError(errorOut, errorSize, "CIA OPEN FAILED");
        return -1;
    }
    if (R_FAILED(amInit())) {
        fclose(file);
        SetError(errorOut, errorSize, "AM SERVICE UNAVAILABLE");
        return -1;
    }

    /* Disallow HOME Menu and sleep while an AM CIA install transaction is active. */
    aptSetHomeAllowed(false);
    aptSetSleepAllowed(false);

    Handle ciaHandle = 0;
    if (R_FAILED(AM_StartCiaInstall(MEDIATYPE_SD, &ciaHandle))) {
        aptSetSleepAllowed(true);
        aptSetHomeAllowed(true);
        amExit();
        fclose(file);
        SetError(errorOut, errorSize, "CIA INSTALL REFUSED");
        return -1;
    }

    uint8_t *buf = (uint8_t *)malloc(IO_CHUNK_BYTES);
    if (!buf) {
        AM_CancelCIAInstall(ciaHandle);
        aptSetSleepAllowed(true);
        aptSetHomeAllowed(true);
        amExit();
        fclose(file);
        SetError(errorOut, errorSize, "OUT OF MEMORY");
        return -1;
    }

    u64 offset = 0;
    int ok = 1;
    for (;;) {
        if (shouldCancel && shouldCancel(user)) {
            SetError(errorOut, errorSize, "CANCELLED");
            ok = 0;
            break;
        }
        size_t got = fread(buf, 1, IO_CHUNK_BYTES, file);
        if (got == 0) {
            if (ferror(file)) {
                SetError(errorOut, errorSize, "CIA READ FAILED");
                ok = 0;
            }
            break;
        }
        u32 written = 0;
        Result res = FSFILE_Write(ciaHandle, &written, offset, buf, (u32)got, FS_WRITE_FLUSH);
        if (R_FAILED(res) || written != (u32)got) {
            SetError(errorOut, errorSize, "CIA WRITE FAILED");
            ok = 0;
            break;
        }
        offset += written;
        if (onProgress)
            onProgress((uint32_t)offset, total, user);
    }

    free(buf);
    fclose(file);

    if (!ok) {
        AM_CancelCIAInstall(ciaHandle);
        aptSetSleepAllowed(true);
        aptSetHomeAllowed(true);
        amExit();
        return -1;
    }
    if (R_FAILED(AM_FinishCiaInstall(ciaHandle))) {
        AM_CancelCIAInstall(ciaHandle);
        aptSetSleepAllowed(true);
        aptSetHomeAllowed(true);
        amExit();
        SetError(errorOut, errorSize, "CIA COMMIT FAILED");
        return -1;
    }
    aptSetSleepAllowed(true);
    aptSetHomeAllowed(true);
    amExit();
    return 0;
}

int PortUpdateNetRelaunchCia(uint64_t titleId)
{
    if (R_FAILED(APT_PrepareToDoApplicationJump(0, titleId, MEDIATYPE_SD)))
        return -1;
    if (R_FAILED(APT_DoApplicationJump(NULL, 0, NULL)))
        return -1;
    return 0;
}
