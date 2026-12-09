/* Moves the Azahar RPC server off its fixed UDP port 45987.
 *
 * Azahar binds the screenshot RPC server to port 45987 with no setting for it,
 * so a second emulator instance cannot bind. emulator-run.py builds this file
 * into a dylib and injects it into the instances of the extra run slots with
 * DYLD_INSERT_LIBRARIES; GTASA_RPC_PORT names the port to use instead. Without
 * the variable the shim changes nothing. Azahar is ad-hoc signed without the
 * hardened runtime, so dyld accepts the injection.
 */
#include <netinet/in.h>
#include <stdlib.h>
#include <sys/socket.h>

#define AZAHAR_RPC_PORT 45987

static int shim_bind(int fd, const struct sockaddr *address, socklen_t length)
{
    const char *text = getenv("GTASA_RPC_PORT");
    int port = text ? atoi(text) : 0;
    if (port > 0 && port < 65536) {
        if (address->sa_family == AF_INET && length >= sizeof(struct sockaddr_in)) {
            struct sockaddr_in moved = *(const struct sockaddr_in *)address;
            if (moved.sin_port == htons(AZAHAR_RPC_PORT)) {
                moved.sin_port = htons((unsigned short)port);
                return bind(fd, (const struct sockaddr *)&moved, sizeof(moved));
            }
        } else if (address->sa_family == AF_INET6 && length >= sizeof(struct sockaddr_in6)) {
            struct sockaddr_in6 moved = *(const struct sockaddr_in6 *)address;
            if (moved.sin6_port == htons(AZAHAR_RPC_PORT)) {
                moved.sin6_port = htons((unsigned short)port);
                return bind(fd, (const struct sockaddr *)&moved, sizeof(moved));
            }
        }
    }
    return bind(fd, address, length);
}

__attribute__((used)) static struct {
    const void *replacement;
    const void *original;
} const interpose_bind[] __attribute__((section("__DATA,__interpose"))) = {
    {(const void *)shim_bind, (const void *)bind},
};
