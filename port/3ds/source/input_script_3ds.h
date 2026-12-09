#ifndef GTASA_INPUT_SCRIPT_3DS_H
#define GTASA_INPUT_SCRIPT_3DS_H

#include "input_3ds.h"

enum
{
    PORT3DS_SCRIPT_MAX_STEPS = 128,
    PORT3DS_SCRIPT_MAX_LINE = 128,
};

struct Port3dsScriptStep
{
    unsigned time;
    Port3dsInputState input;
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
int Port3dsInputScriptStep(const Port3dsInputScript &script, int current, unsigned elapsed);

#endif
