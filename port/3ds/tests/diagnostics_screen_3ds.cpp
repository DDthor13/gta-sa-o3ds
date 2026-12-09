#include "diagnostics_screen_3ds.h"

#include <3ds.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "diagnostics_3ds.h"

// task-8.10: pages drawn into the framebuffer
// - a test font encodes each character in its glyph
// - the checks decode the pixels back into text
namespace {

int failures;
int initCount;
bool gfxReady;
u64 hostNow;
PrintConsole console;
u8 testFont[256 * 8];
u16 bottomFrame[240 * 320];
GSPGPU_FramebufferFormat bottomFormat = GSP_RGB565_OES;
int flushCount;
int presentCount;
int presentWithoutFlush;
int topCalls;
int hasStereoCalls;
bool flushPending;
u32 lastFlushSize;
const void *lastFlushAddress;
int lockDepth;
int reportsUnderLock;
u8 batteryLevel = 4;
u8 batteryCharging = 1;
// Log lines the screen wrote
char reports[80][96];
int reportCount;
char lastEvent[96];

// Decoded screen: 15 rows of 40 cells
char text[15][41];
u16 foreground[15][40];
u16 background[15][40];
// Bars per row: filled pixels, peak mark, colour
int barFill[15];
int barPeak[15];
u16 barColor[15];

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

#define RGB565(r, g, b) (u16)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
const u16 WHITE = RGB565(255, 255, 255);
const u16 DIM = RGB565(130, 130, 130);
const u16 GOOD = RGB565(40, 220, 40);
const u16 WARN = RGB565(255, 210, 0);
const u16 BAD = RGB565(255, 60, 60);
const u16 HEAD_BACK = RGB565(0, 40, 110);
const u16 HEAD_GOOD = RGB565(80, 255, 80);
const u16 HEAD_BAD_BACK = RGB565(200, 0, 0);
const u16 BAR_EMPTY = RGB565(56, 56, 56);
const u16 BAR_PEAK = WHITE;
const u16 POISON = 0x1234;

// Glyph rows: all set, all clear, the code, its inverse
void MakeFont()
{
    for (int c = 0; c < 256; c++) {
        testFont[c * 8 + 0] = 0xff;
        testFont[c * 8 + 1] = 0x00;
        testFont[c * 8 + 2] = (u8)c;
        testFont[c * 8 + 3] = (u8)~c;
    }
    console.font.gfx = testFont;
    console.font.numChars = 128;
}

// Screen pixel; the framebuffer is column-major
u16 Pixel(int x, int y)
{
    return bottomFrame[x * 240 + (239 - y)];
}

void Decode()
{
    for (int row = 0; row < 15; row++) {
        barFill[row] = 0;
        barPeak[row] = -1;
        barColor[row] = 0;
        for (int column = 0; column < 40; column++) {
            int x = column * 8, y = row * 16;
            u16 fg = Pixel(x, y), bg = Pixel(x, y + 2);
            foreground[row][column] = fg;
            background[row][column] = bg;
            // Glyph row 4 is clear: else a bar
            if (Pixel(x, y + 8) != bg) {
                text[row][column] = ' ';
                for (int dx = 0; dx < 8; dx++) {
                    u16 color = Pixel(x + dx, y + 8);
                    if (color == BAR_PEAK && barPeak[row] < 0)
                        barPeak[row] = column * 8 + dx;
                    else if (color != BAR_EMPTY && color != BAR_PEAK) {
                        barFill[row]++;
                        barColor[row] = color;
                    }
                }
                continue;
            }
            u8 code = 0;
            for (int dx = 0; dx < 8; dx++)
                if (Pixel(x + dx, y + 4) == fg)
                    code |= (u8)(0x80 >> dx);
            text[row][column] = (char)code;
        }
        text[row][40] = '\0';
    }
}

bool Contains(const char *value)
{
    Decode();
    for (int row = 0; row < 15; row++)
        if (strstr(text[row], value))
            return true;
    return false;
}

// Row text without trailing spaces
const char *Row(int row)
{
    static char trimmed[41];
    Decode();
    memcpy(trimmed, text[row], 41);
    for (int i = 39; i >= 0 && trimmed[i] == ' '; i--)
        trimmed[i] = '\0';
    return trimmed;
}

bool RowIs(int row, const char *expected)
{
    const char *actual = Row(row);
    if (strcmp(actual, expected) == 0)
        return true;
    printf("row %d: \"%s\"\n   expected \"%s\"\n", row, actual, expected);
    return false;
}

// Foreground of the first cell of a text
u16 ColorOf(int row, const char *value)
{
    Decode();
    const char *found = strstr(text[row], value);
    return found ? foreground[row][found - text[row]] : 0;
}

void Poison()
{
    for (int i = 0; i < 240 * 320; i++)
        bottomFrame[i] = POISON;
}

bool Poisoned(int row)
{
    return Pixel(0, row * 16 + 1) == POISON;
}

// Frames every interval ms until a time
void RunFrames(u64 until, u64 interval)
{
    while (hostNow + interval <= until) {
        hostNow += interval;
        PortDiagScreenFrame(0);
    }
}

// Frames of 34 ms for a time past one refresh
void Advance(u64 ms)
{
    RunFrames(hostNow + ms, 34);
}

void Touch(int column, int row)
{
    PortDiagScreenTouch(column * 8 + 4, row * 16 + 8);
    Decode();
}

// Meter row: name, amount ending at 35, percent at 40
const char *MeterRow(const char *name, const char *amount, const char *percent)
{
    static char row[41];
    memset(row, ' ', 40);
    row[40] = '\0';
    memcpy(row, name, strlen(name));
    memcpy(row + 35 - strlen(amount), amount, strlen(amount));
    memcpy(row + 40 - strlen(percent), percent, strlen(percent));
    return row;
}

// Header row: left text, marker at the end
const char *HeaderRow(const char *left, const char *right)
{
    static char row[41];
    memset(row, ' ', 40);
    row[40] = '\0';
    memcpy(row, left, strlen(left));
    memcpy(row + 40 - strlen(right), right, strlen(right));
    for (int i = 39; i >= 0 && row[i] == ' '; i--)
        row[i] = '\0';
    return row;
}

bool Reported(const char *line)
{
    for (int i = 0; i < reportCount; i++)
        if (strcmp(reports[i], line) == 0)
            return true;
    printf("not logged: \"%s\"\n", line);
    return false;
}

}  // namespace

extern "C" u64 osGetTime() { return hostNow; }
extern "C" u64 svcGetSystemTick() { return hostNow; }
unsigned long long PortNanoseconds() { return hostNow * 1000000; }
extern "C" void LightLock_Init(LightLock *) {}
extern "C" void LightLock_Lock(LightLock *) { lockDepth++; }
extern "C" void LightLock_Unlock(LightLock *) { lockDepth--; }

extern "C" void gfxInitDefault() { gfxReady = true; }

extern "C" u8 *gfxGetFramebuffer(gfxScreen_t screen, gfx3dSide_t, u16 *width, u16 *height)
{
    CHECK(screen == GFX_BOTTOM);
    *width = 240;
    *height = 320;
    return (u8 *)bottomFrame;
}

extern "C" GSPGPU_FramebufferFormat gfxGetScreenFormat(gfxScreen_t screen)
{
    CHECK(screen == GFX_BOTTOM);
    return bottomFormat;
}

extern "C" u32 gspGetBytesPerPixel(GSPGPU_FramebufferFormat format) { return format == GSP_RGB565_OES ? 2 : 3; }

extern "C" Result GSPGPU_FlushDataCache(const void *address, u32 size)
{
    flushCount++;
    flushPending = true;
    lastFlushAddress = address;
    lastFlushSize = size;
    return 0;
}

extern "C" void gfxScreenSwapBuffers(gfxScreen_t screen, bool hasStereo)
{
    presentCount++;
    if (screen != GFX_BOTTOM)
        topCalls++;
    if (hasStereo)
        hasStereoCalls++;
    if (!flushPending)
        presentWithoutFlush++;
    flushPending = false;
}

// consoleInit clears the screen to black
extern "C" PrintConsole *consoleInit(gfxScreen_t, PrintConsole *)
{
    CHECK(gfxReady);
    initCount++;
    memset(bottomFrame, 0, sizeof(bottomFrame));
    return &console;
}

extern "C" int consoleClear() { return 0; }
extern "C" int iprintf(const char *, ...) { return 0; }
extern "C" PrintConsole *consoleGetDefault() { return &console; }
extern "C" Result ptmuInit() { return 0; }

extern "C" Result PTMU_GetBatteryLevel(u8 *out)
{
    *out = batteryLevel;
    return 0;
}

extern "C" Result PTMU_GetBatteryChargeState(u8 *out)
{
    *out = batteryCharging;
    return 0;
}

void PortDiagReport(const char *event, const char *detail)
{
    if (lockDepth)
        reportsUnderLock++;
    if (reportCount < 80)
        snprintf(reports[reportCount++], sizeof(reports[0]), "%s: %s", event, detail);
}

void PortDiagEvent(const char *event, const char *detail)
{
    if (lockDepth)
        reportsUnderLock++;
    snprintf(lastEvent, sizeof(lastEvent), "%s: %s", event, detail ? detail : "");
}

void PortDiagFailure(const char *, const char *, int) {}

namespace {

const long long MIB = 1024 * 1024;

// Start: header, every page n/a, one present
void CheckStartup()
{
    PortDiagScreenInit();
    CHECK(initCount == 1);
    CHECK(flushCount == 1 && presentCount == 1);
    CHECK(lastFlushAddress == bottomFrame && lastFlushSize == 240 * 320 * 2);
    CHECK(RowIs(0, HeaderRow("FPS n/a", "OK")));
    CHECK(RowIs(1, HeaderRow("build n/a        startup", "0:00")));
    CHECK(RowIs(2, "no events"));
    CHECK(background[0][0] == HEAD_BACK && background[2][39] == HEAD_BACK);
    CHECK(ColorOf(0, "OK") == HEAD_GOOD);
    CHECK(RowIs(3, "mix    n/a"));
    CHECK(ColorOf(3, "n/a") == DIM);
    CHECK(RowIs(4, "cd     n/a"));
    CHECK(RowIs(5, "ogg    n/a"));
    CHECK(RowIs(6, "main   n/a"));
    CHECK(RowIs(7, "gpu    n/a"));
    CHECK(RowIs(8, "heap   n/a"));
    CHECK(RowIs(9, "linear n/a"));
    CHECK(RowIs(10, "vram   n/a"));
    CHECK(RowIs(11, "tex    n/a"));
    CHECK(RowIs(12, "model  n/a"));
    CHECK(RowIs(13, "gx buf n/a"));
    CHECK(RowIs(14, " LOAD  FRAME  STREAM  EVENTS  SETUP  LOG"));
    // Selected tab inverted
    CHECK(background[14][1] == WHITE && background[14][7] != WHITE);
    CHECK(topCalls == 0 && hasStereoCalls == 0 && presentWithoutFlush == 0);
}

// Frame rate over 1 s and 10 s, longest frame
void CheckHeader()
{
    PortDiagScreenState("GS_INIT_ONCE");
    hostNow = 500;
    PortDiagScreenFrame(0);
    // A throttled call neither flushes nor presents
    CHECK(flushCount == 1 && presentCount == 1);
    RunFrames(2100, 40);
    CHECK(RowIs(0, HeaderRow("FPS 25.0  10s 25.0  MAX 40 ms", "OK")));
    CHECK(ColorOf(0, "25.0") == RGB565(255, 220, 0));
    CHECK(RowIs(1, HeaderRow("build n/a        INIT_ONCE", "0:02")));
    CHECK(RowIs(2, "2s ago state INIT_ONCE"));
    // One 250 ms frame, then 50 ms frames
    hostNow += 250;
    PortDiagScreenFrame(0);
    RunFrames(3700, 50);
    // 17 frames in 1030 ms; 55 in 2550 ms
    CHECK(RowIs(0, HeaderRow("FPS 16.5  10s 21.5  MAX 250 ms", "OK")));
    CHECK(ColorOf(0, "250") == WHITE && ColorOf(0, "16.5") == WHITE);
    CHECK(background[0][4] == HEAD_BAD_BACK && background[0][14] == HEAD_BACK);
    CHECK(ColorOf(0, "21.5") == RGB565(255, 220, 0));
    // Ten seconds on: the slow second has left
    RunFrames(15000, 34);
    CHECK(RowIs(0, HeaderRow("FPS 29.4  10s 29.4  MAX 34 ms", "OK")));
    CHECK(ColorOf(0, "29.4") == HEAD_GOOD);
}

// Load page: bars against capacity, peaks, colours
void CheckLoad()
{
    PortDiagScreenFigure(PORT_FIGURE_MAIN, 48000, 52300);
    PortDiagScreenFigure(PORT_FIGURE_MAIN, 41200, 52300);
    PortDiagScreenFigure(PORT_FIGURE_GPU, 9100, 52300);
    // task-8.9 rows: thread cores, busy percent
    PortDiagScreenThreads("cores: mix 2 cd 0 ogg -\nbusy %: mix 41.2 cd 0.4 ogg 9.9");
    PortDiagScreenFigure(PORT_FIGURE_HEAP, 36 * MIB + 8 * MIB / 10 + 1, 48 * MIB);
    PortDiagScreenFigure(PORT_FIGURE_LINEAR, 43 * MIB + 6 * MIB / 10 + 1, 60 * MIB);
    PortDiagScreenFigure(PORT_FIGURE_VRAM, 5 * MIB + MIB / 10 + 1, 6 * MIB);
    PortDiagScreenFigure(PORT_FIGURE_TEXTURE_POOL, 31 * MIB + 7 * MIB / 10 + 1, 32 * MIB);
    PortDiagScreenFigure(PORT_FIGURE_MODEL_POOL, 20 * MIB + MIB / 2, 20 * MIB);
    PortDiagScreenFigure(PORT_FIGURE_COMMANDS, 160 * 1024, 2048 * 1024);
    Advance(1100);
    CHECK(RowIs(3, MeterRow("mix c2", "412/1000 ms/s", "41%")));
    CHECK(RowIs(4, MeterRow("cd c0", "4/1000 ms/s", "0%")));
    CHECK(RowIs(5, MeterRow("ogg", "99/1000 ms/s", "9%")));
    CHECK(RowIs(6, MeterRow("main", "41.2/52.3 ms", "78%")));
    CHECK(ColorOf(6, "78%") == WARN);
    // 88 pixels from column 7; peak: two-pixel mark
    CHECK(barFill[6] == 41200 * 88 / 52300);
    CHECK(barPeak[6] == 56 + 48000 * 88 / 52300 - 2);
    CHECK(barColor[6] == WARN);
    CHECK(RowIs(7, MeterRow("gpu", "9.1/52.3 ms", "17%")));
    CHECK(ColorOf(7, "17%") == GOOD && barColor[7] == GOOD && barPeak[7] < 0);
    CHECK(RowIs(8, MeterRow("heap", "36.8/48.0 MiB", "76%")));
    CHECK(RowIs(9, MeterRow("linear", "43.6/60.0 MiB", "72%")));
    CHECK(RowIs(10, MeterRow("vram", "5.1/6.0 MiB", "85%")));
    CHECK(RowIs(11, MeterRow("tex", "31.7/32.0 MiB", "99%")));
    CHECK(ColorOf(11, "99%") == BAD && barColor[11] == BAD);
    // Over capacity: full bar, percent over 100
    CHECK(RowIs(12, MeterRow("model", "20.5/20.0 MiB", "102%")));
    CHECK(barFill[12] == 88);
    CHECK(RowIs(13, MeterRow("gx buf", "160/2048 KiB", "7%")));
}

// Frame page: parts against the 30 fps budget
void CheckFrame()
{
    PortDiagScreenNextPage();
    CHECK(RowIs(14, " LOAD  FRAME  STREAM  EVENTS  SETUP  LOG"));
    CHECK(background[14][7] == WHITE && background[14][1] != WHITE);
    CHECK(RowIs(3, "frame  n/a"));
    CHECK(RowIs(4, "game   n/a"));
    CHECK(RowIs(5, "draw   n/a"));
    CHECK(RowIs(6, "gpu wt n/a"));
    CHECK(RowIs(7, "vsync  n/a"));
    CHECK(RowIs(8, "other  n/a"));
    CHECK(RowIs(9, "draws  n/a"));
    CHECK(RowIs(10, "tris   n/a"));
    CHECK(RowIs(11, "long   n/a"));
    CHECK(RowIs(12, "stages n/a"));
    CHECK(RowIs(13, "update n/a"));
    PortDiagScreenFigure(PORT_FIGURE_FRAME, 52300, 0);
    PortDiagScreenFigure(PORT_FIGURE_GAME, 18200, 0);
    PortDiagScreenFigure(PORT_FIGURE_DRAW, 21000, 0);
    PortDiagScreenFigure(PORT_FIGURE_GPU_WAIT, 100, 0);
    PortDiagScreenFigure(PORT_FIGURE_VSYNC, 9000, 0);
    PortDiagScreenFigure(PORT_FIGURE_OTHER, 4000, 0);
    PortDiagScreenFigure(PORT_FIGURE_DRAWS, 320, 0);
    PortDiagScreenFigure(PORT_FIGURE_DRAWS_2D, 28, 0);
    PortDiagScreenFigure(PORT_FIGURE_TRIANGLES, 41234, 0);
    PortDiagScreenFigure(PORT_FIGURE_SKINNED, 2, 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_GAME, 98000, 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_DRAW, 40000, 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_GPU_WAIT, 100, 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_VSYNC, 10000, 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_OTHER, 5000, 0);
    PortDiagScreenFigure(PORT_FIGURE_LONG_FRAME, 153000, 0);
    PortDiagScreenText(PORT_TEXT_DRAW_STAGES, "node 9.1 submit 2.0 ms");
    Advance(1100);
    CHECK(RowIs(3, MeterRow("frame", "52.3/33.3 ms", "156%")));
    CHECK(ColorOf(3, "156%") == BAD && barFill[3] == 88);
    CHECK(RowIs(4, MeterRow("game", "18.2/33.3 ms", "54%")));
    CHECK(RowIs(5, MeterRow("draw", "21.0/33.3 ms", "63%")));
    CHECK(RowIs(6, MeterRow("gpu wt", "0.1/33.3 ms", "0%")));
    // One pixel shows a figure above zero
    CHECK(barFill[6] == 1);
    CHECK(RowIs(7, MeterRow("vsync", "9.0/33.3 ms", "27%")));
    CHECK(RowIs(8, MeterRow("other", "4.0/33.3 ms", "12%")));
    CHECK(RowIs(9, "draws  320 world + 28 2D per frame"));
    CHECK(RowIs(10, "tris   41.2k per frame, 2 skinned"));
    CHECK(RowIs(11, "long   153 ms: game 98, draw 40"));
    CHECK(ColorOf(11, "153") == BAD);
    CHECK(RowIs(12, "stages node 9.1 submit 2.0 ms"));
    CHECK(RowIs(13, "update n/a"));
    // Under 200 ms: no event
    CHECK(strstr(Row(2), "frame") == NULL);
    // At the 30 a second cap: on budget
    PortDiagScreenFigure(PORT_FIGURE_FRAME, 33400, 0);
    Touch(8, 14);
    CHECK(RowIs(3, MeterRow("frame", "33.4/33.3 ms", "100%")));
    CHECK(ColorOf(3, "100%") == GOOD && barColor[3] == GOOD);
    PortDiagScreenFigure(PORT_FIGURE_FRAME, 41700, 0);
    Touch(8, 14);
    CHECK(ColorOf(3, "125%") == WARN);
}

// Loading page through the tab, rates per second
void CheckStream()
{
    Touch(14, 14);
    CHECK(background[14][14] == WHITE);
    CHECK(RowIs(3, "SD     n/a"));
    CHECK(RowIs(4, "reader n/a"));
    CHECK(RowIs(5, "read   n/a"));
    CHECK(RowIs(6, "conv   n/a"));
    CHECK(RowIs(7, "queue  n/a"));
    CHECK(RowIs(8, "oldest n/a"));
    CHECK(RowIs(9, "stall  n/a"));
    CHECK(RowIs(10, "subst  n/a"));
    CHECK(RowIs(11, "alloc  n/a"));
    CHECK(RowIs(12, "log    n/a"));
    CHECK(RowIs(13, "screen n/a"));
    PortDiagScreenFigure(PORT_FIGURE_SD_KIB, 1229, 1000000);
    PortDiagScreenFigure(PORT_FIGURE_SD_READS, 38, 1000000);
    PortDiagScreenFigure(PORT_FIGURE_SD_BUSY, 480000, 2000000);
    PortDiagScreenFigure(PORT_FIGURE_SD_BUSY, 120000, 1000000);
    PortDiagScreenFigure(PORT_FIGURE_CONVERSIONS, 3, 0);
    PortDiagScreenFigure(PORT_FIGURE_QUEUE, 12, 0);
    PortDiagScreenFigure(PORT_FIGURE_OLDEST, 1200, 0);
    PortDiagScreenFigure(PORT_FIGURE_STALL, 84000, 0);
    PortDiagScreenFigure(PORT_FIGURE_SUBSTITUTED, 0, 0);
    PortDiagScreenFigure(PORT_FIGURE_REFUSED, 0, 0);
    PortDiagScreenFigure(PORT_FIGURE_LOG, 300, 1000000);
    PortDiagScreenFigure(PORT_FIGURE_SCREEN, 210, 52300);
    Advance(1100);
    CHECK(RowIs(3, "SD     1.20 MiB/s, 38 reads/s"));
    CHECK(RowIs(4, MeterRow("reader", "120/1000 ms/s", "12%")));
    // Peak per second of an earlier, longer interval
    CHECK(barPeak[4] == 56 + 240 * 88 / 1000 - 2);
    CHECK(RowIs(5, "read   3.1 ms per read"));
    CHECK(RowIs(6, "conv   3 per frame"));
    CHECK(RowIs(7, "queue  12 waiting"));
    CHECK(RowIs(8, "oldest 1.2 s waiting"));
    CHECK(RowIs(9, "stall  84.0 ms longest load"));
    CHECK(RowIs(10, "subst  0 textures, 0 KiB"));
    CHECK(RowIs(11, "alloc  0 refused"));
    CHECK(RowIs(12, "log    0.3 ms/s"));
    CHECK(RowIs(13, "screen 0.21 ms per frame"));
    // A warning alone: the marker reads WARN
    PortDiagScreenFigure(PORT_FIGURE_SUBSTITUTED, 4, 512);
    Advance(1100);
    CHECK(RowIs(0, HeaderRow("FPS 29.4  10s 29.4  MAX 34 ms", "WARN")));
    CHECK(ColorOf(0, "WARN") == RGB565(255, 220, 0));
    // A queue with a capacity is a meter
    PortDiagScreenFigure(PORT_FIGURE_QUEUE, 12, 48);
    PortDiagScreenFigure(PORT_FIGURE_REFUSED, 3, 0);
    PortDiagScreenFigure(PORT_FIGURE_SCREEN, 450, 52300);
    Advance(1100);
    CHECK(RowIs(7, MeterRow("queue", "12/48 req", "25%")));
    CHECK(RowIs(10, "subst  4 textures, 512 KiB"));
    CHECK(ColorOf(10, "4 textures") == WARN);
    CHECK(RowIs(11, "alloc  3 refused"));
    CHECK(ColorOf(11, "3 refused") == BAD);
    CHECK(RowIs(13, "screen 0.45 ms per frame"));
    CHECK(ColorOf(13, "0.45") == WARN);
}

// Events: rises, long frames, failures, the marker
void CheckEvents()
{
    // Not on the tab row: the next page
    Touch(20, 5);
    CHECK(background[14][22] == WHITE);
    CHECK(RowIs(3, "   0:19 3 heap allocations refused"));
    CHECK(ColorOf(3, "3 heap") == BAD);
    CHECK(RowIs(4, "   0:18 4 textures substituted"));
    CHECK(ColorOf(4, "4 textures") == WARN);
    CHECK(RowIs(5, "   0:00 state INIT_ONCE"));
    CHECK(ColorOf(5, "state") == WHITE);
    CHECK(RowIs(6, ""));
    // One fault so far: the marker
    CHECK(RowIs(0, HeaderRow("FPS 29.4  10s 29.4  MAX 34 ms", " !1 ")));
    CHECK(ColorOf(0, "!1") == WHITE && background[0][38] == HEAD_BAD_BACK);
    CHECK(RowIs(2, "1s ago 3 heap allocations refused"));
    CHECK(ColorOf(2, "3 heap") == WHITE && background[2][0] == HEAD_BAD_BACK);
    // The first failure is drawn at once
    // - a missing file warns, not a fault
    PortDiagScreenFailure("file open", "sdmc:/3ds/gtasa/user/GTASAsf1.b", 2);
    CHECK(RowIs(2, "0s ago file open errno=2 GTASAsf1.b"));
    CHECK(ColorOf(2, "file open") == RGB565(255, 220, 0) && background[2][0] == HEAD_BACK);
    CHECK(Contains(" !1 "));
    CHECK(RowIs(3, "   0:20 file open errno=2 GTASAsf1.b"));
    CHECK(ColorOf(3, "file open") == WARN);
    // The first fault is drawn at once too
    PortDiagScreenFailure("asset open", "models/gta3.img", 5);
    CHECK(RowIs(2, "0s ago asset open errno=5 gta3.img"));
    CHECK(Contains(" !2 "));
    CHECK(RowIs(3, "   0:20 asset open errno=5 gta3.img"));
    CHECK(ColorOf(3, "asset") == BAD);
    PortDiagScreenFigure(PORT_FIGURE_LONG_FRAME, 250000, 0);
    Advance(1100);
    CHECK(RowIs(3, "   0:20 frame 250 ms: game 98, draw 40"));
    CHECK(ColorOf(3, "frame") == WARN);
    CHECK(RowIs(4, "   0:20 asset open errno=5 gta3.img"));
    CHECK(RowIs(5, "   0:20 file open errno=2 GTASAsf1.b"));
    CHECK(RowIs(6, "   0:19 3 heap allocations refused"));
    CHECK(RowIs(7, "   0:18 4 textures substituted"));
    CHECK(RowIs(8, "   0:00 state INIT_ONCE"));
    CHECK(RowIs(2, "1s ago frame 250 ms: game 98, draw 40"));
    CHECK(background[2][0] == HEAD_BACK && ColorOf(2, "frame") == RGB565(255, 220, 0));
    // A newer ordinary event goes first for 5 s
    PortDiagScreenState("GS_PLAYING_GAME");
    Advance(1100);
    CHECK(RowIs(2, "0s ago state PLAYING_GAME"));
    CHECK(RowIs(3, "   0:21 state PLAYING_GAME"));
    Advance(5000);
    CHECK(RowIs(2, "7s ago frame 250 ms: game 98, draw 40"));
    CHECK(RowIs(1, HeaderRow("build n/a        PLAYING_GAME", "0:27")));
    // Warnings show in the marker for 60 s
    CHECK(RowIs(0, HeaderRow("FPS 29.4  10s 29.4  MAX 34 ms", " !2 ")));
}

// Settings page: texts, battery, grant lines
void CheckSetup()
{
    Touch(30, 14);
    CHECK(RowIs(3, "build  n/a"));
    CHECK(RowIs(4, "scale  n/a"));
    CHECK(RowIs(5, "flush  n/a"));
    CHECK(RowIs(6, "cores  n/a"));
    CHECK(RowIs(7, "thread mix on 2, cd on 0, ogg off"));
    CHECK(RowIs(8, "cpu    n/a"));
    CHECK(RowIs(9, "batt   4/5, charging"));
    CHECK(RowIs(10, "grant n/a"));
    CHECK(RowIs(11, ""));
    CHECK(RowIs(13, "keys   Sel+Right page, Sel+Left log"));
    PortDiagScreenText(PORT_TEXT_BUILD, "fee656a5d+");
    PortDiagScreenText(PORT_TEXT_FLUSH, "blanket, whole linear heap");
    PortDiagScreenText(PORT_TEXT_CORES, "main on 0, core 1 limit 0%");
    PortDiagScreenText(PORT_TEXT_CPU, "804 MHz, L2 on, requested");
    PortDiagScreenDrawDistance("0.700 file");
    PortDiagScreenGrant("grant 98304 of 126976 KiB (full)\nheap 36864 KiB, linear 61440 KiB\nmemtype 6, region 124928 KiB");
    CHECK(RowIs(1, HeaderRow("fee656a5d+       PLAYING_GAME", "0:27")));
    CHECK(RowIs(3, "build  fee656a5d+"));
    CHECK(RowIs(4, "scale  0.700 file"));
    CHECK(RowIs(5, "flush  blanket, whole linear heap"));
    CHECK(RowIs(6, "cores  main on 0, core 1 limit 0%"));
    CHECK(RowIs(8, "cpu    804 MHz, L2 on, requested"));
    CHECK(RowIs(10, "grant 98304 of 126976 KiB (full)"));
    CHECK(RowIs(11, "heap 36864 KiB, linear 61440 KiB"));
    CHECK(RowIs(12, "memtype 6, region 124928 KiB"));
    // Battery read every 10 s
    batteryCharging = 0;
    batteryLevel = 3;
    Advance(1100);
    CHECK(RowIs(9, "batt   4/5, charging"));
    Advance(10000);
    CHECK(RowIs(9, "batt   3/5"));
    // Back to the first page after the last
    PortDiagScreenNextPage();
    Decode();
    CHECK(background[14][1] == WHITE);
}

// Only changed rows are drawn; no change, no present
void CheckRedraw()
{
    Advance(1100);
    Poison();
    int presents = presentCount;
    PortDiagScreenGrant("grant 98304 of 126976 KiB (full)\nheap 36864 KiB, linear 61440 KiB\nmemtype 6, region 124928 KiB");
    CHECK(presentCount == presents);
    for (int row = 0; row < 15; row++)
        CHECK(Poisoned(row));
    // One second on: the clock row only
    Advance(1100);
    CHECK(presentCount == presents + 1);
    CHECK(!Poisoned(1));
    CHECK(Poisoned(0));
    for (int row = 3; row < 15; row++)
        CHECK(Poisoned(row));
    // A changed figure redraws its row only
    PortDiagScreenFigure(PORT_FIGURE_GPU, 12000, 52300);
    Advance(1100);
    CHECK(!Poisoned(7));
    CHECK(Poisoned(6) && Poisoned(8) && Poisoned(14));
    CHECK(flushCount == presentCount);
    // Reset redraws every row
    PortDiagScreenReset();
    CHECK(initCount == 2);
    for (int row = 0; row < 15; row++)
        CHECK(!Poisoned(row));
    CHECK(RowIs(7, MeterRow("gpu", "12.0/52.3 ms", "22%")));
    // Not RGB565: nothing drawn
    bottomFormat = GSP_BGR8_OES;
    Poison();
    PortDiagScreenNextPage();
    CHECK(Poisoned(14));
    bottomFormat = GSP_RGB565_OES;
    PortDiagScreenReset();
}

// The log chord: every page, written after the lock
void CheckLog()
{
    reportCount = 0;
    Touch(37, 14);
    CHECK(reportCount == 3 + 5 * 11);
    CHECK(reportsUnderLock == 0);
    CHECK(strcmp(lastEvent, "screen: pages written") == 0);
    char line[96];
    snprintf(line, sizeof(line), "screen: header: %s", HeaderRow("FPS 29.4  10s 29.4  MAX 34 ms", " !2 "));
    CHECK(Reported(line));
    snprintf(line, sizeof(line), "screen: header: %s", HeaderRow("fee656a5d+       PLAYING_GAME", "0:41"));
    CHECK(Reported(line));
    CHECK(Reported("screen: header: 21s ago frame 250 ms: game 98, draw 40"));
    snprintf(line, sizeof(line), "screen: LOAD: %s", MeterRow("mix c2", "412/1000 ms/s", "41%"));
    CHECK(Reported(line));
    snprintf(line, sizeof(line), "screen: LOAD: %s", MeterRow("heap", "36.8/48.0 MiB", "76%"));
    CHECK(Reported(line));
    CHECK(Reported("screen: FRAME: long   250 ms: game 98, draw 40"));
    CHECK(Reported("screen: STREAM: SD     1.20 MiB/s, 38 reads/s"));
    CHECK(Reported("screen: EVENTS:    0:20 frame 250 ms: game 98, draw 40"));
    CHECK(Reported("screen: SETUP: thread mix on 2, cd on 0, ogg off"));
    CHECK(Contains("0s ago pages written to the log"));
    // The chord entry point does the same
    reportCount = 0;
    PortDiagScreenLogPages();
    CHECK(reportCount == 58);
    CHECK(lockDepth == 0);
}

}  // namespace

int main()
{
    MakeFont();
    CheckStartup();
    CheckHeader();
    CheckLoad();
    CheckFrame();
    CheckStream();
    CheckEvents();
    CheckSetup();
    CheckRedraw();
    CheckLog();
    CHECK(topCalls == 0 && hasStereoCalls == 0 && presentWithoutFlush == 0);
    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("all bottom-screen diagnostics checks passed\n");
    return 0;
}
