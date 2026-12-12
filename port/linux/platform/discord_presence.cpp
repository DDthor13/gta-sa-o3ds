// Discord Rich Presence (#5599): what the player is doing, in their Discord profile, on every platform (the Linux and
// macOS ports, and the Windows exes, whose project builds this unit too).
//
// - **What it shows:** the details line is the mission's name (the title the mission's start prints, in the game's
//   language), "On a mission" until it's shown, else "Free roam"; "In the main menu" before a game is running and
//   "Paused" while the pause menu is open. The state line is the place: the HUD's zone name and the city or county it
//   lies in ("Ganton, Los Santos"), both from the GXT. The elapsed time counts from the game's start. The large image
//   is the Discord application's "logo" asset, when one is uploaded there (Discord shows the app's icon, or nothing,
//   without it).
// - **How:** Discord's local IPC (its public RPC documentation), our own small client: a socket (Linux, macOS) or a
//   named pipe (Windows) "discord-ipc-N", N 0 to 9; frames of an opcode, a length (both 32-bit little-endian) and
//   JSON. The handshake is opcode 0, {"v":1,"client_id":...}; Discord answers with a READY dispatch; then opcode 1
//   frames carry SET_ACTIVITY commands. Opcode 3 (ping) is answered with 4 (pong), opcode 2 (close) ends it.
// - **Never in the game's way:** the game's thread only gathers the strings, once a second
//   (DiscordPresenceProcess, from AppEventHandler's idle events), into a buffer under a lock. A thread of its own
//   connects, retries every 20 seconds while Discord isn't there, and sends the activity only when it changed and at
//   most once every 15 seconds (Discord's limit is 5 updates in 20 seconds), so a change in between waits and the
//   latest one goes. Without Discord nothing is written anywhere; GTASA_PORT_TRACE traces it on stderr.
// - **The switch:** settings.ini's (the Windows registry's) DiscordPresence, 1 on (the default; written when missing,
//   so it's there to find) or 0 off, and Display Setup > Advanced's Discord Presence row (Frontend.cpp,
//   Frontend_PC.cpp). Off clears the activity and closes the connection; the game's end (rsTERMINATE) clears it too.
#ifdef _WIN32
#include <windows.h>
#else
#include "platform.h"

#include <windows.h>

#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include <rwcore.h>
#include <rwplcore.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "Control/entryexits.h"
#include "Control/script.h"
#include "Core/World.h"
#include "Core/zones.h"
#include "FrontEnd/Frontend.h"
#include "Peds/PlayerPed.h"
#include "Text/text.h"
#include "Vehicles/Vehicle.h"
#include "win/GameState.h"
#include "win/osw.h"

LONG ReadRegistryValue(const char *name, void *data, DWORD *type, DWORD size);  // osw.cpp's, osw_linux.cpp's
LONG WriteRegistryString(const char *name, const char *value);
extern "C" UInt16 foreign_table[128];  // font.cpp's: Latin-1 0x80 + i -> the font's code

// The Discord application's ID (the project's "GTA San Andreas Modern", made by the owner, 2026-12-10): public
#define DISCORD_APPLICATION_ID "1580542412986519562"
#define DISCORD_LARGE_IMAGE "logo"  // the application's art asset key, used when uploaded
#define DISCORD_LARGE_TEXT "sa_modern"

#define DISCORD_TEXT_SIZE 128  // Discord's limit for details and state, in characters
#define DISCORD_RETRY_MS 20000  // between connection attempts while Discord isn't there
#define DISCORD_UPDATE_MS 15000  // between two activity updates (Discord allows 5 in 20 s)
#define DISCORD_GATHER_MS 1000  // between two looks at the game's state, on its thread
#define DISCORD_REPLY_MS 5000  // for Discord's READY after the handshake
#define DISCORD_FRAME_MAX 65536  // a frame larger than this ends the connection

enum
{
    OP_HANDSHAKE,
    OP_FRAME,
    OP_CLOSE,
    OP_PING,
    OP_PONG,
};

// ---- the platform's pieces: a monotonic clock, a lock, a thread, the connection -------------------------------------

static bool Traced()
{
    static int traced = -1;
    if (traced < 0)
        traced = getenv("GTASA_PORT_TRACE") ? 1 : 0;
    return traced != 0;
}

#ifdef _WIN32
typedef HANDLE Connection;
#define NO_CONNECTION INVALID_HANDLE_VALUE

static unsigned long long NowMs() { return GetTickCount64(); }
static void SleepMs(unsigned ms) { Sleep(ms); }
static long ProcessId() { return (long)GetCurrentProcessId(); }

static CRITICAL_SECTION Lock;
static void InitLock() { InitializeCriticalSection(&Lock); }
static void Acquire() { EnterCriticalSection(&Lock); }
static void Release() { LeaveCriticalSection(&Lock); }

static DWORD WINAPI WorkerEntry(LPVOID);
static bool StartWorker()
{
    HANDLE thread = CreateThread(NULL, 0, WorkerEntry, NULL, 0, NULL);
    if (!thread)
        return false;
    CloseHandle(thread);
    return true;
}

static Connection OpenConnection(char *where, size_t whereSize)
{
    for (int n = 0; n < 10; n++)
    {
        char name[64];
        sprintf(name, "\\\\.\\pipe\\discord-ipc-%d", n);
        HANDLE pipe = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (pipe != INVALID_HANDLE_VALUE)
        {
            _snprintf(where, whereSize, "%s", name);
            where[whereSize - 1] = 0;
            return pipe;
        }
    }
    return NO_CONNECTION;
}

static void CloseConnection(Connection c) { CloseHandle(c); }

static bool WriteAll(Connection c, const void *data, size_t size)
{
    const char *p = (const char *)data;
    while (size)
    {
        DWORD written = 0;
        if (!WriteFile(c, p, (DWORD)size, &written, NULL) || written == 0)
            return false;
        p += written;
        size -= written;
    }
    return true;
}

// how many bytes are there to read without waiting: -1 when the pipe is gone
static int Available(Connection c)
{
    DWORD available = 0;
    if (!PeekNamedPipe(c, NULL, 0, NULL, &available, NULL))
        return -1;
    return (int)available;
}

static bool ReadAll(Connection c, void *data, size_t size)
{
    char *p = (char *)data;
    while (size)
    {
        DWORD got = 0;
        if (!ReadFile(c, p, (DWORD)size, &got, NULL) || got == 0)
            return false;
        p += got;
        size -= got;
    }
    return true;
}
#else
typedef int Connection;
#define NO_CONNECTION (-1)

static unsigned long long NowMs()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (unsigned long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
static void SleepMs(unsigned ms) { usleep(ms * 1000); }
static long ProcessId() { return (long)getpid(); }

static pthread_mutex_t Lock = PTHREAD_MUTEX_INITIALIZER;
static void InitLock() {}
static void Acquire() { pthread_mutex_lock(&Lock); }
static void Release() { pthread_mutex_unlock(&Lock); }

static void *WorkerEntry(void *);
static bool StartWorker()
{
    pthread_t thread;
    if (pthread_create(&thread, NULL, WorkerEntry, NULL) != 0)
        return false;
    pthread_detach(thread);
    return true;
}

static Connection TryPath(const char *path)
{
    struct sockaddr_un address;
    if (strlen(path) >= sizeof(address.sun_path))
        return NO_CONNECTION;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return NO_CONNECTION;
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));  // macOS: no MSG_NOSIGNAL
#endif
    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    strcpy(address.sun_path, path);
    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0)
    {
        close(fd);
        return NO_CONNECTION;
    }
    return fd;
}

// Discord's sockets: $XDG_RUNTIME_DIR (else $TMPDIR, $TMP, $TEMP, /tmp) on Linux, with the Flatpak's and the Snap's
// folders in it; $TMPDIR (else /tmp) on macOS
static Connection OpenConnection(char *where, size_t whereSize)
{
#ifdef __APPLE__
    static const char *const variables[] = {"TMPDIR"};
    static const char *const folders[] = {""};
#else
    static const char *const variables[] = {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"};
    static const char *const folders[] = {"", "app/com.discordapp.Discord/", "snap.discord/"};
#endif
    const char *base = "/tmp";
    for (size_t i = 0; i < sizeof(variables) / sizeof(variables[0]); i++)
    {
        const char *value = getenv(variables[i]);
        if (value && value[0])
        {
            base = value;
            break;
        }
    }
    size_t length = strlen(base);
    const char *slash = length && base[length - 1] == '/' ? "" : "/";
    for (size_t f = 0; f < sizeof(folders) / sizeof(folders[0]); f++)
    {
        for (int n = 0; n < 10; n++)
        {
            char path[512];
            snprintf(path, sizeof(path), "%s%s%sdiscord-ipc-%d", base, slash, folders[f], n);
            Connection c = TryPath(path);
            if (c != NO_CONNECTION)
            {
                snprintf(where, whereSize, "%s", path);
                return c;
            }
        }
    }
    return NO_CONNECTION;
}

static void CloseConnection(Connection c) { close(c); }

static bool WriteAll(Connection c, const void *data, size_t size)
{
    const char *p = (const char *)data;
#ifdef MSG_NOSIGNAL
    const int flags = MSG_NOSIGNAL;
#else
    const int flags = 0;
#endif
    while (size)
    {
        ssize_t written = send(c, p, size, flags);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return false;
        p += written;
        size -= written;
    }
    return true;
}

static int Available(Connection c)
{
    struct pollfd pfd;
    pfd.fd = c;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int ready = poll(&pfd, 1, 0);
    if (ready < 0)
        return errno == EINTR ? 0 : -1;
    if (ready == 0)
        return 0;
    if (pfd.revents & (POLLERR | POLLNVAL))
        return -1;
    return 1;  // something (or the end, which the read finds)
}

static bool ReadAll(Connection c, void *data, size_t size)
{
    char *p = (char *)data;
    while (size)
    {
        struct pollfd pfd;
        pfd.fd = c;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int ready = poll(&pfd, 1, DISCORD_REPLY_MS);  // a frame's rest comes at once; this thread only waits
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0)
            return false;
        ssize_t got = recv(c, p, size, 0);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return false;
        p += got;
        size -= got;
    }
    return true;
}
#endif

// ---- what the game's thread and the worker share --------------------------------------------------------------------

static bool Started;
// the game's end, asked for by the game's thread (DiscordPresenceShutdown) and said done by the worker, under the lock
static bool QuitRequested;
static bool WorkerDone;

static bool WantedOn;  // the switch
static char WantedDetails[DISCORD_TEXT_SIZE * 4];  // UTF-8
static char WantedState[DISCORD_TEXT_SIZE * 4];
static long long StartTime;  // the game's start, Unix seconds

// ---- the frames -----------------------------------------------------------------------------------------------------

static bool SendFrame(Connection c, unsigned opcode, const char *json, size_t length)
{
    unsigned char header[8];
    for (int i = 0; i < 4; i++)
    {
        header[i] = (unsigned char)(opcode >> (8 * i));
        header[4 + i] = (unsigned char)(length >> (8 * i));
    }
    return WriteAll(c, header, sizeof(header)) && WriteAll(c, json, length);
}

// one frame into buffer (0-terminated): false when the connection is gone or the frame is too big
static bool ReadFrame(Connection c, unsigned *opcode, char *buffer, size_t bufferSize, size_t *length)
{
    unsigned char header[8];
    if (!ReadAll(c, header, sizeof(header)))
        return false;
    *opcode = header[0] | header[1] << 8 | header[2] << 16 | (unsigned)header[3] << 24;
    *length = header[4] | header[5] << 8 | header[6] << 16 | (size_t)header[7] << 24;
    if (*length >= bufferSize)
        return false;
    if (*length && !ReadAll(c, buffer, *length))
        return false;
    buffer[*length] = 0;
    return true;
}

// text as a JSON string's body
static void AppendJsonString(char *out, size_t outSize, const char *text)
{
    size_t used = strlen(out);
    out[used++] = '"';
    for (const unsigned char *p = (const unsigned char *)text; *p && used + 8 < outSize; p++)
    {
        if (*p == '"' || *p == '\\')
        {
            out[used++] = '\\';
            out[used++] = *p;
        }
        else if (*p < 0x20)
            used += sprintf(out + used, "\\u%04x", *p);
        else
            out[used++] = *p;
    }
    out[used++] = '"';
    out[used] = 0;
}

static bool SendActivity(Connection c, const char *details, const char *state, long long start, unsigned nonce)
{
    static char json[4096];
    sprintf(json, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%ld", ProcessId());
    if (details)
    {
        strcat(json, ",\"activity\":{\"details\":");
        AppendJsonString(json, sizeof(json) - 512, details);
        if (state[0])
        {
            strcat(json, ",\"state\":");
            AppendJsonString(json, sizeof(json) - 512, state);
        }
        sprintf(json + strlen(json),
                ",\"timestamps\":{\"start\":%lld},\"assets\":{\"large_image\":\"" DISCORD_LARGE_IMAGE
                "\",\"large_text\":\"" DISCORD_LARGE_TEXT "\"},\"instance\":false}",
                start);
    }
    sprintf(json + strlen(json), "},\"nonce\":\"%u\"}", nonce);
    if (Traced())
        fprintf(stderr, "port: discord: %s\n", details ? json : "clearing the activity");
    return SendFrame(c, OP_FRAME, json, strlen(json));
}

// Discord's frames that came in: pings answered, the rest traced. False when the connection ended
static bool Service(Connection c, bool *ready)
{
    static char buffer[DISCORD_FRAME_MAX];
    for (;;)
    {
        int available = Available(c);
        if (available < 0)
            return false;
        if (available == 0)
            return true;
        unsigned opcode;
        size_t length;
        if (!ReadFrame(c, &opcode, buffer, sizeof(buffer), &length))
            return false;
        if (opcode == OP_PING)
        {
            if (!SendFrame(c, OP_PONG, buffer, length))
                return false;
        }
        else if (opcode == OP_CLOSE)
        {
            if (Traced())
                fprintf(stderr, "port: discord: closed: %s\n", buffer);
            return false;
        }
        else if (opcode == OP_FRAME)
        {
            if (strstr(buffer, "\"READY\""))
                *ready = true;
            if (Traced() && strstr(buffer, "\"ERROR\""))
                fprintf(stderr, "port: discord: %s\n", buffer);
        }
    }
}

// ---- the worker -----------------------------------------------------------------------------------------------------

static void WorkerLoop()
{
    Connection c = NO_CONNECTION;
    bool ready = false;
    unsigned long long connectedAt = 0, nextAttempt = 0, lastUpdate = 0;
    bool everUpdated = false, activityShown = false;
    char sentDetails[sizeof(WantedDetails)] = "", sentState[sizeof(WantedState)] = "";
    unsigned nonce = 0;

    for (;;)
    {
        char details[sizeof(WantedDetails)], state[sizeof(WantedState)];
        bool quit, on;
        long long start;

        Acquire();
        quit = QuitRequested;
        on = WantedOn && !quit;
        strcpy(details, WantedDetails);
        strcpy(state, WantedState);
        start = StartTime;
        Release();

        unsigned long long now = NowMs();
        if (c != NO_CONNECTION && !Service(c, &ready))
        {
            if (Traced())
                fprintf(stderr, "port: discord: the connection ended\n");
            CloseConnection(c);
            c = NO_CONNECTION;
            activityShown = false;
            nextAttempt = now + DISCORD_RETRY_MS;
        }

        if (!on)
        {
            if (c != NO_CONNECTION)
            {
                if (activityShown)
                    SendActivity(c, NULL, NULL, 0, ++nonce);  // cleared at once: the switch, or the game's end
                CloseConnection(c);
                c = NO_CONNECTION;
                activityShown = false;
                if (Traced())
                    fprintf(stderr, "port: discord: %s\n", quit ? "the game's end: disconnected" : "off: disconnected");
            }
            if (quit)
                break;
            nextAttempt = 0;
        }
        else if (c == NO_CONNECTION)
        {
            if (now >= nextAttempt)
            {
                char where[512];
                c = OpenConnection(where, sizeof(where));
                if (c == NO_CONNECTION)
                {
                    static bool traced = false;
                    if (Traced() && !traced)
                        fprintf(stderr, "port: discord: no Discord running (trying again every %d s)\n",
                                DISCORD_RETRY_MS / 1000);
                    traced = true;
                    nextAttempt = now + DISCORD_RETRY_MS;  // silent: Discord isn't running
                }
                else
                {
                    static const char handshake[] = "{\"v\":1,\"client_id\":\"" DISCORD_APPLICATION_ID "\"}";
                    if (Traced())
                        fprintf(stderr, "port: discord: connected to %s\n", where);
                    ready = false;
                    connectedAt = now;
                    sentDetails[0] = sentState[0] = 0;
                    if (!SendFrame(c, OP_HANDSHAKE, handshake, strlen(handshake)))
                    {
                        CloseConnection(c);
                        c = NO_CONNECTION;
                        nextAttempt = now + DISCORD_RETRY_MS;
                    }
                }
            }
        }
        else if (!ready)
        {
            if (now - connectedAt > DISCORD_REPLY_MS)
            {
                if (Traced())
                    fprintf(stderr, "port: discord: no READY: disconnected\n");
                CloseConnection(c);
                c = NO_CONNECTION;
                nextAttempt = now + DISCORD_RETRY_MS;
            }
        }
        else if (details[0] && (!activityShown || strcmp(details, sentDetails) || strcmp(state, sentState)) &&
                 (!everUpdated || now - lastUpdate >= DISCORD_UPDATE_MS))
        {
            // the latest state goes; whatever changed in between was never sent
            if (SendActivity(c, details, state, start, ++nonce))
            {
                strcpy(sentDetails, details);
                strcpy(sentState, state);
                activityShown = true;
                everUpdated = true;
                lastUpdate = now;
            }
        }
        SleepMs(100);
    }
    Acquire();
    WorkerDone = true;
    Release();
}

#ifdef _WIN32
static DWORD WINAPI WorkerEntry(LPVOID)
{
    WorkerLoop();
    return 0;
}
#else
static void *WorkerEntry(void *)
{
    WorkerLoop();
    return NULL;
}
#endif

// ---- the switch -----------------------------------------------------------------------------------------------------

static int8 ChosenPresence = -1;  // the registry's, read once

bool8 GetDiscordPresence()
{
    if (ChosenPresence < 0)
    {
        char value[16];
        DWORD type = 0;
        memset(value, 0, sizeof(value));
        ChosenPresence = 1;
        if (ReadRegistryValue("DiscordPresence", value, &type, sizeof(value) - 1) != 0)
            WriteRegistryString("DiscordPresence", "1");
        else if (type == 4 ? *(DWORD *)value == 0 : atoi(value) == 0)  // REG_DWORD, else REG_SZ
            ChosenPresence = 0;
    }
    return ChosenPresence != 0;
}

void SetDiscordPresence(bool8 on)
{
    ChosenPresence = on ? 1 : 0;
    WriteRegistryString("DiscordPresence", on ? "1" : "0");
    if (!Started)
        return;  // DiscordPresenceProcess reads it when it starts
    Acquire();
    WantedOn = on != 0;
    Release();
}

// ---- the game's side ------------------------------------------------------------------------------------------------

static char MissionTitle[DISCORD_TEXT_SIZE * 4];  // the mission's title, UTF-8, while on a mission

// GXT text (the font's byte codes, font.cpp's foreign_table) as UTF-8, without its ~x~ formatting
static void GxtToUtf8(const char *text, char *out, size_t outSize)
{
    size_t used = 0;
    if (!text)
        text = "";
    for (const unsigned char *p = (const unsigned char *)text; *p && used + 4 < outSize; p++)
    {
        unsigned code = 0;
        if (*p == '~')
        {
            while (p[1] && p[1] != '~')
                p++;
            if (p[1])
                p++;
            continue;
        }
        if (*p == '^')
            code = 0xA1;  // ¡, as the font draws it
        else if (*p < 0x80)
            code = *p;
        else
        {
            for (int i = 0; i < 128; i++)
            {
                if (foreign_table[i] == *p)
                {
                    code = 0x80 + i;
                    break;
                }
            }
        }
        if (code == 0)
            continue;
        if (code < 0x80)
            out[used++] = (char)code;
        else
        {
            out[used++] = (char)(0xC0 | code >> 6);
            out[used++] = (char)(0x80 | (code & 0x3F));
        }
    }
    while (used && out[used - 1] == ' ')
        used--;
    out[used] = 0;
}

// script.cpp's PRINT_BIG in the mission title's style: the first one on a mission is its name (main.scm prints it as
// the mission starts, after setting the mission flag)
void DiscordPresenceMissionTitle(const char *text)
{
    if (CTheScripts::IsPlayerOnAMission() && !MissionTitle[0])
        GxtToUtf8(text, MissionTitle, sizeof(MissionTitle));
}

// the player's place: the HUD's zone (CPlaceName's, the smallest zone around the player, an interior's outside place)
// and the largest navigation zone around it but the whole map's, a city or county (info.zon's LA, SF, VE, RED, FLINTC,
// WHET, BONE, ROBAD), when that's another
static void PlaceName(char *out, size_t outSize)
{
    out[0] = 0;
    CPed *pPlayerPed = CWorld::Players[CWorld::PlayerInFocus].pPed;
    if (!pPlayerPed)
        return;
    CVector position;
    if (pPlayerPed->m_nPedFlags.bInVehicle && pPlayerPed->m_pMyVehicle)
        position = pPlayerPed->m_pMyVehicle->GetPosition();
    else
    {
        position = pPlayerPed->GetPosition();
        CEntryExitManager::GetPositionRelativeToOutsideWorld(position);
    }
    CZone *pZone = CTheZones::FindSmallestZoneForPosition(&position, false);
    if (!pZone)
        return;
    CZone *pLargest = NULL;
    float largestArea = 0.0f;
    // from 1: CTheZones::Init's zone 0 is SAN_AND, the whole map's ("San Andreas")
    for (UInt16 i = 1; i < CTheZones::TotalNumberOfNavigationZones; i++)
    {
        CZone *pCandidate = CTheZones::GetNavigationZone(i);
        if (!CTheZones::PointLiesWithinZone(&position, pCandidate))
            continue;
        float area = (float)(pCandidate->x2 - pCandidate->x1) * (float)(pCandidate->y2 - pCandidate->y1);
        if (area > largestArea)
        {
            largestArea = area;
            pLargest = pCandidate;
        }
    }
    char zone[DISCORD_TEXT_SIZE * 2], city[DISCORD_TEXT_SIZE * 2];
    GxtToUtf8((const char *)pZone->GetTranslatedName(), zone, sizeof(zone));
    city[0] = 0;
    if (pLargest && pLargest->TextLabel != pZone->TextLabel)
        GxtToUtf8((const char *)pLargest->GetTranslatedName(), city, sizeof(city));
    if (zone[0] && city[0] && strcmp(zone, city))
        snprintf(out, outSize, "%s, %s", zone, city);
    else
        snprintf(out, outSize, "%s", zone[0] ? zone : city);
}

// AppEventHandler's idle events (the game's and the front end's), every frame: the state, once a second
void DiscordPresenceProcess()
{
    static unsigned long long nextGather = 0;
    if (!Started)
    {
        Started = true;
        InitLock();
        StartTime = (long long)time(NULL);
        WantedOn = GetDiscordPresence() != 0;
        if (!StartWorker() && Traced())
            fprintf(stderr, "port: discord: no thread\n");
    }

    if (!CTheScripts::IsPlayerOnAMission())
        MissionTitle[0] = 0;

    unsigned long long now = NowMs();
    if (now < nextGather)
        return;
    nextGather = now + DISCORD_GATHER_MS;

    char details[sizeof(WantedDetails)], state[sizeof(WantedState)];
    state[0] = 0;
    if (gGameState != GS_PLAYING_GAME)
        strcpy(details, "In the main menu");
    else
    {
        if (FrontEndMenuManager.m_field5c)  // the pause menu is open
            strcpy(details, "Paused");
        else if (CTheScripts::IsPlayerOnAMission())
            strcpy(details, MissionTitle[0] ? MissionTitle : "On a mission");
        else
            strcpy(details, "Free roam");
        PlaceName(state, sizeof(state));
    }
    // Discord takes 2 to 128 characters: a shorter state goes, a longer one is cut at a character's start
    if (strlen(state) < 2)
        state[0] = 0;
    for (char *text = details; text; text = text == details ? state : NULL)
    {
        size_t characters = 0, i = 0;
        for (; text[i]; i++)
        {
            if (((unsigned char)text[i] & 0xC0) != 0x80 && ++characters > DISCORD_TEXT_SIZE)
                break;
        }
        text[i] = 0;
    }

    Acquire();
    strcpy(WantedDetails, details);
    strcpy(WantedState, state);
    Release();
}

// AppEventHandler's rsTERMINATE: the activity cleared, waiting for that half a second at most
void DiscordPresenceShutdown()
{
    if (!Started)
        return;
    Acquire();
    QuitRequested = true;
    Release();
    for (int i = 0; i < 50; i++)
    {
        Acquire();
        bool done = WorkerDone;
        Release();
        if (done)
            break;
        SleepMs(10);
    }
}
