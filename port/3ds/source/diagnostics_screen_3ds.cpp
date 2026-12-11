#include "diagnostics_screen_3ds.h"

#ifdef GTASA_3DS_DIAGNOSTICS_SCREEN

#include <3ds.h>

#include "platform/platform.h"
#include "diagnostics_3ds.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace {

const unsigned long long UPDATE_PERIOD_MS = 1000;
// task-8.10: superseded 8x8 console text
// // Bottom console: 320x240 pixels, 8x8 font
// const int SCREEN_COLUMNS = 40;
// const int SCREEN_ROWS = 30;
// task-8.10: console font, rows doubled to 8x16
// - framebuffer is 240 high, column-major
const int BOTTOM_WIDTH = 320;
const int BOTTOM_HEIGHT = 240;
const int CELL_WIDTH = 8;
const int CELL_HEIGHT = 16;
const int COLUMNS = BOTTOM_WIDTH / CELL_WIDTH;
const int ROWS = BOTTOM_HEIGHT / CELL_HEIGHT;
// Header rows, page rows, then the tab row
const int HEADER_ROWS = 3;
const int TAB_ROW = ROWS - 1;
const int PAGE_ROWS = TAB_ROW - HEADER_ROWS;
// Names in columns 0-6, values from 7
const int VALUE_COLUMN = 7;
const int BAR_COLUMNS = 11;
const int PERCENT_COLUMN = COLUMNS;
const int AMOUNT_END = COLUMNS - 5;
// Bar pixel rows inside a 16-pixel cell
const int BAR_TOP = 3;
const int BAR_BOTTOM = 13;
// One-second samples kept for peaks and 10 s rates
const int HISTORY = 10;
const int EVENTS = 24;
const long long LONG_FRAME_US = 200000;
// Frame budget at 30 frames a second
const long long BUDGET_US = 33333;
const unsigned long long BATTERY_PERIOD_MS = 10000;
// A warning this recent shows in the marker
const unsigned long long WARN_MS = 60000;
// The header shows an event this new first
const unsigned long long FRESH_MS = 5000;

#define RGB565(r, g, b) (u16)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))

enum Color
{
    NORMAL,
    DIM,
    GOOD,
    WARN,
    BAD,
    HEAD,
    HEAD_DIM,
    HEAD_GOOD,
    HEAD_WARN,
    HEAD_BAD,
    TAB,
    TAB_ON,
    COLORS
};

struct Pair
{
    u16 foreground;
    u16 background;
};

const u16 BLACK = RGB565(0, 0, 0);
const u16 HEAD_BACK = RGB565(0, 40, 110);
const u16 TAB_BACK = RGB565(80, 80, 80);
const Pair palette[COLORS] = {
    {RGB565(255, 255, 255), BLACK},       {RGB565(130, 130, 130), BLACK},     {RGB565(40, 220, 40), BLACK},
    {RGB565(255, 210, 0), BLACK},         {RGB565(255, 60, 60), BLACK},       {RGB565(255, 255, 255), HEAD_BACK},
    {RGB565(150, 160, 190), HEAD_BACK},   {RGB565(80, 255, 80), HEAD_BACK},   {RGB565(255, 220, 0), HEAD_BACK},
    {RGB565(255, 255, 255), RGB565(200, 0, 0)}, {RGB565(230, 230, 230), TAB_BACK}, {BLACK, RGB565(255, 255, 255)},
};
const u16 BAR_EMPTY = RGB565(56, 56, 56);
const u16 BAR_PEAK = RGB565(255, 255, 255);

enum Page
{
    PAGE_LOAD,
    PAGE_FRAME,
    // task-8.10: update split by group
    PAGE_GAME,
    PAGE_STREAM,
    PAGE_EVENTS,
    PAGE_SETUP,
    PAGES
};

// Tab label and its columns on the tab row
struct Tab
{
    const char *name;
    int start;
    int end;
};

// The last tab writes the log
// task-8.10: superseded, five pages
// const Tab tabs[PAGES + 1] = {
//     {"LOAD", 0, 6}, {"FRAME", 6, 13}, {"STREAM", 13, 21}, {"EVENTS", 21, 29}, {"SETUP", 29, 36}, {"LOG", 36, 40},
// };
const Tab tabs[PAGES + 1] = {
    {"LOAD", 0, 5},     {"FRAME", 5, 11},  {"GAME", 11, 16}, {"STREAM", 16, 23},
    {"EVENTS", 23, 30}, {"SETUP", 30, 36}, {"LOG", 36, 40},
};
const int LOG_LINES = HEADER_ROWS + PAGES * PAGE_ROWS;

// Bar in pixels: filled part and peak mark
struct Bar
{
    unsigned char column;
    unsigned char width;
    unsigned char color;
    unsigned char unused;
    unsigned short fill;
    unsigned short peak;
};

struct Row
{
    char text[COLUMNS + 1];
    unsigned char color[COLUMNS];
    Bar bar;
};

struct Figure
{
    bool set;
    long long value;
    long long capacity;
    long long history[HISTORY];
    long long capacities[HISTORY];
    int count;
    int next;
};

struct Event
{
    unsigned long long time;
    unsigned char color;
    char text[COLUMNS + 1];
};

// One-second frame samples for the header
struct Second
{
    unsigned frames;
    unsigned long long ns;
    unsigned long long maxNs;
};

LightLock screenLock;
bool screenReady;
char currentState[48] = "startup";
// task-8.10: superseded, failures are events
// char lastFailure[160];
char grantText[128];
// task-8.7: draw distance scale text
char drawDistanceText[48];
// task-8.9: thread cores and busy rows
char threadsText[96];
// task-8.10: load rows, label and core
// task-6.43: superseded, three threads
// const int THREAD_ROWS = 3;
// char threadNames[THREAD_ROWS][8] = {"mix", "cd", "ogg"};
const int THREAD_ROWS = 4;
char threadNames[THREAD_ROWS][8] = {"mix", "cd", "ogg", "sk"};
// Started threads, and those off core 2
int threadsStarted;
int threadsOffCore2;
// task-8.10: update group names, figure order
const int UPDATE_GROUPS = PORT_FIGURE_UPDATE_OTHER - PORT_FIGURE_UPDATE_STREAM + 1;
const char *const updateNames[UPDATE_GROUPS] = {"stream", "script", "pop",    "peds",   "veh",   "anim", "world", "coll",
                                                "camera", "fx",     "plants", "shadow", "audio", "vis",  "pre",   "other"};
// task-8.5: frame cost counters
// task-8.10: superseded, the pages take figures
// char countersText[480];
// task-8.10: superseded, update groups are figures
// // task-8.8: update time per stage, three rows
// char updateSplitText[160];
// task-6.29: superseded block print time
// unsigned long long countersTicks;
unsigned long long refreshTicks;
// task-8.10: superseded text rows
// // Rows built this refresh, and rows on screen
// char rows[SCREEN_ROWS][SCREEN_COLUMNS + 1];
// char shown[SCREEN_ROWS][SCREEN_COLUMNS + 1];
// int rowCount;
// Rows built this refresh, and rows on screen
Row rows[ROWS];
Row shown[ROWS];
// False after consoleInit clears the screen
bool shownValid;
unsigned long long lastUpdate;
// task-8.10: superseded by the frame rate
// unsigned long long lastFrameNs;
// // Stops when the main loop stops
// unsigned long frameCount;
const u8 *font;
int page;
unsigned long long startMs;
Figure figures[PORT_FIGURES];
char texts[PORT_TEXTS][COLUMNS + 1];
Event events[EVENTS];
int eventCount;
int eventNext;
int faults;
// File and startup failures
int failures;
// task-8.10: failures other than a missing file
int faultFailures;
unsigned long long lastWarnMs;
// Newest fault or warning, kept past the ring
Event problem;
// Frames since the last sample, and the samples
unsigned long long lastFrameNs;
Second current;
Second seconds[HISTORY];
int secondCount;
int secondNext;
bool batteryReady;
unsigned long long batteryMs;
char batteryText[COLUMNS + 1];
// task-8.67: running script name and completion
char testName[8];
bool testNameDone;

// task-5.10: libctru flushes only on newline.
// Flush the bottom framebuffer, then present it.
void PresentBottom()
{
    u16 width = 0, height = 0;
    u8 *frame = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
    // task-5.13: no buffer once screens are released
    if (!frame)
        return;
    GSPGPU_FlushDataCache(frame, (u32)width * height * gspGetBytesPerPixel(gfxGetScreenFormat(GFX_BOTTOM)));
    gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

// task-5.15: zeros the shown lower buffer
// - black in every format, so a format change agrees
// - single buffering selects the shown buffer
void BlankShownBottom()
{
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    u16 width = 0, height = 0;
    u8 *frame = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
    if (!frame)
        return;
    u32 bytes = (u32)width * height * gspGetBytesPerPixel(gfxGetScreenFormat(GFX_BOTTOM));
    memset(frame, 0, bytes);
    GSPGPU_FlushDataCache(frame, bytes);
}

// task-8.10: superseded text rows
// // Split at newlines, wrap at the screen width
// void AddRows(const char *text)
// {
//     while (*text && rowCount < SCREEN_ROWS) {
//         int length = 0;
//         while (text[length] && text[length] != '\n' && length < SCREEN_COLUMNS)
//             length++;
//         memcpy(rows[rowCount], text, length);
//         rows[rowCount][length] = '\0';
//         rowCount++;
//         text += length;
//         if (*text == '\n')
//             text++;
//     }
// }
//
// void AddLine(const char *format, ...)
// {
//     char text[96];
//     va_list args;
//     va_start(args, format);
//     vsnprintf(text, sizeof(text), format, args);
//     va_end(args);
//     AddRows(text);
// }

// task-8.10: row building
void Clear(Row &row, Color color)
{
    memset(&row, 0, sizeof(row));
    memset(row.text, ' ', COLUMNS);
    memset(row.color, color, COLUMNS);
}

// Text from a column, cut at the edge
int Write(Row &row, int column, Color color, const char *text)
{
    for (; *text && column < COLUMNS; text++, column++) {
        if (column < 0)
            continue;
        row.text[column] = *text;
        row.color[column] = (unsigned char)color;
    }
    return column;
}

int Put(Row &row, int column, Color color, const char *format, ...)
{
    char text[96];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return Write(row, column, color, text);
}

// Text ending just before a column
void PutRight(Row &row, int end, Color color, const char *format, ...)
{
    char text[96];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    Write(row, end - (int)strlen(text), color, text);
}

void Recolor(Row &row, Color color)
{
    memset(row.color, color, COLUMNS);
}

// Tenths of a millisecond, as "41.2"
const char *Ms(char *buffer, long long us)
{
    if (us < 0)
        us = 0;
    snprintf(buffer, 16, "%ld.%ld", (long)(us / 1000), (long)(us % 1000 / 100));
    return buffer;
}

// Bytes as MiB with one decimal
const char *Mib(char *buffer, long long bytes)
{
    long long tenths = bytes * 10 / (1024 * 1024);
    snprintf(buffer, 16, "%ld.%ld", (long)(tenths / 10), (long)(tenths % 10));
    return buffer;
}

// Counts: 41234 as "41.2k"
const char *Count(char *buffer, long long count)
{
    if (count < 10000)
        snprintf(buffer, 16, "%ld", (long)count);
    else if (count < 10000000)
        snprintf(buffer, 16, "%ld.%ldk", (long)(count / 1000), (long)(count % 1000 / 100));
    else
        snprintf(buffer, 16, "%ldM", (long)(count / 1000000));
    return buffer;
}

// Milliseconds as "m:ss" or "h:mm:ss"
const char *Clock(char *buffer, unsigned long long ms)
{
    unsigned long seconds = (unsigned long)(ms / 1000);
    if (seconds < 3600)
        snprintf(buffer, 16, "%lu:%02lu", seconds / 60, seconds % 60);
    else
        snprintf(buffer, 16, "%lu:%02lu:%02lu", seconds / 3600, seconds / 60 % 60, seconds % 60);
    return buffer;
}

// Age as "8s", "12m" or "3h"
const char *Age(char *buffer, unsigned long long ms)
{
    unsigned long seconds = (unsigned long)(ms / 1000);
    if (seconds < 60)
        snprintf(buffer, 16, "%lus", seconds);
    else if (seconds < 3600)
        snprintf(buffer, 16, "%lum", seconds / 60);
    else
        snprintf(buffer, 16, "%luh", seconds / 3600);
    return buffer;
}

Color Level(long long percent)
{
    return percent < 75 ? GOOD : percent < 90 ? WARN : BAD;
}

// task-8.10: frame against the 30 a second cap
// - on budget is the goal, not a load
Color FrameLevel(long long percent)
{
    return percent <= 105 ? GOOD : percent <= 150 ? WARN : BAD;
}

long long Peak(const Figure &figure)
{
    long long peak = figure.value;
    for (int i = 0; i < figure.count; i++)
        if (figure.history[i] > peak)
            peak = figure.history[i];
    return peak;
}

unsigned short Pixels(long long value, long long capacity)
{
    long long width = BAR_COLUMNS * CELL_WIDTH;
    if (value <= 0 || capacity <= 0)
        return 0;
    long long pixels = value * width / capacity;
    return (unsigned short)(pixels > width ? width : pixels < 1 ? 1 : pixels);
}

enum Unit
{
    UNIT_MS,
    UNIT_MS_PER_S,
    UNIT_MIB,
    UNIT_KIB,
    UNIT_REQUESTS,
};

const char *Amount(char *buffer, long long value, Unit unit)
{
    switch (unit) {
    case UNIT_MS:
        return Ms(buffer, value);
    case UNIT_MS_PER_S:
        snprintf(buffer, 16, "%ld", (long)(value / 1000));
        return buffer;
    case UNIT_MIB:
        return Mib(buffer, value);
    case UNIT_KIB:
        snprintf(buffer, 16, "%ld", (long)(value / 1024));
        return buffer;
    case UNIT_REQUESTS:
        snprintf(buffer, 16, "%ld", (long)value);
        return buffer;
    }
    return buffer;
}

const char *const unitNames[] = {"ms", "ms/s", "MiB", "KiB", "req"};

void Name(Row &row, const char *name)
{
    Clear(row, NORMAL);
    Write(row, 0, NORMAL, name);
}

bool Missing(Row &row, const Figure &figure)
{
    if (figure.set)
        return false;
    Write(row, VALUE_COLUMN, DIM, "n/a");
    return true;
}

// Bar, used/capacity unit, percent
void MeterValues(Row &row, long long value, long long peak, long long capacity, Unit unit,
                 Color (*level)(long long) = Level)
{
    if (capacity <= 0) {
        Write(row, VALUE_COLUMN, DIM, "n/a");
        return;
    }
    char used[16], limit[16];
    long long percent = value * 100 / capacity;
    Color color = level(percent);
    row.bar.column = VALUE_COLUMN;
    row.bar.width = BAR_COLUMNS;
    row.bar.color = (unsigned char)color;
    row.bar.fill = Pixels(value, capacity);
    row.bar.peak = Pixels(peak, capacity);
    PutRight(row, AMOUNT_END, NORMAL, "%s/%s %s", Amount(used, value, unit), Amount(limit, capacity, unit),
             unitNames[unit]);
    PutRight(row, PERCENT_COLUMN, color, "%ld%%", (long)percent);
}

// Name and meter of a figure
// - capacity 0 takes the figure's own
void Meter(Row &row, const char *name, PortScreenFigure id, Unit unit, long long capacity)
{
    const Figure &figure = figures[id];
    Name(row, name);
    if (!Missing(row, figure))
        MeterValues(row, figure.value, Peak(figure), capacity ? capacity : figure.capacity, unit);
}

// Per-second rate of an interval figure
long long PerSecond(const Figure &figure)
{
    return figure.capacity > 0 ? figure.value * 1000000 / figure.capacity : 0;
}

// Highest per-second rate of the samples
long long PeakPerSecond(const Figure &figure)
{
    long long peak = PerSecond(figure);
    for (int i = 0; i < figure.count; i++)
        if (figure.capacities[i] > 0 && figure.history[i] * 1000000 / figure.capacities[i] > peak)
            peak = figure.history[i] * 1000000 / figure.capacities[i];
    return peak;
}

void TextRow(Row &row, const char *name, const char *text)
{
    Name(row, name);
    if (text[0])
        Write(row, VALUE_COLUMN, NORMAL, text);
    else
        Write(row, VALUE_COLUMN, DIM, "n/a");
}

void AddEvent(Color color, const char *format, ...)
{
    Event &event = events[eventNext];
    event.time = osGetTime();
    event.color = (unsigned char)color;
    va_list args;
    va_start(args, format);
    vsnprintf(event.text, sizeof(event.text), format, args);
    va_end(args);
    eventNext = (eventNext + 1) % EVENTS;
    if (eventCount < EVENTS)
        eventCount++;
    if (color == BAD)
        faults++;
    if (color == WARN)
        lastWarnMs = event.time;
    if (color != NORMAL)
        problem = event;
}

// Newest first; index 0 is the newest
const Event *NewestEvent(int index)
{
    if (index >= eventCount)
        return NULL;
    return &events[(eventNext - 1 - index + EVENTS) % EVENTS];
}

// "128 ms: game 98, draw 20"
void LongFrame(char *buffer, size_t size)
{
    static const PortScreenFigure parts[] = {PORT_FIGURE_LONG_GAME, PORT_FIGURE_LONG_DRAW, PORT_FIGURE_LONG_GPU_WAIT,
                                             PORT_FIGURE_LONG_VSYNC, PORT_FIGURE_LONG_OTHER};
    static const char *const names[] = {"game", "draw", "gpu wt", "vsync", "other"};
    int first = -1, second = -1;
    for (int i = 0; i < 5; i++) {
        if (!figures[parts[i]].set)
            continue;
        long long value = figures[parts[i]].value;
        if (first < 0 || value > figures[parts[first]].value) {
            second = first;
            first = i;
        } else if (second < 0 || value > figures[parts[second]].value)
            second = i;
    }
    int used = snprintf(buffer, size, "%ld ms", (long)(figures[PORT_FIGURE_LONG_FRAME].value / 1000));
    if (first >= 0)
        used += snprintf(buffer + used, size - used, ": %s %ld", names[first],
                         (long)(figures[parts[first]].value / 1000));
    if (second >= 0)
        snprintf(buffer + used, size - used, ", %s %ld", names[second], (long)(figures[parts[second]].value / 1000));
}

// task-8.10: header, three rows
// - frame rate over 1 s and 10 s, longest frame
// - build, state, time since start
// - newest event and its age
void BuildHeader(unsigned long long now)
{
    char a[16], b[16];
    Row &top = rows[0];
    Clear(top, HEAD);
    unsigned frames1 = 0, frames10 = 0;
    unsigned long long ns1 = 0, ns10 = 0, maxNs = 0;
    for (int i = 0; i < secondCount; i++) {
        const Second &second = seconds[i];
        frames10 += second.frames;
        ns10 += second.ns;
        if (second.maxNs > maxNs)
            maxNs = second.maxNs;
    }
    if (secondCount) {
        const Second &last = seconds[(secondNext - 1 + HISTORY) % HISTORY];
        frames1 = last.frames;
        ns1 = last.ns;
    }
    int column = Write(top, 0, HEAD, "FPS ");
    if (ns1) {
        unsigned long tenths1 = (unsigned long)(frames1 * 10000000000ULL / ns1);
        unsigned long tenths10 = (unsigned long)(frames10 * 10000000000ULL / ns10);
        long maxMs = (long)(maxNs / 1000000);
        column = Put(top, column, tenths1 >= 270 ? HEAD_GOOD : tenths1 >= 200 ? HEAD_WARN : HEAD_BAD, "%lu.%lu",
                     tenths1 / 10, tenths1 % 10);
        column = Write(top, column, HEAD, "  10s ");
        column = Put(top, column, tenths10 >= 270 ? HEAD_GOOD : tenths10 >= 200 ? HEAD_WARN : HEAD_BAD, "%lu.%lu",
                     tenths10 / 10, tenths10 % 10);
        column = Write(top, column, HEAD, "  MAX ");
        column = Put(top, column, maxMs <= 50 ? HEAD_GOOD : maxMs <= 100 ? HEAD_WARN : HEAD_BAD, "%ld", maxMs);
        column = Write(top, column, HEAD, " ms");
    } else
        Write(top, column, HEAD_DIM, "n/a");
    int statusColumns = lastWarnMs && now - lastWarnMs < WARN_MS ? 4 : 2;
    if (faults) {
        char status[16];
        snprintf(status, sizeof(status), " !%d ", faults);
        statusColumns = (int)strlen(status);
    }
    // task-8.67: name clipped before the status box
    if (testName[0] && ns1) {
        int room = COLUMNS - statusColumns - column - 1;
        if (room > 0)
            Put(top, column + 1, testNameDone ? HEAD_GOOD : HEAD_WARN, "%.*s", room, testName);
    }
    if (faults)
        PutRight(top, COLUMNS, HEAD_BAD, " !%d ", faults);
    else if (lastWarnMs && now - lastWarnMs < WARN_MS)
        PutRight(top, COLUMNS, HEAD_WARN, "WARN");
    else
        PutRight(top, COLUMNS, HEAD_GOOD, "OK");

    Row &middle = rows[1];
    Clear(middle, HEAD);
    Write(middle, 0, texts[PORT_TEXT_BUILD][0] ? HEAD : HEAD_DIM,
          texts[PORT_TEXT_BUILD][0] ? texts[PORT_TEXT_BUILD] : "build n/a");
    const char *state = strncmp(currentState, "GS_", 3) == 0 ? currentState + 3 : currentState;
    Put(middle, 17, HEAD, "%.14s", state);
    PutRight(middle, COLUMNS, HEAD, "%s", Clock(a, now - startMs));

    // Newest problem, else the newest event
    Row &bottom = rows[2];
    Clear(bottom, HEAD);
    // - an event under 5 s old goes first
    const Event *event = NewestEvent(0);
    if (problem.text[0] && (!event || now - event->time >= FRESH_MS))
        event = &problem;
    if (!event)
        Write(bottom, 0, HEAD_DIM, "no events");
    else {
        Color color = event->color == BAD ? HEAD_BAD : event->color == WARN ? HEAD_WARN : HEAD;
        Recolor(bottom, color);
        Put(bottom, 0, color, "%s ago %s", Age(b, now - event->time), event->text);
    }
}

void BuildLoad(Row *page)
{
    // task-8.9: port threads, busy of one core
    for (int i = 0; i < THREAD_ROWS; i++)
        Meter(page[i], threadNames[i], (PortScreenFigure)(PORT_FIGURE_THREAD0 + i), UNIT_MS_PER_S, 0);
    // task-6.43: superseded, rows below the skin worker's
    // Meter(page[3], "main", PORT_FIGURE_MAIN, UNIT_MS, 0);
    // Meter(page[4], "gpu", PORT_FIGURE_GPU, UNIT_MS, 0);
    // Meter(page[5], "heap", PORT_FIGURE_HEAP, UNIT_MIB, 0);
    // Meter(page[6], "linear", PORT_FIGURE_LINEAR, UNIT_MIB, 0);
    // Meter(page[7], "vram", PORT_FIGURE_VRAM, UNIT_MIB, 0);
    // Meter(page[8], "tex", PORT_FIGURE_TEXTURE_POOL, UNIT_MIB, 0);
    // Meter(page[9], "model", PORT_FIGURE_MODEL_POOL, UNIT_MIB, 0);
    // Meter(page[10], "gx buf", PORT_FIGURE_COMMANDS, UNIT_KIB, 0);
    // - the gx buffer moved to the frame page
    Meter(page[4], "main", PORT_FIGURE_MAIN, UNIT_MS, 0);
    Meter(page[5], "gpu", PORT_FIGURE_GPU, UNIT_MS, 0);
    Meter(page[6], "heap", PORT_FIGURE_HEAP, UNIT_MIB, 0);
    Meter(page[7], "linear", PORT_FIGURE_LINEAR, UNIT_MIB, 0);
    Meter(page[8], "vram", PORT_FIGURE_VRAM, UNIT_MIB, 0);
    Meter(page[9], "tex", PORT_FIGURE_TEXTURE_POOL, UNIT_MIB, 0);
    Meter(page[10], "model", PORT_FIGURE_MODEL_POOL, UNIT_MIB, 0);
}

// task-8.10: two largest update groups
void UpdateLeaders(Row &row)
{
    int first = -1, second = -1;
    for (int group = 0; group < UPDATE_GROUPS; group++) {
        const Figure &figure = figures[PORT_FIGURE_UPDATE_STREAM + group];
        if (!figure.set)
            continue;
        if (first < 0 || figure.value > figures[PORT_FIGURE_UPDATE_STREAM + first].value) {
            second = first;
            first = group;
        } else if (second < 0 || figure.value > figures[PORT_FIGURE_UPDATE_STREAM + second].value)
            second = group;
    }
    Name(row, "update");
    if (first < 0 || second < 0) {
        Write(row, VALUE_COLUMN, DIM, "n/a");
        return;
    }
    char a[16], b[16];
    Put(row, VALUE_COLUMN, NORMAL, "%s %s ms, %s %s ms", updateNames[first],
        Ms(a, figures[PORT_FIGURE_UPDATE_STREAM + first].value), updateNames[second],
        Ms(b, figures[PORT_FIGURE_UPDATE_STREAM + second].value));
}

void BuildFrame(Row *page)
{
    char a[16], b[16], c[16];
    // Meter(page[0], "frame", PORT_FIGURE_FRAME, UNIT_MS, BUDGET_US);
    Name(page[0], "frame");
    if (!Missing(page[0], figures[PORT_FIGURE_FRAME]))
        MeterValues(page[0], figures[PORT_FIGURE_FRAME].value, Peak(figures[PORT_FIGURE_FRAME]), BUDGET_US, UNIT_MS,
                    FrameLevel);
    Meter(page[1], "game", PORT_FIGURE_GAME, UNIT_MS, BUDGET_US);
    Meter(page[2], "draw", PORT_FIGURE_DRAW, UNIT_MS, BUDGET_US);
    Meter(page[3], "gpu wt", PORT_FIGURE_GPU_WAIT, UNIT_MS, BUDGET_US);
    Meter(page[4], "vsync", PORT_FIGURE_VSYNC, UNIT_MS, BUDGET_US);
    Meter(page[5], "other", PORT_FIGURE_OTHER, UNIT_MS, BUDGET_US);
    Name(page[6], "draws");
    // task-6.43: superseded, gx buffer on the load page
    // if (!Missing(page[6], figures[PORT_FIGURE_DRAWS]))
    //     Put(page[6], VALUE_COLUMN, NORMAL, "%s world + %s 2D per frame", Count(a, figures[PORT_FIGURE_DRAWS].value),
    //         Count(b, figures[PORT_FIGURE_DRAWS_2D].value));
    if (!Missing(page[6], figures[PORT_FIGURE_DRAWS])) {
        int column = Put(page[6], VALUE_COLUMN, NORMAL, "%s world + %s 2D", Count(a, figures[PORT_FIGURE_DRAWS].value),
                         Count(b, figures[PORT_FIGURE_DRAWS_2D].value));
        // The frame's share of the gx buffer
        const Figure &commands = figures[PORT_FIGURE_COMMANDS];
        if (commands.set && commands.capacity > 0) {
            long long percent = commands.value * 100 / commands.capacity;
            Put(page[6], column, percent < 75 ? NORMAL : Level(percent), ", gx %ld%%", (long)percent);
        }
    }
    Name(page[7], "tris");
    if (!Missing(page[7], figures[PORT_FIGURE_TRIANGLES]))
        Put(page[7], VALUE_COLUMN, NORMAL, "%s per frame, %s skinned", Count(a, figures[PORT_FIGURE_TRIANGLES].value),
            Count(c, figures[PORT_FIGURE_SKINNED].value));
    Name(page[8], "long");
    if (!Missing(page[8], figures[PORT_FIGURE_LONG_FRAME])) {
        char text[40];
        LongFrame(text, sizeof(text));
        long long ms = figures[PORT_FIGURE_LONG_FRAME].value / 1000;
        Write(page[8], VALUE_COLUMN, ms <= 50 ? GOOD : ms <= 100 ? WARN : BAD, text);
    }
    TextRow(page[9], "stages", texts[PORT_TEXT_DRAW_STAGES]);
    // task-8.10: superseded, the three largest groups
    // TextRow(page[10], "update", texts[PORT_TEXT_UPDATE_PARTS]);
    UpdateLeaders(page[10]);
}

// task-8.10: one group: name, ms, share of update
void UpdateCell(Row &row, int column, int group)
{
    const Figure &figure = figures[PORT_FIGURE_UPDATE_STREAM + group];
    Write(row, column, NORMAL, updateNames[group]);
    if (!figure.set) {
        Write(row, column + 7, DIM, "n/a");
        return;
    }
    char a[16];
    // Under 0.1 ms: grey
    Color color = figure.value < 100 ? DIM : NORMAL;
    PutRight(row, column + 11, color, "%s", Ms(a, figure.value));
    Write(row, column + 12, color, "ms");
    if (figure.capacity > 0)
        PutRight(row, column + 19, color, "%ld%%", (long)(figure.value * 100 / figure.capacity));
}

// task-8.10: update split, two columns of eight
void BuildGame(Row *page)
{
    char a[16], b[16], c[16];
    for (int row = 0; row < 8; row++) {
        Clear(page[row], NORMAL);
        UpdateCell(page[row], 0, row);
        UpdateCell(page[row], 20, row + 8);
    }
    Meter(page[8], "update", PORT_FIGURE_GAME, UNIT_MS, BUDGET_US);
    Name(page[9], "units");
    if (!Missing(page[9], figures[PORT_FIGURE_PEDS]))
        Put(page[9], VALUE_COLUMN, NORMAL, "%s peds, %s cars, %s objects", Count(a, figures[PORT_FIGURE_PEDS].value),
            Count(b, figures[PORT_FIGURE_VEHICLES].value), Count(c, figures[PORT_FIGURE_OBJECTS].value));
    Name(page[10], "coll");
    if (!Missing(page[10], figures[PORT_FIGURE_COLLISIONS]))
        Put(page[10], VALUE_COLUMN, NORMAL, "%s tests, %s repeats, %s stuck", Count(a, figures[PORT_FIGURE_COLLISIONS].value),
            Count(b, figures[PORT_FIGURE_COLLISION_REPEATS].value), Count(c, figures[PORT_FIGURE_COLLISION_STUCK].value));
}

void BuildStream(Row *page)
{
    char a[16], b[16];
    const Figure &kib = figures[PORT_FIGURE_SD_KIB];
    const Figure &reads = figures[PORT_FIGURE_SD_READS];
    Name(page[0], "SD");
    if (!Missing(page[0], kib)) {
        long long rate = PerSecond(kib);
        Put(page[0], VALUE_COLUMN, NORMAL, "%ld.%02ld MiB/s, %ld reads/s", (long)(rate / 1024),
            (long)(rate % 1024 * 100 / 1024), (long)PerSecond(reads));
    }
    // Reader busy time per second
    const Figure &busy = figures[PORT_FIGURE_SD_BUSY];
    Name(page[1], "reader");
    if (!Missing(page[1], busy) && busy.capacity > 0)
        MeterValues(page[1], PerSecond(busy), PeakPerSecond(busy), 1000000, UNIT_MS_PER_S);
    Name(page[2], "read");
    if (!Missing(page[2], busy))
        Put(page[2], VALUE_COLUMN, NORMAL, "%s ms per read", reads.value ? Ms(a, busy.value / reads.value) : "0.0");
    const Figure &conversions = figures[PORT_FIGURE_CONVERSIONS];
    Name(page[3], "conv");
    // task-8.10: superseded, time, rate and late frames
    // if (!Missing(page[3], conversions))
    //     Put(page[3], VALUE_COLUMN, NORMAL, "%s per frame", Count(a, conversions.value));
    if (!Missing(page[3], conversions)) {
        const Figure &late = figures[PORT_FIGURE_CONVERT_LATE];
        Put(page[3], VALUE_COLUMN, late.value ? WARN : NORMAL, "%s ms/frame, %ld/s, %ld late",
            Ms(a, figures[PORT_FIGURE_CONVERT_TIME].value), (long)PerSecond(conversions), (long)late.value);
    }
    const Figure &queue = figures[PORT_FIGURE_QUEUE];
    if (queue.set && queue.capacity > 0)
        Meter(page[4], "queue", PORT_FIGURE_QUEUE, UNIT_REQUESTS, 0);
    else {
        Name(page[4], "queue");
        if (!Missing(page[4], queue))
            Put(page[4], VALUE_COLUMN, NORMAL, "%ld waiting at most", (long)queue.value);
    }
    Name(page[5], "oldest");
    if (!Missing(page[5], figures[PORT_FIGURE_OLDEST]))
        Put(page[5], VALUE_COLUMN, NORMAL, "%s s waiting at most", Ms(a, figures[PORT_FIGURE_OLDEST].value));
    Name(page[6], "stall");
    if (!Missing(page[6], figures[PORT_FIGURE_STALL]))
        Put(page[6], VALUE_COLUMN, NORMAL, "%s ms longest load", Ms(a, figures[PORT_FIGURE_STALL].value));
    const Figure &substituted = figures[PORT_FIGURE_SUBSTITUTED];
    Name(page[7], "subst");
    if (!Missing(page[7], substituted))
        Put(page[7], VALUE_COLUMN, substituted.value ? WARN : NORMAL, "%ld textures, %ld KiB",
            (long)substituted.value, (long)substituted.capacity);
    const Figure &refused = figures[PORT_FIGURE_REFUSED];
    Name(page[8], "alloc");
    if (!Missing(page[8], refused))
        Put(page[8], VALUE_COLUMN, refused.value ? BAD : NORMAL, "%ld refused", (long)refused.value);
    Name(page[9], "log");
    if (!Missing(page[9], figures[PORT_FIGURE_LOG]))
        Put(page[9], VALUE_COLUMN, NORMAL, "%s ms/s", Ms(a, PerSecond(figures[PORT_FIGURE_LOG])));
    const Figure &screen = figures[PORT_FIGURE_SCREEN];
    Name(page[10], "screen");
    if (!Missing(page[10], screen)) {
        snprintf(b, sizeof(b), "%ld.%02ld", (long)(screen.value / 1000), (long)(screen.value % 1000 / 10));
        Put(page[10], VALUE_COLUMN, screen.value < 300 ? NORMAL : WARN, "%s ms per frame", b);
    }
}

void BuildEvents(Row *page, unsigned long long now)
{
    char a[16];
    (void)now;
    for (int i = 0; i < PAGE_ROWS; i++) {
        Clear(page[i], NORMAL);
        const Event *event = NewestEvent(i);
        if (!event) {
            if (i == 0)
                Write(page[i], 0, DIM, "no events since start");
            continue;
        }
        PutRight(page[i], 7, DIM, "%s", Clock(a, event->time - startMs));
        Write(page[i], 8, (Color)event->color, event->text);
    }
}

// task-8.10: superseded, launch facts first
// void BuildSetup(Row *page)
// {
//     TextRow(page[0], "build", texts[PORT_TEXT_BUILD]);
//     TextRow(page[1], "scale", drawDistanceText);
//     TextRow(page[2], "flush", texts[PORT_TEXT_FLUSH]);
//     TextRow(page[3], "cores", texts[PORT_TEXT_CORES]);
//     TextRow(page[4], "thread", texts[PORT_TEXT_THREADS]);
//     TextRow(page[5], "cpu", texts[PORT_TEXT_CPU]);
//     TextRow(page[6], "batt", batteryText);
//     // Grant lines as written, up to three
//     const char *line = grantText;
//     for (int i = 7; i < 10; i++) {
//         Clear(page[i], NORMAL);
//         if (!*line) {
//             if (i == 7)
//                 Write(page[i], 0, DIM, "grant n/a");
//             continue;
//         }
//         int length = 0;
//         while (line[length] && line[length] != '\n')
//             length++;
//         Put(page[i], 0, NORMAL, "%.*s", length, line);
//         line += length;
//         if (*line == '\n')
//             line++;
//     }
//     TextRow(page[10], "keys", "Sel+Right page, Sel+Left log");
// }

// Grant line n (0-2) into buffer, "" if absent
const char *GrantLine(char *buffer, size_t size, int n)
{
    const char *line = grantText;
    for (int i = 0; i < n && *line; i++) {
        const char *next = strchr(line, '\n');
        line = next ? next + 1 : line + strlen(line);
    }
    int length = 0;
    while (line[length] && line[length] != '\n')
        length++;
    snprintf(buffer, size, "%.*s", length, line);
    return buffer;
}

// task-8.10: launch facts first, coloured
// - build and form, grant mode, thread cores
void BuildSetup(Row *page)
{
    char line[COLUMNS + 1];
    // task-6.97: superseded, build alone
    // TextRow(page[0], "build", texts[PORT_TEXT_BUILD]);
    // - the world program follows the build
    if (texts[PORT_TEXT_BUILD][0] && texts[PORT_TEXT_WORLD][0]) {
        snprintf(line, sizeof(line), "%s, %s", texts[PORT_TEXT_BUILD], texts[PORT_TEXT_WORLD]);
        TextRow(page[0], "build", line);
    } else
        TextRow(page[0], "build", texts[PORT_TEXT_BUILD]);
    // "grant G of L KiB (mode)": mode first
    unsigned long granted = 0, limit = 0;
    char mode[16] = "";
    Name(page[1], "memory");
    if (!grantText[0])
        Write(page[1], VALUE_COLUMN, DIM, "n/a");
    else if (sscanf(grantText, "grant %lu of %lu KiB (%15[^)])", &granted, &limit, mode) == 3) {
        Color color = strcmp(mode, "full") == 0 ? GOOD : strcmp(mode, "reduced") == 0 ? WARN : BAD;
        int column = Put(page[1], VALUE_COLUMN, color, "%s", mode);
        Put(page[1], column, NORMAL, ", %lu of %lu KiB", granted, limit);
    } else
        Write(page[1], VALUE_COLUMN, NORMAL, GrantLine(line, sizeof(line), 0));
    Clear(page[2], NORMAL);
    Write(page[2], 0, grantText[0] ? NORMAL : DIM, grantText[0] ? GrantLine(line, sizeof(line), 1) : "heap   n/a");
    Name(page[3], "thread");
    if (!texts[PORT_TEXT_THREADS][0])
        Write(page[3], VALUE_COLUMN, DIM, "n/a");
    else
        Write(page[3], VALUE_COLUMN, threadsOffCore2 ? WARN : threadsStarted ? GOOD : NORMAL, texts[PORT_TEXT_THREADS]);
    TextRow(page[4], "cores", texts[PORT_TEXT_CORES]);
    TextRow(page[5], "cpu", texts[PORT_TEXT_CPU]);
    TextRow(page[6], "scale", drawDistanceText);
    TextRow(page[7], "flush", texts[PORT_TEXT_FLUSH]);
    TextRow(page[8], "batt", batteryText);
    Clear(page[9], NORMAL);
    Write(page[9], 0, NORMAL, GrantLine(line, sizeof(line), 2));
    TextRow(page[10], "keys", "Sel+Right page, Sel+Left log");
}

void BuildPage(int which, Row *page, unsigned long long now)
{
    switch (which) {
    case PAGE_LOAD:
        BuildLoad(page);
        break;
    case PAGE_FRAME:
        BuildFrame(page);
        break;
    case PAGE_GAME:
        BuildGame(page);
        break;
    case PAGE_STREAM:
        BuildStream(page);
        break;
    case PAGE_EVENTS:
        BuildEvents(page, now);
        break;
    default:
        BuildSetup(page);
        break;
    }
}

void BuildTabs()
{
    Row &row = rows[TAB_ROW];
    Clear(row, TAB);
    for (int i = 0; i <= PAGES; i++) {
        Color color = i == page ? TAB_ON : TAB;
        for (int column = tabs[i].start; column < tabs[i].end; column++)
            row.color[column] = (unsigned char)color;
        Write(row, tabs[i].start + 1, color, tabs[i].name);
    }
}

// task-8.10: battery level 0-5, every 10 s
void UpdateBattery(unsigned long long now)
{
    if (!batteryReady || (batteryMs && now - batteryMs < BATTERY_PERIOD_MS))
        return;
    batteryMs = now;
    u8 level = 0, charging = 0;
    if (R_FAILED(PTMU_GetBatteryLevel(&level))) {
        batteryText[0] = '\0';
        return;
    }
    if (R_FAILED(PTMU_GetBatteryChargeState(&charging)))
        charging = 0;
    snprintf(batteryText, sizeof(batteryText), "%u/5%s", level, charging ? ", charging" : "");
}

// One sample per refresh, from frame calls
// Store a figure, keep history; caller locks
void SetFigure(PortScreenFigure id, long long value, long long capacity)
{
    Figure &figure = figures[id];
    long long previous = figure.set ? figure.value : 0;
    if (figure.set) {
        figure.history[figure.next] = figure.value;
        figure.capacities[figure.next] = figure.capacity;
        figure.next = (figure.next + 1) % HISTORY;
        if (figure.count < HISTORY)
            figure.count++;
    }
    figure.set = true;
    figure.value = value;
    figure.capacity = capacity;
    // Rises that are events
    if (id == PORT_FIGURE_REFUSED && value > previous)
        AddEvent(BAD, "%ld heap allocations refused", (long)(value - previous));
    else if (id == PORT_FIGURE_SUBSTITUTED && value > previous)
        AddEvent(WARN, "%ld textures substituted", (long)(value - previous));
    else if (id == PORT_FIGURE_LONG_FRAME && value >= LONG_FRAME_US) {
        char text[40];
        LongFrame(text, sizeof(text));
        AddEvent(WARN, "frame %s", text);
    }
}

// task-8.9 rows, as threads_3ds.cpp writes them
// - "cores: mix 2 cd 2 ogg 2"
// - then "busy %: mix 3.1 cd 0.4 ogg 9.9"
void ParseThreads(const char *text)
{
    if (strncmp(text, "cores:", 6) != 0)
        return;
    const char *cursor = text + 6;
    int length = 0;
    texts[PORT_TEXT_THREADS][0] = '\0';
    threadsStarted = 0;
    threadsOffCore2 = 0;
    for (int i = 0; i < THREAD_ROWS; i++) {
        char label[8], core[4];
        int used = 0;
        if (sscanf(cursor, " %7s %3s%n", label, core, &used) != 2 || strcmp(label, "busy") == 0)
            break;
        cursor += used;
        snprintf(threadNames[i], sizeof(threadNames[i]), core[0] == '-' ? "%s" : "%s c%s", label, core);
        threadsStarted += core[0] != '-';
        threadsOffCore2 += core[0] != '-' && strcmp(core, "2") != 0;
        // "-": not started yet
        char *end = texts[PORT_TEXT_THREADS] + length;
        size_t room = sizeof(texts[PORT_TEXT_THREADS]) - length;
        // task-6.43: superseded, four threads need "c2"
        // if (length < COLUMNS)
        //     length += core[0] == '-' ? snprintf(end, room, "%s%s off", i ? ", " : "", label)
        //                              : snprintf(end, room, "%s%s on %s", i ? ", " : "", label, core);
        if (length < COLUMNS)
            length += core[0] == '-' ? snprintf(end, room, "%s%s off", i ? ", " : "", label)
                                     : snprintf(end, room, "%s%s c%s", i ? ", " : "", label, core);
    }
    const char *busy = strstr(text, "\nbusy %:");
    if (!busy)
        return;
    cursor = busy + 8;
    for (int i = 0; i < THREAD_ROWS; i++) {
        char label[8];
        long whole = 0, tenth = 0;
        int used = 0;
        if (sscanf(cursor, " %7s %ld.%ld%n", label, &whole, &tenth, &used) != 3)
            break;
        cursor += used;
        // Tenths of a percent are ms per second
        SetFigure((PortScreenFigure)(PORT_FIGURE_THREAD0 + i), (whole * 10 + tenth) * 1000, 1000000);
    }
}

void TakeSecond()
{
    if (!current.frames)
        return;
    seconds[secondNext] = current;
    secondNext = (secondNext + 1) % HISTORY;
    if (secondCount < HISTORY)
        secondCount++;
    memset(&current, 0, sizeof(current));
}

// task-8.10: one row's cells, then its bar
void DrawRow(u16 *frame, int row)
{
    const Row &cells = rows[row];
    int top = BOTTOM_HEIGHT - 1 - row * CELL_HEIGHT;
    for (int column = 0; column < COLUMNS; column++) {
        const Pair &pair = palette[cells.color[column]];
        const u8 *glyph = font + (u8)cells.text[column] * 8;
        for (int x = 0; x < CELL_WIDTH; x++) {
            u16 *pixel = frame + (column * CELL_WIDTH + x) * BOTTOM_HEIGHT + top;
            u8 mask = (u8)(0x80 >> x);
            for (int y = 0; y < CELL_HEIGHT; y++)
                pixel[-y] = (glyph[y / 2] & mask) ? pair.foreground : pair.background;
        }
    }
    const Bar &bar = cells.bar;
    if (!bar.width)
        return;
    u16 fill = palette[bar.color].foreground;
    for (int x = 0; x < bar.width * CELL_WIDTH; x++) {
        bool peak = bar.peak > bar.fill && x >= bar.peak - 2 && x < bar.peak;
        u16 color = x < bar.fill ? fill : peak ? BAR_PEAK : BAR_EMPTY;
        u16 *pixel = frame + (bar.column * CELL_WIDTH + x) * BOTTOM_HEIGHT + top;
        for (int y = BAR_TOP; y < BAR_BOTTOM; y++)
            pixel[-y] = color;
    }
}

// task-6.29: superseded clear-and-print refresh
// - libctru flushes both framebuffers per newline
// void Render(bool force)
// {
//     if (!screenReady)
//         return;
//     unsigned long long now = osGetTime();
//     if (!force && now - lastUpdate < UPDATE_PERIOD_MS)
//         return;
//     lastUpdate = now;
//
//     PortMemoryUsage usage;
//     PortMemoryGetUsage(&usage);
//     consoleClear();
//     iprintf("state: %s\n", currentState);
//     iprintf("frame: %llu.%03llu ms #%lu\n", lastFrameNs / 1000000, (lastFrameNs % 1000000) / 1000, frameCount);
//     iprintf("heap free: %lu KiB, %u failed\n", (unsigned long)(usage.freeHeap / 1024), usage.failedAllocations);
//     iprintf("linear free: %lu KiB\n", (unsigned long)(usage.freeLinear / 1024));
//     iprintf("VRAM free: %lu KiB\n", (unsigned long)(usage.freeVram / 1024));
//     iprintf("stream: %lu + %lu KiB\n", (unsigned long)(usage.streamingResident / 1024),
//             (unsigned long)(usage.streamingBuffers / 1024));
//     iprintf("degraded: %u tex, %lu KiB\n", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
//     if (countersText[0]) {
//         unsigned long long start = svcGetSystemTick();
//         iprintf("%s", countersText);
//         countersTicks = svcGetSystemTick() - start;
//     }
//     if (grantText[0])
//         iprintf("%s\n", grantText);
//     if (lastFailure[0])
//         iprintf("last failure:\n%s\n", lastFailure);
//     PresentBottom();
// }

// task-8.10: superseded console text refresh
// // Rewrites changed rows only, without newlines
// // - cursor escapes avoid the per-newline flushes
// // - one bottom flush and present per refresh
// void Render(bool force)
// {
//     if (!screenReady)
//         return;
//     unsigned long long now = osGetTime();
//     if (!force && now - lastUpdate < UPDATE_PERIOD_MS)
//         return;
//     lastUpdate = now;
//     unsigned long long start = svcGetSystemTick();
//
//     PortMemoryUsage usage;
//     PortMemoryGetUsage(&usage);
//     rowCount = 0;
//     AddLine("state: %s", currentState);
//     AddLine("frame: %llu.%03llu ms #%lu", lastFrameNs / 1000000, (lastFrameNs % 1000000) / 1000, frameCount);
//     AddLine("heap free: %lu KiB, %u failed", (unsigned long)(usage.freeHeap / 1024), usage.failedAllocations);
//     AddLine("linear free: %lu KiB", (unsigned long)(usage.freeLinear / 1024));
//     AddLine("VRAM free: %lu KiB", (unsigned long)(usage.freeVram / 1024));
//     // task-6.28: superseded single streaming figure
//     // AddLine("stream: %lu + %lu KiB", (unsigned long)(usage.streamingResident / 1024),
//     //         (unsigned long)(usage.streamingBuffers / 1024));
//     // AddLine("degraded: %u tex, %lu KiB", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
//     // Both pools as used/limit, then substitutions
//     AddLine("tex pool: %lu/%lu KiB, %lu queued", (unsigned long)(usage.textureUsed / 1024),
//             (unsigned long)(usage.textureBudget / 1024), (unsigned long)(usage.textureQueued / 1024));
//     AddLine("stream: %lu/%lu KiB + %lu buf", (unsigned long)(usage.streamingResident / 1024),
//             (unsigned long)(usage.streamingBudget / 1024), (unsigned long)(usage.streamingBuffers / 1024));
//     AddLine("substituted: %u tex, %lu KiB", usage.degradedTextures, (unsigned long)(usage.degradedBytes / 1024));
//     if (drawDistanceText[0])
//         AddLine("draw scale: %s", drawDistanceText);
//     AddRows(threadsText);
//     AddRows(countersText);
//     AddRows(grantText);
//     if (lastFailure[0]) {
//         AddRows("last failure:");
//         AddRows(lastFailure);
//     }
//     // task-8.8: last, so a full screen drops these first
//     AddRows(updateSplitText);
//     for (int row = rowCount; row < SCREEN_ROWS; row++)
//         rows[row][0] = '\0';
//     for (int row = 0; row < SCREEN_ROWS; row++) {
//         if (shownValid && strcmp(rows[row], shown[row]) == 0)
//             continue;
//         iprintf("\x1b[%d;1H%-40s", row + 1, rows[row]);
//         memcpy(shown[row], rows[row], sizeof(shown[row]));
//     }
//     shownValid = true;
//     PresentBottom();
//     refreshTicks = svcGetSystemTick() - start;
// }

// task-8.10: pages drawn into the framebuffer
// - rows compared whole, changed rows drawn
// - one flush and present, only after a change
void Render(bool force)
{
    if (!screenReady || !font)
        return;
    unsigned long long now = osGetTime();
    if (!force && now - lastUpdate < UPDATE_PERIOD_MS)
        return;
    if (now - lastUpdate >= UPDATE_PERIOD_MS)
        TakeSecond();
    lastUpdate = now;
    unsigned long long start = svcGetSystemTick();

    UpdateBattery(now);
    BuildHeader(now);
    BuildPage(page, rows + HEADER_ROWS, now);
    BuildTabs();
    u16 width = 0, height = 0;
    u16 *frame = (u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
    // BGR8 while the generator or the halt draws
    // task-5.13: superseded, no test of the buffer
    // if (width != BOTTOM_HEIGHT || height != BOTTOM_WIDTH || gfxGetScreenFormat(GFX_BOTTOM) != GSP_RGB565_OES)
    // task-5.13: no buffer once screens are released
    if (!frame || width != BOTTOM_HEIGHT || height != BOTTOM_WIDTH ||
        gfxGetScreenFormat(GFX_BOTTOM) != GSP_RGB565_OES)
        return;
    bool drawn = false;
    for (int row = 0; row < ROWS; row++) {
        if (shownValid && memcmp(&rows[row], &shown[row], sizeof(Row)) == 0)
            continue;
        DrawRow(frame, row);
        shown[row] = rows[row];
        drawn = true;
    }
    shownValid = true;
    if (drawn)
        PresentBottom();
    refreshTicks = svcGetSystemTick() - start;
}

void LockScreen()
{
    if (!screenReady) {
        LightLock_Init(&screenLock);
        screenReady = true;
    }
    LightLock_Lock(&screenLock);
}

// Row text without trailing spaces
void Trimmed(char *line, size_t size, const char *label, const Row &row)
{
    int length = COLUMNS;
    while (length > 0 && row.text[length - 1] == ' ')
        length--;
    snprintf(line, size, "%s: %.*s", label, length, row.text);
}

char logLines[LOG_LINES][COLUMNS + 16];

}  // namespace

void PortDiagScreenInit()
{
    LockScreen();
    // task-5.7: console needs gfx allocators
    gfxInitDefault();
    consoleInit(GFX_BOTTOM, NULL);
    // task-8.10: glyphs, time zero, battery service
    font = consoleGetDefault()->font.gfx;
    startMs = osGetTime();
    batteryReady = R_SUCCEEDED(ptmuInit());
    shownValid = false;
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenReset()
{
    LockScreen();
    // task-5.15: consoleInit shows the buffer before clearing
    // - so a BGR8 picture goes black first
    if (gfxGetScreenFormat(GFX_BOTTOM) != GSP_RGB565_OES)
        BlankShownBottom();
    consoleInit(GFX_BOTTOM, NULL);
    shownValid = false;
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenState(const char *state)
{
    LockScreen();
    snprintf(currentState, sizeof(currentState), "%s", state ? state : "unknown");
    // task-8.10: states are events too
    AddEvent(NORMAL, "state %.28s", strncmp(currentState, "GS_", 3) == 0 ? currentState + 3 : currentState);
    Render(false);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenFailure(const char *operation, const char *path, int error)
{
    LockScreen();
    // task-8.10: superseded, failures are events
    // bool firstFailure = lastFailure[0] == '\0';
    // snprintf(lastFailure, sizeof(lastFailure), "%s errno=%d %.96s", operation, error, path ? path : "<null>");
    // Render(firstFailure);
    // A missing file warns; other errors are faults
    // - drawn at once: first failure, first fault
    bool missing = error == ENOENT;
    bool first = failures++ == 0;
    if (!missing && faultFailures++ == 0)
        first = true;
    const char *name = path ? strrchr(path, '/') : NULL;
    AddEvent(missing ? WARN : BAD, "%s errno=%d %s", operation, error, name ? name + 1 : path ? path : "");
    Render(first);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenNote(const char *text)
{
    LockScreen();
    AddEvent(NORMAL, "%s", text ? text : "");
    page = PAGE_EVENTS;
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenGrant(const char *text)
{
    LockScreen();
    snprintf(grantText, sizeof(grantText), "%s", text ? text : "");
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenDrawDistance(const char *text)
{
    LockScreen();
    snprintf(drawDistanceText, sizeof(drawDistanceText), "%s", text ? text : "");
    Render(true);
    LightLock_Unlock(&screenLock);
}

// task-8.9: superseded, threads feed the load page
// void PortDiagScreenThreads(const char *text)
// {
//     LockScreen();
//     snprintf(threadsText, sizeof(threadsText), "%s", text ? text : "");
//     LightLock_Unlock(&screenLock);
// }
void PortDiagScreenThreads(const char *text)
{
    LockScreen();
    snprintf(threadsText, sizeof(threadsText), "%s", text ? text : "");
    ParseThreads(threadsText);
    LightLock_Unlock(&screenLock);
}

// task-8.10: superseded, the pages take figures
// void PortDiagScreenCounters(const char *text)
// {
//     LockScreen();
//     snprintf(countersText, sizeof(countersText), "%s", text ? text : "");
//     LightLock_Unlock(&screenLock);
// }

// task-8.10: superseded, update groups are figures
// void PortDiagScreenUpdateSplit(const char *text)
// {
//     LockScreen();
//     snprintf(updateSplitText, sizeof(updateSplitText), "%s", text ? text : "");
//     LightLock_Unlock(&screenLock);
// }

unsigned long long PortDiagScreenRefreshTicks()
{
    LockScreen();
    unsigned long long ticks = refreshTicks;
    LightLock_Unlock(&screenLock);
    return ticks;
}

void PortDiagScreenFrame(unsigned long long frameStartNs)
{
    LockScreen();
    // task-8.10: superseded, frames feed the header
    // lastFrameNs = frameStartNs ? PortNanoseconds() - frameStartNs : 0;
    // frameCount++;
    (void)frameStartNs;
    unsigned long long now = PortNanoseconds();
    if (lastFrameNs) {
        unsigned long long length = now - lastFrameNs;
        current.frames++;
        current.ns += length;
        if (length > current.maxNs)
            current.maxNs = length;
    }
    lastFrameNs = now;
    Render(false);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenFigure(PortScreenFigure id, long long value, long long capacity)
{
    if (id < 0 || id >= PORT_FIGURES)
        return;
    LockScreen();
    SetFigure(id, value, capacity);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenText(PortScreenText slot, const char *text)
{
    if (slot < 0 || slot >= PORT_TEXTS)
        return;
    LockScreen();
    snprintf(texts[slot], sizeof(texts[slot]), "%s", text ? text : "");
    LightLock_Unlock(&screenLock);
}

// task-8.67: set the running script's name
void PortDiagScreenTestName(const char *name, bool done)
{
    LockScreen();
    // task-8.67: redraw only on a change
    if (testNameDone != done || strcmp(testName, name ? name : "") != 0) {
        snprintf(testName, sizeof(testName), "%s", name ? name : "");
        testNameDone = done;
        Render(true);
    }
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenNextPage()
{
    LockScreen();
    page = (page + 1) % PAGES;
    Render(true);
    LightLock_Unlock(&screenLock);
}

void PortDiagScreenTouch(int x, int y)
{
    if (x < 0 || x >= BOTTOM_WIDTH || y < 0 || y >= BOTTOM_HEIGHT)
        return;
    int tab = -1;
    if (y / CELL_HEIGHT == TAB_ROW)
        for (int i = 0; i <= PAGES; i++)
            if (x / CELL_WIDTH >= tabs[i].start && x / CELL_WIDTH < tabs[i].end)
                tab = i;
    if (tab == PAGES) {
        PortDiagScreenLogPages();
        return;
    }
    LockScreen();
    page = tab >= 0 ? tab : (page + 1) % PAGES;
    Render(true);
    LightLock_Unlock(&screenLock);
}

// task-8.10: rows built under the lock
// - written after it, as diagnostics may draw
void PortDiagScreenLogPages()
{
    LockScreen();
    unsigned long long now = osGetTime();
    int count = 0;
    BuildHeader(now);
    for (int row = 0; row < HEADER_ROWS; row++)
        Trimmed(logLines[count++], sizeof(logLines[0]), "header", rows[row]);
    Row page[PAGE_ROWS];
    for (int which = 0; which < PAGES; which++) {
        BuildPage(which, page, now);
        for (int row = 0; row < PAGE_ROWS; row++)
            Trimmed(logLines[count++], sizeof(logLines[0]), tabs[which].name, page[row]);
    }
    AddEvent(NORMAL, "pages written to the log");
    Render(true);
    LightLock_Unlock(&screenLock);
    for (int line = 0; line < count; line++)
        PortDiagReport("screen", logLines[line]);
    PortDiagEvent("screen", "pages written");
}

#endif
