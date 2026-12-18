#include "cheat_keyboard_3ds.h"

#include "Control/CheatKeys.h"

#include <stdio.h>
#include <string.h>

namespace {

int failures = 0;

#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            failures++;                                                        \
        }                                                                      \
    } while (0)

// Exact GTA San Andreas JamCRC (CKeyGen::GetKey) to verify cheat code matching on host.
uint32_t JamCrc32(const char *text)
{
    uint32_t crc = 0xffffffffu;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        crc ^= (uint32_t)(*p);
        for (int b = 0; b < 8; b++)
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xedb88320u) : (crc >> 1);
    }
    return crc;
}

int FindKeyByChar(const PortCheatKbLayout &layout, char ch)
{
    for (int i = 0; i < layout.keyCount; i++) {
        if (layout.keys[i].kind == PORT_CHEAT_KB_CHAR && layout.keys[i].ch == ch)
            return i;
    }
    return -1;
}

int FindKeyByKind(const PortCheatKbLayout &layout, PortCheatKbKeyKind kind)
{
    for (int i = 0; i < layout.keyCount; i++) {
        if (layout.keys[i].kind == kind)
            return i;
    }
    return -1;
}

void CheckLayoutGeometry()
{
    PortCheatKbLayout layout;
    PortCheatKbBuildLayout(&layout);

    // 10 digits + 26 letters + DEL + BACK + CLEAR + ENTER = 40 keys.
    CHECK(layout.keyCount == 40);
    CHECK(layout.rowCount[0] == 10);
    CHECK(layout.rowCount[1] == 10);
    CHECK(layout.rowCount[2] == 9);
    CHECK(layout.rowCount[3] == 8);
    CHECK(layout.rowCount[4] == 3);

    // Top input bar sits strictly above key rows inside 320x240 bounds.
    CHECK(layout.inputBar.x0 >= 0 && layout.inputBar.x1 <= PORT_CHEAT_KB_WIDTH);
    CHECK(layout.inputBar.y0 >= 0 && layout.inputBar.y1 < PORT_CHEAT_KB_KEYS_TOP);

    // Every key face sits cleanly inside its cell, meets 26 px minimum width, and never overlaps another face.
    for (int i = 0; i < layout.keyCount; i++) {
        const PortCheatKbKey &k = layout.keys[i];
        CHECK(k.cell.x0 >= 0 && k.cell.x1 <= PORT_CHEAT_KB_WIDTH);
        CHECK(k.cell.y0 >= PORT_CHEAT_KB_KEYS_TOP - PORT_CHEAT_KB_KEY_INSET);
        CHECK(k.cell.y1 <= PORT_CHEAT_KB_HEIGHT);
        CHECK(k.cell.x1 - k.cell.x0 >= 26);
        CHECK(k.face.x0 == k.cell.x0 + PORT_CHEAT_KB_KEY_INSET);
        CHECK(k.face.x1 == k.cell.x1 - PORT_CHEAT_KB_KEY_INSET);
        CHECK(k.face.y0 == k.cell.y0 + PORT_CHEAT_KB_KEY_INSET);
        CHECK(k.face.y1 - k.face.y0 == PORT_CHEAT_KB_KEY_PITCH - 2 * PORT_CHEAT_KB_KEY_INSET);

        for (int j = i + 1; j < layout.keyCount; j++) {
            const PortBottomRect &a = k.face;
            const PortBottomRect &b = layout.keys[j].face;
            const bool overlap = a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
            CHECK(!overlap);
        }
    }

    // All digits 0-9 and uppercase A-Z exist once each.
    for (char c = '0'; c <= '9'; c++)
        CHECK(FindKeyByChar(layout, c) >= 0);
    for (char c = 'A'; c <= 'Z'; c++)
        CHECK(FindKeyByChar(layout, c) >= 0);
    CHECK(FindKeyByKind(layout, PORT_CHEAT_KB_BACKSPACE) >= 0);
    CHECK(FindKeyByKind(layout, PORT_CHEAT_KB_CLEAR) >= 0);
    CHECK(FindKeyByKind(layout, PORT_CHEAT_KB_BACK) >= 0);
    CHECK(FindKeyByKind(layout, PORT_CHEAT_KB_ENTER) >= 0);
}

void CheckGapReachingHitTest()
{
    PortCheatKbLayout layout;
    PortCheatKbBuildLayout(&layout);

    // Taps above the key rows do not hit keys.
    CHECK(PortCheatKbHitTest(layout, 160, 10) == -1);
    CHECK(PortCheatKbHitTest(layout, 160, 37) == -1);
    CHECK(PortCheatKbHitTest(layout, -1, 100) == -1);
    CHECK(PortCheatKbHitTest(layout, 320, 100) == -1);

    // Every key face center maps back to that exact key.
    for (int i = 0; i < layout.keyCount; i++) {
        const PortBottomRect &f = layout.keys[i].face;
        const int cx = (f.x0 + f.x1) / 2;
        const int cy = (f.y0 + f.y1) / 2;
        CHECK(PortCheatKbHitTest(layout, cx, cy) == i);
    }

    // Left and right row margins on staggered rows reach the nearest end key (A, L, Z).
    const int idxA = FindKeyByChar(layout, 'A');
    const int idxL = FindKeyByChar(layout, 'L');
    const int idxZ = FindKeyByChar(layout, 'Z');
    CHECK(PortCheatKbHitTest(layout, 2, 138) == idxA);
    CHECK(PortCheatKbHitTest(layout, 317, 138) == idxL);
    CHECK(PortCheatKbHitTest(layout, 2, 178) == idxZ);

    // Bottom edge pixels still reach the bottom action row.
    const int idxEnter = FindKeyByKind(layout, PORT_CHEAT_KB_ENTER);
    CHECK(PortCheatKbHitTest(layout, 260, 239) == idxEnter);
}

void CheckFocusNavigation()
{
    PortCheatKbLayout layout;
    PortCheatKbBuildLayout(&layout);
    PortCheatKbState state;
    PortCheatKbInit(&state);

    // Initial focus starts on 'Q' (row 1, col 0).
    CHECK(layout.keys[state.focusIndex].ch == 'Q');

    // Horizontal wrap left from Q lands on P, right wraps back to Q.
    CHECK(PortCheatKbMoveFocus(layout, &state, 0, -1));
    CHECK(layout.keys[state.focusIndex].ch == 'P');
    CHECK(PortCheatKbMoveFocus(layout, &state, 0, 1));
    CHECK(layout.keys[state.focusIndex].ch == 'Q');

    // Vertical move preserves nearest horizontal center across uneven rows.
    CHECK(PortCheatKbMoveFocus(layout, &state, -1, 0));
    CHECK(layout.keys[state.focusIndex].ch == '1');
    CHECK(PortCheatKbMoveFocus(layout, &state, -1, 0));
    CHECK(layout.keys[state.focusIndex].kind == PORT_CHEAT_KB_BACK);
    CHECK(PortCheatKbMoveFocus(layout, &state, 1, 0));
    CHECK(layout.keys[state.focusIndex].ch == '1' || layout.keys[state.focusIndex].ch == '2');
}

void CheckTouchAndEditing()
{
    PortCheatKbLayout layout;
    PortCheatKbBuildLayout(&layout);
    PortCheatKbState state;
    PortCheatKbInit(&state);

    const char *word = "HESOYAM";
    for (int i = 0; word[i]; i++) {
        const int idx = FindKeyByChar(layout, word[i]);
        CHECK(idx >= 0);
        const PortBottomRect &f = layout.keys[idx].face;
        const int cx = (f.x0 + f.x1) / 2;
        const int cy = (f.y0 + f.y1) / 2;
        PortCheatKbTouchDown(layout, &state, cx, cy);
        CHECK(state.touchDown && state.pressedIndex == idx);
        const PortCheatKbEvent ev = PortCheatKbTouchUp(layout, &state, cx, cy);
        CHECK(ev == PORT_CHEAT_KB_EVENT_TYPED);
        CHECK(!state.touchDown && state.pressedIndex == -1);
    }
    CHECK(strcmp(state.input, "HESOYAM") == 0);
    CHECK(state.inputLen == 7);

    // Touch down and slide onto DEL before releasing activates DEL, not the initial key.
    const int idxQ = FindKeyByChar(layout, 'Q');
    const int idxDel = FindKeyByKind(layout, PORT_CHEAT_KB_BACKSPACE);
    PortCheatKbTouchDown(layout, &state, (layout.keys[idxQ].face.x0 + layout.keys[idxQ].face.x1) / 2,
                         (layout.keys[idxQ].face.y0 + layout.keys[idxQ].face.y1) / 2);
    PortCheatKbTouchMove(layout, &state, (layout.keys[idxDel].face.x0 + layout.keys[idxDel].face.x1) / 2,
                         (layout.keys[idxDel].face.y0 + layout.keys[idxDel].face.y1) / 2);
    CHECK(state.pressedIndex == idxDel);
    CHECK(PortCheatKbTouchUp(layout, &state, (layout.keys[idxDel].face.x0 + layout.keys[idxDel].face.x1) / 2,
                             (layout.keys[idxDel].face.y0 + layout.keys[idxDel].face.y1) / 2) ==
          PORT_CHEAT_KB_EVENT_DELETED);
    CHECK(strcmp(state.input, "HESOYA") == 0);

    // Touch cancel drops press without firing any action.
    PortCheatKbTouchDown(layout, &state, (layout.keys[idxQ].face.x0 + layout.keys[idxQ].face.x1) / 2,
                         (layout.keys[idxQ].face.y0 + layout.keys[idxQ].face.y1) / 2);
    PortCheatKbTouchCancel(&state);
    CHECK(!state.touchDown && state.pressedIndex == -1);
    CHECK(strcmp(state.input, "HESOYA") == 0);

    // Releasing outside keyboard rows (on top input strip) does not emit a key.
    PortCheatKbTouchDown(layout, &state, (layout.keys[idxQ].face.x0 + layout.keys[idxQ].face.x1) / 2,
                         (layout.keys[idxQ].face.y0 + layout.keys[idxQ].face.y1) / 2);
    CHECK(PortCheatKbTouchUp(layout, &state, 100, 10) == PORT_CHEAT_KB_EVENT_NONE);
    CHECK(strcmp(state.input, "HESOYA") == 0);

    // CLEAR empties input and returns NOOP if pressed again while empty.
    CHECK(PortCheatKbClear(&state) == PORT_CHEAT_KB_EVENT_CLEARED);
    CHECK(state.inputLen == 0 && state.input[0] == '\0');
    CHECK(PortCheatKbClear(&state) == PORT_CHEAT_KB_EVENT_NOOP);
    CHECK(PortCheatKbBackspace(&state) == PORT_CHEAT_KB_EVENT_NOOP);

    // Max input length clamps cleanly at PORT_CHEAT_KB_MAX_INPUT.
    for (int i = 0; i < PORT_CHEAT_KB_MAX_INPUT; i++)
        CHECK(PortCheatKbAppendChar(&state, 'A') == PORT_CHEAT_KB_EVENT_TYPED);
    CHECK(PortCheatKbAppendChar(&state, 'B') == PORT_CHEAT_KB_EVENT_NOOP);
    CHECK(state.inputLen == PORT_CHEAT_KB_MAX_INPUT);

    // Status visibility window and render hash reactivity.
    PortCheatKbSetStatus(&state, PORT_CHEAT_KB_STATUS_ACTIVATED, "HESOYAM", 1000u);
    CHECK(PortCheatKbStatusVisible(state, 1000u));
    CHECK(PortCheatKbStatusVisible(state, 1000u + PORT_CHEAT_KB_FEEDBACK_MS - 1u));
    CHECK(!PortCheatKbStatusVisible(state, 1000u + PORT_CHEAT_KB_FEEDBACK_MS));
    const uint32_t h1 = PortCheatKbRenderHash(state, false, true);
    const uint32_t h2 = PortCheatKbRenderHash(state, true, true);
    const uint32_t h3 = PortCheatKbRenderHash(state, false, false);
    CHECK(h1 != h2);
    CHECK(h1 != h3);
}

void CheckPcCheatHashMatching()
{
    char rev[32];

    // Both Rockstar's original phrases and classic PC short codes hash to the exact same JamCRC keys.
    CHECK(PortCheatKbNormalizeAndReverse("HESOYAM", rev, sizeof(rev)) == 7);
    CHECK(strcmp(rev, "MAYOSEH") == 0);
    CHECK(JamCrc32(rev) == CHEAT_KEY_MONEYARMOURHEALTH);

    CHECK(PortCheatKbNormalizeAndReverse("ineedsomehelp", rev, sizeof(rev)) == 13);
    CHECK(JamCrc32(rev) == CHEAT_KEY_MONEYARMOURHEALTH);

    CHECK(PortCheatKbNormalizeAndReverse("LXGIWYL", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_WEAPON1);

    CHECK(PortCheatKbNormalizeAndReverse("KJKSZPJ", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_WEAPON2);

    CHECK(PortCheatKbNormalizeAndReverse("UZUMYMW", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_WEAPON3);

    CHECK(PortCheatKbNormalizeAndReverse("AEZAKMI", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_NOTWANTED);

    CHECK(PortCheatKbNormalizeAndReverse("BAGUVIX", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_BULLETPROOF);

    CHECK(PortCheatKbNormalizeAndReverse("AIWPRTON", rev, sizeof(rev)) == 8);
    CHECK(JamCrc32(rev) == CHEAT_KEY_TANK);

    CHECK(PortCheatKbNormalizeAndReverse("JUMPJET", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_FLYBOY);

    CHECK(PortCheatKbNormalizeAndReverse("18HOLES", rev, sizeof(rev)) == 7);
    CHECK(JamCrc32(rev) == CHEAT_KEY_GOLFCART);

    // Too-short or non-alphanumeric codes are rejected cleanly.
    CHECK(PortCheatKbNormalizeAndReverse("SHORT", rev, sizeof(rev)) == 0);
    CHECK(PortCheatKbNormalizeAndReverse("BAD!CODE", rev, sizeof(rev)) == 0);
    CHECK(PortCheatKbNormalizeAndReverse("", rev, sizeof(rev)) == 0);
}

}  // namespace

int main()
{
    CheckLayoutGeometry();
    CheckGapReachingHitTest();
    CheckFocusNavigation();
    CheckTouchAndEditing();
    CheckPcCheatHashMatching();
    printf(failures ? "FAIL %d\n" : "PASS cheat_keyboard_3ds\n", failures);
    return failures ? 1 : 0;
}
