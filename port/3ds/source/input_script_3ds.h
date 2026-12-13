#ifndef GTASA_INPUT_SCRIPT_3DS_H
#define GTASA_INPUT_SCRIPT_3DS_H

#include "input_3ds.h"

enum
{
    // task-7.13: superseded, room for place visits
    // PORT3DS_SCRIPT_MAX_STEPS = 128,
    PORT3DS_SCRIPT_MAX_STEPS = 256,
    PORT3DS_SCRIPT_MAX_LINE = 128,
    // task-7.13: snap label, terminator included
    PORT3DS_SCRIPT_LABEL = 16,
    // task-8.67: script name, terminator included
    PORT3DS_SCRIPT_NAME_MAX = 8,
    // task-7.11: metres that count as arrived
    PORT3DS_SCRIPT_ARRIVED = 6,
};

// task-7.13: steps that act on the game
enum Port3dsScriptCommand
{
    PORT3DS_SCRIPT_INPUT,
    // warp X Y [H [Z]]: place the player, load the scene
    // - ground searched down from Z, else from 1000
    PORT3DS_SCRIPT_WARP,
    // task-6.119: burn X Y Z H SPEED: burning level flight
    PORT3DS_SCRIPT_BURN,
    // task-6.128: damage X Y H SPEED HEALTH: car damage
    PORT3DS_SCRIPT_DAMAGE,
    // fxcap PERCENT: skip particles above this fraction
    PORT3DS_SCRIPT_FX_CAP,
    // fxbudget TENTHS: limit each frame's drawn fill
    PORT3DS_SCRIPT_FX_BUDGET,
    // task-6.130: fxmeter 0|1: triangle fill metering
    PORT3DS_SCRIPT_FX_METER,
    // fxclass NAME 0|1: one effect class
    PORT3DS_SCRIPT_FX_CLASS,
    // look H: player heading, camera behind
    PORT3DS_SCRIPT_LOOK,
    // snap LABEL: counters since the last snap
    PORT3DS_SCRIPT_SNAP,
    // task-8.67: name TEXT: overlay's script name
    PORT3DS_SCRIPT_NAME,
    // time HH:MM: set the game clock and hold it
    PORT3DS_SCRIPT_TIME,
    // weather N: force a weather type and hold it
    PORT3DS_SCRIPT_WEATHER,
    // task-6.40: vlod N: vehicle low-detail scale, thousandths
    PORT3DS_SCRIPT_VEHICLE_LOD,
    // task-6.79: vwheels 0|1: low-detail vehicles' wheels
    PORT3DS_SCRIPT_VEHICLE_WHEELS,
    // task-7.16: sweep X Y SPEED [LABEL]: placed along a line
    // - from where the player stands, SPEED m/s
    // - ends on reaching the point
    // - LABEL snaps there, as a snap step would
    PORT3DS_SCRIPT_SWEEP,
    // task-6.83: wsets 0|1: wheels apart or as sets
    PORT3DS_SCRIPT_WHEEL_SETS,
    // task-6.99: parts 0|1: command list whole or in parts
    PORT3DS_SCRIPT_COMMAND_PARTS,
    // task-8.64: cmdsum 0|1: command-word checksum
    PORT3DS_SCRIPT_COMMAND_CHECKSUM,
    // task-8.65: farverify 0|1: replay comparison
    PORT3DS_SCRIPT_FAR_VERIFY,
    // task-8.65: farlist 0|1|2: recorded drawing
    PORT3DS_SCRIPT_FAR_LIST,
    // task-6.100: steps of the GPU cost session
    // draw PASS 0|1: far, alpha, grass, fx, fog, fogtex, blend
    // - args: the PortDrawPass, then on
    PORT3DS_SCRIPT_DRAW_PASS,
    // dist N: draw distance scale, thousandths
    PORT3DS_SCRIPT_DRAW_DISTANCE,
    // mlod N: LOD switch distance scale, thousandths
    PORT3DS_SCRIPT_MODEL_DETAIL,
    // view N: 3D view side, thousandths, centred
    PORT3DS_SCRIPT_VIEW,
    // fill N: blended screens over each frame
    PORT3DS_SCRIPT_FILL,
    // vprog N: world program, 0 start, 1 apart, 2 short
    PORT3DS_SCRIPT_WORLD_PROGRAM,
    // task-8.56: order 0|1: channels alternate, or earlier read first
    PORT3DS_SCRIPT_STREAM_ORDER,
    // task-6.115: greach START END: grass fade metres, 0 0 the game's
    PORT3DS_SCRIPT_GRASS_REACH,
    // task-6.117: aspect 0|1: game's 4:3 or screen's
    PORT3DS_SCRIPT_VIEW_ASPECT,
    // task-6.118: layout 0|1: stretched or 4:3 HUD
    PORT3DS_SCRIPT_HUD_LAYOUT,
    // task-5.13: quit: leave by the game's exit path
    PORT3DS_SCRIPT_QUIT,
    // task-6.106: ptail 0|1: parts at the tail points
    PORT3DS_SCRIPT_PART_TAIL,
    // task-6.112: vpath PART N: one part of the vertex path
    // - args: the PortVertexPath, then its value
    PORT3DS_SCRIPT_VERTEX_PATH,
    // traffic 0|1: no ambient cars or peds, area cleared
    PORT3DS_SCRIPT_TRAFFIC,
    // task-6.125: density PEDS CARS: population percentages
    PORT3DS_SCRIPT_DENSITY,
    // task-6.123: pause 0|1 leaves or opens the pause menu
    PORT3DS_SCRIPT_PAUSE,
    // task-6.19: scripted local-light fixture
    PORT3DS_SCRIPT_LOCAL_LIGHT,
    PORT3DS_SCRIPT_LOCAL_CLEAR,
    // task-6.15: scripted Im2D line and point fixture
    PORT3DS_SCRIPT_IM2D_LINES,
    // task-6.22: scripted post-effect modes and camera-copy switch
    PORT3DS_SCRIPT_POST_FX,
    PORT3DS_SCRIPT_CAMERA_COPY,
    // task-8.63: fsprobe [COUNT], default 24, at most 128
    PORT3DS_SCRIPT_FS_PROBE,
    // task-64: vfx <bloom|shadow|fraglight|stencil|matfx|gpuskin> <0|1>
    PORT3DS_SCRIPT_VFX,
};

struct Port3dsScriptStep
{
    unsigned time;
    Port3dsInputState input;
    // task-7.11: steer toward this map point
    bool steer;
    int targetX, targetY;
    // task-7.13: command, its numbers and label
    int command;
    // warp: X, Y, H, Z, Z given
    // burn: X, Y, Z, H, SPEED
    // task-6.128: damage: X, Y, H, SPEED, HEALTH
    int args[5];
    char label[PORT3DS_SCRIPT_LABEL];
};

struct Port3dsInputScript
{
    int count;
    Port3dsScriptStep steps[PORT3DS_SCRIPT_MAX_STEPS];
};

// Returns 0, or the first bad line number.
int Port3dsParseInputScript(const char *text, Port3dsInputScript *script);
// task-6.100: a draw step's pass name, NULL past the last
const char *Port3dsScriptPassName(int pass);
// task-6.112: a vpath step's part name, NULL past the last
const char *Port3dsScriptVertexPathName(int part);
// task-61: a vfx step's effect name, NULL past the last
const char *Port3dsScriptVfxName(int effect);
// Step in force, at most one past current.
// -1 before the first step.
// task-7.11: superseded, without arrival
// int Port3dsInputScriptStep(const Port3dsInputScript &script, int current, unsigned elapsed);
// Arrived at the point also ends a step
int Port3dsInputScriptStep(const Port3dsInputScript &script, int current, unsigned elapsed, bool arrived = false);
// task-7.11: within PORT3DS_SCRIPT_ARRIVED of the point
bool Port3dsInputScriptArrived(const Port3dsScriptStep &step, float x, float y);
// task-7.11: circle pad toward a steering step's point
// - angles in degrees, 0 north, positive to the left
// - vehicle: X follows the heading error
// - on foot: X and Y point at the target
// task-7.11: superseded, without a side-step
// void Port3dsInputScriptSteer(const Port3dsScriptStep &step, float x, float y, float heading, float camera,
//                              bool vehicle, Port3dsInputState *input);
// task-7.12: aside turns the bearing, degrees left
void Port3dsInputScriptSteer(const Port3dsScriptStep &step, float x, float y, float heading, float camera,
                             bool vehicle, Port3dsInputState *input, float aside = 0.0f);

// task-7.16: a sweep's point after a distance
// - from the start toward the step's point
// - heading in degrees, 0 north, positive left
// - true once the point is reached
bool Port3dsInputScriptSweep(const Port3dsScriptStep &step, float startX, float startY, float travelled, float *x,
                             float *y, float *heading);

// task-7.12: progress check for steering steps
struct Port3dsSteerState
{
    float x, y;
    unsigned checked;
    unsigned asideUntil;
    int side;
};

// task-7.12: tuning, metres, milliseconds, metres a second
enum
{
    PORT3DS_SCRIPT_STALL_MS = 1500,
    PORT3DS_SCRIPT_ASIDE_MS = 1500,
};
const float PORT3DS_SCRIPT_STALL_METRES = 1.5f;
const float PORT3DS_SCRIPT_ASIDE_DEGREES = 90.0f;
// About a running player's pace
const float PORT3DS_SCRIPT_SPEED_MAX = 7.0f;
// Gaps between centres
const float PORT3DS_SCRIPT_COAST_GAP = 20.0f;
const float PORT3DS_SCRIPT_BRAKE_GAP = 10.0f;
const float PORT3DS_SCRIPT_BRAKE_SPEED = 3.0f;

// task-7.12: side-step angle while stalled
// - restarts the check outside steering steps
// - moved under STALL_METRES in STALL_MS: aside
// - sides alternate, left first
// - returns degrees left, 0 when not aside
float Port3dsInputScriptAside(Port3dsSteerState *state, bool steering, float x, float y, unsigned elapsed);
// task-7.12: pedal and brake in a vehicle
// - no pedal above SPEED_MAX or near traffic
// - brake when traffic is close
// - ahead: metres to the vehicle in the lane
// - stalled: Y alone, leaving the vehicle
void Port3dsInputScriptPace(bool vehicle, float speed, float ahead, bool stalled, Port3dsInputState *input);

#endif
