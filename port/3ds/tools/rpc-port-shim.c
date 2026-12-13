/* Moves the Azahar RPC server off its fixed UDP port 45987.
 *
 * Azahar binds the screenshot RPC server to port 45987 with no setting for it,
 * so a second emulator instance cannot bind. emulator-run.py builds this file
 * into a shared library and injects it into extra run slots with
 * DYLD_INSERT_LIBRARIES on macOS or LD_PRELOAD on Linux; GTASA_RPC_PORT names
 * the port to use instead. Without the variable the shim changes nothing.
 */
#ifndef __APPLE__
#define _GNU_SOURCE
#include <dlfcn.h>
#endif
#include <netinet/in.h>
#include <stdlib.h>
#include <sys/socket.h>

#define AZAHAR_RPC_PORT 45987

static int rewrite_rpc_address(const struct sockaddr *address, socklen_t length,
                               struct sockaddr_storage *copy, socklen_t *copy_length)
{
    const char *text = getenv("GTASA_RPC_PORT");
    int port = text ? atoi(text) : 0;
    if (port <= 0 || port >= 65536)
        return 0;
    if (address->sa_family == AF_INET && length >= sizeof(struct sockaddr_in)) {
        struct sockaddr_in *moved = (struct sockaddr_in *)copy;
        *moved = *(const struct sockaddr_in *)address;
        if (moved->sin_port == htons(AZAHAR_RPC_PORT)) {
            moved->sin_port = htons((unsigned short)port);
            *copy_length = sizeof(*moved);
            return 1;
        }
    } else if (address->sa_family == AF_INET6 && length >= sizeof(struct sockaddr_in6)) {
        struct sockaddr_in6 *moved = (struct sockaddr_in6 *)copy;
        *moved = *(const struct sockaddr_in6 *)address;
        if (moved->sin6_port == htons(AZAHAR_RPC_PORT)) {
            moved->sin6_port = htons((unsigned short)port);
            *copy_length = sizeof(*moved);
            return 1;
        }
    }
    return 0;
}

#ifdef __APPLE__
static int shim_bind(int fd, const struct sockaddr *address, socklen_t length)
{
    struct sockaddr_storage moved;
    socklen_t moved_length = 0;
    if (rewrite_rpc_address(address, length, &moved, &moved_length))
        return bind(fd, (const struct sockaddr *)&moved, moved_length);
    return bind(fd, address, length);
}

__attribute__((used)) static struct {
    const void *replacement;
    const void *original;
} const interpose_bind[] __attribute__((section("__DATA,__interpose"))) = {
    {(const void *)shim_bind, (const void *)bind},
};
#else
// Interpose bind on Linux using LD_PRELOAD and RTLD_NEXT
typedef int (*real_bind_fn)(int, const struct sockaddr *, socklen_t);

int bind(int fd, const struct sockaddr *address, socklen_t length)
{
    real_bind_fn real_bind = (real_bind_fn)dlsym(RTLD_NEXT, "bind");
    if (!real_bind)
        return -1;
    struct sockaddr_storage moved;
    socklen_t moved_length = 0;
    if (rewrite_rpc_address(address, length, &moved, &moved_length))
        return real_bind(fd, (const struct sockaddr *)&moved, moved_length);
    return real_bind(fd, address, length);
}
#endif
