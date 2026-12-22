#include "../source/input_script_3ds.h"
#include "draw_passes_3ds.h"
#include "fx_fill_3ds.h"
#include "sweep_ground_3ds.h"
#include "vertex_path_3ds.h"
#include "vfx_settings_3ds.h"
#include "wide_aa_3ds.h"

#include <math.h>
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

static Port3dsInputScript script;

static void CheckParse()
{
    const char *text = "# ride forward\n"
                       "\n"
                       "0 -\n"
                       "500 y   # mount\n"
                       "1000\tA+ZR 0 156\r\n"
                       "2500 a+DLEFT+select -156 0 20 -30\n"
                       "4000 - 0 0 0 0";
    CHECK(Port3dsParseInputScript(text, &script) == 0);
    CHECK(script.count == 5);

    CHECK(script.steps[0].time == 0);
    CHECK(script.steps[0].input.buttons == 0);

    CHECK(script.steps[1].time == 500);
    CHECK(script.steps[1].input.buttons == PORT3DS_BUTTON_Y);
    CHECK(script.steps[1].input.circleX == 0 && script.steps[1].input.circleY == 0);

    CHECK(script.steps[2].time == 1000);
    CHECK(script.steps[2].input.buttons == (PORT3DS_BUTTON_A | PORT3DS_BUTTON_ZR));
    CHECK(script.steps[2].input.circleX == 0 && script.steps[2].input.circleY == 156);
    CHECK(script.steps[2].input.cStickX == 0 && script.steps[2].input.cStickY == 0);

    CHECK(script.steps[3].time == 2500);
    CHECK(script.steps[3].input.buttons ==
          (PORT3DS_BUTTON_A | PORT3DS_BUTTON_DPAD_LEFT | PORT3DS_BUTTON_SELECT));
    CHECK(script.steps[3].input.circleX == -156 && script.steps[3].input.circleY == 0);
    CHECK(script.steps[3].input.cStickX == 20 && script.steps[3].input.cStickY == -30);

    CHECK(script.steps[4].time == 4000 && script.steps[4].input.buttons == 0);
}

static void CheckEveryButtonName()
{
    const char *text = "0 A+B+X+Y+L+R+ZL+ZR+SELECT+START+DUP+DDOWN+DLEFT+DRIGHT\n";
    CHECK(Port3dsParseInputScript(text, &script) == 0);
    CHECK(script.count == 1);
    CHECK(script.steps[0].input.buttons ==
          (PORT3DS_BUTTON_A | PORT3DS_BUTTON_B | PORT3DS_BUTTON_X | PORT3DS_BUTTON_Y | PORT3DS_BUTTON_L |
           PORT3DS_BUTTON_R | PORT3DS_BUTTON_ZL | PORT3DS_BUTTON_ZR | PORT3DS_BUTTON_SELECT | PORT3DS_BUTTON_START |
           PORT3DS_BUTTON_DPAD_UP | PORT3DS_BUTTON_DPAD_DOWN | PORT3DS_BUTTON_DPAD_LEFT | PORT3DS_BUTTON_DPAD_RIGHT));
}

static void CheckErrors()
{
    // Each returns its bad line and no steps
    CHECK(Port3dsParseInputScript("0 -\n100 HOME\n", &script) == 2 && script.count == 0);
    CHECK(Port3dsParseInputScript("0 A+\n", &script) == 1 && script.count == 0);
    CHECK(Port3dsParseInputScript("0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 - 0 0 0 0 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 - 157 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 - 0 -157\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 - 1x\n", &script) == 1);
    CHECK(Port3dsParseInputScript("-1 -\n", &script) == 1);
    CHECK(Port3dsParseInputScript("abc -\n", &script) == 1);
    CHECK(Port3dsParseInputScript("100 -\n# same time\n100 A\n", &script) == 3);
    CHECK(Port3dsParseInputScript("100 -\n50 A\n", &script) == 2);

    char longLine[PORT3DS_SCRIPT_MAX_LINE + 8];
    memset(longLine, ' ', sizeof(longLine));
    memcpy(longLine, "0 A", 3);
    longLine[sizeof(longLine) - 1] = '\0';
    CHECK(Port3dsParseInputScript(longLine, &script) == 1);

    static char many[PORT3DS_SCRIPT_MAX_STEPS * 16 + 32];
    int length = 0;
    for (int i = 0; i <= PORT3DS_SCRIPT_MAX_STEPS; i++)
        length += snprintf(many + length, sizeof(many) - length, "%d -\n", i * 10);
    CHECK(Port3dsParseInputScript(many, &script) == PORT3DS_SCRIPT_MAX_STEPS + 1);
    many[length - (int)strlen("1280 -\n")] = '\0';
    CHECK(Port3dsParseInputScript(many, &script) == 0 && script.count == PORT3DS_SCRIPT_MAX_STEPS);
}

static void CheckEmpty()
{
    CHECK(Port3dsParseInputScript("", &script) == 0 && script.count == 0);
    CHECK(Port3dsParseInputScript("# nothing\n\n", &script) == 0 && script.count == 0);
    CHECK(Port3dsInputScriptStep(script, -1, 0) == -1);
    CHECK(Port3dsInputScriptStep(script, -1, 100000) == -1);
}

static void CheckTiming()
{
    CHECK(Port3dsParseInputScript("200 A\n1000 X\n1500 -\n", &script) == 0);
    CHECK(Port3dsInputScriptStep(script, -1, 0) == -1);
    CHECK(Port3dsInputScriptStep(script, -1, 199) == -1);
    CHECK(Port3dsInputScriptStep(script, -1, 200) == 0);
    CHECK(Port3dsInputScriptStep(script, 0, 999) == 0);
    CHECK(Port3dsInputScriptStep(script, 0, 1000) == 1);
    CHECK(Port3dsInputScriptStep(script, 1, 1499) == 1);
    CHECK(Port3dsInputScriptStep(script, 1, 1500) == 2);
    // The last step stays in force
    CHECK(Port3dsInputScriptStep(script, 2, 0xffffffffu) == 2);

    // A late frame advances one step only
    CHECK(Port3dsInputScriptStep(script, -1, 1500) == 0);
    CHECK(Port3dsInputScriptStep(script, 0, 1500) == 1);
    CHECK(Port3dsInputScriptStep(script, 1, 0xffffffffu) == 2);

    CHECK(Port3dsParseInputScript("0 B\n", &script) == 0);
    CHECK(Port3dsInputScriptStep(script, -1, 0) == 0);
}

// Verify map-point steering script syntax and angle calculation
static void CheckSteer()
{
    CHECK(Port3dsParseInputScript("0 A @2400,-1154\n100 A @-10,20 30\n200 - 40 0\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].steer && script.steps[0].targetX == 2400 && script.steps[0].targetY == -1154);
    CHECK(script.steps[0].input.buttons == PORT3DS_BUTTON_A && script.steps[0].input.circleX == 0);
    CHECK(script.steps[1].steer && script.steps[1].targetX == -10 && script.steps[1].input.circleY == 30);
    CHECK(!script.steps[2].steer && script.steps[2].input.circleX == 40);
    CHECK(Port3dsParseInputScript("0 A @2400\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 A @x,1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 A @1,4001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 A 0 @1,1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 A @1,1 0 0 0 0\n", &script) == 1);

    Port3dsScriptStep step;
    memset(&step, 0, sizeof(step));
    step.steer = true;
    step.targetX = 0;
    step.targetY = 100;
    Port3dsInputState input;
    // Vehicle: straight ahead, a little and far left
    memset(&input, 0, sizeof(input));
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 0.0f, true, &input);
    CHECK(input.circleX == 0 && input.circleY == 0);
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, -15.0f, 0.0f, true, &input);
    CHECK(input.circleX == -52);
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, -90.0f, 0.0f, true, &input);
    CHECK(input.circleX == -156);
    // Behind, wrapped through 180
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 170.0f, 0.0f, true, &input);
    CHECK(input.circleX == 156);
    step.targetX = -100;
    step.targetY = 0;
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 75.0f, 0.0f, true, &input);
    CHECK(input.circleX == -52);
    // On foot: relative to the camera
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 90.0f, false, &input);
    CHECK(input.circleX == 0 && input.circleY == 156);
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 0.0f, false, &input);
    CHECK(input.circleX == -156 && input.circleY == 0);
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 180.0f, false, &input);
    CHECK(input.circleX == 156 && input.circleY == 0);
    // Arrival within the radius ends the step
    step.targetX = 10;
    step.targetY = 10;
    CHECK(Port3dsInputScriptArrived(step, 14.0f, 13.0f));
    CHECK(!Port3dsInputScriptArrived(step, 15.0f, 14.0f));
    CHECK(Port3dsParseInputScript("0 A @0,100\n5000 X\n6000 -\n", &script) == 0);
    CHECK(Port3dsInputScriptStep(script, 0, 100, true) == 1);
    CHECK(Port3dsInputScriptStep(script, 0, 100, false) == 0);
    CHECK(Port3dsInputScriptStep(script, -1, 0, true) == 0);
    CHECK(Port3dsInputScriptStep(script, 2, 100, true) == 2);
    // Without a point nothing changes
    step.steer = false;
    input.circleX = 7;
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 0.0f, true, &input);
    CHECK(input.circleX == 7);
    CHECK(!Port3dsInputScriptArrived(step, 10.0f, 10.0f));
}

// Verify stall-recovery side-stepping and traffic pace throttling
static void CheckPace()
{
    Port3dsScriptStep step;
    memset(&step, 0, sizeof(step));
    step.steer = true;
    step.targetX = 0;
    step.targetY = 100;
    Port3dsInputState input;
    memset(&input, 0, sizeof(input));
    // A side-step turns the bearing left
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 0.0f, true, &input, 30.0f);
    CHECK(input.circleX == -104);
    Port3dsInputScriptSteer(step, 0.0f, 0.0f, 0.0f, 0.0f, false, &input, -90.0f);
    CHECK(input.circleX == 156 && input.circleY == 0);

    Port3dsSteerState state;
    memset(&state, 0, sizeof(state));
    CHECK(Port3dsInputScriptAside(&state, false, 0.0f, 0.0f, 1000) == 0.0f);
    // Moving: no side-step
    CHECK(Port3dsInputScriptAside(&state, true, 0.0f, 1.0f, 2000) == 0.0f);
    CHECK(Port3dsInputScriptAside(&state, true, 0.0f, 3.0f, 2500) == 0.0f);
    // Checked once per interval
    CHECK(Port3dsInputScriptAside(&state, true, 0.0f, 3.2f, 3000) == 0.0f);
    // Stalled over the interval: left
    CHECK(Port3dsInputScriptAside(&state, true, 0.0f, 3.5f, 4000) == 90.0f);
    CHECK(Port3dsInputScriptAside(&state, true, 5.0f, 3.5f, 5499) == 90.0f);
    // Its end restarts the check
    CHECK(Port3dsInputScriptAside(&state, true, 6.0f, 3.5f, 5500) == 0.0f);
    CHECK(Port3dsInputScriptAside(&state, true, 6.5f, 3.5f, 6999) == 0.0f);
    // Stalled again: right
    CHECK(Port3dsInputScriptAside(&state, true, 6.5f, 3.5f, 7000) == -90.0f);
    // Outside steering the side-step ends
    CHECK(Port3dsInputScriptAside(&state, false, 6.5f, 3.5f, 7100) == 0.0f);
    CHECK(Port3dsInputScriptAside(&state, true, 6.5f, 3.5f, 7200) == 0.0f);

    // Pace: on foot unchanged
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsInputScriptPace(false, 20.0f, 0.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A);
    // Clear road under the cap: pedal
    Port3dsInputScriptPace(true, 6.0f, 25.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A);
    // Over the cap: coast
    Port3dsInputScriptPace(true, 8.0f, 25.0f, false, &input);
    CHECK(input.buttons == 0);
    // Traffic within the coast gap
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsInputScriptPace(true, 5.0f, 15.0f, false, &input);
    CHECK(input.buttons == 0);
    // Close traffic: brake, unless nearly stopped
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsInputScriptPace(true, 5.0f, 8.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_X);
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsInputScriptPace(true, 2.0f, 8.0f, false, &input);
    CHECK(input.buttons == 0);
    // Stalled in a vehicle: Y alone
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsInputScriptPace(true, 0.0f, 25.0f, true, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_Y);
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsInputScriptPace(false, 0.0f, 25.0f, true, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A);
}

// Verify warp, look, snap, time, and weather script commands
static void CheckCommands()
{
    const char *text = "0 weather 1\n"
                       "10 TIME 12:05\n"
                       "20 warp 2267 -1171\n"
                       "30 warp -2026 160 -90 67\n"
                       "40 look 270\n"
                       "50 snap -\n"
                       "60 snap grove.N_0\n"
                       "70 A\n";
    CHECK(Port3dsParseInputScript(text, &script) == 0);
    CHECK(script.count == 8);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_WEATHER && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_TIME && script.steps[1].args[0] == 12 &&
          script.steps[1].args[1] == 5);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_WARP && script.steps[2].args[0] == 2267 &&
          script.steps[2].args[1] == -1171 && script.steps[2].args[2] == 0 && script.steps[2].args[4] == 0);
    CHECK(script.steps[3].args[0] == -2026 && script.steps[3].args[1] == 160 && script.steps[3].args[2] == -90);
    // Optional search height
    CHECK(script.steps[3].args[3] == 67 && script.steps[3].args[4] == 1);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_LOOK && script.steps[4].args[0] == 270);
    CHECK(script.steps[5].command == PORT3DS_SCRIPT_SNAP && strcmp(script.steps[5].label, "-") == 0);
    CHECK(strcmp(script.steps[6].label, "grove.N_0") == 0);
    // Command steps hold no input
    CHECK(script.steps[2].input.buttons == 0 && !script.steps[2].steer);
    CHECK(script.steps[7].command == PORT3DS_SCRIPT_INPUT && script.steps[7].input.buttons == PORT3DS_BUTTON_A);

    CHECK(Port3dsParseInputScript("0 warp 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 warp 1 2 3 4 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 warp 1 2 3 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 warp 4001 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 warp 0 0 361\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 look\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 snap\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 snap a/b\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 snap 0123456789abcdef\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 time 12\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 time 24:00\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 time 12:60\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 weather 23\n", &script) == 1);
}

// Verify script name directive parsing and character limits
static void CheckName()
{
    CHECK(Port3dsParseInputScript("0 name tour-1\n", &script) == 0);
    CHECK(script.count == 1 && script.steps[0].command == PORT3DS_SCRIPT_NAME);
    CHECK(strcmp(script.steps[0].label, "tour-1") == 0);
    CHECK(Port3dsParseInputScript("0 name menupgs\n", &script) == 0);
    CHECK(Port3dsParseInputScript("0 name menupages\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 name Tour\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 name tour_1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 name\n", &script) == 1);
}

// Verify a cue's word, its text to the end of the line, and the time it counts down to
static void CheckCue()
{
    CHECK(Port3dsParseInputScript("0 cue table lay it flat, on a table   # comment\n"
                                  "5 traffic 0\n"
                                  "3000 CUE slow-l\n"
                                  "4000 cue hold  abcdefghijklmnopqrstuvwx\r\n"
                                  "5000 cue -\n"
                                  "6000 cue done\n"
                                  "7000 name other\n"
                                  "9000 quit\n", &script) == 0);
    char text[PORT3DS_SCRIPT_CUE_TEXT + 1];
    CHECK(script.count == 8 && script.steps[0].command == PORT3DS_SCRIPT_CUE);
    CHECK(strcmp(script.steps[0].label, "table") == 0);
    Port3dsScriptCueText(script.steps[0], text);
    CHECK(strcmp(text, "lay it flat, on a table") == 0);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_CUE && strcmp(script.steps[2].label, "slow-l") == 0);
    Port3dsScriptCueText(script.steps[2], text);
    CHECK(text[0] == '\0');
    Port3dsScriptCueText(script.steps[3], text);
    CHECK(strcmp(text, "abcdefghijklmnopqrstuvwx") == 0);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_CUE && strcmp(script.steps[4].label, "-") == 0);
    CHECK(Port3dsInputScriptCueEnd(script, 0) == 3000);
    CHECK(Port3dsInputScriptCueEnd(script, 3) == 5000);
    CHECK(Port3dsInputScriptCueEnd(script, 5) == 9000);
    CHECK(Port3dsInputScriptCueEnd(script, 7) == 9000);
    CHECK(Port3dsParseInputScript("0 cue\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cue - text\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cue eightlet\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cue Table\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cue hold abcdefghijklmnopqrstuvwxy\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cue hold a~b\n", &script) == 1);
}

// Verify burning aircraft script command bounds and arguments
static void CheckBurn()
{
    CHECK(Port3dsParseInputScript("0 burn 2800 -2950 150 90 40\n10 BURN -4000 4000 -1000 -360 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_BURN && script.steps[0].args[0] == 2800 &&
          script.steps[0].args[1] == -2950 && script.steps[0].args[2] == 150 && script.steps[0].args[3] == 90 &&
          script.steps[0].args[4] == 40);
    CHECK(script.steps[1].args[0] == -4000 && script.steps[1].args[1] == 4000 && script.steps[1].args[2] == -1000 &&
          script.steps[1].args[3] == -360 && script.steps[1].args[4] == 1);
    CHECK(Port3dsParseInputScript("0 burn 1 2 3 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 burn 1 2 3 4 5 6\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 burn 4001 2 3 4 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 burn 1 2 1001 4 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 burn 1 2 3 361 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 burn 1 2 3 4 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 burn 1 2 3 4 61\n", &script) == 1);
}

// Verify damaged car script command bounds and arguments
static void CheckDamage()
{
    CHECK(Port3dsParseInputScript("0 damage 2050 1340 180 15 640\n10 DAMAGE -4000 4000 -360 0 1\n"
                                  "20 damage 4000 -4000 360 40 1000\n",
                                  &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_DAMAGE && script.steps[0].args[0] == 2050 &&
          script.steps[0].args[1] == 1340 && script.steps[0].args[2] == 180 && script.steps[0].args[3] == 15 &&
          script.steps[0].args[4] == 640);
    CHECK(script.steps[1].args[0] == -4000 && script.steps[1].args[1] == 4000 && script.steps[1].args[2] == -360 &&
          script.steps[1].args[3] == 0 && script.steps[1].args[4] == 1);
    CHECK(script.steps[2].args[3] == 40 && script.steps[2].args[4] == 1000);
    CHECK(Port3dsParseInputScript("0 damage 1 2 3 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 damage 1 2 3 4 5 6\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 damage 1 2 361 4 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 damage 1 2 3 -1 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 damage 1 2 3 41 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 damage 1 2 3 4 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 damage 1 2 3 4 1001\n", &script) == 1);
}

// Verify particle screen-fill cap and budget command parsing
static void CheckFxCuts()
{
    CHECK(Port3dsParseInputScript("0 fxcap 0\n10 FXCAP 100\n20 fxbudget 0\n30 FXBUDGET 1000\n", &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_FX_CAP && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_FX_CAP && script.steps[1].args[0] == 100);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_FX_BUDGET && script.steps[2].args[0] == 0);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_FX_BUDGET && script.steps[3].args[0] == 1000);
    CHECK(Port3dsParseInputScript("0 fxcap\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxcap -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxcap 101\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxcap 1 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxbudget\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxbudget -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxbudget 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxbudget 1 2\n", &script) == 1);
}

// Verify particle class meter and protected class toggles
static void CheckFxClasses()
{
    CHECK(Port3dsParseInputScript("0 fxmeter 0\n10 FXMETER 1\n20 fxclass particle 0\n30 FXCLASS LIGHT 1\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_FX_METER && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_FX_METER && script.steps[1].args[0] == 1);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_FX_CLASS && script.steps[2].args[0] == PORT_FX_PARTICLE &&
          script.steps[2].args[1] == 0);
    CHECK(script.steps[3].args[0] == PORT_FX_LIGHT && script.steps[3].args[1] == 1);
    CHECK(Port3dsParseInputScript("0 fxmeter\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxmeter 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxmeter 1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass particle\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass particle 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass unknown 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass hud 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass world 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass unclassed 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fxclass hud 1\n", &script) == 1);
}

// Verify vehicle low-detail scale parsing in thousandths
static void CheckVehicleLod()
{
    CHECK(Port3dsParseInputScript("0 vlod 536\n10 vlod 1000\n20 VLOD 300\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_VEHICLE_LOD && script.steps[0].args[0] == 536);
    CHECK(script.steps[1].args[0] == 1000 && script.steps[2].args[0] == 300);
    CHECK(Port3dsParseInputScript("0 vlod 299\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vlod 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vlod\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vlod 0.5\n", &script) == 1);
}

// Verify low-detail vehicle wheel toggle command parsing
static void CheckVehicleWheels()
{
    CHECK(Port3dsParseInputScript("0 vwheels 0\n10 VWHEELS 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_VEHICLE_WHEELS && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_VEHICLE_WHEELS && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 vwheels 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vwheels -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vwheels\n", &script) == 1);
}

// Verify sweep command parsing and target interpolation geometry
static void CheckSweep()
{
    CHECK(Port3dsParseInputScript("0 sweep 2271 -1149 15\n10 SWEEP -4000 4000 60\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_SWEEP && script.steps[0].args[0] == 2271 &&
          script.steps[0].args[1] == -1149 && script.steps[0].args[2] == 15);
    CHECK(script.steps[1].args[2] == 60 && !script.steps[1].steer);
    CHECK(Port3dsParseInputScript("0 sweep 1 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweep 1 1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweep 1 1 61\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweep 4001 1 10\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweep 1 1 10 a/b\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweep 1 1 10 v15.200 x\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweep 1 1 10 v15.200\n", &script) == 0);
    CHECK(strcmp(script.steps[0].label, "v15.200") == 0);

    Port3dsScriptStep step;
    memset(&step, 0, sizeof(step));
    step.command = PORT3DS_SCRIPT_SWEEP;
    step.args[0] = -30;
    step.args[1] = 40;
    float x, y, heading;
    // Part way along, facing the point
    CHECK(!Port3dsInputScriptSweep(step, 0.0f, 0.0f, 25.0f, &x, &y, &heading));
    CHECK(fabsf(x + 15.0f) < 0.001f && fabsf(y - 20.0f) < 0.001f);
    CHECK(fabsf(heading - 36.8699f) < 0.01f);
    // At and past the end: the point exactly
    CHECK(Port3dsInputScriptSweep(step, 0.0f, 0.0f, 50.0f, &x, &y, &heading));
    CHECK(x == -30.0f && y == 40.0f);
    CHECK(Port3dsInputScriptSweep(step, 0.0f, 0.0f, 80.0f, &x, &y, &heading));
    CHECK(x == -30.0f && y == 40.0f);
    // Already there
    CHECK(Port3dsInputScriptSweep(step, -30.0f, 40.0f, 0.0f, &x, &y, &heading));

    // Guided 3D sweep (sweepz) parses into PORT3DS_SCRIPT_SWEEP with Z in args[3] and flag in args[4]
    CHECK(Port3dsParseInputScript("0 sweepz 2676 2159 -4 55\n"
                                  "10 SWEEPZ -1944 140 25 60 sf.cranberry\n"
                                  "20 sweepz -4000 4000 -1000 1\n"
                                  "30 sweepz 4000 -4000 1000 60 -\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_SWEEP && script.steps[0].args[0] == 2676 &&
          script.steps[0].args[1] == 2159 && script.steps[0].args[2] == 55 && script.steps[0].args[3] == -4 &&
          script.steps[0].args[4] == 1 && script.steps[0].label[0] == '\0');
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_SWEEP && script.steps[1].args[0] == -1944 &&
          script.steps[1].args[1] == 140 && script.steps[1].args[2] == 60 && script.steps[1].args[3] == 25 &&
          script.steps[1].args[4] == 1 && strcmp(script.steps[1].label, "sf.cranberry") == 0);
    CHECK(script.steps[2].args[3] == -1000 && script.steps[2].args[2] == 1 && script.steps[2].args[4] == 1);
    CHECK(script.steps[3].args[3] == 1000 && script.steps[3].args[2] == 60 && strcmp(script.steps[3].label, "-") == 0);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 3 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 3 61\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 1001 30\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 -1001 30\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 4001 2 10 30\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 10 30 a/b\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 10 30 0123456789abcdef\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 sweepz 1 2 10 30 lbl extra\n", &script) == 1);

    // 3D interpolation linearly blends guided Z and preserves startZ on unguided sweeps
    float z = 0.0f;
    step.args[0] = -30;
    step.args[1] = 40;
    step.args[3] = -4;
    step.args[4] = 1;
    CHECK(!Port3dsInputScriptSweep3D(step, 0.0f, 0.0f, 10.0f, 25.0f, &x, &y, &z, &heading));
    CHECK(fabsf(x + 15.0f) < 0.001f && fabsf(y - 20.0f) < 0.001f && fabsf(z - 3.0f) < 0.001f);
    CHECK(Port3dsInputScriptSweep3D(step, 0.0f, 0.0f, 10.0f, 50.0f, &x, &y, &z, &heading));
    CHECK(x == -30.0f && y == 40.0f && z == -4.0f);
    step.args[4] = 0;
    CHECK(!Port3dsInputScriptSweep3D(step, 0.0f, 0.0f, 10.0f, 25.0f, &x, &y, &z, &heading));
    CHECK(fabsf(z - 10.0f) < 0.001f);
}

// Verify vehicle wheel set rendering toggle command parsing
static void CheckWheelSets()
{
    CHECK(Port3dsParseInputScript("0 wsets 0\n10 WSETS 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_WHEEL_SETS && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_WHEEL_SETS && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 wsets 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wsets\n", &script) == 1);
}

// Verify command list whole and split part toggles
static void CheckCommandParts()
{
    CHECK(Port3dsParseInputScript("0 parts 1\n10 PARTS 0\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_COMMAND_PARTS && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_COMMAND_PARTS && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 parts 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 parts\n", &script) == 1);
    // Verify particle tail point toggle command parsing
    CHECK(Port3dsParseInputScript("0 ptail 0\n10 PTAIL 1\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_PART_TAIL && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_PART_TAIL && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 ptail 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 ptail\n", &script) == 1);
}

// Verify GPU command-word checksum verification toggle parsing
static void CheckCommandChecksum()
{
    CHECK(Port3dsParseInputScript("0 cmdsum 1\n10 CMDSUM 0\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_COMMAND_CHECKSUM && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_COMMAND_CHECKSUM && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 cmdsum 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cmdsum\n", &script) == 1);
    // Verify far-pass replay comparison toggle command parsing
    CHECK(Port3dsParseInputScript("0 farverify 1\n10 FARVERIFY 0\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_FAR_VERIFY && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_FAR_VERIFY && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 farverify 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 farverify\n", &script) == 1);
    // Verify far-pass recorded drawing mode command parsing
    CHECK(Port3dsParseInputScript("0 farlist 1\n10 FARLIST 2\n20 farlist 0\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_FAR_LIST && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_FAR_LIST && script.steps[1].args[0] == 2);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_FAR_LIST && script.steps[2].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 farlist 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 farlist\n", &script) == 1);
}

// Verify streaming channel order toggle command parsing
static void CheckStreamOrder()
{
    CHECK(Port3dsParseInputScript("0 order 0\n10 ORDER 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_STREAM_ORDER && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_STREAM_ORDER && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 order 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 order\n", &script) == 1);
}

// Verify grass fade distance override command parsing
static void CheckGrassReach()
{
    CHECK(Port3dsParseInputScript("0 greach 30 50\n10 GREACH 0 0\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_GRASS_REACH && script.steps[0].args[0] == 30 &&
          script.steps[0].args[1] == 50);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_GRASS_REACH && script.steps[1].args[0] == 0 &&
          script.steps[1].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 greach 50 30\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 greach 30 30\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 greach 30 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 greach 30 301\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 greach 30\n", &script) == 1);
}

// Verify aspect ratio selection toggle command parsing
static void CheckViewAspect()
{
    CHECK(Port3dsParseInputScript("0 aspect 0\n10 ASPECT 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_VIEW_ASPECT && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_VIEW_ASPECT && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 aspect 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 aspect\n", &script) == 1);
}

// Verify HUD layout scaling toggle command parsing
static void CheckHudLayout()
{
    CHECK(Port3dsParseInputScript("0 layout 0\n10 LAYOUT 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_HUD_LAYOUT && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_HUD_LAYOUT && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 layout 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 layout\n", &script) == 1);
}

// Verify GPU cost session draw pass and limit commands
static void CheckGpuCost()
{
    CHECK(Port3dsParseInputScript("0 draw far 0\n10 DRAW Blend 1\n20 draw fogtex 0\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_DRAW_PASS && script.steps[0].args[0] == PORT_PASS_FAR &&
          script.steps[0].args[1] == 0);
    CHECK(script.steps[1].args[0] == PORT_PASS_BLEND && script.steps[1].args[1] == 1);
    CHECK(script.steps[2].args[0] == PORT_PASS_FOG_UNIT);
    for (int pass = 0; pass < PORT_PASSES; pass++) {
        char line[40];
        snprintf(line, sizeof(line), "0 draw %s 1\n", Port3dsScriptPassName(pass));
        CHECK(Port3dsParseInputScript(line, &script) == 0 && script.steps[0].args[0] == pass);
    }
    CHECK(Port3dsScriptPassName(PORT_PASSES) == NULL && Port3dsScriptPassName(-1) == NULL);
    CHECK(Port3dsParseInputScript("0 draw sky 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 draw far 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 draw far\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 dist 500\n10 mlod 300\n20 view 1000\n30 fill 16\n40 vprog 2\n", &script) ==
          0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_DRAW_DISTANCE && script.steps[0].args[0] == 500);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_MODEL_DETAIL && script.steps[1].args[0] == 300);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_VIEW && script.steps[2].args[0] == 1000);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_FILL && script.steps[3].args[0] == 16);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_WORLD_PROGRAM && script.steps[4].args[0] == 2);
    CHECK(Port3dsParseInputScript("0 dist 299\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mlod 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 view 200\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fill 17\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fill -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vprog 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vprog\n", &script) == 1);
}

// Verify per-triangle vertex path tuning command parsing
static void CheckVertexPath()
{
    CHECK(Port3dsParseInputScript("0 vpath attr 2\n10 VPATH Index 8\n20 vpath tris 200\n30 vpath cull 2\n"
                                  "40 vpath four 0\n",
                                  &script) == 0);
    CHECK(script.count == 5);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_VERTEX_PATH && script.steps[0].args[0] == PORT_VPATH_ATTRIBUTES &&
          script.steps[0].args[1] == 2);
    CHECK(script.steps[1].args[0] == PORT_VPATH_INDEX && script.steps[1].args[1] == 8);
    CHECK(script.steps[2].args[0] == PORT_VPATH_TRIS && script.steps[2].args[1] == 200);
    CHECK(script.steps[3].args[0] == PORT_VPATH_CULL && script.steps[3].args[1] == 2);
    CHECK(script.steps[4].args[0] == PORT_VPATH_FOUR && script.steps[4].args[1] == 0);
    for (int part = 0; part < PORT_VPATHS; part++) {
        char line[40];
        snprintf(line, sizeof(line), "0 vpath %s 1\n", Port3dsScriptVertexPathName(part));
        bool takesOne = part != PORT_VPATH_INDEX && part != PORT_VPATH_TRIS;
        CHECK((Port3dsParseInputScript(line, &script) == 0) == takesOne);
    }
    CHECK(Port3dsScriptVertexPathName(PORT_VPATHS) == NULL && Port3dsScriptVertexPathName(-1) == NULL);
    CHECK(Port3dsParseInputScript("0 vpath attr 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath attr 6\n", &script) == 1);
    // Verify vertex path field bitmask command bounds and default
    CHECK(Port3dsParseInputScript("0 vpath fields 23\n10 VPATH Fields 0\n", &script) == 0);
    CHECK(script.count == 2 && script.steps[0].command == PORT3DS_SCRIPT_VERTEX_PATH &&
          script.steps[0].args[0] == PORT_VPATH_FIELDS && script.steps[0].args[1] == 23 &&
          script.steps[1].args[0] == PORT_VPATH_FIELDS && script.steps[1].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 vpath fields 32\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath fields -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath fields\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath index 12\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath cull 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath tris 150\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath clip 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath four 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath skin 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vpath attr\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 traffic 0\n10 TRAFFIC 1\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TRAFFIC && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_TRAFFIC && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 traffic 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 traffic\n", &script) == 1);
    // Verify independent pedestrian and vehicle density percentage parsing
    CHECK(Port3dsParseInputScript("0 density 50 25\n10 DENSITY 200 0\n", &script) == 0);
    CHECK(script.count == 2 && script.steps[0].command == PORT3DS_SCRIPT_DENSITY &&
          script.steps[0].args[0] == 50 && script.steps[0].args[1] == 25 &&
          script.steps[1].command == PORT3DS_SCRIPT_DENSITY && script.steps[1].args[0] == 200 &&
          script.steps[1].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 density 201 100\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 density 100 -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 density 100\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 density 100 100 100\n", &script) == 1);
}

// Verify quit script command accepts zero trailing arguments
static void CheckQuit()
{
    CHECK(Port3dsParseInputScript("0 quit\n", &script) == 0);
    CHECK(script.count == 1 && script.steps[0].command == PORT3DS_SCRIPT_QUIT);
    CHECK(Port3dsParseInputScript("0 QUIT\n", &script) == 0);
    CHECK(Port3dsParseInputScript("0 quit 1\n", &script) == 1);
}

// Verify fsprobe count defaults to 24 and enforces bounds
static void CheckFsProbe()
{
    CHECK(Port3dsParseInputScript("0 fsprobe\n10 FSPROBE 1\n20 fsprobe 128\n", &script) == 0);
    CHECK(script.count == 3 && script.steps[0].command == PORT3DS_SCRIPT_FS_PROBE &&
          script.steps[0].args[0] == 24 && script.steps[1].command == PORT3DS_SCRIPT_FS_PROBE &&
          script.steps[1].args[0] == 1 && script.steps[1].time == 10 && script.steps[2].args[0] == 128);
    CHECK(Port3dsParseInputScript("0 fsprobe 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fsprobe 129\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fsprobe -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fsprobe nope\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fsprobe 1 2\n", &script) == 1);
}

// Verify heapfill size bounds and the optional repeat switch
static void CheckHeapFill()
{
    CHECK(Port3dsParseInputScript("0 heapfill 0\n10 HEAPFILL 65536 1\n20 heapfill 512 0\n", &script) == 0);
    CHECK(script.count == 3 && script.steps[0].command == PORT3DS_SCRIPT_HEAP_FILL && script.steps[0].args[0] == 0 &&
          script.steps[0].args[1] == 0 && script.steps[1].args[0] == 65536 && script.steps[1].args[1] == 1 &&
          script.steps[2].args[0] == 512 && script.steps[2].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 heapfill\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 heapfill -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 heapfill 65537\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 heapfill 1 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 heapfill 1 1 1\n", &script) == 1);
}

// Verify pause menu open and close command parsing
static void CheckPause()
{
    CHECK(Port3dsParseInputScript("0 pause 1\n10 PAUSE 0\n", &script) == 0);
    CHECK(script.count == 2 && script.steps[0].command == PORT3DS_SCRIPT_PAUSE &&
          script.steps[0].args[0] == 1 && script.steps[1].command == PORT3DS_SCRIPT_PAUSE &&
          script.steps[1].args[0] == 0 && script.steps[1].time == 10);
    CHECK(Port3dsParseInputScript("0 pause\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 pause 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 pause -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 pause 1 0\n", &script) == 1);
}

// Verify scripted local light creation and clear commands
static void CheckLocalLights()
{
    CHECK(Port3dsParseInputScript("0 localight point 0 1 -2\n10 LOCALIGHT SPOT -4000 4000 10\n"
                                  "20 localight soft 1 2 3\n30 localclear\n", &script) == 0);
    CHECK(script.count == 4 && script.steps[0].command == PORT3DS_SCRIPT_LOCAL_LIGHT &&
          script.steps[0].args[0] == 0 && script.steps[0].args[3] == -2 &&
          script.steps[1].args[0] == 1 && script.steps[1].args[1] == -4000 &&
          script.steps[2].args[0] == 2 && script.steps[3].command == PORT3DS_SCRIPT_LOCAL_CLEAR &&
          script.steps[0].args[4] == 24);
    CHECK(Port3dsParseInputScript("0 localight point 0 0 0 200\n", &script) == 0 && script.steps[0].args[4] == 200);
    CHECK(Port3dsParseInputScript("0 localight point 0 0 0 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 localight point 0 0 0 501\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 localight directional 0 0 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 localight point 0 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 localight point 0 0 4001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 localclear 1\n", &script) == 1);
}

// Verify scripted Im2D line overlay toggle command parsing
static void CheckIm2DLines()
{
    CHECK(Port3dsParseInputScript("0 im2dlines 1\n10 IM2DLINES 0\n", &script) == 0);
    CHECK(script.count == 2 && script.steps[0].command == PORT3DS_SCRIPT_IM2D_LINES && script.steps[0].args[0] == 1 &&
          script.steps[1].command == PORT3DS_SCRIPT_IM2D_LINES && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 im2dlines\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 im2dlines 2\n", &script) == 1);
}

// Verify scripted post-effect mode and camera-copy switch parsing
static void CheckPostFx()
{
    CHECK(Port3dsParseInputScript("0 postfx off\n10 postfx nocolor\n20 POSTFX SPEED\n30 postfx heat\n"
                                  "40 postfx night\n50 postfx infrared\n60 postfx cctv\n70 postfx underwater\n"
                                  "80 camcopy 0\n90 CAMCOPY 1\n", &script) == 0);
    CHECK(script.count == 10 && script.steps[0].command == PORT3DS_SCRIPT_POST_FX && script.steps[0].args[0] == 0 &&
          script.steps[1].args[0] == 1 && script.steps[2].args[0] == 2 && script.steps[3].args[0] == 3 &&
          script.steps[4].args[0] == 4 && script.steps[5].args[0] == 5 && script.steps[6].args[0] == 6 &&
          script.steps[7].args[0] == 7 && script.steps[8].command == PORT3DS_SCRIPT_CAMERA_COPY &&
          script.steps[8].args[0] == 0 && script.steps[9].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 postfx\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 postfx unknown\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 camcopy 2\n", &script) == 1);
}

// Verify runtime visual effects toggle script command parsing
static void CheckVfx()
{
    CHECK(PortVfxGetBloom());
    CHECK(PortVfxGetRealTimeShadow());
    CHECK(PortVfxGetFragLighting());
    CHECK(!PortVfxGetStencilShadows());
    CHECK(PortVfxGetMatFxEnv());
    CHECK(!PortVfxGetHqTextures());
    CHECK(PortVfxGetGpuSkinning());
    CHECK(PortVfxGetShadows());
    CHECK(Port3dsParseInputScript("0 vfx bloom 1\n10 VFX SHADOW 0\n20 vfx fraglight 1\n"
                                  "30 vfx stencil 1\n40 VFX MatFx 0\n50 vfx gpuskin 0\n60 VFX GPUSKIN 1\n"
                                  "70 vfx shadows 0\n80 VFX SHADOWS 1\n",
                                  &script) == 0);
    CHECK(script.count == 9 && script.steps[0].command == PORT3DS_SCRIPT_VFX &&
          script.steps[0].args[0] == PORT_VFX_BLOOM && script.steps[0].args[1] == 1 &&
          script.steps[1].args[0] == PORT_VFX_REALTIME_SHADOW && script.steps[1].args[1] == 0 &&
          script.steps[2].args[0] == PORT_VFX_FRAG_LIGHTING && script.steps[2].args[1] == 1 &&
          script.steps[3].args[0] == PORT_VFX_STENCIL_SHADOWS && script.steps[3].args[1] == 1 &&
          script.steps[4].args[0] == PORT_VFX_MATFX_ENV && script.steps[4].args[1] == 0 &&
          script.steps[5].args[0] == PORT_VFX_GPU_SKINNING && script.steps[5].args[1] == 0 &&
          script.steps[6].args[0] == PORT_VFX_GPU_SKINNING && script.steps[6].args[1] == 1 &&
          script.steps[7].args[0] == PORT_VFX_SHADOWS && script.steps[7].args[1] == 0 &&
          script.steps[8].args[0] == PORT_VFX_SHADOWS && script.steps[8].args[1] == 1);
    for (int id = 0; id < PORT_VFX_COUNT; id++) {
        const char *name = Port3dsScriptVfxName(id);
        if (!name)
            continue;
        char line[40];
        snprintf(line, sizeof(line), "0 vfx %s 1\n", name);
        CHECK(Port3dsParseInputScript(line, &script) == 0 && script.steps[0].args[0] == id);
    }
    CHECK(Port3dsScriptVfxName(-1) == NULL && Port3dsScriptVfxName(PORT_VFX_HQ_TEXTURES) == NULL &&
          Port3dsScriptVfxName(PORT_VFX_COUNT) == NULL);
    CHECK(PortVfxGetGpuSkinning());
    CHECK(Port3dsParseInputScript("0 vfx\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx bloom\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx bloom 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx bloom -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx unknown 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx hqtex 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx bloom 1 0\n", &script) == 1);
}

// Verify top-screen 2D mode script command parsing (`vfx wide` and `top2d`).
static void CheckTop2D()
{
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_NORMAL);
    PortVfxSetTop2DMode(PORT_TOP_2D_SSAA_2X);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_SSAA_2X);
    PortVfxSetTop2DMode(PORT_TOP_2D_WIDE_800);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_WIDE_800);
    PortVfxSetTop2DMode(5);
    CHECK(PortVfxGetTop2DMode() == PORT_TOP_2D_NORMAL);

    CHECK(Port3dsParseInputScript("0 vfx wide 0\n"
                                  "10 VFX WIDE 1\n"
                                  "20 vfx wide 2\n"
                                  "30 top2d 0\n"
                                  "40 TOP2D 1\n"
                                  "50 top2d 2\n",
                                  &script) == 0);
    CHECK(script.count == 6);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TOP_2D && script.steps[0].args[0] == PORT_TOP_2D_NORMAL);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_TOP_2D && script.steps[1].args[0] == PORT_TOP_2D_SSAA_2X);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_TOP_2D && script.steps[2].args[0] == PORT_TOP_2D_WIDE_800);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_TOP_2D && script.steps[3].args[0] == PORT_TOP_2D_NORMAL);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_TOP_2D && script.steps[4].args[0] == PORT_TOP_2D_SSAA_2X);
    CHECK(script.steps[5].command == PORT3DS_SCRIPT_TOP_2D && script.steps[5].args[0] == PORT_TOP_2D_WIDE_800);

    CHECK(Port3dsParseInputScript("0 vfx wide\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx wide -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx wide 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx wide 1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 top2d\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 top2d -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 top2d 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 top2d abc\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 top2d 1 0\n", &script) == 1);
}

// Verify immediate and post-warp ETC refusal script command parsing
static void CheckTexRefuse()
{
    CHECK(Port3dsParseInputScript("0 texrefuse 4\n10 TEXREFUSE 0.5\n20 texrefuse 0\n"
                                  "30 texrefuse_warp 4\n40 TEXREFUSE_WARP 1.25\n50 texrefuse_warp 0\n",
                                  &script) == 0);
    CHECK(script.count == 6);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TEX_REFUSE && script.steps[0].args[0] == 4000);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_TEX_REFUSE && script.steps[1].args[0] == 500);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_TEX_REFUSE && script.steps[2].args[0] == 0);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_TEX_REFUSE_WARP && script.steps[3].args[0] == 4000);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_TEX_REFUSE_WARP && script.steps[4].args[0] == 1250);
    CHECK(script.steps[5].command == PORT3DS_SCRIPT_TEX_REFUSE_WARP && script.steps[5].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 texrefuse 600\n10 texrefuse_warp 600.000\n", &script) == 0 &&
          script.steps[0].args[0] == 600000 && script.steps[1].args[0] == 600000);
    CHECK(Port3dsParseInputScript("0 texrefuse\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse 601\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse 600.001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse 1.2345\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse 4.\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse .5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse 4s\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse 4 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse_warp\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse_warp -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse_warp 601\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 texrefuse_warp abc\n", &script) == 1);
}

void CheckStereo()
{
    Port3dsInputScript script;
    CHECK(Port3dsParseInputScript("0 stereo 1 100\n"
                                  "1000 stereo 1 45\n"
                                  "2000 stereo 1\n"
                                  "3000 stereo 1 0\n"
                                  "4000 stereo 0\n",
                                  &script) == 0);
    CHECK(script.count == 5);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_STEREO && script.steps[0].args[0] == 1 &&
          script.steps[0].args[1] == 100);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_STEREO && script.steps[1].args[0] == 1 &&
          script.steps[1].args[1] == 45);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_STEREO && script.steps[2].args[0] == 1 &&
          script.steps[2].args[1] == 100);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_STEREO && script.steps[3].args[0] == 1 &&
          script.steps[3].args[1] == 0);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_STEREO && script.steps[4].args[0] == 0 &&
          script.steps[4].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 stereo\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 stereo 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 stereo -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 stereo 1 -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 stereo 1 101\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 stereo 1 50 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 stereo abc\n", &script) == 1);
}

// Verify sweep ground height selection against bridge decks, ramps, and overhead hits
static void CheckSweepGround()
{
    CHECK(fabsf(Port3dsSweepStepClimb(1.0f, 3.0f) - 1.10f) < 0.0001f);
    CHECK(fabsf(Port3dsSweepStepClimb(0.0f, 3.0f) - 0.35f) < 0.0001f);
    CHECK(fabsf(Port3dsSweepStepClimb(5.0f, 3.0f) - 3.0f) < 0.0001f);
    CHECK(Port3dsSweepStepClimb(1.0f, 0.0f) == 0.0f);

    float out = -999.0f;
    // Multi-layer deck with overhead cable/beam selects road top, not cable or underside
    const float bridgeHits[] = {62.2f, 60.05f, 59.35f};
    CHECK(Port3dsSweepSelectGroundZ(bridgeHits, 3, 60.0f, 1.0f, 3.0f, &out));
    CHECK(fabsf(out - 60.05f) < 0.0001f);

    const float unsortedHits[] = {59.35f, 64.0f, 62.2f, 60.05f};
    CHECK(Port3dsSweepSelectGroundZ(unsortedHits, 4, 60.0f, 1.0f, 3.0f, &out));
    CHECK(fabsf(out - 60.05f) < 0.0001f);

    // Uphill ramp within the horizontal step climb budget climbs smoothly
    const float rampHits[] = {60.85f, 59.5f};
    CHECK(Port3dsSweepSelectGroundZ(rampHits, 2, 60.0f, 1.0f, 3.0f, &out));
    CHECK(fabsf(out - 60.85f) < 0.0001f);

    // Vertical ledge with no roadway below falls back to lowest hit within maxClimb
    const float ledgeHits[] = {62.8f, 61.7f};
    CHECK(Port3dsSweepSelectGroundZ(ledgeHits, 2, 60.0f, 1.0f, 3.0f, &out));
    CHECK(fabsf(out - 61.7f) < 0.0001f);

    // Downhill drop ignores overhead hit and takes highest road below climb limit
    const float dropHits[] = {62.0f, 57.5f, 56.8f};
    CHECK(Port3dsSweepSelectGroundZ(dropHits, 3, 60.0f, 1.0f, 3.0f, &out));
    CHECK(fabsf(out - 57.5f) < 0.0001f);

    // Hits only above maxClimb or empty candidates return false without overwriting out
    out = -123.0f;
    const float tooHigh[] = {63.1f};
    CHECK(!Port3dsSweepSelectGroundZ(tooHigh, 1, 60.0f, 1.0f, 3.0f, &out));
    CHECK(out == -123.0f);
    CHECK(!Port3dsSweepSelectGroundZ(bridgeHits, 0, 60.0f, 1.0f, 3.0f, &out));
    CHECK(!Port3dsSweepSelectGroundZ(NULL, 3, 60.0f, 1.0f, 3.0f, &out));
    CHECK(!Port3dsSweepSelectGroundZ(bridgeHits, 3, 60.0f, 1.0f, 3.0f, NULL));

    // Guided rail probe ignores tunnel ceilings, overhead highway decks, and bridge trusses
    const float sfTunnelHits[] = {22.5f, 5.2f, -0.54f};
    CHECK(Port3dsSweepSelectGuidedZ(sfTunnelHits, 3, -1.0f, 2.5f, &out));
    CHECK(fabsf(out - (-0.54f)) < 0.0001f);

    const float lvUnderpassHits[] = {10.2f, 2.5f, -3.58f};
    CHECK(Port3dsSweepSelectGuidedZ(lvUnderpassHits, 3, -4.0f, 2.5f, &out));
    CHECK(fabsf(out - (-3.58f)) < 0.0001f);

    const float kincaidHits[] = {39.8f, 33.58f, 32.80f, 0.0f};
    CHECK(Port3dsSweepSelectGuidedZ(kincaidHits, 4, 34.0f, 2.5f, &out));
    CHECK(fabsf(out - 33.58f) < 0.0001f);

    out = -123.0f;
    const float overheadOnly[] = {10.2f, 2.5f};
    CHECK(!Port3dsSweepSelectGuidedZ(overheadOnly, 2, -4.0f, 2.5f, &out));
    CHECK(out == -123.0f);
    CHECK(!Port3dsSweepSelectGuidedZ(sfTunnelHits, 0, -1.0f, 2.5f, &out));
    CHECK(!Port3dsSweepSelectGuidedZ(NULL, 3, -1.0f, 2.5f, &out));
    CHECK(!Port3dsSweepSelectGuidedZ(sfTunnelHits, 3, -1.0f, -0.1f, &out));
    CHECK(!Port3dsSweepSelectGuidedZ(sfTunnelHits, 3, -1.0f, 2.5f, NULL));
}

static void CheckBottomScreenAndTopHud()
{
    CHECK(Port3dsParseInputScript("0 bottom 0\n"
                                  "10 BOTTOM 1\n"
                                  "20 bottom 2\n"
                                  "30 bottom 3\n"
                                  "40 bottom full\n"
                                  "50 bottom split\n"
                                  "60 bottom panorama\n"
                                  "70 BOTTOM OFF\n"
                                  "80 vfx bottom 1\n"
                                  "90 VFX BOTTOM panorama\n"
                                  "100 tophud 0\n"
                                  "110 tophud 1\n"
                                  "120 tophud 2\n"
                                  "130 TOPHUD AUTO\n"
                                  "140 tophud full\n"
                                  "150 tophud minimal\n"
                                  "160 vfx tophud minimal\n",
                                  &script) == 0);
    CHECK(script.count == 17);
    for (int i = 0; i < 4; i++) {
        CHECK(script.steps[i].command == PORT3DS_SCRIPT_BOTTOM_SCREEN && script.steps[i].args[0] == i);
        CHECK(script.steps[i + 4].command == PORT3DS_SCRIPT_BOTTOM_SCREEN && script.steps[i + 4].args[0] == i);
    }
    CHECK(script.steps[8].command == PORT3DS_SCRIPT_BOTTOM_SCREEN && script.steps[8].args[0] == 1);
    CHECK(script.steps[9].command == PORT3DS_SCRIPT_BOTTOM_SCREEN && script.steps[9].args[0] == 2);
    for (int i = 0; i < 3; i++) {
        CHECK(script.steps[10 + i].command == PORT3DS_SCRIPT_TOP_HUD && script.steps[10 + i].args[0] == i);
        CHECK(script.steps[13 + i].command == PORT3DS_SCRIPT_TOP_HUD && script.steps[13 + i].args[0] == i);
    }
    CHECK(script.steps[16].command == PORT3DS_SCRIPT_TOP_HUD && script.steps[16].args[0] == 2);

    CHECK(Port3dsParseInputScript("0 remap 1\n10 REMAP 0\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_REMAP && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_REMAP && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 remap\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 remap 2\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 bottom\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bottom 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bottom -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bottom bogus\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bottom 0 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx bottom\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx bottom 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tophud\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tophud 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tophud bogus\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vfx tophud 3\n", &script) == 1);
}

// Verify tank command parsing, bounds, and fixed 1000 HP assignment
static void CheckTank()
{
    CHECK(Port3dsParseInputScript("0 tank 2050 1340 180 15\n"
                                  "10 TANK -4000 4000 -360 0\n"
                                  "20 tank 4000 -4000 360 40\n",
                                  &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TANK && script.steps[0].args[0] == 2050 &&
          script.steps[0].args[1] == 1340 && script.steps[0].args[2] == 180 && script.steps[0].args[3] == 15 &&
          script.steps[0].args[4] == 1000);
    CHECK(script.steps[1].args[0] == -4000 && script.steps[1].args[1] == 4000 && script.steps[1].args[2] == -360 &&
          script.steps[1].args[3] == 0 && script.steps[1].args[4] == 1000);
    CHECK(script.steps[2].args[0] == 4000 && script.steps[2].args[1] == -4000 && script.steps[2].args[2] == 360 &&
          script.steps[2].args[3] == 40 && script.steps[2].args[4] == 1000);
    CHECK(Port3dsParseInputScript("0 tank\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 3 4 1000\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 4001 2 3 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank -4001 2 3 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 4001 3 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 -4001 3 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 361 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 -361 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 3 -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 3 41\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 tank 1 2 3 fast\n", &script) == 1);
}

// Verify wanted level script command parsing and range bounds
static void CheckWanted()
{
    CHECK(Port3dsParseInputScript("0 wanted 0\n10 WANTED 4\n20 wanted 6\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_WANTED && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_WANTED && script.steps[1].args[0] == 4);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_WANTED && script.steps[2].args[0] == 6);
    CHECK(Port3dsParseInputScript("0 wanted clean\n", &script) == 0);
    CHECK(script.steps[0].args[0] == 0 && script.steps[0].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 wanted clean 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted 7\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted 4 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted max\n", &script) == 1);
}

// Verify police helicopter spawn count script command parsing
static void CheckHelis()
{
    CHECK(Port3dsParseInputScript("0 helis 1\n10 HELIS 2\n20 helis 4\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_HELIS && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_HELIS && script.steps[1].args[0] == 2);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_HELIS && script.steps[2].args[0] == 4);
    CHECK(Port3dsParseInputScript("0 helis\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 helis 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 helis -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 helis 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 helis 2 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 helis two\n", &script) == 1);
}

// Verify explicit frame cap script command accepts only 20, 30, or 60
static void CheckFpsLimit()
{
    CHECK(Port3dsParseInputScript("0 fpslimit 20\n10 FPSLIMIT 30\n20 fpslimit 60\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_FPS_LIMIT && script.steps[0].args[0] == 20);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_FPS_LIMIT && script.steps[1].args[0] == 30);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_FPS_LIMIT && script.steps[2].args[0] == 60);
    CHECK(Port3dsParseInputScript("0 fpslimit\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 15\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 25\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 45\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 59\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 61\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 120\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit -30\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit 30 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 fpslimit max\n", &script) == 1);
}

// Verify hot VRAM texture cache toggle command accepts 0 or 1 only
static void CheckVramTex()
{
    CHECK(Port3dsParseInputScript("0 vramtex 0\n10 VRAMTEX 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_VRAM_TEX && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_VRAM_TEX && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 vramtex\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vramtex -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vramtex 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vramtex 1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vramtex abc\n", &script) == 1);
}

// Verify interior entry-exit command parsing, optional coordinates, and extended height range
static void CheckEnex()
{
    CHECK(Port3dsParseInputScript("0 enex BAR1\n"
                                  "10 ENEX bar1 493 -19 0 1001\n"
                                  "20 enex LAstrip -4000 4000 -360 -1000\n"
                                  "30 enex MAFCAS 4000 -4000 360 2000\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_ENEX && strcmp(script.steps[0].label, "BAR1") == 0 &&
          script.steps[0].args[0] == 0 && script.steps[0].args[1] == 0 && script.steps[0].args[2] == 0 &&
          script.steps[0].args[3] == 0 && script.steps[0].args[4] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_ENEX && strcmp(script.steps[1].label, "bar1") == 0 &&
          script.steps[1].args[0] == 493 && script.steps[1].args[1] == -19 && script.steps[1].args[2] == 0 &&
          script.steps[1].args[3] == 1001 && script.steps[1].args[4] == 1);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_ENEX && strcmp(script.steps[2].label, "LAstrip") == 0 &&
          script.steps[2].args[0] == -4000 && script.steps[2].args[1] == 4000 && script.steps[2].args[2] == -360 &&
          script.steps[2].args[3] == -1000 && script.steps[2].args[4] == 1);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_ENEX && strcmp(script.steps[3].label, "MAFCAS") == 0 &&
          script.steps[3].args[0] == 4000 && script.steps[3].args[1] == -4000 && script.steps[3].args[2] == 360 &&
          script.steps[3].args[3] == 2000 && script.steps[3].args[4] == 1);
    CHECK(Port3dsParseInputScript("0 enex\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 0 1001 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex bar/1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex 0123456789abcdef\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 4001 -19 0 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 -4001 -19 0 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 4001 0 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -4001 0 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 361 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 -361 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 0 2001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 0 -1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 enex BAR1 493 -19 0 high\n", &script) == 1);
}

// Verify endmission script command accepts zero trailing arguments
static void CheckEndMission()
{
    CHECK(Port3dsParseInputScript("0 endmission\n10 ENDMISSION\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_END_MISSION);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_END_MISSION);
    CHECK(Port3dsParseInputScript("0 endmission 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 endmission now\n", &script) == 1);
}

// Verify the bottom map comparison switches and the touch stick layout name
static void CheckMapRoads()
{
    CHECK(Port3dsParseInputScript("0 maproads 0\n10 MAPROADS 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_MAP_ROADS && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_MAP_ROADS && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 maproads\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 maproads 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mapupscale 0\n10 MAPUPSCALE 1\n", &script) == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_MAP_UPSCALE && script.steps[1].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 mapupscale\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mapupscale 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bottom sticks\n10 bottom 4\n", &script) == 0);
    CHECK(script.steps[0].args[0] == 4 && script.steps[1].args[0] == 4);
}

// Verify opaque_sort and early_depth render toggle commands accept 0 or 1 only
static void CheckOpaqueSortAndEarlyDepth()
{
    CHECK(Port3dsParseInputScript("0 opaque_sort 0\n"
                                  "10 OPAQUE_SORT 1\n"
                                  "20 early_depth 0\n"
                                  "30 EARLY_DEPTH 1\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_OPAQUE_SORT && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_OPAQUE_SORT && script.steps[1].args[0] == 1);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_EARLY_DEPTH && script.steps[2].args[0] == 0);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_EARLY_DEPTH && script.steps[3].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 opaque_sort\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 opaque_sort -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 opaque_sort 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 opaque_sort 1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 opaque_sort on\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 early_depth\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 early_depth -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 early_depth 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 early_depth 1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 early_depth on\n", &script) == 1);
}

// Verify NRG-500 motorcycle spawn command parsing and coordinate bounds.
static void CheckBike()
{
    CHECK(Port3dsParseInputScript("0 bike 2781 1769 0\n"
                                  "10 BIKE 2781 1769 180 10\n"
                                  "20 bike -4000 4000 -360 -1000\n"
                                  "30 bike 4000 -4000 360 1000\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_BIKE && script.steps[0].args[0] == 2781 &&
          script.steps[0].args[1] == 1769 && script.steps[0].args[2] == 0 && script.steps[0].args[4] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_BIKE && script.steps[1].args[0] == 2781 &&
          script.steps[1].args[1] == 1769 && script.steps[1].args[2] == 180 && script.steps[1].args[3] == 10 &&
          script.steps[1].args[4] == 1);
    CHECK(script.steps[2].args[0] == -4000 && script.steps[2].args[1] == 4000 && script.steps[2].args[2] == -360 &&
          script.steps[2].args[3] == -1000 && script.steps[2].args[4] == 1);
    CHECK(script.steps[3].args[0] == 4000 && script.steps[3].args[1] == -4000 && script.steps[3].args[2] == 360 &&
          script.steps[3].args[3] == 1000 && script.steps[3].args[4] == 1);
    CHECK(Port3dsParseInputScript("0 bike\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2 3 4 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 4001 2 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike -4001 2 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 4001 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 -4001 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2 361\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2 -361\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2 0 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2 0 -1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 bike 1 2 north\n", &script) == 1);
}

// Verify photo script command accepts zero trailing arguments.
static void CheckPhoto()
{
    CHECK(Port3dsParseInputScript("0 photo\n10 PHOTO\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_PHOTO);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_PHOTO);
    CHECK(Port3dsParseInputScript("0 photo 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 photo now\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 photo 1 2\n", &script) == 1);
}

// Verify the screen dump command takes exactly one label that is safe in a file name.
static void CheckShot()
{
    CHECK(Port3dsParseInputScript("0 shot hud\n10 SHOT night-5s\n20 shot a.b_c-123456789\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_SHOT && strcmp(script.steps[0].label, "hud") == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_SHOT && strcmp(script.steps[1].label, "night-5s") == 0);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_SHOT && strcmp(script.steps[2].label, "a.b_c-123456789") == 0);
    CHECK(Port3dsParseInputScript("0 shot\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 shot one two\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 shot sixteen-chars-xx\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 shot a/b\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 shot a:b\n", &script) == 1);
}

// Verify the motion sensor capture command takes one duration from 1 to 150 seconds
static void CheckGyroLog()
{
    CHECK(Port3dsParseInputScript("0 gyrolog 1\n10 GYROLOG 120\n20 gyrolog 150 # longest\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_GYRO_LOG && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_GYRO_LOG && script.steps[1].args[0] == 120);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_GYRO_LOG && script.steps[2].args[0] == 150);
    CHECK(Port3dsParseInputScript("0 gyrolog\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 gyrolog 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 gyrolog -5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 gyrolog 151\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 gyrolog 2.5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 gyrolog 5 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 gyrolog on\n", &script) == 1);
}

// Verify the injected rotation rate and the lock-on fixture take their numbers.
static void CheckGyroRateAndLockTest()
{
    CHECK(Port3dsParseInputScript("0 gyrorate 0 45 -1000\n10 GYRORATE 0 0 0\n20 locktest 0\n30 locktest 3\n"
                                  "40 LOCKTEST clear\n",
                                  &script) == 0);
    CHECK(script.count == 5);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_GYRO_RATE && script.steps[0].args[0] == 0 &&
          script.steps[0].args[1] == 45 && script.steps[0].args[2] == -1000);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_GYRO_RATE && script.steps[1].args[2] == 0);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_LOCK_TEST && script.steps[2].args[0] == 0);
    CHECK(script.steps[3].args[0] == 3 && script.steps[4].args[0] == -1);
    static const char *const bad[] = {"0 gyrorate",        "0 gyrorate 1 2", "0 gyrorate 1 2 3 4", "0 gyrorate 0 0 1001",
                                      "0 gyrorate 0 a 0",  "0 locktest",     "0 locktest 4",       "0 locktest -1",
                                      "0 locktest 1 1",    "0 locktest on"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);
}

// Verify the gyro aiming switch takes zero or one.
static void CheckGyroAim()
{
    CHECK(Port3dsParseInputScript("0 gyroaim 1\n10 GYROAIM 0\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_GYRO_AIM && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_GYRO_AIM && script.steps[1].args[0] == 0);
    static const char *const bad[] = {"0 gyroaim", "0 gyroaim 2", "0 gyroaim -1", "0 gyroaim on", "0 gyroaim 1 1"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);
}

// Verify the touch command takes a bottom-screen point or a release.
void CheckTouch()
{
    CHECK(Port3dsParseInputScript("0 touch 0 0\n100 touch 319 239\n200 touch -\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TOUCH && script.steps[0].args[2] == 1);
    CHECK(script.steps[1].args[0] == 319 && script.steps[1].args[1] == 239 && script.steps[1].args[2] == 1);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_TOUCH && script.steps[2].args[2] == 0);
    CHECK(Port3dsParseInputScript("0 touch\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 touch 10\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 touch 320 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 touch 0 240\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 touch 1 2 3\n", &script) == 1);
}

// Verify cannon aiming, driving, roadblock and tally command syntax.
static void CheckStripCommands()
{
    CHECK(Port3dsParseInputScript("0 wanted 4\n10 wanted 4 4\n20 wanted 0 1\n", &script) == 0);
    CHECK(script.steps[0].args[0] == 4 && script.steps[0].args[1] == 6);
    CHECK(script.steps[1].args[0] == 4 && script.steps[1].args[1] == 4);
    CHECK(Port3dsParseInputScript("0 wanted 4 3\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted 4 7\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 wanted 4 4 4\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 aimheli 1\n10 AIMHELI 0\n20 drive 2048 -1330 12\n30 drive 1 2 60 out.mid\n"
                                  "40 drive 1 2 1 out.end leg\n50 roadblock 2038 1392 2076 -1396\n60 tally\n",
                                  &script) == 0);
    CHECK(script.count == 7);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_AIM_HELI && script.steps[0].args[0] == 1 &&
          script.steps[0].args[1] == PORT3DS_AIM_TILT_DEFAULT);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_AIM_HELI && script.steps[1].args[0] == 0);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_DRIVE && script.steps[2].steer &&
          script.steps[2].targetX == 2048 && script.steps[2].targetY == -1330 && script.steps[2].args[2] == 12 &&
          script.steps[2].args[3] == 0 && script.steps[2].label[0] == '\0');
    CHECK(script.steps[3].args[2] == 60 && script.steps[3].args[3] == 0 &&
          strcmp(script.steps[3].label, "out.mid") == 0);
    CHECK(script.steps[4].args[3] == 1 && strcmp(script.steps[4].label, "out.end") == 0);
    CHECK(script.steps[5].command == PORT3DS_SCRIPT_ROADBLOCK && !script.steps[5].steer &&
          script.steps[5].args[0] == 2038 && script.steps[5].args[1] == 1392 && script.steps[5].args[2] == 2076 &&
          script.steps[5].args[3] == -1396);
    CHECK(script.steps[6].command == PORT3DS_SCRIPT_TALLY);
    CHECK(Port3dsParseInputScript("0 aimheli 1 0\n10 aimheli 1 20\n", &script) == 0);
    CHECK(script.steps[0].args[1] == 0 && script.steps[1].args[0] == 1 && script.steps[1].args[1] == 20);
    static const char *const bad[] = {"0 aimheli",          "0 aimheli 2",          "0 aimheli 1 21",
                                      "0 aimheli 1 -1",     "0 aimheli 1 5 5",
                                      "0 drive 1 2",        "0 drive 1 2 0",        "0 drive 1 2 61",
                                      "0 drive 4001 2 10",  "0 drive 1 2 10 a/b",   "0 drive 1 2 10 a stop",
                                      "0 drive 1 2 10 a leg b", "0 roadblock 1 2 3", "0 roadblock 1 2 3 4 5",
                                      "0 roadblock 1 2 1 2", "0 roadblock 1 2 3 4001", "0 tally 1"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);
}

// Verify mission variable, wait and plane aiming command syntax, and the flight stick.
static void CheckAirCommands()
{
    CHECK(Port3dsParseInputScript("0 mvar g1408 21\n10 MVAR L34\n20 await l1023 -5\n30 await g65532 1000000\n"
                                  "40 aimjet 150\n50 AIMJET 0\n",
                                  &script) == 0);
    CHECK(script.count == 6);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_MISSION_VAR && script.steps[0].args[0] == 0 &&
          script.steps[0].args[1] == 1408 && script.steps[0].args[2] == 21 && script.steps[0].args[3] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_MISSION_VAR && script.steps[1].args[0] == 1 &&
          script.steps[1].args[1] == 34 && script.steps[1].args[3] == 0);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_AWAIT && script.steps[2].args[0] == 1 &&
          script.steps[2].args[1] == 1023 && script.steps[2].args[2] == -5 && !script.steps[2].steer);
    CHECK(script.steps[3].args[1] == 65532 && script.steps[3].args[2] == 1000000);
    CHECK(script.steps[4].command == PORT3DS_SCRIPT_AIM_JET && script.steps[4].args[0] == 150);
    CHECK(script.steps[5].command == PORT3DS_SCRIPT_AIM_JET && script.steps[5].args[0] == 0);
    static const char *const bad[] = {"0 mvar",         "0 mvar 34",        "0 mvar l",       "0 mvar l1024",
                                      "0 mvar g1410",   "0 mvar g65536",    "0 mvar l-1",     "0 mvar l34 x",
                                      "0 mvar l34 1 2", "0 mvar l34 1000001", "0 await l34",  "0 await x34 1",
                                      "0 await l34 1 2", "0 aimjet",        "0 aimjet 501",   "0 aimjet -1",
                                      "0 aimjet 10 1"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);

    // A wait holds the pad input of the step before it, and nothing after a command
    CHECK(Port3dsParseInputScript("0 A 10 20\n10 await l1 2\n20 await l1 3\n30 -\n", &script) == 0);
    CHECK(Port3dsInputScriptHeld(script, 1).buttons == PORT3DS_BUTTON_A &&
          Port3dsInputScriptHeld(script, 1).circleX == 10 && Port3dsInputScriptHeld(script, 1).circleY == 20);
    CHECK(Port3dsInputScriptHeld(script, 0).buttons == PORT3DS_BUTTON_A);
    CHECK(Port3dsInputScriptHeld(script, 2).buttons == 0 && Port3dsInputScriptHeld(script, 3).buttons == 0);

    Port3dsFlightAim aim;
    memset(&aim, 0, sizeof(aim));
    Port3dsInputState input;
    memset(&input, 0, sizeof(input));
    input.buttons = PORT3DS_BUTTON_A;
    Port3dsFlightSteer(aim, &input);
    CHECK(input.circleX == 0 && input.circleY == 0 && input.buttons == PORT3DS_BUTTON_A);
    // A point to the right rolls right first, and one above pulls the nose up
    aim.bearing = 90.0f;
    Port3dsFlightSteer(aim, &input);
    CHECK(input.circleX == 156 && input.circleY == 0);
    aim.bearing = 0.0f;
    aim.elevation = 40.0f;
    Port3dsFlightSteer(aim, &input);
    CHECK(input.circleX == 0 && input.circleY == -156);
    // At the steepest bank the roll stops and the pull turns the plane
    aim.elevation = 0.0f;
    aim.bearing = -90.0f;
    aim.bank = -PORT3DS_FLIGHT_BANK_MAX;
    Port3dsFlightSteer(aim, &input);
    CHECK(input.circleX == 0 && input.circleY == -156);
    // A nose above the target rolls past the steepest bank to come down
    aim.elevation = -40.0f;
    Port3dsFlightSteer(aim, &input);
    CHECK(input.circleX < 0);
    // Turning already, the stick eases against the rates
    aim.elevation = 0.0f;
    aim.bearing = aim.bank = 0.0f;
    aim.rollRate = 30.0f;
    aim.pitchRate = -10.0f;
    Port3dsFlightSteer(aim, &input);
    CHECK(input.circleX < -40 && input.circleX > -80 && input.circleY < -40 && input.circleY > -80);
}

// Verify airborne start and level flight command syntax, the point flown at, and the throttle.
static void CheckFlight()
{
    CHECK(Port3dsParseInputScript("0 airstart 7500 -2478 200 110 60\n10 fly 1477 1640 80 45\n20 snap a\n30 FLY -\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_AIR_START && !script.steps[0].steer &&
          script.steps[0].args[0] == 7500 && script.steps[0].args[1] == -2478 && script.steps[0].args[2] == 200 &&
          script.steps[0].args[3] == 110 && script.steps[0].args[4] == 60);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_FLY && !script.steps[1].steer &&
          script.steps[1].args[0] == 1477 && script.steps[1].args[1] == 1640 && script.steps[1].args[2] == 80 &&
          script.steps[1].args[3] == 45 && script.steps[1].args[4] == 1);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_FLY && script.steps[3].args[4] == 0);
    static const char *const bad[] = {"0 airstart 1 2 3 4",      "0 airstart 1 2 3 4 5 6", "0 airstart 10001 2 3 4 5",
                                      "0 airstart 1 2 -1 4 5",   "0 airstart 1 2 3 361 5", "0 airstart 1 2 3 4 101",
                                      "0 fly",                   "0 fly 1 2 3",            "0 fly 1 2 3 0",
                                      "0 fly 1 2 3 101",         "0 fly 1 2 1001 5",       "0 fly 1 2 3 4 5",
                                      "0 fly - 1"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);

    Port3dsScriptStep step;
    memset(&step, 0, sizeof(step));
    step.args[0] = 1000;
    float x, y;
    // Far off the plane flies at the target, near and past it along the same line
    CHECK(!Port3dsFlightPoint(step, 0.0f, 0.0f, 100.0f, 30.0f, &x, &y) && x == 1000.0f && y == 0.0f);
    CHECK(!Port3dsFlightPoint(step, 0.0f, 0.0f, 900.0f, 30.0f, &x, &y) && x == 1100.0f && y == 0.0f);
    CHECK(Port3dsFlightPoint(step, 0.0f, 0.0f, 1050.0f, -30.0f, &x, &y) && x == 1250.0f && y == 0.0f);
    CHECK(Port3dsFlightPoint(step, 1000.0f, 0.0f, 900.0f, 0.0f, &x, &y));

    Port3dsInputState input;
    memset(&input, 0, sizeof(input));
    Port3dsFlightPace(40.0f, 45.0f, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A);
    input.buttons = 0;
    Port3dsFlightPace(47.0f, 45.0f, &input);
    CHECK(input.buttons == 0);
    Port3dsFlightPace(50.0f, 45.0f, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_X);
}

// Verify throttle, braking, reversing and passed-target detection for driven steps.
static void CheckDrive()
{
    Port3dsInputState input;
    memset(&input, 0, sizeof(input));
    Port3dsInputScriptDrive(5.0f, 12.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A);
    // Coast inside the margin, brake above it
    Port3dsInputScriptDrive(13.0f, 12.0f, false, &input);
    CHECK(input.buttons == 0);
    Port3dsInputScriptDrive(14.5f, 12.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_X);
    // A sharp turn lowers the speed limit
    input.circleX = -140;
    Port3dsInputScriptDrive(7.0f, 12.0f, false, &input);
    CHECK(input.buttons == 0 && input.circleX == -156);
    // A boat keeps the throttle there
    input.circleX = -140;
    Port3dsInputScriptDrive(7.0f, 12.0f, false, &input, true);
    CHECK(input.buttons == PORT3DS_BUTTON_A && input.circleX == -156);
    input.buttons = 0;
    // Small corrections clear the deadzone, none stay centred
    input.circleX = 16;
    Port3dsInputScriptDrive(7.0f, 12.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A && input.circleX == 58);
    input.circleX = 4;
    Port3dsInputScriptDrive(7.0f, 12.0f, false, &input);
    CHECK(input.circleX == 4);
    input.circleX = -140;
    Port3dsInputScriptDrive(4.5f, 4.0f, false, &input);
    CHECK(input.buttons == 0);
    // A stall reverses on opposite lock and leaves other buttons alone
    input.buttons = PORT3DS_BUTTON_A | PORT3DS_BUTTON_B;
    Port3dsInputScriptDrive(0.0f, 12.0f, true, &input);
    CHECK(input.buttons == (PORT3DS_BUTTON_X | PORT3DS_BUTTON_B) && input.circleX == 156);

    Port3dsScriptStep step;
    memset(&step, 0, sizeof(step));
    step.steer = true;
    step.targetX = 0;
    step.targetY = 100;
    CHECK(!Port3dsInputScriptPassed(step, 0.0f, 0.0f, 10.0f, 99.0f));
    CHECK(Port3dsInputScriptPassed(step, 0.0f, 0.0f, 10.0f, 101.0f));
    CHECK(!Port3dsInputScriptPassed(step, 0.0f, 0.0f, 16.0f, 101.0f));
    CHECK(!Port3dsInputScriptPassed(step, 0.0f, 100.0f, 0.0f, 120.0f));

    // Follow the line, not the far target, with an optional shift to the right
    Port3dsScriptStep follow = step;
    Port3dsInputScriptFollow(&follow, 0.0f, 0.0f, 6.0f, 20.0f, 0.0f);
    CHECK(follow.targetX == 0 && follow.targetY == 38);
    follow = step;
    Port3dsInputScriptFollow(&follow, 0.0f, 0.0f, 6.0f, 20.0f, 4.0f);
    CHECK(follow.targetX == 4 && follow.targetY == 38);
    follow = step;
    Port3dsInputScriptFollow(&follow, 0.0f, 0.0f, 6.0f, 90.0f, 4.0f);
    CHECK(follow.targetX == 0 && follow.targetY == 100);
}

static bool Near(float value, float expected)
{
    return fabsf(value - expected) < 0.05f;
}

// Verify the chase command, the trail it follows, and its stick, throttle and brake.
static void CheckChase()
{
    CHECK(Port3dsParseInputScript("0 chase freight 5 -12 35\n10 CHASE 471 -2 -200 40\n20 chase -\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_CHASE && !script.steps[0].steer &&
          strcmp(script.steps[0].label, "freight") == 0 && script.steps[0].args[0] == 5 &&
          script.steps[0].args[1] == -12 && script.steps[0].args[2] == 35 && script.steps[0].args[3] == 1);
    CHECK(strcmp(script.steps[1].label, "471") == 0 && script.steps[1].args[0] == -2 &&
          script.steps[1].args[1] == -200 && script.steps[1].args[2] == 40);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_CHASE && script.steps[2].label[0] == '\0' &&
          script.steps[2].args[3] == 0);
    static const char *const bad[] = {"0 chase",              "0 chase quad",          "0 chase quad 5 -12",
                                      "0 chase quad 5 -12 0", "0 chase quad 5 -12 41", "0 chase quad 51 -12 30",
                                      "0 chase quad 5 201 30", "0 chase a/b 5 -12 30", "0 chase - 5 -12 30",
                                      "0 chase quad 5 -12 30 1"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);

    // Points closer than the spacing are left out, and the ring drops the oldest ones
    static Port3dsChaseTrail trail;
    memset(&trail, 0, sizeof(trail));
    for (int i = 0; i <= 60; i++)
        Port3dsChaseTrailAdd(&trail, 0.0f, (float)i);
    CHECK(trail.count == 21 && Near(trail.y[20], 60.0f));

    // Far from the start the follower is led to it, and the gap counts that way too
    Port3dsChasePoint point;
    Port3dsChaseFollow(&trail, 0.0f, -40.0f, 0.0f, 61.0f, 0.0f, 20.0f, 5.0f, &point);
    CHECK(Near(point.x, 0.0f) && Near(point.y, 0.0f) && Near(point.gap, 101.0f) && trail.passed == 0);
    // On the trail the point lies ahead and to its right
    Port3dsChaseFollow(&trail, 4.0f, 10.0f, 0.0f, 61.0f, 0.0f, 20.0f, 5.0f, &point);
    CHECK(Near(point.x, 5.0f) && Near(point.y, 30.0f) && Near(point.gap, 51.0f) && Near(point.right, 4.0f));
    CHECK(trail.passed == 3);
    // Past the end the line runs on through the target along its heading, here west
    Port3dsChaseFollow(&trail, 0.0f, 55.0f, 0.0f, 61.0f, 90.0f, 20.0f, 5.0f, &point);
    CHECK(Near(point.x, -14.0f) && Near(point.y, 66.0f) && Near(point.gap, 6.0f));
    // A passed point is never gone back to
    Port3dsChaseFollow(&trail, 0.0f, 10.0f, 0.0f, 61.0f, 0.0f, 20.0f, 0.0f, &point);
    CHECK(trail.passed >= 18);
    for (int i = 0; i < 2 * PORT3DS_CHASE_POINTS; i++)
        Port3dsChaseTrailAdd(&trail, 0.0f, 100.0f + 4.0f * i);
    CHECK(trail.count == 21 + 2 * PORT3DS_CHASE_POINTS && trail.passed == trail.count - PORT3DS_CHASE_POINTS);

    CHECK(Near(Port3dsChaseAhead(0.0f), 8.0f) && Near(Port3dsChaseAhead(20.0f), 20.0f) &&
          Near(Port3dsChaseAhead(40.0f), 26.0f));

    Port3dsInputState input;
    memset(&input, 0, sizeof(input));
    // Behind its place it speeds up past the target, up to the limit
    Port3dsChaseInput(0.0f, 0.0f, 32.0f, 30.0f, 10.0f, 35.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A && input.circleX == 0);
    input.buttons = PORT3DS_BUTTON_B;
    Port3dsChaseInput(0.0f, 0.0f, 36.0f, 30.0f, 50.0f, 35.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_B);
    // Ahead of it, it falls back
    input.buttons = 0;
    Port3dsChaseInput(0.0f, 0.0f, 30.0f, 30.0f, -20.0f, 35.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_X);
    // A point to the left takes left stick, a turn already under way eases it
    input.buttons = 0;
    Port3dsChaseInput(15.0f, 0.0f, 20.0f, 30.0f, 0.0f, 35.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_A && input.circleX == -119);
    Port3dsChaseInput(15.0f, 50.0f, 20.0f, 30.0f, 0.0f, 35.0f, false, &input);
    CHECK(input.circleX == -80);
    Port3dsChaseInput(-350.0f, 66.0f, 20.0f, 30.0f, 0.0f, 35.0f, false, &input);
    CHECK(input.circleX == 0);
    // A sharp turn is taken slowly
    input.buttons = 0;
    Port3dsChaseInput(-90.0f, 0.0f, 20.0f, 30.0f, 0.0f, 35.0f, false, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_X && input.circleX == 156);
    // A stall reverses on opposite lock
    input.buttons = 0;
    Port3dsChaseInput(-90.0f, 0.0f, 0.0f, 30.0f, 0.0f, 35.0f, true, &input);
    CHECK(input.buttons == PORT3DS_BUTTON_X && input.circleX == -156);
}

// Verify cannon angles, reach limits, target choice, stick deflection and alignment.
static void CheckAim()
{
    Port3dsAimSolution aim;
    Port3dsAimSolve(0.0f, 40.0f, 0.0f, &aim);
    CHECK(Near(aim.yaw, 0.0f) && Near(aim.elevation, 0.0f) && Near(aim.distance, 40.0f) && aim.reachable);
    // Left is positive, and the rise per metre is the sine of the elevation
    Port3dsAimSolve(-40.0f, 0.0f, 20.0f, &aim);
    CHECK(Near(aim.yaw, 90.0f) && Near(aim.elevation, 30.0f) && aim.inRange && aim.reachable);
    Port3dsAimSolve(30.0f, -30.0f, 0.0f, &aim);
    CHECK(Near(aim.yaw, -135.0f));
    // Outside the cone: too steep, too low, overhead, too far
    Port3dsAimSolve(0.0f, 30.0f, 18.0f, &aim);
    CHECK(aim.inRange && !aim.reachable);
    Port3dsAimSolve(0.0f, 30.0f, -5.0f, &aim);
    CHECK(aim.inRange && !aim.reachable);
    Port3dsAimSolve(0.0f, 0.0f, 20.0f, &aim);
    CHECK(Near(aim.elevation, 90.0f) && !aim.reachable);
    Port3dsAimSolve(0.0f, 61.0f, 10.0f, &aim);
    CHECK(!aim.inRange && !aim.reachable);

    Port3dsAimSolution targets[3];
    Port3dsAimSolve(0.0f, 10.0f, 20.0f, &targets[0]);
    Port3dsAimSolve(0.0f, 50.0f, 10.0f, &targets[1]);
    Port3dsAimSolve(0.0f, 45.0f, 10.0f, &targets[2]);
    CHECK(Port3dsAimSelect(targets, 0, -1, 0.0f) == -1);
    // The nearest is out of reach, so the nearest reachable one wins
    CHECK(Port3dsAimSelect(targets, 1, -1, 0.0f) == 0);
    CHECK(Port3dsAimSelect(targets, 3, -1, 0.0f) == 2);
    CHECK(Port3dsAimSelect(targets, 3, 1, 0.0f) == 1);
    CHECK(Port3dsAimSelect(targets, 3, 0, 0.0f) == 2);
    // A target behind loses to a farther one the gun already faces
    Port3dsAimSolve(0.0f, -20.0f, 5.0f, &targets[0]);
    CHECK(Port3dsAimSelect(targets, 3, -1, 0.0f) == 2);
    CHECK(Port3dsAimSelect(targets, 3, -1, 180.0f) == 0);
    CHECK(Port3dsAimSelect(targets, 3, -1, -170.0f) == 0);

    // The tolerance shrinks with distance between its bounds
    CHECK(Port3dsAimAligned(7.0f, 0.0f, 10.0f) && !Port3dsAimAligned(9.0f, 0.0f, 10.0f));
    CHECK(Port3dsAimAligned(-2.5f, 2.5f, 30.0f) && !Port3dsAimAligned(0.0f, 3.0f, 30.0f));

    CHECK(Port3dsAimAligned(358.5f, 0.0f, 50.0f) && !Port3dsAimAligned(2.5f, 0.0f, 50.0f));
}

// Verify mission launch, health hold, molotov, and in-area placement commands.
static void CheckMission()
{
    CHECK(Port3dsParseInputScript("0 mission 23\n10 MISSION 0\n20 mission 199\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_MISSION && script.steps[0].args[0] == 23);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_MISSION && script.steps[1].args[0] == 0);
    CHECK(script.steps[2].args[0] == 199);
    CHECK(Port3dsParseInputScript("0 mission\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mission -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mission 200\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mission crash1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 mission 23 1\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 health 100\n10 health 0\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_HEALTH && script.steps[0].args[0] == 100);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_HEALTH && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 health\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 health -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 health 101\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 missionkey Q\n10 missionkey s\n20 missionkey 7\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_MISSION_KEY && script.steps[0].args[0] == 'Q');
    CHECK(script.steps[1].args[0] == 'S' && script.steps[2].args[0] == '7');
    CHECK(Port3dsParseInputScript("0 missionkey\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 missionkey QS\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 missionkey +\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 missionkey Q 1\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 molotov 2346 -1189 29\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_MOLOTOV && script.steps[0].args[0] == 2346 &&
          script.steps[0].args[1] == -1189 && script.steps[0].args[2] == 29);
    CHECK(Port3dsParseInputScript("0 molotov 2346 -1189\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 molotov 4001 -1189 29\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 molotov 2346 -4001 29\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 molotov 2346 -1189 2001\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 flameshare 75\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_FLAME_SHARE && script.steps[0].args[0] == 75);
    CHECK(Port3dsParseInputScript("0 flameshare\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 flameshare 89\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 flameshare -1\n", &script) == 0);
    CHECK(Port3dsParseInputScript("0 flameshare -2\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 carfires 12\n10 carfires 0\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_CAR_FIRES && script.steps[0].args[0] == 12);
    CHECK(Port3dsParseInputScript("0 carfires\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 carfires 13\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 carfires -1\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 place 2337 -1181 279 1031\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_PLACE && script.steps[0].args[0] == 2337 &&
          script.steps[0].args[1] == -1181 && script.steps[0].args[2] == 279 && script.steps[0].args[3] == 1031);
    CHECK(Port3dsParseInputScript("0 place 2337 -1181 279\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 place 2337 -1181 361 1031\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 place 2337 -1181 0 2001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 place 4001 -1181 0 1031\n", &script) == 1);
}

// Verify the switch that keeps cutscenes playing.
static void CheckCutscenes()
{
    CHECK(Port3dsParseInputScript("0 cutscenes 1\n10 CUTSCENES 0\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_CUTSCENES && script.steps[0].args[0] == 1);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_CUTSCENES && script.steps[1].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 cutscenes\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscenes 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscenes keep\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscenes 1 1\n", &script) == 1);
}

// Verify the saved game named by a script's first step.
static void CheckLoadSave()
{
    CHECK(Port3dsParseInputScript("0 loadsave 1\n100 snap here\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_LOAD_SAVE && script.steps[0].args[0] == 1);
    CHECK(Port3dsParseInputScript("# the last slot\n\n50 LOADSAVE 8\n", &script) == 0);
    CHECK(script.steps[0].time == 50 && script.steps[0].args[0] == PORT3DS_SAVE_SLOTS);
    CHECK(Port3dsParseInputScript("0 loadsave\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 loadsave 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 loadsave 9\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 loadsave one\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 loadsave 1 2\n", &script) == 1);
    // Any later step that names a saved game is refused
    CHECK(Port3dsParseInputScript("0 name start\n100 loadsave 1\n", &script) == 2);
    CHECK(Port3dsParseInputScript("0 loadsave 1\n100 loadsave 2\n", &script) == 2);
    CHECK(Port3dsParseInputScript("0 -\n100 A\n200 loadsave 3\n", &script) == 3);
}

// Verify the sound file command, whose label "-" ends the running file.
static void CheckSoundFile()
{
    CHECK(Port3dsParseInputScript("0 soundfile clip_1\n500 SoundFile -\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_SOUND_FILE && strcmp(script.steps[0].label, "clip_1") == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_SOUND_FILE && strcmp(script.steps[1].label, "-") == 0);
    static const char *const bad[] = {"0 soundfile", "0 soundfile a b", "0 soundfile a/b",
                                      "0 soundfile 0123456789abcdef"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);
}

// Verify the camera commands, their decimal metres, and the track and orbit places.
static void CheckCamera()
{
    CHECK(Port3dsParseInputScript("0 camfrom 2495 -1668.5 13.25\n"
                                  "10 camlook -4000 4000 -0.5\n"
                                  "20 CAMLOOK Player\n"
                                  "30 campath 2500 -1700 40 6000\n"
                                  "40 campath 2500.1 -1700.05 2000 1 EASE\n"
                                  "50 camtrack 4 -1.5 0.75 5000\n"
                                  "60 camorbit 6 2 12000 6000\n"
                                  "70 camorbit 1 -0.5 -500 600000 -90\n"
                                  "80 camoff\n"
                                  "90 camoff ease\n",
                                  &script) == 0);
    CHECK(script.count == 10);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_CAM_FROM && script.steps[0].args[0] == 249500 &&
          script.steps[0].args[1] == -166850 && script.steps[0].args[2] == 1325);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_CAM_LOOK && script.steps[1].args[0] == -400000 &&
          script.steps[1].args[1] == 400000 && script.steps[1].args[2] == -50 && script.steps[1].args[3] == 0);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_CAM_LOOK && script.steps[2].args[3] == 1);
    CHECK(script.steps[3].command == PORT3DS_SCRIPT_CAM_PATH && script.steps[3].args[0] == 250000 &&
          script.steps[3].args[1] == -170000 && script.steps[3].args[2] == 4000 && script.steps[3].args[3] == 6000 &&
          script.steps[3].args[4] == 0);
    CHECK(script.steps[4].args[0] == 250010 && script.steps[4].args[1] == -170005 &&
          script.steps[4].args[2] == 200000 && script.steps[4].args[3] == 1 && script.steps[4].args[4] == 1);
    CHECK(script.steps[5].command == PORT3DS_SCRIPT_CAM_TRACK && script.steps[5].args[0] == 400 &&
          script.steps[5].args[1] == -150 && script.steps[5].args[2] == 75 && script.steps[5].args[3] == 5000);
    // An orbit starts behind the subject unless a start angle is given
    CHECK(script.steps[6].command == PORT3DS_SCRIPT_CAM_ORBIT && script.steps[6].args[0] == 600 &&
          script.steps[6].args[1] == 200 && script.steps[6].args[2] == 12000 && script.steps[6].args[3] == 6000 &&
          script.steps[6].args[4] == 180);
    CHECK(script.steps[7].args[0] == 100 && script.steps[7].args[1] == -50 && script.steps[7].args[2] == -500 &&
          script.steps[7].args[3] == 600000 && script.steps[7].args[4] == -90);
    CHECK(script.steps[8].command == PORT3DS_SCRIPT_CAM_OFF && script.steps[8].args[0] == 0);
    CHECK(script.steps[9].command == PORT3DS_SCRIPT_CAM_OFF && script.steps[9].args[0] == 1);

    static const char *const bad[] = {
        "0 camfrom",                    "0 camfrom 1 2",                "0 camfrom 1 2 3 4",
        "0 camfrom 4000.01 0 0",        "0 camfrom 0 -4001 0",          "0 camfrom 0 0 2000.5",
        "0 camfrom 0 0 -1001",          "0 camfrom 1. 2 3",             "0 camfrom .5 2 3",
        "0 camfrom 1.234 2 3",          "0 camfrom 1,5 2 3",            "0 camfrom - 2 3",
        "0 camfrom player",             "0 camlook",                    "0 camlook 1 2",
        "0 camlook car",                "0 camlook player 1",           "0 campath 1 2 3",
        "0 campath 1 2 3 0",            "0 campath 1 2 3 600001",       "0 campath 1 2 3 1.5",
        "0 campath 1 2 3 1000 smooth",  "0 campath 1 2 3 1000 ease 1",  "0 campath player 1000",
        "0 camtrack 4 0 0",             "0 camtrack 0 0 0 1000",        "0 camtrack 501 0 0 1000",
        "0 camtrack 4 0 -500.01 1000",  "0 camtrack 4 0 0 0",           "0 camtrack 4 0 0 1000 ease",
        "0 camorbit 6 2 12000",         "0 camorbit 0.99 2 12000 1000", "0 camorbit 501 2 12000 1000",
        "0 camorbit 6 501 12000 1000",  "0 camorbit 6 2 499 1000",      "0 camorbit 6 2 -499 1000",
        "0 camorbit 6 2 0 1000",        "0 camorbit 6 2 600001 1000",   "0 camorbit 6 2 12000 0",
        "0 camorbit 6 2 12000 1000 361", "0 camorbit 6 2 12000 1000 0 1", "0 camoff cut",
        "0 camoff ease 1",              "0 cam off"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(Port3dsParseInputScript(bad[i], &script) == 1);

    // Right of a subject facing north is east; facing west it is north
    Port3dsScriptStep track;
    memset(&track, 0, sizeof(track));
    track.args[0] = 400;
    track.args[1] = 100;
    track.args[2] = 50;
    float x, y, z;
    Port3dsCameraTrackOffset(track, 0.0f, &x, &y, &z);
    CHECK(Near(x, 4.0f) && Near(y, 1.0f) && Near(z, 0.5f));
    Port3dsCameraTrackOffset(track, 90.0f, &x, &y, &z);
    CHECK(Near(x, -1.0f) && Near(y, 4.0f) && Near(z, 0.5f));
    Port3dsCameraTrackOffset(track, -180.0f, &x, &y, &z);
    CHECK(Near(x, -4.0f) && Near(y, -1.0f));

    // An orbit starts behind a subject facing north and turns left seen from above
    Port3dsScriptStep orbit;
    memset(&orbit, 0, sizeof(orbit));
    orbit.args[0] = 600;
    orbit.args[1] = 200;
    orbit.args[2] = 12000;
    orbit.args[4] = 180;
    Port3dsCameraOrbitOffset(orbit, 0.0f, 0, &x, &y, &z);
    CHECK(Near(x, 0.0f) && Near(y, -6.0f) && Near(z, 2.0f));
    Port3dsCameraOrbitOffset(orbit, 0.0f, 3000, &x, &y, &z);
    CHECK(Near(x, 6.0f) && Near(y, 0.0f) && Near(z, 2.0f));
    Port3dsCameraOrbitOffset(orbit, 0.0f, 6000, &x, &y, &z);
    CHECK(Near(x, 0.0f) && Near(y, 6.0f));
    // Whole turns leave the place unchanged, however many have passed
    Port3dsCameraOrbitOffset(orbit, 0.0f, 12000 * 40 + 3000, &x, &y, &z);
    CHECK(Near(x, 6.0f) && Near(y, 0.0f));
    // The start angle counts from the subject's heading; a negative period turns clockwise
    orbit.args[4] = 0;
    Port3dsCameraOrbitOffset(orbit, 90.0f, 0, &x, &y, &z);
    CHECK(Near(x, -6.0f) && Near(y, 0.0f));
    orbit.args[2] = -12000;
    Port3dsCameraOrbitOffset(orbit, 90.0f, 3000, &x, &y, &z);
    CHECK(Near(x, 0.0f) && Near(y, 6.0f));
}

// Verify the eased turn rate, its trim, the stick that gives it, and which targets are followed.
static void CheckAimTurn()
{
    // The rate grows by the easing, never beyond the limit, and ends slowly
    float rate = 0.0f, angle = 90.0f, peak = 0.0f, change = 0.0f;
    int frames = 0;
    for (; frames < 300 && (angle > 0.5f || rate > 1.0f); frames++) {
        float next = Port3dsAimRate(rate, angle, 40.0f, 60.0f, 1.0f / 30.0f);
        change = fmaxf(change, fabsf(next - rate));
        rate = next;
        peak = fmaxf(peak, rate);
        angle -= rate / 30.0f;
        CHECK(angle > -0.5f);
    }
    CHECK(frames > 80 && frames < 130 && Near(peak, 40.0f) && change < 2.05f);
    CHECK(Near(Port3dsAimRate(0.0f, 90.0f, 40.0f, 60.0f, 0.1f), 6.0f));
    CHECK(Near(Port3dsAimRate(0.0f, -90.0f, 40.0f, 60.0f, 0.1f), -6.0f));
    // Wrapped yaw takes the short way, and a new target turns the rate round smoothly
    CHECK(Near(Port3dsAimRate(0.0f, 350.0f, 40.0f, 60.0f, 0.1f), -6.0f));
    CHECK(Near(Port3dsAimRate(40.0f, -90.0f, 40.0f, 60.0f, 0.1f), 34.0f));

    CHECK(Near(Port3dsAimTrim(1.0f, 10.0f, 0.1f), 5.0f) && Near(Port3dsAimTrim(1.0f, -10.0f, 0.1f), -3.0f));
    CHECK(Near(Port3dsAimTrim(59.0f, 90.0f, 0.1f), 60.0f) && Near(Port3dsAimTrim(-59.0f, -90.0f, 0.1f), -60.0f));
    // The camera swings toward the motion, by its distance and by the angle, and not at a stand
    CHECK(Near(Port3dsAimSwing(10.0f, 90.0f, 10.0f), 67.5f + 57.3f));
    CHECK(Near(Port3dsAimSwing(10.0f, 270.0f, 10.0f), -67.5f - 57.3f));
    CHECK(Near(Port3dsAimSwing(10.0f, 0.0f, 10.0f), 0.0f) && Port3dsAimSwing(0.5f, 90.0f, 10.0f) == 0.0f);

    Port3dsStickConfig config;
    config.sensitivityPct = 100;
    config.deadzonePct = 15;
    config.curveMode = PORT_3DS_STICK_CURVE_LINEAR;
    int x = 9, y = 9;
    Port3dsAimStick(0.0f, 0.0f, config, &x, &y);
    CHECK(x == 0 && y == 0);
    // Left yaw pushes the stick left, up pushes it up, and full rates need full stick
    Port3dsAimStick(138.0f, 0.0f, config, &x, &y);
    CHECK(x == -156 && y == 0);
    Port3dsAimStick(0.0f, -83.0f, config, &x, &y);
    CHECK(x == 0 && y == -156);
    Port3dsAimStick(0.0f, 41.0f, config, &x, &y);
    CHECK(x == 0 && y == 156);
    // The stick mapping of the game gives the square root of the rate share back
    for (int curve = 0; curve < PORT_3DS_STICK_CURVE_COUNT; curve++) {
        config.curveMode = curve;
        config.deadzonePct = 10 + curve * 10;
        Port3dsAimStick(-34.5f, 0.0f, config, &x, &y);
        int32_t axisX = 0, axisY = 0;
        Port3dsMapStick((int16_t)x, (int16_t)y, config, &axisX, &axisY);
        CHECK(axisX > 980 && axisX < 1020 && axisY == 0);
    }

    Port3dsAimSolution aim;
    Port3dsAimSolve(-80.0f, 10.0f, 5.0f, &aim);
    CHECK(Port3dsAimFollows(aim, false, false) && !Port3dsAimFollows(aim, true, false) &&
          Port3dsAimFollows(aim, true, true));
    Port3dsAimSolve(0.0f, -30.0f, 5.0f, &aim);
    CHECK(Port3dsAimFollows(aim, false, false) && !Port3dsAimFollows(aim, true, true));
    Port3dsAimSolve(0.0f, 95.0f, 5.0f, &aim);
    CHECK(!Port3dsAimFollows(aim, false, true));
    // Near overhead, 55 degrees up and then 90
    Port3dsAimSolve(0.0f, 10.0f, 8.2f, &aim);
    CHECK(!Port3dsAimFollows(aim, false, false) && Port3dsAimFollows(aim, false, true));
    Port3dsAimSolve(0.0f, 5.0f, 12.0f, &aim);
    CHECK(!Port3dsAimFollows(aim, false, true));

    // A camera pitched 5 degrees gives the gun 20 degrees of elevation.
    // The steering stops a degree short of that, at 19 degrees.
    // The targets stand at 19.9 and 20.1 degrees, then below the gun's range.
    CHECK(Near(Port3dsAimCeiling(5.0f), 19.0f));
    Port3dsAimSolve(0.0f, 30.0f, 10.211f, &aim);
    CHECK(Near(aim.elevation, 19.9f) && !Port3dsAimAbove(aim, 5.0f) && Near(Port3dsAimElevation(aim, 5.0f), 19.0f));
    Port3dsAimSolve(0.0f, 30.0f, 10.310f, &aim);
    CHECK(Near(aim.elevation, 20.1f) && Port3dsAimAbove(aim, 5.0f) && Near(Port3dsAimElevation(aim, 5.0f), 19.0f));
    CHECK(!Port3dsAimAbove(aim, 6.0f) && Near(Port3dsAimElevation(aim, 6.0f), 20.0f));
    CHECK(Near(Port3dsAimElevation(aim, 7.0f), 20.1f));
    Port3dsAimSolve(0.0f, 30.0f, -8.0f, &aim);
    CHECK(!Port3dsAimAbove(aim, 0.0f) && Near(Port3dsAimElevation(aim, 0.0f), PORT3DS_AIM_ELEVATION_MIN));
    // The trim is left alone far under the ceiling, and cut near it.
    CHECK(Near(Port3dsAimCapTrim(5.0f, 10.0f, 20.0f), 5.0f) && Near(Port3dsAimCapTrim(-2.0f, 0.0f, 0.0f), -2.0f));
    CHECK(Near(Port3dsAimCapTrim(3.0f, 0.0f, 0.0f), 0.0f) && Near(Port3dsAimCapTrim(1.0f, 6.0f, 1.0f), -2.0f));
    // One degree above the ceiling the rate and the trim together turn down.
    CHECK(Near(Port3dsAimCapTrim(0.0f, -2.0f, -1.0f), -2.0f));
    // The highest tilt steers the gun to a degree below its limit.
    // No tilt steers the gun above that limit.
    Port3dsAimSolve(0.0f, 20.0f, 20.0f, &aim);
    CHECK(Port3dsAimAbove(aim, PORT3DS_AIM_TILT_MAX) &&
          Near(Port3dsAimElevation(aim, PORT3DS_AIM_TILT_MAX), PORT3DS_AIM_ELEVATION_MAX - PORT3DS_AIM_TILT_MARGIN) &&
          Near(Port3dsAimElevation(aim, 40.0f), PORT3DS_AIM_ELEVATION_MAX));
}

// Verify the halt command, its brake and handbrake, and the road checks of driven vehicles.
static void CheckHaltAndRoad()
{
    CHECK(Port3dsParseInputScript("0 halt\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_HALT && !script.steps[0].steer);
    CHECK(Port3dsParseInputScript("0 halt 1\n", &script) == 1);

    Port3dsInputState input;
    memset(&input, 0, sizeof(input));
    input.circleX = 16;
    input.buttons = PORT3DS_BUTTON_A | PORT3DS_BUTTON_B;
    Port3dsInputScriptHalt(8.0f, &input);
    CHECK(input.buttons == (PORT3DS_BUTTON_X | PORT3DS_BUTTON_B) && input.circleX == 58);
    // Rolling back is stopped by the throttle, on mirrored steering
    input.circleX = 16;
    Port3dsInputScriptHalt(-8.0f, &input);
    CHECK(input.buttons == (PORT3DS_BUTTON_A | PORT3DS_BUTTON_B) && input.circleX == -58);
    Port3dsInputScriptHalt(-0.5f, &input);
    CHECK(input.buttons == (PORT3DS_BUTTON_R | PORT3DS_BUTTON_B) && input.circleX == 0);

    CHECK(Near(Port3dsScriptRoadGap(3.0f, 50.0f, 0.0f, 0.0f, 0.0f, 100.0f, 5.4f), -2.4f));
    CHECK(Near(Port3dsScriptRoadGap(-7.4f, 50.0f, 0.0f, 0.0f, 0.0f, 100.0f, 5.4f), 2.0f));
    CHECK(Near(Port3dsScriptRoadGap(0.0f, 110.0f, 0.0f, 0.0f, 0.0f, 100.0f, 5.4f), 4.6f));
    CHECK(Near(Port3dsScriptRoadGap(3.0f, 4.0f, 0.0f, 0.0f, 0.0f, 0.0f, 5.0f), 0.0f));
    // Tarmac, markings, a lifted wheel, glass and vehicles pass; pavement and grass do not
    CHECK(Port3dsScriptRoadSurface(-1) && Port3dsScriptRoadSurface(1) && Port3dsScriptRoadSurface(8) &&
          Port3dsScriptRoadSurface(45) && Port3dsScriptRoadSurface(63));
    CHECK(!Port3dsScriptRoadSurface(4) && !Port3dsScriptRoadSurface(9) && !Port3dsScriptRoadSurface(74));
}

// Verify the pursuit count by model, its order, its overflow and its text.
static void CheckPursuit()
{
    CHECK(Port3dsParseInputScript("0 wanted 5 5\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_WANTED && script.steps[0].args[0] == 5 &&
          script.steps[0].args[1] == 5);

    Port3dsPursuitCount count;
    char text[64];
    memset(&count, 0, sizeof(count));
    CHECK(Port3dsPursuitText(count, text, sizeof(text)) == 0 && text[0] == '\0');
    static const int seen[] = {433, 432, 433, 598, 433, 427};
    for (unsigned i = 0; i < sizeof(seen) / sizeof(seen[0]); i++)
        Port3dsPursuitAdd(&count, seen[i]);
    CHECK(count.total == 6 && count.kinds == 4 && count.unlisted == 0);
    CHECK(count.models[0] == 427 && count.models[1] == 432 && count.models[2] == 433 && count.models[3] == 598);
    CHECK(count.counts[0] == 1 && count.counts[1] == 1 && count.counts[2] == 3 && count.counts[3] == 1);
    CHECK(Port3dsPursuitText(count, text, sizeof(text)) == 24);
    CHECK(strcmp(text, " 427:1 432:1 433:3 598:1") == 0);
    // An item is written whole or not at all
    CHECK(Port3dsPursuitText(count, text, 14) == 12 && strcmp(text, " 427:1 432:1") == 0);
    CHECK(Port3dsPursuitText(count, text, 13) == 12 && strcmp(text, " 427:1 432:1") == 0);
    CHECK(Port3dsPursuitText(count, text, 12) == 6 && strcmp(text, " 427:1") == 0);
    CHECK(Port3dsPursuitText(count, text, 1) == 0 && text[0] == '\0');

    // Models past the last slot are counted together
    memset(&count, 0, sizeof(count));
    for (int model = 400 + PORT3DS_PURSUIT_MODELS + 1; model >= 400; model--)
        Port3dsPursuitAdd(&count, model);
    Port3dsPursuitAdd(&count, 400);
    Port3dsPursuitAdd(&count, 402);
    CHECK(count.kinds == PORT3DS_PURSUIT_MODELS && count.total == PORT3DS_PURSUIT_MODELS + 4);
    CHECK(count.unlisted == 3 && count.models[0] == 402 && count.counts[0] == 2);
    CHECK(count.models[PORT3DS_PURSUIT_MODELS - 1] == 400 + PORT3DS_PURSUIT_MODELS + 1);
    char longText[160];
    int length = Port3dsPursuitText(count, longText, sizeof(longText));
    CHECK(length == (int)strlen(longText) && strcmp(longText + length - 8, " other:3") == 0);
}

// Verify clothing by body part, the body statistics, and the player rebuild.
static void CheckOutfit()
{
    char texture[PORT3DS_CLOTHES_TEXTURE + 1];
    CHECK(Port3dsParseInputScript("0 clothes torso hoodyAgreen hoodyA\n"
                                  "10 CLOTHES Legs cutoffchinosblue shorts\n"
                                  "20 clothes feet sneakerbincgang sneaker\n"
                                  "30 clothes hat - -\n"
                                  "40 clothes extra1 a b\n",
                                  &script) == 0);
    CHECK(script.count == 5);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_CLOTHES && script.steps[0].args[0] == 0);
    CHECK(strcmp(script.steps[0].label, "hoodyA") == 0);
    Port3dsScriptClothesTexture(script.steps[0], texture);
    CHECK(strcmp(texture, "hoodyAgreen") == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_CLOTHES && script.steps[1].args[0] == 2);
    CHECK(strcmp(script.steps[1].label, "shorts") == 0);
    Port3dsScriptClothesTexture(script.steps[1], texture);
    CHECK(strcmp(texture, "cutoffchinosblue") == 0);
    CHECK(script.steps[2].args[0] == 3 && strcmp(script.steps[2].label, "sneaker") == 0);
    Port3dsScriptClothesTexture(script.steps[2], texture);
    CHECK(strcmp(texture, "sneakerbincgang") == 0);
    CHECK(script.steps[3].args[0] == 7 && strcmp(script.steps[3].label, "-") == 0);
    Port3dsScriptClothesTexture(script.steps[3], texture);
    CHECK(strcmp(texture, "-") == 0);
    CHECK(script.steps[4].args[0] == 8 && strcmp(script.steps[4].label, "b") == 0);
    Port3dsScriptClothesTexture(script.steps[4], texture);
    CHECK(strcmp(texture, "a") == 0);

    static const char *const parts[PORT3DS_CLOTHES_PARTS] = {"torso", "head",    "legs", "feet",  "necklace",
                                                             "watch", "glasses", "hat",  "extra1"};
    for (int part = 0; part < PORT3DS_CLOTHES_PARTS; part++) {
        char line[64];
        snprintf(line, sizeof(line), "0 clothes %s tex model\n", parts[part]);
        CHECK(Port3dsParseInputScript(line, &script) == 0);
        CHECK(script.steps[0].args[0] == part);
        CHECK(strcmp(Port3dsScriptClothesPart(part), parts[part]) == 0);
    }
    CHECK(Port3dsScriptClothesPart(-1) == NULL);
    CHECK(Port3dsScriptClothesPart(PORT3DS_CLOTHES_PARTS) == NULL);

    CHECK(Port3dsParseInputScript("0 clothes\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes torso hoodyagreen\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes torso hoodyagreen hoodya 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes arms hoodyagreen hoodya\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes 0 hoodyagreen hoodya\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes legs cutoffchinosblues shorts\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes legs jeans abcdefghijklmnop\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes legs je/ans jeans\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 clothes legs jeans je/ans\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 body 0 1000\n10 BODY 1000 0\n20 body 200 500\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_BODY && script.steps[0].args[0] == 0 &&
          script.steps[0].args[1] == 1000);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_BODY && script.steps[1].args[0] == 1000 &&
          script.steps[1].args[1] == 0);
    CHECK(script.steps[2].args[0] == 200 && script.steps[2].args[1] == 500);
    CHECK(Port3dsParseInputScript("0 body\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 body 500\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 body 500 500 500\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 body -1 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 body 0 1001\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 body fat lean\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 rebuild\n10 REBUILD\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_REBUILD && script.steps[1].command == PORT3DS_SCRIPT_REBUILD);
    CHECK(Port3dsParseInputScript("0 rebuild 1\n", &script) == 1);
}

// Verify vehicle and train creation commands with ground and airborne points.
static void CheckVehicleStart()
{
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900,180 90 45\n"
                                  "10 VEHICLE 481 2490,-1668 0\n"
                                  "20 vehicle hydra -4000,4000,-1000 -360 100\n"
                                  "30 vehicle bmx 4000,-4000,1000 360 0\n",
                                  &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_VEHICLE && strcmp(script.steps[0].label, "dodo") == 0);
    CHECK(script.steps[0].args[0] == 1700 && script.steps[0].args[1] == -900 && script.steps[0].args[2] == 90 &&
          script.steps[0].args[3] == 45 && script.steps[0].args[4] == 180);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_VEHICLE && strcmp(script.steps[1].label, "481") == 0);
    CHECK(script.steps[1].args[0] == 2490 && script.steps[1].args[1] == -1668 && script.steps[1].args[2] == 0 &&
          script.steps[1].args[3] == 0 && script.steps[1].args[4] == PORT3DS_SCRIPT_NO_HEIGHT);
    CHECK(script.steps[2].args[0] == -4000 && script.steps[2].args[1] == 4000 && script.steps[2].args[2] == -360 &&
          script.steps[2].args[3] == 100 && script.steps[2].args[4] == -1000);
    CHECK(script.steps[3].args[0] == 4000 && script.steps[3].args[1] == -4000 && script.steps[3].args[2] == 360 &&
          script.steps[3].args[3] == 0 && script.steps[3].args[4] == 1000);
    CHECK(script.steps[0].args[5] == PORT3DS_SCRIPT_ANY_EXTRA && script.steps[1].args[5] == PORT3DS_SCRIPT_ANY_EXTRA);
    // Command steps hold no steering target
    CHECK(!script.steps[0].steer && script.steps[0].input.buttons == 0);
    CHECK(Port3dsParseInputScript("0 vehicle\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700 -900 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700, 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo ,-900 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900, 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900,180,2 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 4001,-900 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-4001 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900,1001 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900,-1001 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 361\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 west\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 90 101\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 90 -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle stallion 1700,-900 90 0 2\n10 vehicle mesa 1700,-900 90 5 -1\n", &script) ==
          0);
    CHECK(script.steps[0].args[3] == 0 && script.steps[0].args[5] == 2 && script.steps[1].args[5] == -1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 90 45 6\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 90 45 -2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle dodo 1700,-900 90 45 1 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle do/do 1700,-900 90\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 vehicle 0123456789abcdef 1700,-900 90\n", &script) == 1);

    CHECK(Port3dsParseInputScript("0 train passenger -1944,100 0 5\n"
                                  "10 TRAIN Freight 2864,1300,11 180\n"
                                  "20 train passenger -1944,100 0 40\n",
                                  &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TRAIN && strcmp(script.steps[0].label, "passenger") == 0);
    CHECK(script.steps[0].args[0] == -1944 && script.steps[0].args[1] == 100 && script.steps[0].args[2] == 0 &&
          script.steps[0].args[3] == 5 && script.steps[0].args[4] == PORT3DS_SCRIPT_NO_HEIGHT);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_TRAIN && strcmp(script.steps[1].label, "freight") == 0);
    CHECK(script.steps[1].args[0] == 2864 && script.steps[1].args[1] == 1300 && script.steps[1].args[2] == 180 &&
          script.steps[1].args[3] == 0 && script.steps[1].args[4] == 11);
    CHECK(script.steps[2].args[3] == 40);
    CHECK(Port3dsParseInputScript("0 train\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger -1944,100\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger -1944 100 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train tram -1944,100 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train 538 -1944,100 0\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger -1944,100 0 41\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger -1944,100 0 -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger -1944,100 0 5 1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 train passenger -1944,100 361\n", &script) == 1);
}

// Verify the cutscene command's name and its optional interior area.
static void CheckCutscene()
{
    CHECK(Port3dsParseInputScript("0 cutscene SWEET2B\n", &script) == 0);
    CHECK(script.count == 1 && script.steps[0].command == PORT3DS_SCRIPT_CUTSCENE);
    CHECK(strcmp(script.steps[0].label, "SWEET2B") == 0 && script.steps[0].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 CUTSCENE woozie2 1\n", &script) == 0);
    CHECK(strcmp(script.steps[0].label, "WOOZIE2") == 0 && script.steps[0].args[0] == 1);
    CHECK(Port3dsParseInputScript("0 cutscene cas_11a 18\n", &script) == 0);
    CHECK(strcmp(script.steps[0].label, "CAS_11A") == 0 && script.steps[0].args[0] == PORT3DS_CUTSCENE_AREA_MAX);
    // The cutscenes switch stays a command of its own
    CHECK(Port3dsParseInputScript("0 cutscenes 1\n100 cutscene EPILOG\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_CUTSCENES && script.steps[1].command == PORT3DS_SCRIPT_CUTSCENE);
    CHECK(Port3dsParseInputScript("0 cutscene\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscene SWEET2BX\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscene SWEET.2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscene SWEET2B 19\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscene SWEET2B -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscene SWEET2B 1 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 cutscene SWEET2B ease\n", &script) == 1);
}

// Verify the switch that hides and restores the top screen HUD.
static void CheckHud()
{
    CHECK(Port3dsParseInputScript("0 hud 0\n10 HUD 1\n", &script) == 0);
    CHECK(script.count == 2);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_HUD && script.steps[0].args[0] == 0);
    CHECK(script.steps[1].command == PORT3DS_SCRIPT_HUD && script.steps[1].args[0] == 1);
    // The top HUD declutter mode stays a command of its own
    CHECK(Port3dsParseInputScript("0 tophud 1\n10 hud 0\n", &script) == 0);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_TOP_HUD && script.steps[1].command == PORT3DS_SCRIPT_HUD);
    CHECK(Port3dsParseInputScript("0 hud\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud off\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud 0 1\n", &script) == 1);
    // The second level leaves the texts out too, and only hiding has one
    CHECK(Port3dsParseInputScript("0 hud 0 texts\n10 hud 0\n20 HUD 0 TEXTS\n30 hud 1\n", &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].args[0] == 0 && script.steps[0].args[1] == 1);
    CHECK(script.steps[1].args[0] == 0 && script.steps[1].args[1] == 0);
    CHECK(script.steps[2].args[0] == 0 && script.steps[2].args[1] == 1);
    CHECK(script.steps[3].args[0] == 1 && script.steps[3].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 hud 1 texts\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud 0 text\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud texts\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud 0 texts 1\n", &script) == 1);
    // The third level leaves out the script's own drawing and the help box as well
    CHECK(Port3dsParseInputScript("0 hud 0 all\n10 HUD 0 ALL\n20 hud 0 texts\n30 hud 1\n", &script) == 0);
    CHECK(script.count == 4);
    CHECK(script.steps[0].args[0] == 0 && script.steps[0].args[1] == 2);
    CHECK(script.steps[1].args[0] == 0 && script.steps[1].args[1] == 2);
    CHECK(script.steps[2].args[1] == 1 && script.steps[3].args[1] == 0);
    CHECK(Port3dsParseInputScript("0 hud 1 all\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud all\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud 0 alls\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 hud 0 texts all\n", &script) == 1);
}

// Verify the rhythm challenge autoplay switch and its share of missed cues.
static void CheckRhythm()
{
    CHECK(Port3dsParseInputScript("0 rhythm 1\n10 RHYTHM 1 25\n20 rhythm 0\n", &script) == 0);
    CHECK(script.count == 3);
    CHECK(script.steps[0].command == PORT3DS_SCRIPT_RHYTHM && script.steps[0].args[0] == 1);
    CHECK(script.steps[0].args[1] == 0);
    CHECK(script.steps[1].args[0] == 1 && script.steps[1].args[1] == 25);
    CHECK(script.steps[2].command == PORT3DS_SCRIPT_RHYTHM && script.steps[2].args[0] == 0);
    CHECK(Port3dsParseInputScript("0 rhythm 1 100\n", &script) == 0);
    CHECK(Port3dsParseInputScript("0 rhythm\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 rhythm 2\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 rhythm on\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 rhythm 1 101\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 rhythm 1 -1\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 rhythm 0 5\n", &script) == 1);
    CHECK(Port3dsParseInputScript("0 rhythm 1 5 5\n", &script) == 1);
}

// Verify the stick directions, press timing and missed share of the autoplay.
static void CheckRhythmPlay()
{
    // Horizontal and vertical direction of each cue type, zero for none
    static const int directions[18][2] = {{0, 0}, {0, -1}, {-1, 0}, {0, 1}, {1, 0},   {0, 0}, {0, 0},  {0, 0},  {0, 0},
                                          {-1, 0}, {1, 0}, {1, 1},  {-1, -1}, {0, 1}, {0, -1}, {-1, 1}, {1, -1}, {0, 0}};
    for (int cue = 0; cue < 18; cue++) {
        Port3dsInputState input;
        memset(&input, 0, sizeof(input));
        const int *want = directions[cue];
        bool dance = cue <= PORT3DS_RHYTHM_DANCE_RIGHT;
        CHECK(Port3dsRhythmPress(cue, &input) == (want[0] || want[1]));
        CHECK((dance ? input.circleX : input.cStickX) == want[0] * 156);
        CHECK((dance ? input.circleY : input.cStickY) == want[1] * 156);
        CHECK((dance ? input.cStickX : input.circleX) == 0 && (dance ? input.cStickY : input.circleY) == 0);
        CHECK(input.buttons == 0);
    }
    // The type that ends a track asks for nothing
    Port3dsInputState input;
    CHECK(!Port3dsRhythmPress(33, &input));

    CHECK(!Port3dsRhythmDue(17, 33) && Port3dsRhythmDue(16, 33) && Port3dsRhythmDue(-17, 33));
    CHECK(Port3dsRhythmDue(-PORT3DS_RHYTHM_LATE_MS, 33) && !Port3dsRhythmDue(-PORT3DS_RHYTHM_LATE_MS - 1, 33));

    CHECK(Port3dsRhythmHeld(10, 900) && Port3dsRhythmHeld(-199, 900) && !Port3dsRhythmHeld(-200, 900));
    CHECK(Port3dsRhythmHeld(-99, 300) && !Port3dsRhythmHeld(-100, 300));
    CHECK(Port3dsRhythmHeld(-199, 0) && !Port3dsRhythmHeld(-200, 0));

    static const int shares[] = {0, 1, 10, 33, 50, 99, 100};
    for (int i = 0; i < 7; i++) {
        int missed = 0;
        for (int k = 0; k < 100; k++)
            missed += Port3dsRhythmMissed(k, shares[i]) ? 1 : 0;
        CHECK(missed == shares[i]);
    }
}

int main()
{
    CheckCommands();
    CheckName();
    CheckCue();
    CheckBurn();
    CheckDamage();
    CheckFxCuts();
    CheckFxClasses();
    CheckSweep();
    CheckSweepGround();
    CheckVehicleLod();
    CheckVehicleWheels();
    CheckWheelSets();
    CheckCommandParts();
    CheckCommandChecksum();
    CheckStreamOrder();
    CheckGrassReach();
    CheckViewAspect();
    CheckHudLayout();
    CheckGpuCost();
    CheckVertexPath();
    CheckQuit();
    CheckFsProbe();
    CheckHeapFill();
    CheckPause();
    CheckLocalLights();
    CheckIm2DLines();
    CheckPostFx();
    CheckVfx();
    CheckTop2D();
    CheckTexRefuse();
    CheckStereo();
    CheckBottomScreenAndTopHud();
    CheckTank();
    CheckWanted();
    CheckHelis();
    CheckFpsLimit();
    CheckVramTex();
    CheckEnex();
    CheckEndMission();
    CheckOpaqueSortAndEarlyDepth();
    CheckMapRoads();
    CheckTouch();
    CheckBike();
    CheckPhoto();
    CheckShot();
    CheckGyroLog();
    CheckGyroRateAndLockTest();
    CheckGyroAim();
    CheckStripCommands();
    CheckAirCommands();
    CheckFlight();
    CheckDrive();
    CheckChase();
    CheckAim();
    CheckMission();
    CheckSteer();
    CheckPace();
    CheckParse();
    CheckEveryButtonName();
    CheckErrors();
    CheckEmpty();
    CheckTiming();
    CheckCutscenes();
    CheckLoadSave();
    CheckCamera();
    CheckAimTurn();
    CheckHaltAndRoad();
    CheckPursuit();
    CheckOutfit();
    CheckVehicleStart();
    CheckSoundFile();
    CheckCutscene();
    CheckHud();
    CheckRhythm();
    CheckRhythmPlay();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
