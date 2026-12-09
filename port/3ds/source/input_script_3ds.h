#ifndef GTASA_INPUT_SCRIPT_3DS_H
#define GTASA_INPUT_SCRIPT_3DS_H

#include "input_3ds.h"

enum
{
    PORT3DS_SCRIPT_MAX_STEPS = 128,
    PORT3DS_SCRIPT_MAX_LINE = 128,
    // task-7.11: metres that count as arrived
    PORT3DS_SCRIPT_ARRIVED = 6,
};

struct Port3dsScriptStep
{
    unsigned time;
    Port3dsInputState input;
    // task-7.11: steer toward this map point
    bool steer;
    int targetX, targetY;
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
