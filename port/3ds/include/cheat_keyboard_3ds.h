#ifndef GTASA_3DS_CHEAT_KEYBOARD_H
#define GTASA_3DS_CHEAT_KEYBOARD_H

#include <stddef.h>
#include <stdint.h>

#include "bottom_pickers_3ds.h"

const int PORT_CHEAT_KB_WIDTH = 320;
const int PORT_CHEAT_KB_HEIGHT = 240;
const int PORT_CHEAT_KB_KEY_PITCH = 40;
const int PORT_CHEAT_KB_KEY_INSET = 2;
const int PORT_CHEAT_KB_LOWER_EDGE = 2;
const int PORT_CHEAT_KB_KEYS_TOP = 40;
const int PORT_CHEAT_KB_ROWS = 5;
const int PORT_CHEAT_KB_MAX_KEYS = 48;
const int PORT_CHEAT_KB_MAX_INPUT = 29;
const int PORT_CHEAT_KB_MIN_CODE_LEN = 6;
const uint32_t PORT_CHEAT_KB_FEEDBACK_MS = 3500u;

enum PortCheatKbKeyKind {
    PORT_CHEAT_KB_CHAR = 0,
    PORT_CHEAT_KB_BACKSPACE,
    PORT_CHEAT_KB_CLEAR,
    PORT_CHEAT_KB_BACK,
    PORT_CHEAT_KB_ENTER
};

enum PortCheatKbEvent {
    PORT_CHEAT_KB_EVENT_NONE = 0,
    PORT_CHEAT_KB_EVENT_TYPED,
    PORT_CHEAT_KB_EVENT_DELETED,
    PORT_CHEAT_KB_EVENT_CLEARED,
    PORT_CHEAT_KB_EVENT_SUBMIT,
    PORT_CHEAT_KB_EVENT_BACK,
    PORT_CHEAT_KB_EVENT_NOOP
};

enum PortCheatKbStatus {
    PORT_CHEAT_KB_STATUS_NONE = 0,
    PORT_CHEAT_KB_STATUS_ACTIVATED,
    PORT_CHEAT_KB_STATUS_DEACTIVATED,
    PORT_CHEAT_KB_STATUS_INVALID
};

struct PortCheatKbKey {
    int row;
    int col;
    PortCheatKbKeyKind kind;
    char ch;
    const char *label;
    const char *badge;
    PortBottomRect cell;
    PortBottomRect face;
};

struct PortCheatKbLayout {
    PortBottomRect inputBar;
    PortCheatKbKey keys[PORT_CHEAT_KB_MAX_KEYS];
    int keyCount;
    int rowFirst[PORT_CHEAT_KB_ROWS];
    int rowCount[PORT_CHEAT_KB_ROWS];
};

struct PortCheatKbState {
    char input[PORT_CHEAT_KB_MAX_INPUT + 1];
    int inputLen;
    int focusIndex;
    int pressedIndex;
    bool touchDown;
    bool pendingSubmit;
    bool pendingBack;
    PortCheatKbStatus status;
    char lastCode[PORT_CHEAT_KB_MAX_INPUT + 1];
    uint32_t statusTimeMs;
    uint32_t editCounter;
};

void PortCheatKbBuildLayout(PortCheatKbLayout *out);
void PortCheatKbInit(PortCheatKbState *state);
void PortCheatKbResetOnOpen(PortCheatKbState *state);

int PortCheatKbHitTest(const PortCheatKbLayout &layout, int x, int y);
bool PortCheatKbMoveFocus(const PortCheatKbLayout &layout, PortCheatKbState *state, int dRow, int dCol);

PortCheatKbEvent PortCheatKbActivateKey(const PortCheatKbLayout &layout, PortCheatKbState *state, int keyIndex);
PortCheatKbEvent PortCheatKbAppendChar(PortCheatKbState *state, char ch);
PortCheatKbEvent PortCheatKbBackspace(PortCheatKbState *state);
PortCheatKbEvent PortCheatKbClear(PortCheatKbState *state);

void PortCheatKbTouchDown(const PortCheatKbLayout &layout, PortCheatKbState *state, int x, int y);
void PortCheatKbTouchMove(const PortCheatKbLayout &layout, PortCheatKbState *state, int x, int y);
PortCheatKbEvent PortCheatKbTouchUp(const PortCheatKbLayout &layout, PortCheatKbState *state, int x, int y);
void PortCheatKbTouchCancel(PortCheatKbState *state);

void PortCheatKbSetStatus(PortCheatKbState *state, PortCheatKbStatus status, const char *code, uint32_t nowMs);
bool PortCheatKbStatusVisible(const PortCheatKbState &state, uint32_t nowMs);

// Normalize an entered cheat code to uppercase ASCII and reverse it for JamCRC hashing.
int PortCheatKbNormalizeAndReverse(const char *code, char *outReversed, size_t outSize);
uint32_t PortCheatKbRenderHash(const PortCheatKbState &state, bool caretVisible, bool statusVisible);

#endif
