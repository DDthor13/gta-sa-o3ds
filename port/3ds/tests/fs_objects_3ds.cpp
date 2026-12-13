#include "fs_objects_3ds.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

// Host tests for tracking held file system objects, refusals, and probe
namespace {

int failures;
u64 now;
Thread current;
bool heldHere;
// Lines: "E " events, "N " written at once, "R " reports
std::vector<std::string> lines;
// Probe opens refused from this count on; -1 never
int refuseAfter = -1;
int probeOpens;
int probeCloses;
int archiveCalls;
int archiveCloses;
Result archiveResult;
Handle nextHandle = 0x1000;
const Result OUT_OF_RESOURCE = (Result)0xD860466C;
const Result NOT_FOUND = (Result)0xC8804478;
const Result PATH_NOT_FOUND = (Result)0xC92044FA;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

void Add(const char *kind, const char *event, const char *detail)
{
    lines.push_back(std::string(kind) + event + ": " + detail);
}

// A UTF-16 path as libctru's sdmc device sends it
struct WidePath {
    u16 text[256];
    FS_Path path;
    explicit WidePath(const char *ascii)
    {
        size_t length = strlen(ascii);
        for (size_t i = 0; i <= length; i++)
            text[i] = (u16)(unsigned char)ascii[i];
        // Padding as libctru may leave it
        memset(&path.type, 0xa5, sizeof(path.type));
        *(u8 *)&path.type = PATH_UTF16;
        path.size = (u32)((length + 1) * 2);
        path.data = text;
    }
};

FS_Path Ascii(const char *text)
{
    FS_Path path;
    path.type = PATH_ASCII;
    path.size = (u32)strlen(text) + 1;
    path.data = text;
    return path;
}

bool Has(size_t index, const char *text)
{
    return index < lines.size() && lines[index].find(text) != std::string::npos;
}

size_t CountHaving(const char *text)
{
    size_t count = 0;
    for (size_t i = 0; i < lines.size(); i++)
        count += lines[i].find(text) != std::string::npos ? 1 : 0;
    return count;
}

}  // namespace

void PortDiagEvent(const char *event, const char *detail)
{
    Add("E ", event, detail ? detail : "");
}

void PortDiagEventNow(const char *event, const char *detail)
{
    Add("N ", event, detail);
}

void PortDiagReport(const char *event, const char *detail)
{
    Add("R ", event, detail);
}

bool PortDiagHeldHere()
{
    return heldHere;
}

extern "C" {
void LightLock_Init(LightLock *lock)
{
    *lock = 1;
}
void LightLock_Lock(LightLock *lock)
{
    *lock = -1;
}
void LightLock_Unlock(LightLock *lock)
{
    *lock = 1;
}
u64 svcGetSystemTick()
{
    return now;
}
Result svcGetThreadPriority(s32 *out, Handle handle)
{
    *out = handle == CUR_THREAD_HANDLE ? (current ? 0x2f : 0x30) : 0;
    return 0;
}
Thread threadGetCurrent()
{
    return current;
}
FS_Path fsMakePath(FS_PathType type, const void *path)
{
    FS_Path made;
    made.type = type;
    made.size = (u32)strlen((const char *)path) + 1;
    made.data = path;
    return made;
}
Result FSUSER_OpenArchive(FS_Archive *archive, FS_ArchiveID, FS_Path)
{
    archiveCalls++;
    *archive = 7;
    return archiveResult;
}
Result FSUSER_CloseArchive(FS_Archive)
{
    archiveCloses++;
    return 0;
}
Result __real_FSUSER_OpenFile(Handle *out, FS_Archive archive, FS_Path path, u32, u32)
{
    if (archive != 7 || path.type != PATH_ASCII || strcmp((const char *)path.data, "/3ds/gtasa/data/script/main.scm"))
        return NOT_FOUND;
    if (refuseAfter >= 0 && probeOpens >= refuseAfter)
        return OUT_OF_RESOURCE;
    probeOpens++;
    *out = nextHandle++;
    return 0;
}
Result __real_FSFILE_Close(Handle)
{
    probeCloses++;
    return 0;
}
}

// Names, counts and the report at player control
static void CheckHeld()
{
    WidePath main("/3ds/gtasa/data/script/main.scm");
    WidePath log("/3ds/gtasa/user/headless.log");
    WidePath bank("/3ds/gtasa/audio/SFX/FEET");
    WidePath user("/3ds/gtasa/user/");
    WidePath root("/");
    PortFsOpened(PORT_FS_FILE, 0x10, log.path);
    PortFsOpened(PORT_FS_FILE, 0x11, main.path);
    PortFsOpened(PORT_FS_FILE, 0x12, bank.path);
    PortFsOpened(PORT_FS_FILE, 0x13, bank.path);
    PortFsOpened(PORT_FS_DIRECTORY, 0x14, user.path);
    PortFsOpened(PORT_FS_DIRECTORY, 0x15, root.path);
    PortFsClosing(PORT_FS_FILE, 0x11);
    PortFsClosing(PORT_FS_DIRECTORY, 0x15);
    // A handle never opened here: no change
    PortFsClosing(PORT_FS_FILE, 0x99);
    lines.clear();
    PortFsReport("control");
    CHECK(lines.size() == 2);
    CHECK(Has(0, "R fs objects: control files=3/4 dirs=1/2 untracked=0"));
    CHECK(Has(1, "R fs objects: held 1/1: headless.log FEET*2 user/"));
    CHECK(!Has(1, "main.scm"));

    // ASCII paths with backslashes; the root as "/"
    // - gta.dat takes the slot main.scm left
    PortFsOpened(PORT_FS_FILE, 0x16, Ascii("data\\gta.dat"));
    PortFsOpened(PORT_FS_DIRECTORY, 0x17, root.path);
    lines.clear();
    PortFsReport("control");
    CHECK(Has(1, "held 1/1: headless.log gta.dat FEET*2 user/ //"));
    PortFsClosing(PORT_FS_FILE, 0x16);
    PortFsClosing(PORT_FS_DIRECTORY, 0x17);
    PortFsClosing(PORT_FS_FILE, 0x10);
    PortFsClosing(PORT_FS_FILE, 0x12);
    PortFsClosing(PORT_FS_FILE, 0x13);
    PortFsClosing(PORT_FS_DIRECTORY, 0x14);
    lines.clear();
    PortFsReport("control");
    CHECK(Has(0, "control files=0/4 dirs=0/2 untracked=0"));
    CHECK(Has(1, "held 1/1: none"));
}

// A refusal's line: decoded, thread, time up, names
static void CheckRefused()
{
    WidePath main("/3ds/gtasa/data/script/main.scm");
    WidePath image("/3ds/gtasa/models/gta3.img");
    PortFsOpened(PORT_FS_FILE, 0x20, image.path);
    lines.clear();
    // "Not found": the game probes for files
    PortFsRefused(PORT_FS_FILE, NOT_FOUND, main.path);
    PortFsRefused(PORT_FS_FILE, PATH_NOT_FOUND, main.path);
    CHECK(lines.empty());
    // The log's own open: its lock is held
    heldHere = true;
    PortFsRefused(PORT_FS_FILE, OUT_OF_RESOURCE, main.path);
    heldHere = false;
    CHECK(lines.empty());
    now = SYSCLOCK_ARM11 * 3245ULL / 100;
    PortFsRefused(PORT_FS_FILE, OUT_OF_RESOURCE, main.path);
    CHECK(lines.size() == 2);
    CHECK(Has(0, "N fs objects: refused file result=0xd860466c level=27 summary=3 module=17 description=620 "
                 "name=main.scm thread=main prio=0x30 up=32.4s files=1/4 dirs=0/2 untracked=0"));
    CHECK(Has(1, "N fs objects: held 1/1: gta3.img"));
    // Another thread, a directory
    current = (Thread)&lines;
    lines.clear();
    PortFsRefused(PORT_FS_DIRECTORY, OUT_OF_RESOURCE, Ascii("/3ds/gtasa/user/"));
    current = NULL;
    CHECK(Has(0, "refused directory result=0xd860466c"));
    CHECK(Has(0, "name=user thread=other prio=0x2f"));
    PortFsClosing(PORT_FS_FILE, 0x20);
    now = 0;
}

// Past the table's room: counted, closed back to zero
static void CheckUntracked()
{
    WidePath bank("/3ds/gtasa/audio/SFX/GENRL");
    const int OPENS = 100;
    for (int i = 0; i < OPENS; i++)
        PortFsOpened(PORT_FS_FILE, (Handle)(0x100 + i), bank.path);
    lines.clear();
    PortFsReport("control");
    CHECK(Has(0, "control files=100/100 dirs=0/2 untracked=4"));
    CHECK(Has(1, "held 1/1: GENRL*96"));
    for (int i = 0; i < OPENS; i++)
        PortFsClosing(PORT_FS_FILE, (Handle)(0x100 + i));
    lines.clear();
    PortFsReport("control");
    CHECK(Has(0, "control files=0/100 dirs=0/2 untracked=0"));
}

// Many names: lines of at most 280 names' bytes
static void CheckLongList()
{
    char path[64];
    std::vector<WidePath *> paths;
    for (int i = 0; i < 40; i++) {
        snprintf(path, sizeof(path), "/3ds/gtasa/user/file-number-%02d.dat", i);
        paths.push_back(new WidePath(path));
        PortFsOpened(PORT_FS_FILE, (Handle)(0x300 + i), paths.back()->path);
    }
    lines.clear();
    PortFsReport("control");
    CHECK(lines.size() == 4);
    CHECK(Has(1, "held 1/3: file-number-00.dat "));
    CHECK(Has(3, "held 3/3: "));
    CHECK(Has(3, " file-number-39.dat"));
    size_t named = 0;
    for (size_t i = 1; i < lines.size(); i++) {
        size_t colon = lines[i].find("held ");
        size_t start = lines[i].find(": ", colon) + 2;
        CHECK(lines[i].size() - start <= 280);
        for (size_t at = lines[i].find("file-number-", start); at != std::string::npos;
             at = lines[i].find("file-number-", at + 1))
            named++;
        CHECK(lines[i][lines[i].size() - 1] != ' ');
    }
    CHECK(named == 40);
    for (int i = 0; i < 40; i++) {
        PortFsClosing(PORT_FS_FILE, (Handle)(0x300 + i));
        delete paths[i];
    }
}

void ResetProbe()
{
    refuseAfter = -1;
    probeOpens = probeCloses = 0;
    archiveCalls = archiveCloses = 0;
    archiveResult = 0;
    lines.clear();
}

// Bounded progress, refusal and cleanup
static void CheckProbe()
{
    WidePath log("/3ds/gtasa/user/headless.log");
    PortFsOpened(PORT_FS_FILE, 0x40, log.path);
    ResetProbe();
    PortFsProbe(3);
    CHECK(probeOpens == 3 && probeCloses == 3 && archiveCalls == 1 && archiveCloses == 1);
    CHECK(lines.size() == 5);
    CHECK(Has(0, "N fs objects: probe call archive limit=3"));
    CHECK(Has(1, "N fs objects: probe call open=1/3"));
    CHECK(Has(2, "N fs objects: probe call open=2/3"));
    CHECK(Has(3, "N fs objects: probe call open=3/3"));
    CHECK(Has(4, "N fs objects: probe held=3/3 result=0x00000000"));
    ResetProbe();
    refuseAfter = 2;
    PortFsProbe(4);
    CHECK(probeOpens == 2 && probeCloses == 2 && archiveCalls == 1 && archiveCloses == 1);
    CHECK(lines.size() == 5);
    CHECK(Has(0, "N fs objects: probe call archive limit=4"));
    CHECK(Has(3, "N fs objects: probe call open=3/4"));
    CHECK(Has(4, "N fs objects: probe held=2/4 result=0xd860466c level=27 summary=3 module=17 description=620 "
                 "stage=file game files=1/100 dirs=0/2 name=main.scm"));
    ResetProbe();
    PortFsProbe();
    CHECK(probeOpens == 24 && probeCloses == 24 && archiveCalls == 1 && archiveCloses == 1);
    CHECK(lines.size() == 26);
    CHECK(Has(0, "N fs objects: probe call archive limit=24"));
    CHECK(Has(24, "N fs objects: probe call open=24/24"));
    CHECK(Has(25, "N fs objects: probe held=24/24 result=0x00000000"));
    ResetProbe();
    archiveResult = OUT_OF_RESOURCE;
    PortFsProbe(1);
    CHECK(probeOpens == 0 && probeCloses == 0 && archiveCalls == 1 && archiveCloses == 0);
    CHECK(lines.size() == 2);
    CHECK(Has(0, "N fs objects: probe call archive limit=1"));
    CHECK(Has(1, "N fs objects: probe held=0/1 result=0xd860466c"));
    CHECK(Has(1, "stage=archive"));
    // The game's table is untouched by the probe
    lines.clear();
    PortFsReport("control");
    CHECK(Has(0, "control files=1/100"));
    CHECK(CountHaving("main.scm") == 0);
    PortFsClosing(PORT_FS_FILE, 0x40);
}

int main()
{
    CheckHeld();
    CheckRefused();
    CheckUntracked();
    CheckLongList();
    CheckProbe();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
