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
    // look H: player heading, camera behind
    PORT3DS_SCRIPT_LOOK,
    // snap LABEL: counters since the last snap
    PORT3DS_SCRIPT_SNAP,
    // time HH:MM: set the game clock
    PORT3DS_SCRIPT_TIME,
    // weather N: force a weather type
    PORT3DS_SCRIPT_WEATHER,
    // task-6.40: vlod N: vehicle low-detail scale, thousandths
    PORT3DS_SCRIPT_VEHICLE_LOD,
    // task-6.79: vwheels 0|1: low-detail vehicles' wheels
    PORT3DS_SCRIPT_VEHICLE_WHEELS,
    // task-6.83: wsets 0|1: wheels apart or as sets
    PORT3DS_SCRIPT_WHEEL_SETS,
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
void Port3dsInputScriptSteer(const Port3dsScriptStep &step, float x, float y, float heading, float camera,
                             bool vehicle, Port3dsInputState *input);

#endif
