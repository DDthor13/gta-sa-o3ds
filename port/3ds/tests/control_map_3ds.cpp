#include "../source/input_3ds.h"
#include "control_map_3ds.h"
#include "touch_sticks_3ds.h"
#include "special_stick_3ds.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool Same(const Port3dsControlMap &a, const Port3dsControlMap &b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

static Port3dsMappedState MapInput(const Port3dsInputState &input, Port3dsChordState *chord)
{
    Port3dsMappedState output;
    Port3dsMapInput(input, &output, chord);
    return output;
}

// Native buttons of every remappable input, in input id order.
static const unsigned nativeInputs[PORT3DS_MAP_INPUTS] = {
    PORT3DS_BUTTON_B,
    PORT3DS_BUTTON_A,
    PORT3DS_BUTTON_X,
    PORT3DS_BUTTON_Y,
    PORT3DS_BUTTON_ZL,
    PORT3DS_BUTTON_ZR,
    PORT3DS_BUTTON_L,
    PORT3DS_BUTTON_R,
    PORT3DS_BUTTON_SELECT,
    PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L,
    PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_R,
    PORT3DS_BUTTON_DPAD_UP,
    PORT3DS_BUTTON_DPAD_RIGHT,
    PORT3DS_BUTTON_DPAD_DOWN,
    PORT3DS_BUTTON_DPAD_LEFT,
    PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_UP,
    PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_DOWN,
};

// Hold one physical input for a frame, releasing Select where it acts on release.
static Port3dsMappedState Press(int input)
{
    Port3dsChordState chord = {};
    Port3dsInputState state = {nativeInputs[input], 0, 0, 0, 0};
    Port3dsMappedState output = MapInput(state, &chord);
    if (input == PORT3DS_MAP_SELECT) {
        state.buttons = 0;
        output = MapInput(state, &chord);
    }
    return output;
}

static void CheckDefaults()
{
    const Port3dsControlMap &map = Port3dsDefaultControlMap();
    CHECK(Port3dsControlMapValid(map));
    CHECK(Port3dsGetStickPreset(map) == PORT3DS_STICKS_DEFAULT);
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++) {
        CHECK(map.buttons[i] == i);
        CHECK(Port3dsMapInputName(i)[0] != '\0');
        const Port3dsFunctionInfo &info = Port3dsMapFunctionInfo(i);
        CHECK(info.label[0] && info.onFoot[0] && info.inVehicle[0]);
        CHECK(Port3dsHeldMapInputs(Press(i)) == (1u << i));
    }

    // Default remapping leaves every physical input unchanged.
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++) {
        const Port3dsMappedState before = Press(i);
        Port3dsMappedState after = before;
        Port3dsRemapState remap = {};
        Port3dsRemapButtons(map, false, &remap, &after);
        CHECK(memcmp(before.buttons, after.buttons, sizeof(before.buttons)) == 0);
        CHECK(before.actions == after.actions);
    }
}

static void CheckSwap()
{
    Port3dsControlMap map = Port3dsDefaultControlMap();
    // One assignment exchanges crouch on Select+L with camera view on Select.
    CHECK(Port3dsAssignButton(&map, PORT3DS_MAP_SELECT_L, PORT3DS_MAP_SELECT) == PORT3DS_MAP_SELECT);
    CHECK(map.buttons[PORT3DS_MAP_SELECT_L] == PORT3DS_MAP_SELECT);
    CHECK(map.buttons[PORT3DS_MAP_SELECT] == PORT3DS_MAP_SELECT_L);
    CHECK(Port3dsControlMapValid(map));

    Port3dsRemapState remap = {};
    Port3dsMappedState state = Press(PORT3DS_MAP_SELECT);
    Port3dsRemapButtons(map, false, &remap, &state);
    CHECK(Port3dsHeldMapInputs(state) == (1u << PORT3DS_MAP_SELECT_L));
    state = Press(PORT3DS_MAP_SELECT_L);
    Port3dsRemapButtons(map, false, &remap, &state);
    CHECK(Port3dsHeldMapInputs(state) == (1u << PORT3DS_MAP_SELECT));
    CHECK(strcmp(Port3dsJoyButtonInputName(map, 9), "Select+L") == 0);
    CHECK(strcmp(Port3dsJoyButtonInputName(map, 10), "Select") == 0);
    CHECK(strcmp(Port3dsJoyButtonInputName(map, 12), "Start") == 0);
    CHECK(strcmp(Port3dsJoyButtonInputName(map, 13), "D-Pad Up") == 0);

    // R held before Select keeps its function in this layout while L chords.
    Port3dsAssignButton(&map, PORT3DS_MAP_R, PORT3DS_MAP_L);
    const unsigned frames[][2] = {
        {PORT3DS_BUTTON_R, 1u << PORT3DS_MAP_L},
        {PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_R, 1u << PORT3DS_MAP_L},
        {PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_R | PORT3DS_BUTTON_L,
         1u << PORT3DS_MAP_L | 1u << PORT3DS_MAP_SELECT},
        {PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L, 1u << PORT3DS_MAP_SELECT},
        {PORT3DS_BUTTON_L, 0},
        {0, 0},
        {PORT3DS_BUTTON_L, 1u << PORT3DS_MAP_R},
        {PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_L, 1u << PORT3DS_MAP_R},
    };
    Port3dsChordState chord = {};
    remap = Port3dsRemapState();
    for (unsigned i = 0; i < sizeof(frames) / sizeof(frames[0]); i++) {
        const Port3dsInputState input = {frames[i][0], 0, 0, 0, 0};
        state = MapInput(input, &chord);
        Port3dsRemapButtons(map, false, &remap, &state);
        CHECK(Port3dsHeldMapInputs(state) == frames[i][1]);
    }
    Port3dsAssignButton(&map, PORT3DS_MAP_R, PORT3DS_MAP_R);

    // Repeating the current assignment and unknown ids change nothing.
    const Port3dsControlMap before = map;
    CHECK(Port3dsAssignButton(&map, PORT3DS_MAP_A, PORT3DS_MAP_A) == -1);
    CHECK(Port3dsAssignButton(&map, PORT3DS_MAP_A, PORT3DS_MAP_INPUTS) == -1);
    CHECK(Port3dsAssignButton(&map, -1, PORT3DS_MAP_A) == -1);
    CHECK(Port3dsAssignAxis(&map, PORT3DS_AXES, 0) == -1);
    CHECK(Same(before, map));

    // Any assignment sequence keeps every function on exactly one input.
    unsigned seed = 1;
    for (int i = 0; i < 2000; i++) {
        seed = seed * 1103515245u + 12345u;
        Port3dsAssignButton(&map, (seed >> 8) % PORT3DS_MAP_INPUTS, (seed >> 16) % PORT3DS_MAP_INPUTS);
        Port3dsAssignAxis(&map, (seed >> 8) % PORT3DS_AXES, (seed >> 16) % PORT3DS_AXES);
        CHECK(Port3dsControlMapValid(map));
    }
    for (int input = 0; input < PORT3DS_MAP_INPUTS; input++) {
        Port3dsRemapState fresh = {};
        state = Press(input);
        Port3dsRemapButtons(map, false, &fresh, &state);
        const unsigned held = Port3dsHeldMapInputs(state);
        CHECK(held != 0 && (held & (held - 1)) == 0);
    }
    Port3dsResetButtons(&map);
    Port3dsResetSticks(&map);
    CHECK(Same(map, Port3dsDefaultControlMap()));
}

static void CheckStartAndDiagnostics()
{
    Port3dsControlMap map = Port3dsDefaultControlMap();
    Port3dsAssignButton(&map, PORT3DS_MAP_A, PORT3DS_MAP_SELECT_UP);
    Port3dsRemapState remap = {};
    Port3dsChordState chord = {};
    Port3dsInputState input = {PORT3DS_BUTTON_START, 0, 0, 0, 0};
    Port3dsMappedState state = MapInput(input, &chord);
    Port3dsRemapButtons(map, false, &remap, &state);
    CHECK(state.buttons[11] != 0 && Port3dsHeldMapInputs(state) == 0);

    input.buttons = PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_DPAD_RIGHT;
    state = MapInput(input, &chord);
    const unsigned actions = state.actions;
    CHECK(actions != 0);
    Port3dsRemapButtons(map, false, &remap, &state);
    CHECK(state.actions == actions && Port3dsHeldMapInputs(state) == 0);

    // A chord can drive a button, and the button then drives the walk action.
    state = Press(PORT3DS_MAP_SELECT_UP);
    Port3dsRemapButtons(map, false, &remap, &state);
    CHECK(state.buttons[1] != 0 && (state.actions & PORT3DS_ACTION_WALK) == 0);
    state = Press(PORT3DS_MAP_A);
    Port3dsRemapButtons(map, false, &remap, &state);
    CHECK(state.buttons[1] == 0 && (state.actions & PORT3DS_ACTION_WALK) != 0);
}

static void CheckHeldAcrossChange()
{
    Port3dsControlMap swapped = Port3dsDefaultControlMap();
    Port3dsAssignButton(&swapped, PORT3DS_MAP_A, PORT3DS_MAP_B);
    Port3dsRemapState remap = {};
    Port3dsMappedState state = Press(PORT3DS_MAP_B);
    Port3dsRemapButtons(Port3dsDefaultControlMap(), false, &remap, &state);
    CHECK(state.buttons[0] != 0);

    // B stays quiet until released, while an unchanged button still works.
    state = Press(PORT3DS_MAP_B);
    state.buttons[2] = state.buttons[0];
    Port3dsRemapButtons(swapped, false, &remap, &state);
    CHECK(Port3dsHeldMapInputs(state) == (1u << PORT3DS_MAP_X));
    state = Press(PORT3DS_MAP_B);
    Port3dsRemapButtons(swapped, false, &remap, &state);
    CHECK(Port3dsHeldMapInputs(state) == 0);
    Port3dsMappedState neutral = {};
    Port3dsRemapButtons(swapped, false, &remap, &neutral);
    state = Press(PORT3DS_MAP_B);
    Port3dsRemapButtons(swapped, false, &remap, &state);
    CHECK(Port3dsHeldMapInputs(state) == (1u << PORT3DS_MAP_A));
}

// One frame with these physical inputs down; returns the functions that act.
static unsigned Frame(const Port3dsControlMap &map, bool inMenu, Port3dsRemapState *remap, unsigned inputs)
{
    Port3dsMappedState state = {};
    Port3dsMapHeldInputs(Port3dsDefaultControlMap(), inputs, &state);
    CHECK(Port3dsHeldMapInputs(state) == inputs);
    Port3dsRemapButtons(inMenu ? Port3dsDefaultControlMap() : map, inMenu, remap, &state);
    return Port3dsHeldMapInputs(state);
}

static unsigned FunctionOf(const Port3dsControlMap &map, int input)
{
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++)
        if (map.buttons[i] == input)
            return 1u << i;
    return 0;
}

static bool UsedByMenus(int input)
{
    return input != PORT3DS_MAP_L && input != PORT3DS_MAP_R && input != PORT3DS_MAP_SELECT &&
           input != PORT3DS_MAP_SELECT_L && input != PORT3DS_MAP_SELECT_R && input != PORT3DS_MAP_SELECT_UP &&
           input != PORT3DS_MAP_SELECT_DOWN;
}

static void CheckMenuSides(const Port3dsControlMap &map)
{
    for (int i = 0; i < PORT3DS_MAP_INPUTS; i++) {
        const unsigned input = 1u << i;
        const unsigned function = FunctionOf(map, i);

        // Held since before the menu opened: inert there, then working again in play.
        Port3dsRemapState remap = {};
        CHECK(Frame(map, false, &remap, 0) == 0);
        CHECK(Frame(map, false, &remap, input) == function);
        CHECK(Frame(map, true, &remap, input) == 0);
        CHECK(Frame(map, true, &remap, input) == 0);
        CHECK(remap.resumed == 0);
        CHECK(Frame(map, false, &remap, input) == function);
        CHECK(remap.resumed == input);
        CHECK(Frame(map, false, &remap, input) == function);
        CHECK(remap.resumed == 0);

        // Released and pressed again in the menu, it is a press of the menu.
        CHECK(Frame(map, true, &remap, input) == 0);
        CHECK(Frame(map, true, &remap, 0) == 0);
        CHECK(Frame(map, true, &remap, input) == input);
        CHECK(Frame(map, true, &remap, input) == input);

        // In play it waits for its release, unless no menu uses the button.
        const unsigned passed = UsedByMenus(i) ? 0 : function;
        CHECK(Frame(map, false, &remap, input) == passed);
        CHECK(remap.resumed == 0);
        CHECK(Frame(map, false, &remap, input) == passed);
        // A menu opened and closed meanwhile does not bring it back.
        CHECK(Frame(map, true, &remap, input) == 0);
        CHECK(Frame(map, false, &remap, input) == passed);
        CHECK(Frame(map, false, &remap, 0) == 0);
        CHECK(Frame(map, false, &remap, input) == function);

        // First pressed after the menu closed, it acts at once.
        CHECK(Frame(map, true, &remap, 0) == 0);
        CHECK(Frame(map, false, &remap, input) == function);
        CHECK(remap.resumed == 0);
    }

    // Each button keeps its own side while several are down.
    const unsigned a = 1u << PORT3DS_MAP_A, b = 1u << PORT3DS_MAP_B, r = 1u << PORT3DS_MAP_R;
    Port3dsRemapState remap = {};
    CHECK(Frame(map, false, &remap, a) == FunctionOf(map, PORT3DS_MAP_A));
    CHECK(Frame(map, true, &remap, a) == 0);
    CHECK(Frame(map, true, &remap, a | b | r) == (b | r));
    CHECK(Frame(map, false, &remap, a | b | r) ==
          (FunctionOf(map, PORT3DS_MAP_A) | FunctionOf(map, PORT3DS_MAP_R)));
    CHECK(remap.resumed == a);

    // Start opens and closes the menu, so it always passes.
    remap = Port3dsRemapState();
    for (int frame = 0; frame < 6; frame++) {
        const bool inMenu = frame == 2 || frame == 3;
        Port3dsMappedState state = {};
        state.buttons[11] = 0x80;
        Port3dsRemapButtons(inMenu ? Port3dsDefaultControlMap() : map, inMenu, &remap, &state);
        CHECK(state.buttons[11] == 0x80);
    }
}

static void CheckMenuPresses()
{
    CheckMenuSides(Port3dsDefaultControlMap());
    Port3dsControlMap swapped = Port3dsDefaultControlMap();
    Port3dsAssignButton(&swapped, PORT3DS_MAP_A, PORT3DS_MAP_B);
    Port3dsAssignButton(&swapped, PORT3DS_MAP_L, PORT3DS_MAP_R);
    Port3dsAssignButton(&swapped, PORT3DS_MAP_SELECT_UP, PORT3DS_MAP_X);
    CheckMenuSides(swapped);

    // An input that was given another function in the menu waits for its release.
    const unsigned r = 1u << PORT3DS_MAP_R;
    Port3dsRemapState remap = {};
    CHECK(Frame(Port3dsDefaultControlMap(), false, &remap, r) == r);
    CHECK(Frame(Port3dsDefaultControlMap(), true, &remap, r) == 0);
    CHECK(Frame(swapped, false, &remap, r) == 0);
    CHECK(remap.resumed == 0);
    CHECK(Frame(swapped, false, &remap, 0) == 0);
    CHECK(Frame(swapped, false, &remap, r) == FunctionOf(swapped, PORT3DS_MAP_R));
}

static Port3dsStickConfig Config(int sensitivity, int deadzone, int curve)
{
    Port3dsStickConfig cfg;
    cfg.sensitivityPct = sensitivity;
    cfg.deadzonePct = deadzone;
    cfg.curveMode = curve;
    return cfg;
}

static Port3dsMappedState Route(const Port3dsControlMap &map, int cx, int cy, int sx, int sy,
                                const Port3dsStickConfig &circle, const Port3dsStickConfig &cstick)
{
    const Port3dsInputState input = {0, cx, cy, sx, sy};
    Port3dsMappedState state = {};
    Port3dsRouteSticks(input, map, circle, cstick, &state);
    return state;
}

static void CheckDefaultRouting()
{
    // Default routing reproduces the direct mapping exactly for all tuning values.
    const int sensitivities[] = {25, 100, 200};
    for (int s = 0; s < 3; s++) {
        for (int curve = 0; curve < PORT_3DS_STICK_CURVE_COUNT; curve++) {
            const Port3dsStickConfig circle = Config(sensitivities[s], 10, curve);
            const Port3dsStickConfig cstick = Config(sensitivities[2 - s], 5 + s * 15, curve);
            Port3dsCStickConfig cstickCfg;
            cstickCfg.sensitivityPct = PORT_3DS_CSTICK_SENS_DEFAULT;
            cstickCfg.deadzonePct = cstick.deadzonePct;
            for (int x = -160; x <= 160; x += 20) {
                for (int y = -160; y <= 160; y += 20) {
                    const Port3dsInputState input = {0, x, y, y, x};
                    Port3dsChordState chord = {};
                    Port3dsMappedState direct;
                    Port3dsMapInput(input, &direct, &chord, &cstickCfg, &circle, curve);
                    const Port3dsMappedState routed =
                        Route(Port3dsDefaultControlMap(), x, y, y, x, circle, cstick);
                    CHECK(direct.leftX == routed.leftX && direct.leftY == routed.leftY);
                    CHECK(direct.rightX == routed.rightX && direct.rightY == routed.rightY);
                }
            }
        }
    }
}

static void CheckAxisInvariants()
{
    const Port3dsStickConfig cfg = Config(100, 10, 0);
    int maps = 0;
    for (int code = 0; code < 256; code++) {
        Port3dsControlMap map = Port3dsDefaultControlMap();
        for (int axis = 0; axis < PORT3DS_AXES; axis++)
            map.axes[axis] = (unsigned char)((code >> (axis * 2)) & 3);
        if (!Port3dsControlMapValid(map))
            continue;
        maps++;
        for (int flags = 0; flags < 16; flags++) {
            for (int axis = 0; axis < PORT3DS_AXES; axis++)
                map.inverted[axis] = (unsigned char)((flags >> axis) & 1);
            // Each source moves exactly one game axis, in opposite directions.
            for (int source = 0; source < PORT3DS_AXES; source++) {
                int raw[4] = {0, 0, 0, 0};
                raw[source] = 120;
                const Port3dsMappedState up = Route(map, raw[0], raw[1], raw[2], raw[3], cfg, cfg);
                raw[source] = -120;
                const Port3dsMappedState down = Route(map, raw[0], raw[1], raw[2], raw[3], cfg, cfg);
                const int first[4] = {up.leftX, up.leftY, up.rightX, up.rightY};
                const int second[4] = {down.leftX, down.leftY, down.rightX, down.rightY};
                for (int axis = 0; axis < PORT3DS_AXES; axis++) {
                    if (map.axes[axis] == source)
                        CHECK(first[axis] != 0 && first[axis] == -second[axis]);
                    else
                        CHECK(first[axis] == 0 && second[axis] == 0);
                }
            }
        }
    }
    CHECK(maps == 24);
}

static void CheckPresetsAndInversion()
{
    Port3dsControlMap map = Port3dsDefaultControlMap();
    map.inverted[PORT3DS_AXIS_CAMERA_Y] = 1;
    Port3dsSetStickPreset(&map, PORT3DS_STICKS_SWAPPED);
    CHECK(Port3dsControlMapValid(map) && Port3dsGetStickPreset(map) == PORT3DS_STICKS_SWAPPED);
    CHECK(map.inverted[PORT3DS_AXIS_CAMERA_Y] == 1);

    const Port3dsStickConfig cfg = Config(100, 10, 0);
    const Port3dsMappedState plain = Route(Port3dsDefaultControlMap(), 0, 0, 90, 60, cfg, cfg);
    const Port3dsMappedState state = Route(map, 90, 60, 0, 0, cfg, cfg);
    CHECK(state.leftX == 0 && state.leftY == 0);
    CHECK(state.rightX == plain.rightX && state.rightY == -plain.rightY);

    // Sensitivity shapes movement but leaves camera axes at full range.
    const Port3dsStickConfig slow = Config(25, 10, 0);
    CHECK(Route(map, 90, 0, 0, 0, slow, cfg).rightX == plain.rightX ||
          Route(map, 90, 0, 0, 0, slow, cfg).rightX == Route(map, 90, 0, 0, 0, cfg, cfg).rightX);
    CHECK(Route(map, 0, 0, 70, 0, cfg, slow).leftX < Route(map, 0, 0, 70, 0, cfg, cfg).leftX);

    CHECK(strcmp(Port3dsAxisDirectionName(map, PORT3DS_AXIS_CAMERA_Y, true), "Circle Pad Up") == 0);
    CHECK(strcmp(Port3dsAxisDirectionName(map, PORT3DS_AXIS_MOVE_X, true), "C-Stick Right") == 0);

    CHECK(Port3dsAssignAxis(&map, PORT3DS_AXIS_MOVE_X, PORT3DS_SOURCE_CIRCLE_X) == PORT3DS_AXIS_CAMERA_X);
    CHECK(Port3dsGetStickPreset(map) == PORT3DS_STICKS_CUSTOM);
}

static void CheckAxisCycle()
{
    // Four steps visit every source once and restore the starting map.
    Port3dsControlMap map = Port3dsDefaultControlMap();
    Port3dsAxisCycle cycle = {};
    unsigned visited = 0;
    for (int i = 0; i < PORT3DS_AXES; i++) {
        Port3dsCycleAxis(&cycle, &map, PORT3DS_AXIS_MOVE_Y, 1);
        CHECK(Port3dsControlMapValid(map));
        visited |= 1u << map.axes[PORT3DS_AXIS_MOVE_Y];
    }
    CHECK(visited == 15u && Same(map, Port3dsDefaultControlMap()));
    Port3dsCycleAxis(&cycle, &map, PORT3DS_AXIS_MOVE_Y, 1);
    Port3dsCycleAxis(&cycle, &map, PORT3DS_AXIS_MOVE_Y, -1);
    CHECK(Same(map, Port3dsDefaultControlMap()));

    // A map changed elsewhere becomes the new starting point.
    Port3dsSetStickPreset(&map, PORT3DS_STICKS_SWAPPED);
    const Port3dsControlMap swapped = map;
    for (int i = 0; i < PORT3DS_AXES; i++)
        Port3dsCycleAxis(&cycle, &map, PORT3DS_AXIS_MOVE_Y, -1);
    CHECK(Same(map, swapped));
}

static void CheckImport()
{
    Port3dsControlMap map = Port3dsDefaultControlMap();
    const bool none[6] = {false, false, false, false, false, false};
    Port3dsImportStickInversions(&map, none);
    CHECK(Same(map, Port3dsDefaultControlMap()));

    // The X inversion belongs to the stick, so it follows the swap to game Y.
    const bool flags[6] = {true, false, false, true, true, false};
    Port3dsImportStickInversions(&map, flags);
    CHECK(Port3dsControlMapValid(map));
    CHECK(map.axes[PORT3DS_AXIS_MOVE_X] == PORT3DS_SOURCE_CIRCLE_Y);
    CHECK(map.axes[PORT3DS_AXIS_MOVE_Y] == PORT3DS_SOURCE_CIRCLE_X);
    CHECK(map.inverted[PORT3DS_AXIS_MOVE_X] == 0 && map.inverted[PORT3DS_AXIS_MOVE_Y] == 1);
    CHECK(map.axes[PORT3DS_AXIS_CAMERA_Y] == PORT3DS_SOURCE_CSTICK_Y);
    CHECK(map.inverted[PORT3DS_AXIS_CAMERA_X] == 0 && map.inverted[PORT3DS_AXIS_CAMERA_Y] == 1);
}

static void CheckText()
{
    char text[PORT3DS_CONTROL_MAP_TEXT];
    Port3dsControlMap read;
    CHECK(Port3dsEncodeControlMap(Port3dsDefaultControlMap(), text, sizeof(text)));
    CHECK(strcmp(text, "1:ABCDEFGHIJKLMNOPQ:0123:0000") == 0);
    CHECK(!Port3dsEncodeControlMap(Port3dsDefaultControlMap(), text, sizeof(text) - 1));

    Port3dsControlMap map = Port3dsDefaultControlMap();
    Port3dsAssignButton(&map, PORT3DS_MAP_SELECT_L, PORT3DS_MAP_SELECT);
    Port3dsSetStickPreset(&map, PORT3DS_STICKS_SWAPPED);
    map.inverted[PORT3DS_AXIS_MOVE_Y] = 1;
    CHECK(Port3dsEncodeControlMap(map, text, sizeof(text)));
    CHECK(strcmp(text, "1:ABCDEFGHJIKLMNOPQ:2301:0100") == 0);
    CHECK(Port3dsDecodeControlMap(text, &read) && Same(map, read));

    const char *invalid[] = {
        "",
        "1",
        "2:ABCDEFGHIJKLMNOPQ:0123:0000",
        "1:ABCDEFGHIJKLMNOPQ:0123:000",
        "1:ABCDEFGHIJKLMNOPQ:0123:00000",
        "1:AACDEFGHIJKLMNOPQ:0123:0000",
        "1:ABCDEFGHIJKLMNOPR:0123:0000",
        "1:abcdefghijklmnopq:0123:0000",
        "1:ABCDEFGHIJKLMNOPQ:0122:0000",
        "1:ABCDEFGHIJKLMNOPQ:0124:0000",
        "1:ABCDEFGHIJKLMNOPQ:0123:0002",
        "1:ABCDEFGHIJKLMNOPQ-0123:0000",
        "1:ABCDEFGHIJKLMNOPQ:0123-0000",
    };
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        read = map;
        CHECK(!Port3dsDecodeControlMap(invalid[i], &read));
        CHECK(Same(read, Port3dsDefaultControlMap()));
    }
    CHECK(!Port3dsDecodeControlMap(NULL, &read));

    map.axes[0] = map.axes[1];
    CHECK(!Port3dsControlMapValid(map) && !Port3dsEncodeControlMap(map, text, sizeof(text)));
}

static void CheckCapture()
{
    Port3dsCaptureState capture = {};
    CHECK(Port3dsCaptureTake(&capture) == PORT3DS_CAPTURE_IDLE);
    Port3dsCaptureBegin(&capture);
    // The button that opened the capture is ignored until released.
    Port3dsCaptureFeed(&capture, 1u << PORT3DS_MAP_A, false);
    CHECK(Port3dsCaptureTake(&capture) == PORT3DS_CAPTURE_WAITING);
    Port3dsCaptureFeed(&capture, 0, false);
    Port3dsCaptureFeed(&capture, 1u << PORT3DS_MAP_SELECT_L, false);
    Port3dsCaptureFeed(&capture, 1u << PORT3DS_MAP_B, false);
    CHECK(Port3dsCaptureTake(&capture) == PORT3DS_MAP_SELECT_L);
    CHECK(Port3dsCaptureTake(&capture) == PORT3DS_CAPTURE_IDLE);

    Port3dsCaptureBegin(&capture);
    Port3dsCaptureFeed(&capture, 0, false);
    Port3dsCaptureFeed(&capture, 0, true);
    CHECK(Port3dsCaptureTake(&capture) == PORT3DS_CAPTURE_CANCELLED);
}

// Route a fully pushed touch stick with no physical stick deflected.
static Port3dsMappedState RouteTouch(const Port3dsControlMap &map, PortTouchStick stick, int dx, int dy)
{
    int raw[4] = {0, 0, 0, 0};
    int x, y;
    PortTouchStickVector(stick, PortTouchStickCenterX(stick) + dx, PORT_TOUCH_STICK_CENTER_Y + dy, &x, &y);
    const int first = stick == PORT_TOUCH_STICK_LEFT ? 0 : 2;
    PortTouchStickMerge(x, y, &raw[first], &raw[first + 1]);
    const Port3dsStickConfig config = Config(100, 10, PORT_3DS_STICK_CURVE_LINEAR);
    return Route(map, raw[0], raw[1], raw[2], raw[3], config, config);
}

static void CheckTouchStickRouting()
{
    Port3dsControlMap map = Port3dsDefaultControlMap();
    Port3dsMappedState left = RouteTouch(map, PORT_TOUCH_STICK_LEFT, PORT_TOUCH_STICK_TRAVEL, 0);
    Port3dsMappedState right = RouteTouch(map, PORT_TOUCH_STICK_RIGHT, PORT_TOUCH_STICK_TRAVEL, 0);
    CHECK(left.leftX > 0 && left.rightX == 0);
    CHECK(right.rightX > 0 && right.leftX == 0);

    // Swapped sticks give the left touch stick the camera and the right one movement.
    Port3dsSetStickPreset(&map, PORT3DS_STICKS_SWAPPED);
    left = RouteTouch(map, PORT_TOUCH_STICK_LEFT, PORT_TOUCH_STICK_TRAVEL, 0);
    right = RouteTouch(map, PORT_TOUCH_STICK_RIGHT, PORT_TOUCH_STICK_TRAVEL, 0);
    CHECK(left.rightX > 0 && left.leftX == 0);
    CHECK(right.leftX > 0 && right.rightX == 0);

    // Inversion follows the game axis, whichever stick drives it.
    const int cameraUp = RouteTouch(map, PORT_TOUCH_STICK_LEFT, 0, -PORT_TOUCH_STICK_TRAVEL).rightY;
    map.inverted[PORT3DS_AXIS_CAMERA_Y] = 1;
    CHECK(cameraUp != 0);
    CHECK(RouteTouch(map, PORT_TOUCH_STICK_LEFT, 0, -PORT_TOUCH_STICK_TRAVEL).rightY == -cameraUp);
}

int main()
{
    CheckTouchStickRouting();
    CheckDefaults();
    CheckSwap();
    CheckStartAndDiagnostics();
    CheckHeldAcrossChange();
    CheckMenuPresses();
    CheckDefaultRouting();
    CheckAxisInvariants();
    CheckPresetsAndInversion();
    CheckAxisCycle();
    CheckImport();
    CheckText();
    CheckCapture();
    if (failures) {
        fprintf(stderr, "control_map_3ds_test: %d failed\n", failures);
        return 1;
    }
    printf("control_map_3ds_test: ok\n");
    return 0;
}
