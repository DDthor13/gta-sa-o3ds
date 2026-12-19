/* HTTPS client and CIA installer using Mbed TLS over 3DS system services. */
#include "updater_net_3ds.h"
#include "updater_roots_3ds.h"

#include <3ds.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509.h>
#include <mbedtls/x509_crt.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netdb.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define SOC_BUFFER_ALIGN 0x1000
#define SOC_BUFFER_SIZE 0x20000
#define NET_TIMEOUT_MS 12000
#define NET_POLL_MS 250
#define REQUEST_BUFFER_MAX 4096
#define HEADER_BUFFER_MAX 16384
#define IO_CHUNK_BYTES 16384
#define CIA_WRITE_CHUNK_BYTES 131072

typedef struct {
    int sock;
    PortUpdateCancelFn shouldCancel;
    void *user;
    int lastErrno;
    int lastRevents;
} NetBioContext;

typedef struct {
    const char *stage;
    int err;
    int revents;
    int soErr;
    int timedOut;
} ConnectDiag;

static void SetError(char *out, size_t size, const char *message)
{
    if (out && size)
        snprintf(out, size, "%s", message ? message : "UPDATE FAILED");
}

static void SetErrorFmt(char *out, size_t size, const char *fmt, ...)
{
    if (!out || !size)
        return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(out, size, fmt, args);
    va_end(args);
}

static size_t FindHeaderEnd(const char *buf, size_t len)
{
    if (len < 4)
        return 0;
    for (size_t i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n')
            return i + 4;
    }
    return 0;
}

/* Use poll directly so descriptors above FD_SETSIZE remain safe on 3DS. */
static int WaitSocket(int sock, int forWrite, int timeoutMs, PortUpdateCancelFn shouldCancel,
                      void *user, int *reventsOut)
{
    int elapsed = 0;
    if (reventsOut)
        *reventsOut = 0;
    while (elapsed < timeoutMs) {
        if (shouldCancel && shouldCancel(user))
            return -2;
        int slice = timeoutMs - elapsed;
        if (slice > NET_POLL_MS)
            slice = NET_POLL_MS;
        struct pollfd pfd;
        pfd.fd = sock;
        pfd.events = forWrite ? POLLOUT : POLLIN;
        pfd.revents = 0;
        int ready = poll(&pfd, 1, slice);
        if (ready > 0) {
            if (reventsOut)
                *reventsOut = pfd.revents;
            if (pfd.revents & POLLNVAL) {
                errno = EBADF;
                return -1;
            }
            return 1;
        }
        if (ready < 0 && errno != EINTR)
            return -1;
        elapsed += slice;
    }
    return 0;
}

static int BioSend(void *ctx, const unsigned char *buf, size_t len)
{
    NetBioContext *bio = (NetBioContext *)ctx;
    int revents = 0;
    int wait = WaitSocket(bio->sock, 1, NET_TIMEOUT_MS, bio->shouldCancel, bio->user, &revents);
    bio->lastRevents = revents;
    if (wait == -2)
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    if (wait == 0)
        return MBEDTLS_ERR_SSL_TIMEOUT;
    if (wait < 0) {
        bio->lastErrno = errno;
        return MBEDTLS_ERR_NET_SEND_FAILED;
    }
    ssize_t sent = send(bio->sock, buf, len, 0);
    if (sent < 0) {
        bio->lastErrno = errno;
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            return MBEDTLS_ERR_SSL_WANT_WRITE;
        if (errno == EPIPE || errno == ECONNRESET)
            return MBEDTLS_ERR_NET_CONN_RESET;
        return MBEDTLS_ERR_NET_SEND_FAILED;
    }
    return (int)sent;
}

static int BioRecvTimeout(void *ctx, unsigned char *buf, size_t len, uint32_t timeout)
{
    NetBioContext *bio = (NetBioContext *)ctx;
    int limit = timeout ? (int)timeout : NET_TIMEOUT_MS;
    int revents = 0;
    int wait = WaitSocket(bio->sock, 0, limit, bio->shouldCancel, bio->user, &revents);
    bio->lastRevents = revents;
    if (wait == -2 || wait == 0)
        return MBEDTLS_ERR_SSL_TIMEOUT;
    if (wait < 0) {
        bio->lastErrno = errno;
        return MBEDTLS_ERR_NET_RECV_FAILED;
    }
    ssize_t got = recv(bio->sock, buf, len, 0);
    if (got < 0) {
        bio->lastErrno = errno;
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            return MBEDTLS_ERR_SSL_WANT_READ;
        if (errno == ECONNRESET)
            return MBEDTLS_ERR_NET_CONN_RESET;
        return MBEDTLS_ERR_NET_RECV_FAILED;
    }
    return (int)got;
}

static int BioRecv(void *ctx, unsigned char *buf, size_t len)
{
    return BioRecvTimeout(ctx, buf, len, NET_TIMEOUT_MS);
}

static int ConnectTcp(const char *host, uint16_t port, PortUpdateCancelFn shouldCancel,
                      void *user, ConnectDiag *diag)
{
    memset(diag, 0, sizeof(*diag));
    struct addrinfo hints;
    struct addrinfo *list = NULL;
    char portStr[16];
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portStr, sizeof(portStr), "%u", (unsigned)port);
    int gaiRc = getaddrinfo(host, portStr, &hints, &list);
    if (gaiRc != 0 || !list) {
        diag->stage = "dns";
        diag->err = gaiRc ? gaiRc : errno;
        return -1;
    }

    int sock = -1;
    for (struct addrinfo *cur = list; cur; cur = cur->ai_next) {
        if (shouldCancel && shouldCancel(user))
            break;
        sock = socket(cur->ai_family, cur->ai_socktype, cur->ai_protocol);
        if (sock < 0) {
            diag->stage = "socket";
            diag->err = errno;
            continue;
        }
        int flags = fcntl(sock, F_GETFL, 0);
        if (flags >= 0)
            fcntl(sock, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(sock, cur->ai_addr, cur->ai_addrlen);
        if (rc == 0)
            break;
        if (errno == EINPROGRESS || errno == EALREADY || errno == EWOULDBLOCK) {
            int connected = 0;
            int elapsed = 0;
            while (elapsed < NET_TIMEOUT_MS) {
                if (shouldCancel && shouldCancel(user))
                    break;
                int slice = NET_TIMEOUT_MS - elapsed;
                if (slice > NET_POLL_MS)
                    slice = NET_POLL_MS;
                struct pollfd pfd;
                pfd.fd = sock;
                pfd.events = POLLOUT;
                pfd.revents = 0;
                int ready = poll(&pfd, 1, slice);
                if (ready < 0) {
                    if (errno == EINTR)
                        continue;
                    diag->stage = "poll";
                    diag->err = errno;
                    break;
                }
                if (ready == 0) {
                    elapsed += slice;
                    continue;
                }
                diag->revents = pfd.revents;
                if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
                    int soErr = 0;
                    socklen_t errLen = sizeof(soErr);
                    if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &soErr, &errLen) == 0)
                        diag->soErr = soErr;
                    diag->stage = "connect";
                    diag->err = soErr > 0 ? soErr : ECONNREFUSED;
                    break;
                }
                if (pfd.revents & POLLOUT) {
                    /* Verify completion via connect or getpeername because soc:U keeps SO_ERROR as -26. */
                    int rc2 = connect(sock, cur->ai_addr, cur->ai_addrlen);
                    if (rc2 == 0 || errno == EISCONN) {
                        connected = 1;
                        break;
                    }
                    int err2 = errno;
                    if (err2 == EINPROGRESS || err2 == EALREADY || err2 == EWOULDBLOCK) {
                        struct sockaddr_storage peer;
                        socklen_t peerLen = sizeof(peer);
                        if (getpeername(sock, (struct sockaddr *)&peer, &peerLen) == 0) {
                            connected = 1;
                            break;
                        }
                        svcSleepThread(20000000ULL);
                        elapsed += 20;
                        continue;
                    }
                    diag->stage = "connect";
                    diag->err = err2;
                    break;
                }
                elapsed += slice;
            }
            if (connected)
                break;
            if (!diag->stage && elapsed >= NET_TIMEOUT_MS) {
                diag->stage = "timeout";
                diag->timedOut = 1;
                diag->err = ETIMEDOUT;
            }
        } else {
            diag->stage = "connect";
            diag->err = errno;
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
        PortUpdateNetDiag("updater net fail", "soc memalign failed");
        SetError(errorOut, errorSize, "OUT OF MEMORY FOR NETWORK");
        return -1;
    }
    Result socRes = socInit(socBuf, SOC_BUFFER_SIZE);
    if (R_FAILED(socRes)) {
        free(socBuf);
        char diag[96];
        snprintf(diag, sizeof(diag), "socInit res=0x%08lX", (unsigned long)socRes);
        PortUpdateNetDiag("updater net fail", diag);
        SetErrorFmt(errorOut, errorSize, "SOC INIT (0x%08lX)", (unsigned long)socRes);
        return -1;
    }
    Result sslcRes = sslcInit(0);
    if (R_FAILED(sslcRes)) {
        socExit();
        free(socBuf);
        char diag[96];
        snprintf(diag, sizeof(diag), "sslcInit res=0x%08lX", (unsigned long)sslcRes);
        PortUpdateNetDiag("updater net fail", diag);
        SetErrorFmt(errorOut, errorSize, "SSLC INIT (0x%08lX)", (unsigned long)sslcRes);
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
    int seedRc = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                                       (const unsigned char *)pers, strlen(pers));
    if (seedRc != 0) {
        unsigned absRc = seedRc < 0 ? (unsigned)(-seedRc) : (unsigned)seedRc;
        char diag[96];
        snprintf(diag, sizeof(diag), "drbg seed rc=-0x%04X", absRc);
        PortUpdateNetDiag("updater tls fail", diag);
        SetErrorFmt(errorOut, errorSize, "TLS RNG SEED (-0x%04X)", absRc);
        goto cleanup;
    }
    int caRc = mbedtls_x509_crt_parse(&cacert, (const unsigned char *)GTASA_3DS_UPDATER_ROOT_CAS,
                                      sizeof(GTASA_3DS_UPDATER_ROOT_CAS));
    if (caRc < 0) {
        unsigned absRc = (unsigned)(-caRc);
        char diag[96];
        snprintf(diag, sizeof(diag), "root ca parse rc=-0x%04X", absRc);
        PortUpdateNetDiag("updater tls fail", diag);
        SetErrorFmt(errorOut, errorSize, "ROOT CA PARSE (-0x%04X)", absRc);
        goto cleanup;
    }
    if (caRc > 0) {
        char diag[96];
        snprintf(diag, sizeof(diag), "root ca partial parse failed=%d", caRc);
        PortUpdateNetDiag("updater tls warn", diag);
    }
    LoadExtraCaFile(&cacert, extraCaPath);

    ConnectDiag connDiag;
    sock = ConnectTcp(host, port, shouldCancel, user, &connDiag);
    if (sock < 0) {
        if (shouldCancel && shouldCancel(user)) {
            SetError(errorOut, errorSize, "CANCELLED");
            goto cleanup;
        }
        char diag[160];
        snprintf(diag, sizeof(diag), "host=%s port=%u stage=%s err=%d revents=0x%X soErr=%d",
                 host, (unsigned)port, connDiag.stage ? connDiag.stage : "unknown",
                 connDiag.err, (unsigned)connDiag.revents, connDiag.soErr);
        PortUpdateNetDiag("updater tcp fail", diag);
        if (connDiag.stage && strcmp(connDiag.stage, "dns") == 0)
            SetErrorFmt(errorOut, errorSize, "DNS LOOKUP FAILED (%d)", connDiag.err);
        else if (connDiag.timedOut)
            SetError(errorOut, errorSize, "TCP CONNECT TIMEOUT");
        else
            SetErrorFmt(errorOut, errorSize, "TCP CONNECT (E=%d)", connDiag.err);
        goto cleanup;
    }

    int cfgRc = mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                            MBEDTLS_SSL_PRESET_DEFAULT);
    if (cfgRc != 0) {
        unsigned absRc = cfgRc < 0 ? (unsigned)(-cfgRc) : (unsigned)cfgRc;
        SetErrorFmt(errorOut, errorSize, "TLS CONFIG (-0x%04X)", absRc);
        goto cleanup;
    }
    mbedtls_ssl_conf_min_version(&conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &cacert, NULL);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_read_timeout(&conf, NET_TIMEOUT_MS);

    int setupRc = mbedtls_ssl_setup(&ssl, &conf);
    if (setupRc == 0)
        setupRc = mbedtls_ssl_set_hostname(&ssl, host);
    if (setupRc != 0) {
        unsigned absRc = setupRc < 0 ? (unsigned)(-setupRc) : (unsigned)setupRc;
        SetErrorFmt(errorOut, errorSize, "TLS SETUP (-0x%04X)", absRc);
        goto cleanup;
    }

    NetBioContext bio;
    memset(&bio, 0, sizeof(bio));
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
            unsigned absRc = rc < 0 ? (unsigned)(-rc) : (unsigned)rc;
            char diag[160];
            snprintf(diag, sizeof(diag), "host=%s rc=-0x%04X flags=0x%08lX errno=%d revents=0x%X",
                     host, absRc, (unsigned long)flags, bio.lastErrno, (unsigned)bio.lastRevents);
            PortUpdateNetDiag("updater tls fail", diag);
            if (flags != 0 && flags != 0xffffffffu) {
                uint32_t clockOnly = MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE;
                if ((flags & ~clockOnly) == 0)
                    SetErrorFmt(errorOut, errorSize, "SET 3DS DATE/TIME (F=0x%lX)", (unsigned long)flags);
                else
                    SetErrorFmt(errorOut, errorSize, "TLS CERT ERROR (F=0x%lX)", (unsigned long)flags);
            } else if (rc == MBEDTLS_ERR_SSL_TIMEOUT) {
                SetError(errorOut, errorSize, "TLS HANDSHAKE TIMEOUT");
            } else {
                SetErrorFmt(errorOut, errorSize, "TLS HANDSHAKE (-0x%04X)", absRc);
            }
            goto cleanup;
        }
    }

    request = (char *)malloc(REQUEST_BUFFER_MAX);
    headerBuf = (char *)malloc(HEADER_BUFFER_MAX);
    ioBuf = (uint8_t *)malloc(IO_CHUNK_BYTES);
    if (!request || !headerBuf || !ioBuf) {
        SetError(errorOut, errorSize, "OUT OF MEMORY");
        goto cleanup;
    }

    char hostHeader[280];
    if (port == 443)
        snprintf(hostHeader, sizeof(hostHeader), "%s", host);
    else
        snprintf(hostHeader, sizeof(hostHeader), "%s:%u", host, (unsigned)port);

    int reqLen = snprintf(request, REQUEST_BUFFER_MAX,
                          "GET %s HTTP/1.1\r\n"
                          "Host: %s\r\n"
                          "User-Agent: %s\r\n"
                          "Accept: %s\r\n"
                          "Accept-Encoding: identity\r\n"
                          "Connection: close\r\n\r\n",
                          path, hostHeader, userAgent, accept);
    if (reqLen <= 0 || reqLen >= REQUEST_BUFFER_MAX) {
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
            unsigned absRc = rc < 0 ? (unsigned)(-rc) : (unsigned)rc;
            char diag[128];
            snprintf(diag, sizeof(diag), "host=%s write rc=-0x%04X errno=%d", host, absRc, bio.lastErrno);
            PortUpdateNetDiag("updater http fail", diag);
            SetErrorFmt(errorOut, errorSize, "REQUEST WRITE (-0x%04X)", absRc);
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
        size_t toRead = IO_CHUNK_BYTES;
        if (!headerDone) {
            size_t room = (HEADER_BUFFER_MAX - 1) - headerLen;
            if (room == 0) {
                PortUpdateNetDiag("updater http fail", "header exceeded 16 KiB");
                SetError(errorOut, errorSize, "HTTP HEADER TOO LARGE");
                goto cleanup;
            }
            if (toRead > room)
                toRead = room;
        }
        rc = mbedtls_ssl_read(&ssl, ioBuf, toRead);
        if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
            continue;
        if (rc == 0 || rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
            break;
        if (rc < 0) {
            unsigned absRc = (unsigned)(-rc);
            char diag[128];
            snprintf(diag, sizeof(diag), "host=%s read rc=-0x%04X errno=%d revents=0x%X",
                     host, absRc, bio.lastErrno, (unsigned)bio.lastRevents);
            PortUpdateNetDiag("updater http fail", diag);
            SetErrorFmt(errorOut, errorSize, "DOWNLOAD ERR (-0x%04X)", absRc);
            goto cleanup;
        }

        size_t got = (size_t)rc;
        if (!headerDone) {
            memcpy(headerBuf + headerLen, ioBuf, got);
            headerLen += got;
            headerBuf[headerLen] = '\0';
            size_t headBytes = FindHeaderEnd(headerBuf, headerLen);
            if (!headBytes) {
                if (headerLen >= HEADER_BUFFER_MAX - 1) {
                    PortUpdateNetDiag("updater http fail", "header terminator not found");
                    SetError(errorOut, errorSize, "HTTP HEADER TOO LARGE");
                    goto cleanup;
                }
                continue;
            }
            headerDone = 1;
            int headStatus = onHeader ? onHeader(headerBuf, headBytes, user) : 1;
            if (headStatus == 0) {
                result = 0;
                goto cleanup;
            }
            if (headStatus < 0) {
                char diag[128];
                snprintf(diag, sizeof(diag), "host=%s invalid header bytes=%u", host, (unsigned)headBytes);
                PortUpdateNetDiag("updater http fail", diag);
                SetError(errorOut, errorSize, "INVALID HTTP RESPONSE");
                goto cleanup;
            }
            size_t extra = headerLen - headBytes;
            if (extra > 0 && onBody) {
                int bodyStatus = onBody((const uint8_t *)(headerBuf + headBytes), extra, user);
                if (bodyStatus <= 0) {
                    SetError(errorOut, errorSize, shouldCancel && shouldCancel(user) ? "CANCELLED" : "WRITE FAILED");
                    goto cleanup;
                }
                if (bodyStatus > 1)
                    break;
            }
        } else if (onBody) {
            int bodyStatus = onBody(ioBuf, got, user);
            if (bodyStatus <= 0) {
                SetError(errorOut, errorSize, shouldCancel && shouldCancel(user) ? "CANCELLED" : "WRITE FAILED");
                goto cleanup;
            }
            if (bodyStatus > 1)
                break;
        }
    }

    if (!headerDone) {
        PortUpdateNetDiag("updater http fail", "empty response");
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

    bool dbReady = false;
    if (R_FAILED(AM_QueryAvailableExternalTitleDatabase(&dbReady)) || !dbReady)
        AM_InitializeExternalTitleDatabase(false);

    u64 ownTitleId = 0;
    const bool haveOwnTitleId = R_SUCCEEDED(APT_GetProgramID(&ownTitleId)) && ownTitleId != 0;
    if (haveOwnTitleId) {
        /* Clear any orphaned pending title left by an interrupted earlier install. */
        Result delRes = AM_DeletePendingTitle(MEDIATYPE_SD, ownTitleId);
        if (R_FAILED(delRes) && R_SUMMARY(delRes) != RS_NOTFOUND) {
            char diag[96];
            snprintf(diag, sizeof(diag), "pre-install delete pending res=0x%08lX", (unsigned long)delRes);
            PortUpdateNetDiag("updater am warn", diag);
        }
    }

    Handle ciaHandle = 0;
    if (R_FAILED(AM_StartCiaInstall(MEDIATYPE_SD, &ciaHandle))) {
        amExit();
        fclose(file);
        SetError(errorOut, errorSize, "CIA INSTALL REFUSED");
        return -1;
    }

    size_t chunkBytes = CIA_WRITE_CHUNK_BYTES;
    uint8_t *buf = (uint8_t *)malloc(chunkBytes);
    if (!buf) {
        chunkBytes = IO_CHUNK_BYTES;
        buf = (uint8_t *)malloc(chunkBytes);
    }
    if (!buf) {
        AM_CancelCIAInstall(ciaHandle);
        if (haveOwnTitleId)
            AM_DeletePendingTitle(MEDIATYPE_SD, ownTitleId);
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
        size_t got = fread(buf, 1, chunkBytes, file);
        if (got == 0) {
            if (ferror(file)) {
                SetError(errorOut, errorSize, "CIA READ FAILED");
                ok = 0;
            }
            break;
        }
        size_t done = 0;
        while (done < got) {
            u32 written = 0;
            Result res = FSFILE_Write(ciaHandle, &written, offset, buf + done, (u32)(got - done), 0);
            if (R_FAILED(res) || written == 0) {
                SetError(errorOut, errorSize, "CIA WRITE FAILED");
                ok = 0;
                break;
            }
            offset += written;
            done += written;
        }
        if (!ok)
            break;
        if (onProgress)
            onProgress((uint32_t)offset, total, user);
    }

    free(buf);
    fclose(file);

    if (!ok) {
        AM_CancelCIAInstall(ciaHandle);
        if (haveOwnTitleId)
            AM_DeletePendingTitle(MEDIATYPE_SD, ownTitleId);
        amExit();
        return -1;
    }
    if (R_FAILED(AM_FinishCiaInstall(ciaHandle))) {
        AM_CancelCIAInstall(ciaHandle);
        if (haveOwnTitleId)
            AM_DeletePendingTitle(MEDIATYPE_SD, ownTitleId);
        amExit();
        SetError(errorOut, errorSize, "CIA COMMIT FAILED");
        return -1;
    }
    amExit();
    return 0;
}

int PortUpdateNetRelaunchCia(uint64_t titleId)
{
    (void)titleId;
    /* Hand off to libctru aptExit chainloader so APT_CloseApplication is skipped cleanly. */
    aptSetChainloaderToSelf();
    return 0;
}
