#include "input_script_3ds.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace {

const long STICK_MAX = 156;
const long TIME_MAX = 0x7fffffffL;
const int MIN_FIELDS = 2;
const int MAX_FIELDS = 6;
// task-7.11: map points and steering
const long MAP_MAX = 4000;
const float FULL_STEER_DEGREES = 45.0f;
const float DEGREES = 57.29578f;

struct ButtonName
{
    const char *name;
    unsigned button;
};

const ButtonName buttonNames[] = {
    {"A", PORT3DS_BUTTON_A},           {"B", PORT3DS_BUTTON_B},
    {"X", PORT3DS_BUTTON_X},           {"Y", PORT3DS_BUTTON_Y},
    {"L", PORT3DS_BUTTON_L},           {"R", PORT3DS_BUTTON_R},
    {"ZL", PORT3DS_BUTTON_ZL},         {"ZR", PORT3DS_BUTTON_ZR},
    {"SELECT", PORT3DS_BUTTON_SELECT}, {"START", PORT3DS_BUTTON_START},
    {"DUP", PORT3DS_BUTTON_DPAD_UP},   {"DDOWN", PORT3DS_BUTTON_DPAD_DOWN},
    {"DLEFT", PORT3DS_BUTTON_DPAD_LEFT}, {"DRIGHT", PORT3DS_BUTTON_DPAD_RIGHT},
};

bool ParseButtons(char *field, unsigned *buttons)
{
    *buttons = 0;
    if (strcmp(field, "-") == 0)
        return true;
    for (char *name = field;;) {
        char *next = strchr(name, '+');
        if (next)
            *next = '\0';
        unsigned i = 0;
        while (i < sizeof(buttonNames) / sizeof(buttonNames[0]) && strcasecmp(name, buttonNames[i].name) != 0)
            i++;
        if (i == sizeof(buttonNames) / sizeof(buttonNames[0]))
            return false;
        *buttons |= buttonNames[i].button;
        if (!next)
            return true;
        name = next + 1;
    }
}

bool ParseNumber(const char *field, long low, long high, long *value)
{
    char *end;
    *value = strtol(field, &end, 10);
    return end != field && *end == '\0' && *value >= low && *value <= high;
}

// task-7.11: "@X,Y", a map point in metres
bool ParsePoint(char *field, Port3dsScriptStep *step)
{
    char *comma = strchr(field, ',');
    if (field[0] != '@' || !comma)
        return false;
    *comma = '\0';
    long x, y;
    if (!ParseNumber(field + 1, -MAP_MAX, MAP_MAX, &x) || !ParseNumber(comma + 1, -MAP_MAX, MAP_MAX, &y))
        return false;
    step->steer = true;
    step->targetX = (int)x;
    step->targetY = (int)y;
    return true;
}

// Angle wrapped to -180..180
float Wrap(float degrees)
{
    while (degrees > 180.0f)
        degrees -= 360.0f;
    while (degrees < -180.0f)
        degrees += 360.0f;
    return degrees;
}

// Field count, 0 for blank, -1 if bad
int ParseLine(char *line, Port3dsScriptStep *step)
{
    char *comment = strchr(line, '#');
    if (comment)
        *comment = '\0';
    char *fields[MAX_FIELDS + 1];
    int count = 0;
    for (char *c = line; *c;) {
        while (*c == ' ' || *c == '\t' || *c == '\r')
            *c++ = '\0';
        if (!*c)
            break;
        if (count == MAX_FIELDS)
            return -1;
        fields[count++] = c;
        while (*c && *c != ' ' && *c != '\t' && *c != '\r')
            c++;
    }
    if (count == 0)
        return 0;
    if (count < MIN_FIELDS)
        return -1;

    long values[MAX_FIELDS] = {0, 0, 0, 0, 0, 0};
    if (!ParseNumber(fields[0], 0, TIME_MAX, &values[0]) || !ParseButtons(fields[1], &step->input.buttons))
        return -1;
    step->steer = false;
    step->targetX = step->targetY = 0;
    // task-7.11: a point may replace circle X
    if (count > 2 && fields[2][0] == '@' && !ParsePoint(fields[2], step))
        return -1;
    for (int i = step->steer ? 3 : 2; i < count; i++)
        if (!ParseNumber(fields[i], -STICK_MAX, STICK_MAX, &values[i]))
            return -1;
    step->time = (unsigned)values[0];
    step->input.circleX = (int)values[2];
    step->input.circleY = (int)values[3];
    step->input.cStickX = (int)values[4];
    step->input.cStickY = (int)values[5];
    return count;
}

int Fail(Port3dsInputScript *script, int lineNumber)
{
    script->count = 0;
    return lineNumber;
}

}  // namespace

int Port3dsParseInputScript(const char *text, Port3dsInputScript *script)
{
    memset(script, 0, sizeof(*script));
    int lineNumber = 0;
    while (*text) {
        lineNumber++;
        const char *end = strchr(text, '\n');
        size_t length = end ? (size_t)(end - text) : strlen(text);
        if (length >= PORT3DS_SCRIPT_MAX_LINE)
            return Fail(script, lineNumber);
        char line[PORT3DS_SCRIPT_MAX_LINE];
        memcpy(line, text, length);
        line[length] = '\0';
        text += end ? length + 1 : length;

        Port3dsScriptStep step;
        int fields = ParseLine(line, &step);
        if (fields == 0)
            continue;
        if (fields < 0 || script->count == PORT3DS_SCRIPT_MAX_STEPS)
            return Fail(script, lineNumber);
        // Times strictly increase
        if (script->count && step.time <= script->steps[script->count - 1].time)
            return Fail(script, lineNumber);
        script->steps[script->count++] = step;
    }
    return 0;
}

void Port3dsInputScriptSteer(const Port3dsScriptStep &step, float x, float y, float heading, float camera,
                             bool vehicle, Port3dsInputState *input)
{
    if (!step.steer)
        return;
    float dx = step.targetX - x, dy = step.targetY - y;
    if (dx == 0.0f && dy == 0.0f)
        return;
    // Bearing: 0 north, positive to the left
    float bearing = atan2f(-dx, dy) * DEGREES;
    if (vehicle) {
        float error = Wrap(bearing - heading);
        float steer = -error / FULL_STEER_DEGREES;
        steer = steer > 1.0f ? 1.0f : steer < -1.0f ? -1.0f : steer;
        input->circleX = (int)floorf(steer * STICK_MAX + 0.5f);
        return;
    }
    // On foot the pad is camera-relative
    float relative = Wrap(bearing - camera) / DEGREES;
    input->circleX = (int)floorf(-sinf(relative) * STICK_MAX + 0.5f);
    input->circleY = (int)floorf(cosf(relative) * STICK_MAX + 0.5f);
}

bool Port3dsInputScriptArrived(const Port3dsScriptStep &step, float x, float y)
{
    float dx = step.targetX - x, dy = step.targetY - y;
    return step.steer && dx * dx + dy * dy < (float)(PORT3DS_SCRIPT_ARRIVED * PORT3DS_SCRIPT_ARRIVED);
}

int Port3dsInputScriptStep(const Port3dsInputScript &script, int current, unsigned elapsed, bool arrived)
{
    // Every step lasts at least one frame
    // task-7.11: superseded, time alone
    // if (current + 1 < script.count && script.steps[current + 1].time <= elapsed)
    if (current + 1 < script.count && (script.steps[current + 1].time <= elapsed || (current >= 0 && arrived)))
        return current + 1;
    return current;
}
