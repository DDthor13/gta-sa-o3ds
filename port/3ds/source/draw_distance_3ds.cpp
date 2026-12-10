#include "draw_distance_3ds.h"

#include <stdio.h>

namespace {

float drawDistanceScale = 1.0f;
PortDrawDistanceSource drawDistanceSource = PORT_DRAW_DISTANCE_DEFAULT;
// task-6.100: LOD switch distance factor
// task-6.116: superseded, the PC's distance
// float modelDetailScale = 1.0f;
float modelDetailScale = GTASA_3DS_MODEL_DETAIL_DEFAULT;

float Limited(float scale)
{
    if (scale < GTASA_3DS_DRAW_DISTANCE_MIN)
        return GTASA_3DS_DRAW_DISTANCE_MIN;
    return scale > GTASA_3DS_DRAW_DISTANCE_MAX ? GTASA_3DS_DRAW_DISTANCE_MAX : scale;
}

bool IsSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

// One unsigned decimal number between spaces
bool ParseNumber(const char *text, double *value)
{
    while (IsSpace(*text))
        text++;
    double result = 0.0;
    int digits = 0;
    while (IsDigit(*text)) {
        // beyond this the value is clamped anyway
        if (result < 1.0e9)
            result = result * 10.0 + (*text - '0');
        digits++;
        text++;
    }
    if (*text == '.') {
        text++;
        double place = 0.1;
        while (IsDigit(*text)) {
            result += (*text - '0') * place;
            place *= 0.1;
            digits++;
            text++;
        }
    }
    while (IsSpace(*text))
        text++;
    if (digits == 0 || *text != '\0')
        return false;
    *value = result;
    return true;
}

}  // namespace

PortDrawDistanceSource PortDrawDistanceLoad(const char *text)
{
    drawDistanceScale = 1.0f;
    drawDistanceSource = PORT_DRAW_DISTANCE_DEFAULT;
    if (!text)
        return drawDistanceSource;

    double value = 0.0;
    if (!ParseNumber(text, &value)) {
        drawDistanceSource = PORT_DRAW_DISTANCE_MALFORMED;
        return drawDistanceSource;
    }
    drawDistanceSource = PORT_DRAW_DISTANCE_FILE;
    // compared as float, so the limits themselves are in range
    float scale = (float)value;
    if (scale < GTASA_3DS_DRAW_DISTANCE_MIN) {
        scale = GTASA_3DS_DRAW_DISTANCE_MIN;
        drawDistanceSource = PORT_DRAW_DISTANCE_CLAMPED;
    } else if (scale > GTASA_3DS_DRAW_DISTANCE_MAX) {
        scale = GTASA_3DS_DRAW_DISTANCE_MAX;
        drawDistanceSource = PORT_DRAW_DISTANCE_CLAMPED;
    }
    drawDistanceScale = scale;
    return drawDistanceSource;
}

float PortDrawDistanceScale()
{
    return drawDistanceScale;
}

void PortDrawDistanceDescribe(char *text, unsigned size)
{
    // task-6.100: superseded, no script source
    // static const char *const names[] = {"default", "file", "clamped", "malformed"};
    static const char *const names[] = {"default", "file", "clamped", "malformed", "script"};
    unsigned thousandths = (unsigned)(drawDistanceScale * 1000.0f + 0.5f);
    snprintf(text, size, "%u.%03u %s", thousandths / 1000, thousandths % 1000, names[drawDistanceSource]);
}

bool PortParseDecimal(const char *text, double *value)
{
    return ParseNumber(text, value);
}

void PortDrawDistanceSet(float scale)
{
    drawDistanceScale = Limited(scale);
    drawDistanceSource = PORT_DRAW_DISTANCE_SCRIPT;
}

void PortModelDetailSet(float scale)
{
    modelDetailScale = Limited(scale);
}

float PortModelDetailScale()
{
    return modelDetailScale;
}
