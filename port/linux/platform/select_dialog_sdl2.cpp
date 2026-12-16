// The start-up selection window (#4686): PC's device selection dialog (osw.cpp's DialogFunc on its resource 104, "Device
// Selection": the prompt, the adapter's and the video mode's drop-down lists, OK and EXIT), drawn with SDL2 in the
// classic Windows look its resource has, with the renderer's list added under the two. The port has no Win32 dialogs:
// the window is SDL's, drawn in software (an SDL renderer on a streaming texture), so it opens on X11, on Wayland and
// on the offscreen driver alike, before the game's window and its GL or Vulkan surface exist.
//
// It works as the Win32 combo boxes do: a click opens a list and a click in it chooses; Tab and Shift+Tab move the
// focus, Up and Down change the focused list's choice (Alt+Down or F4 open it), Enter is OK (the default button) and
// Escape is EXIT. A renderer this build doesn't have is greyed and can't be chosen. Under the lists, as the Windows
// exes' dialog has it, the "Don't ask again" check box (sa.ini's SkipDeviceWindow, osw_linux.cpp's PortSelectDevice):
// a click on it or its label, or Space while it has the focus, checks or clears it.
//
// Tests: $GTASA_PORT_SELECT "ok" or "exit" draws the window once and takes that button; $GTASA_PORT_SELECT_SHOT writes
// the window's pixels (a binary PPM) there first; $GTASA_PORT_SELECT_OPEN 0, 1 or 2 opens that list for the picture.
// $GTASA_PORT_SELECT "ok-skip" is "ok" with the box checked first, "ok-ask" with it cleared.
#include "platform.h"

#include <SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "dialog_font.h"

namespace {

// the classic Windows colours (COLOR_3DFACE and its shades, COLOR_HIGHLIGHT)
const Uint32 FACE = 0xd4d0c8, LIGHT = 0xffffff, SHADOW = 0x808080, DARK = 0x404040, BLACK = 0x000000,
             WHITE = 0xffffff, HIGHLIGHT = 0x0a246a, GREYTEXT = 0x808080;

// the window's height grows by the note's lines (#4745): what the last start's renderer said, under the lists and the
// check box
const int WIDTH = 384, BASE_HEIGHT = 216, NOTE_LINES = 3, NOTE_COLUMNS = (WIDTH - 24) / 8,
          MAX_HEIGHT = BASE_HEIGHT + NOTE_LINES * 16 + 8;
int HEIGHT = BASE_HEIGHT;
const Uint32 NOTE = 0x800000;  // a dark red
const int GLYPH_W = 8, GLYPH_H = 16, ROW_H = 18;

struct Rect
{
    int x, y, w, h;
    bool Contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

enum Control { COMBO_DISPLAY, COMBO_MODE, COMBO_RENDERER, CHECK_SKIP, BUTTON_OK, BUTTON_EXIT, NUM_CONTROLS };

// the check box's rectangle is its box and its label, the part a click toggles it in (a Win32 BS_AUTOCHECKBOX's)
const char SKIP_LABEL[] = "Don't ask again (hold Shift to see it)";
const int CHECK_BOX = 13, CHECK_LABEL_X = 12 + CHECK_BOX + 6;
Rect controls[NUM_CONTROLS] = {
    {12, 34, 360, 22},
    {12, 62, 360, 22},
    {12, 114, 360, 22},
    {12, 144, CHECK_BOX + 6 + (int)(sizeof(SKIP_LABEL) - 1) * 8 + 2, 18},
    {64, 176, 88, 26},
    {232, 176, 88, 26},
};
const int NOTE_Y = 168, BUTTON_Y = 176;

// the note, wrapped at spaces into at most NOTE_LINES lines (the last cut short with "...")
std::vector<std::string> noteLines;

void WrapNote(const char *note)
{
    noteLines.clear();
    std::string rest = note;
    while (!rest.empty() && (int)noteLines.size() < NOTE_LINES) {
        size_t cut = rest.size();
        if ((int)cut > NOTE_COLUMNS) {
            cut = rest.rfind(' ', NOTE_COLUMNS);
            if (cut == std::string::npos || cut == 0)
                cut = NOTE_COLUMNS;
        }
        std::string line = rest.substr(0, cut);
        rest.erase(0, cut);
        while (!rest.empty() && rest[0] == ' ')
            rest.erase(0, 1);
        if (!rest.empty() && (int)noteLines.size() == NOTE_LINES - 1)
            line = line.substr(0, NOTE_COLUMNS - 3) + "...";
        noteLines.push_back(line);
    }
    int extra = noteLines.empty() ? 0 : (int)noteLines.size() * 16 + 8;
    HEIGHT = BASE_HEIGHT + extra;
    controls[BUTTON_OK].y = controls[BUTTON_EXIT].y = BUTTON_Y + extra;
}

struct State
{
    PortSelectionDialog *dialog;
    Uint32 pixels[WIDTH * MAX_HEIGHT];
    int focus;
    int open;    // the combo whose list is open, or -1
    int hot;     // the open list's item under the mouse (or chosen by the keys)
    int scroll;  // the open list's first item shown
    int pressed; // the button held down, or -1
    // keys already down when the window opened or gained the focus: not presses in it until released (below)
    bool held[SDL_NUM_SCANCODES];
};

// A key that is down when the window opens or gains the focus wasn't pressed in it: one still held from what started
// the game (the Enter that ran it), or one the X server keeps down (a test's XTEST press whose release went nowhere once
// the window it closed was gone). SDL sends a KEYDOWN for each such key when the window gains the focus, which was
// taken as OK or EXIT at once, so the window closed before it was seen (rv9's second start). A Win32 dialog gets no
// WM_KEYDOWN for a key pressed before it had the focus. Such a key counts again once it's released.
void MarkHeldKeys(State &s)
{
    int count = 0;
    const Uint8 *keys = SDL_GetKeyboardState(&count);
    for (int i = 0; i < count && i < SDL_NUM_SCANCODES; i++)
        if (keys[i])
            s.held[i] = true;
}

void Fill(State &s, int x, int y, int w, int h, Uint32 colour)
{
    for (int py = y < 0 ? 0 : y; py < y + h && py < HEIGHT; py++)
        for (int px = x < 0 ? 0 : x; px < x + w && px < WIDTH; px++)
            s.pixels[py * WIDTH + px] = colour;
}

void Text(State &s, int x, int y, const char *text, Uint32 colour, int maxWidth = WIDTH)
{
    for (; *text && maxWidth >= GLYPH_W; text++, x += GLYPH_W, maxWidth -= GLYPH_W) {
        unsigned char c = (unsigned char)*text;
        if (c < 32 || c > 126)
            c = '?';
        const unsigned char *glyph = dialogFont[c - 32];
        for (int row = 0; row < GLYPH_H; row++)
            for (int bit = 0; bit < GLYPH_W; bit++)
                if (glyph[row] & (0x80 >> bit)) {
                    int px = x + bit, py = y + row;
                    if (px >= 0 && py >= 0 && px < WIDTH && py < HEIGHT)
                        s.pixels[py * WIDTH + px] = colour;
                }
    }
}

// a 3D edge: the outer and inner colours of the top and left, then of the bottom and right
void Edge(State &s, const Rect &r, Uint32 outerTL, Uint32 innerTL, Uint32 outerBR, Uint32 innerBR)
{
    Fill(s, r.x, r.y, r.w, 1, outerTL);
    Fill(s, r.x, r.y, 1, r.h, outerTL);
    Fill(s, r.x + 1, r.y + 1, r.w - 2, 1, innerTL);
    Fill(s, r.x + 1, r.y + 1, 1, r.h - 2, innerTL);
    Fill(s, r.x, r.y + r.h - 1, r.w, 1, outerBR);
    Fill(s, r.x + r.w - 1, r.y, 1, r.h, outerBR);
    Fill(s, r.x + 1, r.y + r.h - 2, r.w - 2, 1, innerBR);
    Fill(s, r.x + r.w - 2, r.y + 1, 1, r.h - 2, innerBR);
}

void FocusRect(State &s, int x, int y, int w, int h)
{
    for (int i = 0; i < w; i += 2) {
        Fill(s, x + i, y, 1, 1, BLACK);
        Fill(s, x + i, y + h - 1, 1, 1, BLACK);
    }
    for (int i = 0; i < h; i += 2) {
        Fill(s, x, y + i, 1, 1, BLACK);
        Fill(s, x + w - 1, y + i, 1, 1, BLACK);
    }
}

void List(PortSelectionDialog *d, int combo, PortSelectionItem **items, int **count, int **selected)
{
    switch (combo) {
    case COMBO_DISPLAY:
        *items = d->displays, *count = &d->numDisplays, *selected = &d->display;
        break;
    case COMBO_MODE:
        *items = d->modes, *count = &d->numModes, *selected = &d->mode;
        break;
    default:
        *items = d->renderers, *count = &d->numRenderers, *selected = &d->renderer;
        break;
    }
}

int VisibleRows(int combo)
{
    int rows = (HEIGHT - (controls[combo].y + controls[combo].h) - 2) / ROW_H;
    return rows < 1 ? 1 : rows;
}

void DrawCombo(State &s, int combo)
{
    const Rect &r = controls[combo];
    PortSelectionItem *items;
    int *count, *selected;
    List(s.dialog, combo, &items, &count, &selected);
    Edge(s, r, SHADOW, DARK, LIGHT, FACE);
    Fill(s, r.x + 2, r.y + 2, r.w - 4, r.h - 4, WHITE);
    // the button with the arrow
    Rect button = {r.x + r.w - 2 - 17, r.y + 2, 17, r.h - 4};
    Fill(s, button.x, button.y, button.w, button.h, FACE);
    Edge(s, button, FACE, LIGHT, DARK, SHADOW);
    int ax = button.x + button.w / 2 - 3, ay = button.y + button.h / 2 - 1;
    for (int i = 0; i < 4; i++)
        Fill(s, ax + i, ay + i, 7 - 2 * i, 1, BLACK);
    if (*selected >= 0 && *selected < *count) {
        int tx = r.x + 4, ty = r.y + (r.h - GLYPH_H) / 2, tw = button.x - tx - 2;
        if (s.focus == combo && s.open != combo) {
            Fill(s, r.x + 3, r.y + 3, button.x - r.x - 4, r.h - 6, HIGHLIGHT);
            Text(s, tx, ty, items[*selected].label, WHITE, tw);
        } else
            Text(s, tx, ty, items[*selected].label, items[*selected].enabled ? BLACK : GREYTEXT, tw);
    }
}

void DrawOpenList(State &s)
{
    if (s.open < 0)
        return;
    const Rect &r = controls[s.open];
    PortSelectionItem *items;
    int *count, *selected;
    List(s.dialog, s.open, &items, &count, &selected);
    int rows = *count < VisibleRows(s.open) ? *count : VisibleRows(s.open);
    Rect list = {r.x, r.y + r.h, r.w, rows * ROW_H + 2};
    Fill(s, list.x, list.y, list.w, list.h, BLACK);
    Fill(s, list.x + 1, list.y + 1, list.w - 2, list.h - 2, WHITE);
    for (int row = 0; row < rows; row++) {
        int item = s.scroll + row;
        if (item >= *count)
            break;
        int y = list.y + 1 + row * ROW_H;
        Uint32 colour = items[item].enabled ? BLACK : GREYTEXT;
        if (item == s.hot && items[item].enabled) {
            Fill(s, list.x + 1, y, list.w - 2, ROW_H, HIGHLIGHT);
            colour = WHITE;
        }
        Text(s, list.x + 4, y + 1, items[item].label, colour, list.w - 8);
    }
}

void DrawButton(State &s, int control, const char *label)
{
    Rect r = controls[control];
    bool isDefault = control == BUTTON_OK ? s.focus != BUTTON_EXIT : s.focus == BUTTON_EXIT;
    if (isDefault) {
        Fill(s, r.x, r.y, r.w, 1, BLACK);
        Fill(s, r.x, r.y + r.h - 1, r.w, 1, BLACK);
        Fill(s, r.x, r.y, 1, r.h, BLACK);
        Fill(s, r.x + r.w - 1, r.y, 1, r.h, BLACK);
        r.x++, r.y++, r.w -= 2, r.h -= 2;
    }
    Fill(s, r.x, r.y, r.w, r.h, FACE);
    int shift = 0;
    if (s.pressed == control) {
        Edge(s, r, SHADOW, SHADOW, SHADOW, FACE);
        shift = 1;
    } else
        Edge(s, r, LIGHT, FACE, DARK, SHADOW);
    int length = (int)strlen(label) * GLYPH_W;
    Text(s, r.x + (r.w - length) / 2 + shift, r.y + (r.h - GLYPH_H) / 2 + shift, label, BLACK);
    if (s.focus == control)
        FocusRect(s, r.x + 4, r.y + 4, r.w - 8, r.h - 8);
}

// the classic check box: a sunken white box, its tick when checked (grey while the mouse holds it down), the label
// beside it and the focus rectangle around the label
void DrawCheck(State &s)
{
    const Rect &r = controls[CHECK_SKIP];
    Rect box = {r.x, r.y + (r.h - CHECK_BOX) / 2, CHECK_BOX, CHECK_BOX};
    Edge(s, box, SHADOW, DARK, LIGHT, FACE);
    Fill(s, box.x + 2, box.y + 2, box.w - 4, box.h - 4, s.pressed == CHECK_SKIP ? FACE : WHITE);
    if (s.dialog->skipNextTime) {
        // the tick: 7 columns, 3 pixels tall, down then up
        static const int drop[7] = {2, 3, 4, 3, 2, 1, 0};
        for (int i = 0; i < 7; i++)
            Fill(s, box.x + 3 + i, box.y + 3 + drop[i], 1, 3, BLACK);
    }
    int textY = r.y + (r.h - GLYPH_H) / 2;
    Text(s, CHECK_LABEL_X, textY, SKIP_LABEL, BLACK);
    if (s.focus == CHECK_SKIP)
        FocusRect(s, CHECK_LABEL_X - 2, textY, (int)(sizeof(SKIP_LABEL) - 1) * GLYPH_W + 4, GLYPH_H);
}

void Draw(State &s)
{
    Fill(s, 0, 0, WIDTH, HEIGHT, FACE);
    Text(s, 12, 12, "Please select the Device To Use:", BLACK);
    Text(s, 12, 94, "Renderer:", BLACK);
    DrawCombo(s, COMBO_DISPLAY);
    DrawCombo(s, COMBO_MODE);
    DrawCombo(s, COMBO_RENDERER);
    DrawCheck(s);
    for (size_t i = 0; i < noteLines.size(); i++)
        Text(s, 12, NOTE_Y + (int)i * 16, noteLines[i].c_str(), NOTE);
    DrawButton(s, BUTTON_OK, "OK");
    DrawButton(s, BUTTON_EXIT, "EXIT");
    DrawOpenList(s);
}

void WriteShot(State &s, const char *path)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        fprintf(stderr, "selection: can't write %s\n", path);
        return;
    }
    fprintf(file, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    for (int i = 0; i < WIDTH * HEIGHT; i++) {
        unsigned char rgb[3] = {(unsigned char)(s.pixels[i] >> 16), (unsigned char)(s.pixels[i] >> 8),
                                (unsigned char)s.pixels[i]};
        fwrite(rgb, 1, 3, file);
    }
    fclose(file);
    fprintf(stderr, "selection: the window written to %s\n", path);
}

// the next enabled item from `from` in `step`'s direction, or `from` if there is none
int Step(PortSelectionItem *items, int count, int from, int step)
{
    for (int i = from + step; i >= 0 && i < count; i += step)
        if (items[i].enabled)
            return i;
    return from;
}

void Choose(State &s, int combo, int item)
{
    PortSelectionItem *items;
    int *count, *selected;
    List(s.dialog, combo, &items, &count, &selected);
    if (item < 0 || item >= *count || !items[item].enabled || item == *selected)
        return;
    *selected = item;
    if (combo == COMBO_DISPLAY) {
        // DialogFunc's command 1000 (DialogCommandOk): another adapter, its modes
        PortWindowSetDisplay(item);
        if (s.dialog->listModes)
            s.dialog->listModes(s.dialog);
    }
}

void Open(State &s, int combo)
{
    PortSelectionItem *items;
    int *count, *selected;
    List(s.dialog, combo, &items, &count, &selected);
    s.open = combo;
    s.focus = combo;
    s.hot = *selected;
    int rows = VisibleRows(combo);
    s.scroll = *selected - rows / 2;
    if (s.scroll > *count - rows)
        s.scroll = *count - rows;
    if (s.scroll < 0)
        s.scroll = 0;
}

void KeepHotVisible(State &s)
{
    int rows = VisibleRows(s.open);
    if (s.hot < s.scroll)
        s.scroll = s.hot;
    if (s.hot >= s.scroll + rows)
        s.scroll = s.hot - rows + 1;
}

// the list item under the mouse in the open list, or -1
int ItemAt(State &s, int x, int y)
{
    const Rect &r = controls[s.open];
    PortSelectionItem *items;
    int *count, *selected;
    List(s.dialog, s.open, &items, &count, &selected);
    int rows = *count < VisibleRows(s.open) ? *count : VisibleRows(s.open);
    Rect list = {r.x, r.y + r.h + 1, r.w, rows * ROW_H};
    if (!list.Contains(x, y))
        return -1;
    return s.scroll + (y - list.y) / ROW_H;
}

}  // namespace

bool PortWindowSelectionDialog(PortSelectionDialog *dialog)
{
    static State s;
    s.dialog = dialog;
    s.focus = COMBO_DISPLAY;
    s.open = -1;
    s.pressed = -1;
    memset(s.held, 0, sizeof(s.held));
    const char *automatic = getenv("GTASA_PORT_SELECT");
    const char *shot = getenv("GTASA_PORT_SELECT_SHOT");
    const char *openList = getenv("GTASA_PORT_SELECT_OPEN");
    WrapNote(dialog->note);
    if (dialog->note[0])
        fprintf(stderr, "selection: %s\n", dialog->note);

    SDL_Window *window = SDL_CreateWindow("Device Selection", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WIDTH,
                                          HEIGHT, SDL_WINDOW_HIDDEN);
    SDL_Renderer *renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE) : NULL;
    SDL_Texture *texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING,
                                                        WIDTH, HEIGHT)
                                    : NULL;
    if (!texture) {
        // no window to draw (no display): the saved choices, as if OK
        fprintf(stderr, "selection: no window (%s): the saved choices\n", SDL_GetError());
        if (texture)
            SDL_DestroyTexture(texture);
        if (renderer)
            SDL_DestroyRenderer(renderer);
        if (window)
            SDL_DestroyWindow(window);
        return true;
    }
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    SDL_PumpEvents();
    MarkHeldKeys(s);

    if (openList && atoi(openList) >= 0 && atoi(openList) < 3)
        Open(s, atoi(openList));

    int result = -1;
    bool drawn = false;
    while (result < 0) {
        Draw(s);
        SDL_UpdateTexture(texture, NULL, s.pixels, WIDTH * sizeof(Uint32));
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, NULL, NULL);
        SDL_RenderPresent(renderer);
        if (!drawn && (automatic || shot)) {
            drawn = true;
            if (shot)
                WriteShot(s, PortStartPath(shot).c_str());
            if (automatic) {
                if (strcmp(automatic, "ok-skip") == 0 || strcmp(automatic, "ok-ask") == 0)
                    dialog->skipNextTime = strcmp(automatic, "ok-skip") == 0;
                result = strcmp(automatic, "exit") != 0;
                break;
            }
        }

        SDL_Event event;
        if (!SDL_WaitEvent(&event))
            continue;
        switch (event.type) {
        case SDL_QUIT:
            result = 0;
            break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_CLOSE)
                result = 0;
            else if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                MarkHeldKeys(s);
            break;
        case SDL_MOUSEMOTION:
            if (s.open >= 0) {
                int item = ItemAt(s, event.motion.x, event.motion.y);
                if (item >= 0)
                    s.hot = item;
            }
            break;
        case SDL_MOUSEWHEEL:
            if (s.open >= 0) {
                PortSelectionItem *items;
                int *count, *selected;
                List(dialog, s.open, &items, &count, &selected);
                s.scroll -= event.wheel.y;
                if (s.scroll > *count - VisibleRows(s.open))
                    s.scroll = *count - VisibleRows(s.open);
                if (s.scroll < 0)
                    s.scroll = 0;
            }
            break;
        case SDL_MOUSEBUTTONDOWN: {
            if (event.button.button != SDL_BUTTON_LEFT)
                break;
            int x = event.button.x, y = event.button.y;
            if (s.open >= 0) {
                int item = ItemAt(s, x, y);
                int combo = s.open;
                s.open = -1;
                if (item >= 0) {
                    Choose(s, combo, item);
                    break;
                }
                if (controls[combo].Contains(x, y))
                    break;  // a click on the open combo closes it
            }
            for (int c = 0; c < NUM_CONTROLS; c++)
                if (controls[c].Contains(x, y)) {
                    s.focus = c;
                    if (c <= COMBO_RENDERER)
                        Open(s, c);
                    else
                        s.pressed = c;
                }
            break;
        }
        case SDL_MOUSEBUTTONUP:
            if (event.button.button == SDL_BUTTON_LEFT && s.pressed >= 0) {
                if (controls[s.pressed].Contains(event.button.x, event.button.y)) {
                    if (s.pressed == CHECK_SKIP)
                        dialog->skipNextTime = !dialog->skipNextTime;
                    else
                        result = s.pressed == BUTTON_OK;
                }
                s.pressed = -1;
            }
            break;
        case SDL_KEYUP:
            if (event.key.keysym.scancode < SDL_NUM_SCANCODES)
                s.held[event.key.keysym.scancode] = false;
            break;
        case SDL_KEYDOWN: {
            SDL_Keycode key = event.key.keysym.sym;
            if (event.key.keysym.scancode < SDL_NUM_SCANCODES && s.held[event.key.keysym.scancode])
                break;  // down since before the window had it (MarkHeldKeys)
            // a held key repeats only in the lists (as a combo box's Up and Down do)
            if (event.key.repeat && key != SDLK_UP && key != SDLK_DOWN)
                break;
            bool alt = (event.key.keysym.mod & KMOD_ALT) != 0;
            if (s.open >= 0) {
                PortSelectionItem *items;
                int *count, *selected;
                List(dialog, s.open, &items, &count, &selected);
                if (key == SDLK_UP || key == SDLK_DOWN) {
                    if (alt)
                        s.open = -1;
                    else {
                        s.hot = Step(items, *count, s.hot, key == SDLK_UP ? -1 : 1);
                        KeepHotVisible(s);
                    }
                } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_F4) {
                    int combo = s.open;
                    s.open = -1;
                    Choose(s, combo, s.hot);
                } else if (key == SDLK_ESCAPE || key == SDLK_TAB)
                    s.open = -1;
                break;
            }
            if (key == SDLK_TAB)
                s.focus = (s.focus + ((event.key.keysym.mod & KMOD_SHIFT) ? NUM_CONTROLS - 1 : 1)) % NUM_CONTROLS;
            else if (key == SDLK_ESCAPE)
                result = 0;
            else if (key == SDLK_RETURN || key == SDLK_KP_ENTER)
                result = s.focus != BUTTON_EXIT;
            else if (key == SDLK_SPACE && s.focus >= BUTTON_OK)
                result = s.focus == BUTTON_OK;
            else if (key == SDLK_SPACE && s.focus == CHECK_SKIP)
                dialog->skipNextTime = !dialog->skipNextTime;
            else if (s.focus <= COMBO_RENDERER && ((key == SDLK_DOWN && alt) || key == SDLK_F4))
                Open(s, s.focus);
            else if (s.focus <= COMBO_RENDERER && (key == SDLK_UP || key == SDLK_DOWN)) {
                PortSelectionItem *items;
                int *count, *selected;
                List(dialog, s.focus, &items, &count, &selected);
                Choose(s, s.focus, Step(items, *count, *selected, key == SDLK_UP ? -1 : 1));
            } else if (key == SDLK_LEFT || key == SDLK_RIGHT)
                s.focus = (s.focus + (key == SDLK_LEFT ? NUM_CONTROLS - 1 : 1)) % NUM_CONTROLS;
            break;
        }
        }
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    // the game's start from here: the trace's gaps between event pumps count from the window's close (#4742)
    PortWindowKeepAlive("the selection window's close");
    return result != 0;
}
