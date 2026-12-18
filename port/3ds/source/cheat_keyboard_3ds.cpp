#include "cheat_keyboard_3ds.h"

#include <string.h>

namespace {

struct KeySpec {
    PortCheatKbKeyKind kind;
    char ch;
    const char *label;
    const char *badge;
    int parts;
    int skipParts;
};

int PartX(int part, int totalParts)
{
    return (PORT_CHEAT_KB_WIDTH * part) / totalParts;
}

void AppendRow(PortCheatKbLayout *out, int rowIndex, int totalParts, const KeySpec *specs, int count)
{
    out->rowFirst[rowIndex] = out->keyCount;
    out->rowCount[rowIndex] = 0;

    const int top = PORT_CHEAT_KB_KEYS_TOP - PORT_CHEAT_KB_KEY_INSET + rowIndex * PORT_CHEAT_KB_KEY_PITCH;
    const int bottom =
        (rowIndex + 1 == PORT_CHEAT_KB_ROWS) ? PORT_CHEAT_KB_HEIGHT : (top + PORT_CHEAT_KB_KEY_PITCH);

    int partCursor = 0;
    for (int i = 0; i < count && out->keyCount < PORT_CHEAT_KB_MAX_KEYS; i++) {
        partCursor += specs[i].skipParts;
        const int x0 = PartX(partCursor, totalParts);
        const int x1 = PartX(partCursor + specs[i].parts, totalParts);
        partCursor += specs[i].parts;

        PortCheatKbKey &key = out->keys[out->keyCount++];
        key.row = rowIndex;
        key.col = i;
        key.kind = specs[i].kind;
        key.ch = specs[i].ch;
        key.label = specs[i].label;
        key.badge = specs[i].badge;

        key.cell.x0 = x0;
        key.cell.y0 = top;
        key.cell.x1 = x1;
        key.cell.y1 = bottom;

        key.face.x0 = x0 + PORT_CHEAT_KB_KEY_INSET;
        key.face.y0 = top + PORT_CHEAT_KB_KEY_INSET;
        key.face.x1 = x1 - PORT_CHEAT_KB_KEY_INSET;
        key.face.y1 = top + PORT_CHEAT_KB_KEY_PITCH - PORT_CHEAT_KB_KEY_INSET;

        out->rowCount[rowIndex]++;
    }
}

int CenterX(const PortBottomRect &r)
{
    return (r.x0 + r.x1) / 2;
}

int HorizontalDistanceToCell(const PortBottomRect &cell, int x)
{
    if (x < cell.x0)
        return cell.x0 - x;
    if (x >= cell.x1)
        return x + 1 - cell.x1;
    return 0;
}

char ToUpperAscii(char c)
{
    if (c >= 'a' && c <= 'z')
        return (char)(c - ('a' - 'A'));
    return c;
}

bool IsCheatCodeChar(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

}  // namespace

void PortCheatKbBuildLayout(PortCheatKbLayout *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof(*out));

    // Top strip holds the recessed typed-code display above the five key rows.
    out->inputBar.x0 = 4;
    out->inputBar.y0 = 3;
    out->inputBar.x1 = PORT_CHEAT_KB_WIDTH - 4;
    out->inputBar.y1 = PORT_CHEAT_KB_KEYS_TOP - 4;

    static const KeySpec kRow0[10] = {
        {PORT_CHEAT_KB_CHAR, '1', "1", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, '2', "2", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, '3', "3", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, '4', "4", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, '5', "5", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, '6', "6", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, '7', "7", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, '8', "8", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, '9', "9", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, '0', "0", NULL, 4, 0},
    };
    static const KeySpec kRow1[10] = {
        {PORT_CHEAT_KB_CHAR, 'Q', "Q", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'W', "W", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'E', "E", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'R', "R", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'T', "T", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'Y', "Y", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'U', "U", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'I', "I", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'O', "O", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'P', "P", NULL, 4, 0},
    };
    static const KeySpec kRow2[9] = {
        {PORT_CHEAT_KB_CHAR, 'A', "A", NULL, 4, 2}, {PORT_CHEAT_KB_CHAR, 'S', "S", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'D', "D", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'F', "F", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'G', "G", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'H', "H", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'J', "J", NULL, 4, 0}, {PORT_CHEAT_KB_CHAR, 'K', "K", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'L', "L", NULL, 4, 0},
    };
    static const KeySpec kRow3[8] = {
        {PORT_CHEAT_KB_CHAR, 'Z', "Z", NULL, 4, 2},      {PORT_CHEAT_KB_CHAR, 'X', "X", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'C', "C", NULL, 4, 0},      {PORT_CHEAT_KB_CHAR, 'V', "V", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'B', "B", NULL, 4, 0},      {PORT_CHEAT_KB_CHAR, 'N', "N", NULL, 4, 0},
        {PORT_CHEAT_KB_CHAR, 'M', "M", NULL, 4, 0},      {PORT_CHEAT_KB_BACKSPACE, '\0', "DEL", "X", 10, 0},
    };
    static const KeySpec kRow4[3] = {
        {PORT_CHEAT_KB_BACK, '\0', "BACK", "B", 11, 0},
        {PORT_CHEAT_KB_CLEAR, '\0', "CLEAR", "Y", 11, 0},
        {PORT_CHEAT_KB_ENTER, '\0', "ENTER", "START", 18, 0},
    };

    AppendRow(out, 0, 40, kRow0, 10);
    AppendRow(out, 1, 40, kRow1, 10);
    AppendRow(out, 2, 40, kRow2, 9);
    AppendRow(out, 3, 40, kRow3, 8);
    AppendRow(out, 4, 40, kRow4, 3);
}

void PortCheatKbInit(PortCheatKbState *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    // Focus starts on 'Q' (row 1, col 0) for fast letter entry with the D-Pad.
    state->focusIndex = 10;
    state->pressedIndex = -1;
}

void PortCheatKbResetOnOpen(PortCheatKbState *state)
{
    if (!state)
        return;
    state->input[0] = '\0';
    state->inputLen = 0;
    state->focusIndex = 10;
    state->pressedIndex = -1;
    state->touchDown = false;
    state->pendingSubmit = false;
    state->pendingBack = false;
    state->status = PORT_CHEAT_KB_STATUS_NONE;
    state->lastCode[0] = '\0';
    state->statusTimeMs = 0;
    state->editCounter++;
}

int PortCheatKbHitTest(const PortCheatKbLayout &layout, int x, int y)
{
    if (x < 0 || x >= PORT_CHEAT_KB_WIDTH || y < 0 || y >= PORT_CHEAT_KB_HEIGHT)
        return -1;
    const int top = PORT_CHEAT_KB_KEYS_TOP - PORT_CHEAT_KB_KEY_INSET;
    if (y < top)
        return -1;

    int row = (y - top) / PORT_CHEAT_KB_KEY_PITCH;
    if (row < 0)
        return -1;
    if (row >= PORT_CHEAT_KB_ROWS)
        row = PORT_CHEAT_KB_ROWS - 1;

    const int first = layout.rowFirst[row];
    const int count = layout.rowCount[row];
    if (count <= 0)
        return -1;

    // Match taps across narrow gaps to the nearest key on that row.
    int bestIndex = first;
    int bestDist = HorizontalDistanceToCell(layout.keys[first].cell, x);
    for (int i = 1; i < count; i++) {
        const int idx = first + i;
        const int dist = HorizontalDistanceToCell(layout.keys[idx].cell, x);
        if (dist < bestDist) {
            bestDist = dist;
            bestIndex = idx;
        }
    }
    return bestIndex;
}

bool PortCheatKbMoveFocus(const PortCheatKbLayout &layout, PortCheatKbState *state, int dRow, int dCol)
{
    if (!state || layout.keyCount <= 0)
        return false;
    if (state->focusIndex < 0 || state->focusIndex >= layout.keyCount)
        state->focusIndex = 0;

    const PortCheatKbKey &cur = layout.keys[state->focusIndex];
    int nextIndex = state->focusIndex;

    if (dCol != 0) {
        const int first = layout.rowFirst[cur.row];
        const int count = layout.rowCount[cur.row];
        if (count > 0) {
            int col = (cur.col + dCol) % count;
            if (col < 0)
                col += count;
            nextIndex = first + col;
        }
    } else if (dRow != 0) {
        int nextRow = (cur.row + dRow) % PORT_CHEAT_KB_ROWS;
        if (nextRow < 0)
            nextRow += PORT_CHEAT_KB_ROWS;
        const int first = layout.rowFirst[nextRow];
        const int count = layout.rowCount[nextRow];
        const int targetX = CenterX(cur.cell);
        int bestIndex = first;
        int bestDist = -1;
        for (int i = 0; i < count; i++) {
            const int idx = first + i;
            const int cx = CenterX(layout.keys[idx].cell);
            const int dist = cx >= targetX ? (cx - targetX) : (targetX - cx);
            if (bestDist < 0 || dist < bestDist) {
                bestDist = dist;
                bestIndex = idx;
            }
        }
        nextIndex = bestIndex;
    }

    if (nextIndex == state->focusIndex)
        return false;
    state->focusIndex = nextIndex;
    state->editCounter++;
    return true;
}

PortCheatKbEvent PortCheatKbAppendChar(PortCheatKbState *state, char ch)
{
    if (!state)
        return PORT_CHEAT_KB_EVENT_NONE;
    const char up = ToUpperAscii(ch);
    if (!IsCheatCodeChar(up))
        return PORT_CHEAT_KB_EVENT_NOOP;
    if (state->inputLen >= PORT_CHEAT_KB_MAX_INPUT)
        return PORT_CHEAT_KB_EVENT_NOOP;
    state->input[state->inputLen++] = up;
    state->input[state->inputLen] = '\0';
    state->editCounter++;
    return PORT_CHEAT_KB_EVENT_TYPED;
}

PortCheatKbEvent PortCheatKbBackspace(PortCheatKbState *state)
{
    if (!state || state->inputLen <= 0)
        return PORT_CHEAT_KB_EVENT_NOOP;
    state->input[--state->inputLen] = '\0';
    state->editCounter++;
    return PORT_CHEAT_KB_EVENT_DELETED;
}

PortCheatKbEvent PortCheatKbClear(PortCheatKbState *state)
{
    if (!state || state->inputLen <= 0)
        return PORT_CHEAT_KB_EVENT_NOOP;
    state->input[0] = '\0';
    state->inputLen = 0;
    state->editCounter++;
    return PORT_CHEAT_KB_EVENT_CLEARED;
}

PortCheatKbEvent PortCheatKbActivateKey(const PortCheatKbLayout &layout, PortCheatKbState *state, int keyIndex)
{
    if (!state || keyIndex < 0 || keyIndex >= layout.keyCount)
        return PORT_CHEAT_KB_EVENT_NONE;

    const PortCheatKbKey &key = layout.keys[keyIndex];
    switch (key.kind) {
    case PORT_CHEAT_KB_CHAR:
        return PortCheatKbAppendChar(state, key.ch);
    case PORT_CHEAT_KB_BACKSPACE:
        return PortCheatKbBackspace(state);
    case PORT_CHEAT_KB_CLEAR:
        return PortCheatKbClear(state);
    case PORT_CHEAT_KB_ENTER:
        return PORT_CHEAT_KB_EVENT_SUBMIT;
    case PORT_CHEAT_KB_BACK:
        return PORT_CHEAT_KB_EVENT_BACK;
    }
    return PORT_CHEAT_KB_EVENT_NONE;
}

void PortCheatKbTouchDown(const PortCheatKbLayout &layout, PortCheatKbState *state, int x, int y)
{
    if (!state)
        return;
    state->touchDown = true;
    const int hit = PortCheatKbHitTest(layout, x, y);
    state->pressedIndex = hit;
    if (hit >= 0)
        state->focusIndex = hit;
    state->editCounter++;
}

void PortCheatKbTouchMove(const PortCheatKbLayout &layout, PortCheatKbState *state, int x, int y)
{
    if (!state || !state->touchDown)
        return;
    const int hit = PortCheatKbHitTest(layout, x, y);
    if (hit != state->pressedIndex) {
        state->pressedIndex = hit;
        if (hit >= 0)
            state->focusIndex = hit;
        state->editCounter++;
    }
}

PortCheatKbEvent PortCheatKbTouchUp(const PortCheatKbLayout &layout, PortCheatKbState *state, int x, int y)
{
    if (!state || !state->touchDown)
        return PORT_CHEAT_KB_EVENT_NONE;
    state->touchDown = false;
    const int hit = PortCheatKbHitTest(layout, x, y);
    const int target = (hit >= 0) ? hit : state->pressedIndex;
    state->pressedIndex = -1;
    state->editCounter++;
    if (hit < 0 || target < 0)
        return PORT_CHEAT_KB_EVENT_NONE;
    state->focusIndex = target;
    return PortCheatKbActivateKey(layout, state, target);
}

void PortCheatKbTouchCancel(PortCheatKbState *state)
{
    if (!state)
        return;
    state->touchDown = false;
    state->pressedIndex = -1;
    state->editCounter++;
}

void PortCheatKbSetStatus(PortCheatKbState *state, PortCheatKbStatus status, const char *code, uint32_t nowMs)
{
    if (!state)
        return;
    state->status = status;
    state->statusTimeMs = nowMs;
    state->lastCode[0] = '\0';
    if (code) {
        size_t len = strlen(code);
        if (len > (size_t)PORT_CHEAT_KB_MAX_INPUT)
            len = (size_t)PORT_CHEAT_KB_MAX_INPUT;
        memcpy(state->lastCode, code, len);
        state->lastCode[len] = '\0';
    }
    state->editCounter++;
}

bool PortCheatKbStatusVisible(const PortCheatKbState &state, uint32_t nowMs)
{
    if (state.status == PORT_CHEAT_KB_STATUS_NONE)
        return false;
    return (nowMs - state.statusTimeMs) < PORT_CHEAT_KB_FEEDBACK_MS;
}

int PortCheatKbNormalizeAndReverse(const char *code, char *outReversed, size_t outSize)
{
    if (!code || !outReversed || outSize == 0)
        return 0;
    char clean[PORT_CHEAT_KB_MAX_INPUT + 1];
    int len = 0;
    for (const char *p = code; *p; p++) {
        if (*p == ' ' || *p == '\t')
            continue;
        const char up = ToUpperAscii(*p);
        if (!IsCheatCodeChar(up))
            return 0;
        if (len >= PORT_CHEAT_KB_MAX_INPUT || (size_t)(len + 1) >= outSize)
            return 0;
        clean[len++] = up;
    }
    if (len < PORT_CHEAT_KB_MIN_CODE_LEN)
        return 0;
    for (int i = 0; i < len; i++)
        outReversed[i] = clean[len - 1 - i];
    outReversed[len] = '\0';
    return len;
}

uint32_t PortCheatKbRenderHash(const PortCheatKbState &state, bool caretVisible, bool statusVisible)
{
    uint32_t h = 2166136261u;
    h ^= (uint32_t)state.inputLen;
    h *= 16777619u;
    h ^= (uint32_t)(state.focusIndex + 17);
    h *= 16777619u;
    h ^= (uint32_t)(state.pressedIndex + 31);
    h *= 16777619u;
    h ^= (uint32_t)(state.touchDown ? 1u : 0u);
    h *= 16777619u;
    h ^= (uint32_t)state.status;
    h *= 16777619u;
    h ^= (uint32_t)(caretVisible ? 1u : 0u);
    h *= 16777619u;
    h ^= (uint32_t)(statusVisible ? 1u : 0u);
    h *= 16777619u;
    h ^= state.editCounter;
    h *= 16777619u;
    for (int i = 0; i < state.inputLen; i++) {
        h ^= (uint8_t)state.input[i];
        h *= 16777619u;
    }
    for (int i = 0; state.lastCode[i]; i++) {
        h ^= (uint8_t)state.lastCode[i];
        h *= 16777619u;
    }
    return h;
}
