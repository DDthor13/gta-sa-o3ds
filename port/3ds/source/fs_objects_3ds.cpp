#include "fs_objects_3ds.h"

#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"

#ifdef GTASA_3DS_COUNTERS

// task-8.60: the probe's opens skip the wraps
extern "C" {
Result __real_FSUSER_OpenFile(Handle *out, FS_Archive archive, FS_Path path, u32 openFlags, u32 attributes);
Result __real_FSFILE_Close(Handle handle);
}

namespace {

// Table room; objects past it still counted
const int HELD_SLOTS = 96;
const size_t NAME_BYTES = 24;
// Path text read for its last part
const size_t PATH_BYTES = 256;
// Held names per log line, at most
const size_t NAMES_LINE = 280;
// task-8.60: the probe's ceiling
const int PROBE_MAX = 128;
// The file refused first on the console
const char PROBE_PATH[] = "/3ds/gtasa/data/script/main.scm";
const char *const KIND_NAMES[PORT_FS_KINDS] = {"file", "directory"};
// A missing folder on the path; libctru: ENOENT
const u32 PATH_NOT_FOUND = 0xC92044FA;

struct Held {
    Handle handle;
    int kind;
    char name[NAME_BYTES];
};

// Zero is an unlocked LightLock to libctru
LightLock heldLock;
Held held[HELD_SLOTS];
int heldNow[PORT_FS_KINDS];
int heldMost[PORT_FS_KINDS];
// Held objects past the table's room
int untracked;
// One report at a time: shared buffers
LightLock reportLock;
char names[HELD_SLOTS * (NAME_BYTES + 8)];
Handle probeHandles[PROBE_MAX];
// Process start, for the time up
const u64 processStart = svcGetSystemTick();

// Counts taken with the names
struct Counts {
    int now[PORT_FS_KINDS];
    int most[PORT_FS_KINDS];
    int untracked;
};

// The last part of an FS path, in ASCII
// - other characters as '?'; the root as "/"
void PathName(const FS_Path &path, char *name, size_t size)
{
    char text[PATH_BYTES];
    size_t used = 0;
    // libctru's short enum: bytes 1 to 3 are padding
    unsigned type = *(const u8 *)&path.type;
    if (path.data && type == PATH_UTF16) {
        const u16 *wide = (const u16 *)path.data;
        for (size_t i = 0; i < path.size / 2 && wide[i] && used + 1 < sizeof(text); i++)
            text[used++] = wide[i] < 0x80 ? (char)wide[i] : '?';
    } else if (path.data && type == PATH_ASCII) {
        const char *ascii = (const char *)path.data;
        for (size_t i = 0; i < path.size && ascii[i] && used + 1 < sizeof(text); i++)
            text[used++] = ascii[i];
    }
    while (used && (text[used - 1] == '/' || text[used - 1] == '\\'))
        used--;
    text[used] = '\0';
    size_t start = used;
    while (start && text[start - 1] != '/' && text[start - 1] != '\\')
        start--;
    snprintf(name, size, "%s", text[start] ? text + start : "/");
}

bool Alike(const Held &a, const Held &b)
{
    return a.handle && b.handle && a.kind == b.kind && strcmp(a.name, b.name) == 0;
}

// Held names into names, with the counts
// - alike ones once, as NAME*N; directories end in "/"
void TakeNames(Counts &counts)
{
    LightLock_Lock(&heldLock);
    size_t used = 0;
    names[0] = '\0';
    for (int i = 0; i < HELD_SLOTS; i++) {
        if (!held[i].handle)
            continue;
        bool seen = false;
        for (int j = 0; j < i && !seen; j++)
            seen = Alike(held[j], held[i]);
        if (seen)
            continue;
        int alike = 1;
        for (int j = i + 1; j < HELD_SLOTS; j++)
            alike += Alike(held[j], held[i]) ? 1 : 0;
        char count[16] = "";
        if (alike > 1)
            snprintf(count, sizeof(count), "*%d", alike);
        int written = snprintf(names + used, sizeof(names) - used, "%s%s%s%s", used ? " " : "", held[i].name,
                               held[i].kind == PORT_FS_DIRECTORY ? "/" : "", count);
        if (written < 0 || (size_t)written >= sizeof(names) - used)
            break;
        used += (size_t)written;
    }
    for (int k = 0; k < PORT_FS_KINDS; k++) {
        counts.now[k] = heldNow[k];
        counts.most[k] = heldMost[k];
    }
    counts.untracked = untracked;
    LightLock_Unlock(&heldLock);
}

// One line's end: a space, NAMES_LINE at most
size_t LineEnd(size_t start, size_t length)
{
    if (length - start <= NAMES_LINE)
        return length;
    size_t end = start + NAMES_LINE;
    while (end > start && names[end] != ' ')
        end--;
    return end > start ? end : start + NAMES_LINE;
}

size_t NextStart(size_t end)
{
    return names[end] == ' ' ? end + 1 : end;
}

// The names as "held I/N: ..." lines
void WriteNames(void (*write)(const char *, const char *))
{
    size_t length = strlen(names);
    if (!length) {
        write("fs objects", "held 1/1: none");
        return;
    }
    int lines = 0;
    for (size_t start = 0; start < length; lines++)
        start = NextStart(LineEnd(start, length));
    int line = 0;
    for (size_t start = 0; start < length; start = NextStart(LineEnd(start, length))) {
        char detail[NAMES_LINE + 32];
        size_t end = LineEnd(start, length);
        snprintf(detail, sizeof(detail), "held %d/%d: %.*s", ++line, lines, (int)(end - start), names + start);
        write("fs objects", detail);
    }
}

// The result's fields, as libctru splits them
void Decode(char *text, size_t size, Result result)
{
    u32 value = (u32)result;
    snprintf(text, size, "result=0x%08lx level=%lu summary=%lu module=%lu description=%lu", (unsigned long)value,
             (unsigned long)R_LEVEL(value), (unsigned long)R_SUMMARY(value), (unsigned long)R_MODULE(value),
             (unsigned long)R_DESCRIPTION(value));
}

}  // namespace

void PortFsOpened(int kind, Handle handle, const FS_Path &path)
{
    if (kind < 0 || kind >= PORT_FS_KINDS)
        return;
    char name[NAME_BYTES];
    PathName(path, name, sizeof(name));
    LightLock_Lock(&heldLock);
    if (++heldNow[kind] > heldMost[kind])
        heldMost[kind] = heldNow[kind];
    int slot = 0;
    while (slot < HELD_SLOTS && held[slot].handle)
        slot++;
    if (slot < HELD_SLOTS) {
        held[slot].handle = handle;
        held[slot].kind = kind;
        memcpy(held[slot].name, name, sizeof(name));
    } else
        untracked++;
    LightLock_Unlock(&heldLock);
}

void PortFsClosing(int kind, Handle handle)
{
    if (kind < 0 || kind >= PORT_FS_KINDS)
        return;
    LightLock_Lock(&heldLock);
    int slot = 0;
    while (slot < HELD_SLOTS && !(held[slot].handle == handle && held[slot].kind == kind))
        slot++;
    if (slot < HELD_SLOTS) {
        held[slot].handle = 0;
        heldNow[kind]--;
    } else if (untracked && heldNow[kind] > 0) {
        // One past the table's room closed
        untracked--;
        heldNow[kind]--;
    }
    LightLock_Unlock(&heldLock);
}

void PortFsRefused(int kind, Result result, const FS_Path &path)
{
    u32 value = (u32)result;
    if (kind < 0 || kind >= PORT_FS_KINDS || R_SUMMARY(value) == RS_NOTFOUND || value == PATH_NOT_FOUND ||
        PortDiagHeldHere())
        return;
    char name[NAME_BYTES];
    PathName(path, name, sizeof(name));
    unsigned long tenths = (unsigned long)((svcGetSystemTick() - processStart) * 10 / SYSCLOCK_ARM11);
    bool onMain = threadGetCurrent() == NULL;
    // Port threads differ by priority
    s32 priority = -1;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    LightLock_Lock(&reportLock);
    Counts counts;
    TakeNames(counts);
    char decoded[96];
    Decode(decoded, sizeof(decoded), result);
    char detail[320];
    snprintf(detail, sizeof(detail),
             "refused %s %s name=%s thread=%s prio=0x%lx up=%lu.%lus files=%d/%d dirs=%d/%d untracked=%d",
             KIND_NAMES[kind], decoded, name, onMain ? "main" : "other", (unsigned long)priority, tenths / 10,
             tenths % 10, counts.now[PORT_FS_FILE], counts.most[PORT_FS_FILE], counts.now[PORT_FS_DIRECTORY],
             counts.most[PORT_FS_DIRECTORY], counts.untracked);
    PortDiagEventNow("fs objects", detail);
    WriteNames(PortDiagEventNow);
    LightLock_Unlock(&reportLock);
}

void PortFsReport(const char *when)
{
    LightLock_Lock(&reportLock);
    Counts counts;
    TakeNames(counts);
    char detail[160];
    snprintf(detail, sizeof(detail), "%s files=%d/%d dirs=%d/%d untracked=%d", when, counts.now[PORT_FS_FILE],
             counts.most[PORT_FS_FILE], counts.now[PORT_FS_DIRECTORY], counts.most[PORT_FS_DIRECTORY],
             counts.untracked);
    PortDiagReport("fs objects", detail);
    WriteNames(PortDiagReport);
    LightLock_Unlock(&reportLock);
}

// task-8.63: superseded, unlogged 128-open probe
// void PortFsProbe()
// {
//     FS_Archive archive = 0;
//     Result result = FSUSER_OpenArchive(&archive, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""));
//     bool archiveOpen = R_SUCCEEDED(result);
//     int opened = 0;
//     if (archiveOpen) {
//         FS_Path path = fsMakePath(PATH_ASCII, PROBE_PATH);
//         while (opened < PROBE_MAX) {
//             Handle handle = 0;
//             result = __real_FSUSER_OpenFile(&handle, archive, path, FS_OPEN_READ, 0);
//             if (R_FAILED(result))
//                 break;
//             probeHandles[opened++] = handle;
//         }
//     }
//     LightLock_Lock(&heldLock);
//     int files = heldNow[PORT_FS_FILE];
//     int filesMost = heldMost[PORT_FS_FILE];
//     int dirs = heldNow[PORT_FS_DIRECTORY];
//     int dirsMost = heldMost[PORT_FS_DIRECTORY];
//     LightLock_Unlock(&heldLock);
//     for (int i = 0; i < opened; i++)
//         __real_FSFILE_Close(probeHandles[i]);
//     if (archiveOpen)
//         FSUSER_CloseArchive(archive);
//     char decoded[96];
//     Decode(decoded, sizeof(decoded), R_FAILED(result) ? result : 0);
//     char detail[256];
//     snprintf(detail, sizeof(detail), "probe held=%d/%d %s stage=%s game files=%d/%d dirs=%d/%d name=main.scm",
//              opened, PROBE_MAX, decoded, archiveOpen ? "file" : "archive", files, filesMost, dirs, dirsMost);
//     PortDiagEvent("fs objects", detail);
// }

void PortFsProbe(int limit)
{
    FS_Archive archive = 0;
    char progress[96];
    snprintf(progress, sizeof(progress), "probe call archive limit=%d", limit);
    PortDiagEventNow("fs objects", progress);
    Result result = FSUSER_OpenArchive(&archive, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""));
    bool archiveOpen = R_SUCCEEDED(result);
    int opened = 0;
    if (archiveOpen) {
        FS_Path path = fsMakePath(PATH_ASCII, PROBE_PATH);
        while (opened < limit) {
            snprintf(progress, sizeof(progress), "probe call open=%d/%d", opened + 1, limit);
            PortDiagEventNow("fs objects", progress);
            Handle handle = 0;
            result = __real_FSUSER_OpenFile(&handle, archive, path, FS_OPEN_READ, 0);
            if (R_FAILED(result))
                break;
            probeHandles[opened++] = handle;
        }
    }
    // The game's, while the probe held its own
    LightLock_Lock(&heldLock);
    int files = heldNow[PORT_FS_FILE];
    int filesMost = heldMost[PORT_FS_FILE];
    int dirs = heldNow[PORT_FS_DIRECTORY];
    int dirsMost = heldMost[PORT_FS_DIRECTORY];
    LightLock_Unlock(&heldLock);
    for (int i = 0; i < opened; i++)
        __real_FSFILE_Close(probeHandles[i]);
    if (archiveOpen)
        FSUSER_CloseArchive(archive);
    char decoded[96];
    Decode(decoded, sizeof(decoded), R_FAILED(result) ? result : 0);
    char detail[256];
    snprintf(detail, sizeof(detail), "probe held=%d/%d %s stage=%s game files=%d/%d dirs=%d/%d name=main.scm",
             opened, limit, decoded, archiveOpen ? "file" : "archive", files, filesMost, dirs, dirsMost);
    PortDiagEventNow("fs objects", detail);
}

#endif
