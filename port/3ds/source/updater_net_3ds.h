#ifndef GTASA_3DS_UPDATER_NET_H
#define GTASA_3DS_UPDATER_NET_H

#include <stddef.h>
#include <stdint.h>

/* C boundary compiled with short enums for Mbed TLS and libctru headers. */
#ifdef __cplusplus
extern "C" {
#endif

typedef int (*PortUpdateCancelFn)(void *user);
typedef int (*PortUpdateHeaderFn)(const char *header, size_t length, void *user);
/* Return > 1 when body is complete, 1 to continue, or <= 0 on failure. */
typedef int (*PortUpdateBodyFn)(const uint8_t *data, size_t size, void *user);
typedef void (*PortUpdateProgressFn)(uint32_t done, uint32_t total, void *user);

void PortUpdateNetDiag(const char *event, const char *detail);
int PortUpdateNetWifiReady(void);
int PortUpdateNetHttpsRequest(const char *host, uint16_t port, const char *path,
                              const char *userAgent, const char *accept,
                              const char *extraCaPath,
                              PortUpdateHeaderFn onHeader, PortUpdateBodyFn onBody,
                              PortUpdateCancelFn shouldCancel, void *user,
                              char *errorOut, size_t errorSize);
int PortUpdateNetInstallCia(const char *ciaPath, PortUpdateProgressFn onProgress,
                            PortUpdateCancelFn shouldCancel, void *user,
                            char *errorOut, size_t errorSize);
int PortUpdateNetRelaunchCia(uint64_t titleId);

#ifdef __cplusplus
}
#endif

#endif
