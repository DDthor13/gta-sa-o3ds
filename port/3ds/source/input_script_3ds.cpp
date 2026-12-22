#include "input_script_3ds.h"

#include "draw_passes_3ds.h"
#include "fx_fill_3ds.h"
#include "gyro_3ds.h"
#include "vertex_path_3ds.h"
#include "vfx_settings_3ds.h"
#include "wide_aa_3ds.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace {

const long STICK_MAX = 156;
const long TIME_MAX = 0x7fffffffL;
const int MIN_FIELDS = 2;
const int MAX_FIELDS = 7;
// Map coordinates and steering conversion constants.
const long MAP_MAX = 4000;
const float FULL_STEER_DEGREES = 45.0f;
const float DEGREES = 57.29578f;
const long HEADING_MAX = 360;
const long HEIGHT_MAX = 1000;
const long INTERIOR_HEIGHT_MAX = 2000;
const long WEATHER_MAX = 22;
// Vehicle low-detail switch scale bounds in thousandths.
const long VEHICLE_LOD_MIN = 300;
const long VEHICLE_LOD_MAX = 1000;
// Maximum sweep movement speed in metres per second.
const long SWEEP_SPEED_MAX = 60;
// Maximum scripted driving speed in metres per second.
const long DRIVE_SPEED_MAX = 60;
// Maximum speed of a scripted chase in metres per second.
const long CHASE_SPEED_MAX = 40;
// Stick deflection above which a driven turn slows down, near 30 degrees off.
const int DRIVE_TURN_STICK = 104;
// Driven steering starts outside the Circle Pad deadzone and grows faster.
const int DRIVE_STEER_MIN = 40;
const int DRIVE_STEER_IDLE = 4;
// Largest offsets in metres of a chase from its target's trail and place.
const long CHASE_RIGHT_MAX = 50;
const long CHASE_FRONT_MAX = 200;
// Trail pieces searched ahead of the last passed point, and the distance at which its start counts as reached.
const int CHASE_SEARCH = 20;
const float CHASE_START_RANGE = 10.0f;
// Distance steered to: its least and greatest value, and its growth per metre per second.
const float CHASE_AHEAD_MIN = 8.0f;
const float CHASE_AHEAD_MAX = 26.0f;
const float CHASE_AHEAD_TIME = 0.6f;
// Bearing error that takes the full stick, and the seconds of the present turn taken off it.
const float CHASE_FULL_STEER = 22.0f;
const float CHASE_TURN_TIME = 0.15f;
const float CHASE_STEER_IDLE = 0.02f;
// Speed added per metre short of the place, speed kept in sharp turns, and coasting margin.
const float CHASE_GAP_GAIN = 0.4f;
const float CHASE_TURN_DEGREES = 35.0f;
const float CHASE_TURN_SPEED = 9.0f;
const float CHASE_BRAKE_MARGIN = 3.0f;
// Turn rate wanted per degree of error close to the target, and the share of the easing planned on.
const float AIM_RATE_GAIN = 4.0f;
const float AIM_EASE_SHARE = 0.8f;
// Trim growth per second of rate error, and its bound in degrees per second.
const float AIM_TRIM_RATE = 4.0f;
const float AIM_TRIM_MAX = 60.0f;
// Car camera turn rates in degrees per second at full C-Stick, sideways, up and down.
const float AIM_STICK_YAW = 138.0f;
const float AIM_STICK_UP = 41.0f;
const float AIM_STICK_DOWN = 83.0f;
// Swing of the car camera per degree off and metre per second across its view, and its bound.
const float AIM_SWING_GAIN = 0.075f;
const float AIM_SWING_MAX = 143.0f;
// Smallest share of the full stick axis worth pressing.
const float AIM_STICK_IDLE = 0.03f;
// Target body radius in metres and alignment tolerance bounds in degrees.
const float AIM_TARGET_RADIUS = 1.5f;
const float AIM_TOLERANCE_MIN = 1.5f;
const float AIM_TOLERANCE_MAX = 8.0f;
// First and last surface numbers of the game's table for ground beside a carriageway:
// - pavement and concrete, natural ground, generated scenery ground, park grass
const int groundOffRoad[][2] = {{4, 7}, {9, 41}, {74, 157}, {160, 160}};
// Scale bounds in thousandths and blended fill screen limit.
const long SCALE_MIN = 300;
const long SCALE_MAX = 1000;
const long FILL_MAX = 16;
const long WORLD_PROGRAM_MAX = 2;
const long VERTEX_PATH_MAX = 200;
// Maximum grass fade distance in metres.
const long GRASS_REACH_MAX = 300;
const long TEX_REFUSE_MAX_MS = 600000;
// Highest slot of the game's mission offset table.
const long MISSION_MAX = 199;
const long HEALTH_MAX = 100;
// Flames and smoke together stay below 88 percent of the fill budget.
const long FLAME_SHARE_MAX = 88;
// Largest scripted rotation rate in degrees per second.
const long GYRO_RATE_MAX = 1000;
// Internal parser tag normalizing sweepz into PORT3DS_SCRIPT_SWEEP with guided height.
const int PARSE_SWEEP_Z = -1;
// Longest camera move in milliseconds and widest camera offset in metres.
const long CAMERA_MS_MAX = 600000;
const long CAMERA_REACH_MAX = 500;
// Shortest time of one orbit turn in milliseconds.
const long CAMERA_PERIOD_MIN = 500;
// Bounds of the mission script variables that a script can name, and of their values.
const long MISSION_GLOBAL_MAX = 65532;
const long MISSION_LOCAL_MAX = 1023;
const long MISSION_VALUE_MAX = 1000000;
// Longest distance in metres at which a scripted plane may fire.
const long AIM_JET_RANGE_MAX = 500;
// Bounds of scripted flight, which reaches past the map's edge, and its braking margin.
const long FLIGHT_PLACE_MAX = 10000;
const long FLIGHT_SPEED_MAX = 100;
const float FLIGHT_BRAKE_MARGIN = 4.0f;
// Bank per degree of bearing, then stick share per degree and per degree each second.
const float FLIGHT_BANK_GAIN = 4.0f;
const float FLIGHT_BANK_EXTRA = 20.0f;
const float FLIGHT_ROLL_GAIN = 0.02f;
const float FLIGHT_ROLL_DAMPING = 0.006f;
const float FLIGHT_PITCH_GAIN = 0.05f;
const float FLIGHT_PITCH_DAMPING = 0.02f;

// Draw pass names ordered identically to PortDrawPass.
const char *const passNames[PORT_PASSES] = {"far", "alpha", "grass", "fx", "fog", "fogtex", "blend"};
// Vertex path stage names ordered identically to PortVertexPath.
const char *const vertexPathNames[PORT_VPATHS] = {"attr", "fields", "pack", "vram", "index", "list", "cull", "clip", "tris",
                                                  "four"};
// Runtime visual effect toggle names indexed by PortVfxEffect.
const char *const vfxScriptNames[PORT_VFX_COUNT] = {
    "bloom", "shadow", "fraglight", "stencil", "matfx", NULL, "gpuskin", "shadows",
};

struct CommandName
{
    const char *name;
    int command;
};

const CommandName commandNames[] = {
    {"warp", PORT3DS_SCRIPT_WARP}, {"burn", PORT3DS_SCRIPT_BURN}, {"damage", PORT3DS_SCRIPT_DAMAGE},
    {"tank", PORT3DS_SCRIPT_TANK}, {"wanted", PORT3DS_SCRIPT_WANTED}, {"helis", PORT3DS_SCRIPT_HELIS},
    {"fpslimit", PORT3DS_SCRIPT_FPS_LIMIT}, {"fxcap", PORT3DS_SCRIPT_FX_CAP},
    {"fxbudget", PORT3DS_SCRIPT_FX_BUDGET}, {"fxmeter", PORT3DS_SCRIPT_FX_METER},
    {"fxclass", PORT3DS_SCRIPT_FX_CLASS}, {"look", PORT3DS_SCRIPT_LOOK},
    {"snap", PORT3DS_SCRIPT_SNAP}, {"name", PORT3DS_SCRIPT_NAME},
    {"time", PORT3DS_SCRIPT_TIME}, {"weather", PORT3DS_SCRIPT_WEATHER}, {"vlod", PORT3DS_SCRIPT_VEHICLE_LOD},
    {"vwheels", PORT3DS_SCRIPT_VEHICLE_WHEELS}, {"sweep", PORT3DS_SCRIPT_SWEEP}, {"sweepz", PARSE_SWEEP_Z},
    {"wsets", PORT3DS_SCRIPT_WHEEL_SETS}, {"parts", PORT3DS_SCRIPT_COMMAND_PARTS},
    {"cmdsum", PORT3DS_SCRIPT_COMMAND_CHECKSUM}, {"farverify", PORT3DS_SCRIPT_FAR_VERIFY},
    {"farlist", PORT3DS_SCRIPT_FAR_LIST},
    {"quit", PORT3DS_SCRIPT_QUIT},
    {"draw", PORT3DS_SCRIPT_DRAW_PASS}, {"dist", PORT3DS_SCRIPT_DRAW_DISTANCE},
    {"mlod", PORT3DS_SCRIPT_MODEL_DETAIL}, {"view", PORT3DS_SCRIPT_VIEW}, {"fill", PORT3DS_SCRIPT_FILL},
    {"vprog", PORT3DS_SCRIPT_WORLD_PROGRAM}, {"ptail", PORT3DS_SCRIPT_PART_TAIL},
    {"order", PORT3DS_SCRIPT_STREAM_ORDER}, {"greach", PORT3DS_SCRIPT_GRASS_REACH},
    {"aspect", PORT3DS_SCRIPT_VIEW_ASPECT}, {"layout", PORT3DS_SCRIPT_HUD_LAYOUT},
    {"pause", PORT3DS_SCRIPT_PAUSE}, {"localight", PORT3DS_SCRIPT_LOCAL_LIGHT},
    {"localclear", PORT3DS_SCRIPT_LOCAL_CLEAR}, {"im2dlines", PORT3DS_SCRIPT_IM2D_LINES},
    {"postfx", PORT3DS_SCRIPT_POST_FX}, {"camcopy", PORT3DS_SCRIPT_CAMERA_COPY},
    {"vpath", PORT3DS_SCRIPT_VERTEX_PATH}, {"traffic", PORT3DS_SCRIPT_TRAFFIC},
    {"density", PORT3DS_SCRIPT_DENSITY}, {"fsprobe", PORT3DS_SCRIPT_FS_PROBE},
    {"heapfill", PORT3DS_SCRIPT_HEAP_FILL},
    {"vfx", PORT3DS_SCRIPT_VFX}, {"top2d", PORT3DS_SCRIPT_TOP_2D}, {"texrefuse", PORT3DS_SCRIPT_TEX_REFUSE},
    {"texrefuse_warp", PORT3DS_SCRIPT_TEX_REFUSE_WARP}, {"stereo", PORT3DS_SCRIPT_STEREO},
    {"bottom", PORT3DS_SCRIPT_BOTTOM_SCREEN}, {"tophud", PORT3DS_SCRIPT_TOP_HUD},
    {"vramtex", PORT3DS_SCRIPT_VRAM_TEX}, {"vehbatch", PORT3DS_SCRIPT_VEH_BATCH},
    {"enex", PORT3DS_SCRIPT_ENEX}, {"endmission", PORT3DS_SCRIPT_END_MISSION},
    {"opaque_sort", PORT3DS_SCRIPT_OPAQUE_SORT}, {"early_depth", PORT3DS_SCRIPT_EARLY_DEPTH},
    {"bike", PORT3DS_SCRIPT_BIKE}, {"photo", PORT3DS_SCRIPT_PHOTO},
    {"firetest", PORT3DS_SCRIPT_FIRE_TEST},
    {"gyrolog", PORT3DS_SCRIPT_GYRO_LOG}, {"shot", PORT3DS_SCRIPT_SHOT},
    {"touch", PORT3DS_SCRIPT_TOUCH},
    {"remap", PORT3DS_SCRIPT_REMAP},
    {"aimheli", PORT3DS_SCRIPT_AIM_HELI}, {"drive", PORT3DS_SCRIPT_DRIVE},
    {"roadblock", PORT3DS_SCRIPT_ROADBLOCK}, {"tally", PORT3DS_SCRIPT_TALLY},
    {"mission", PORT3DS_SCRIPT_MISSION}, {"health", PORT3DS_SCRIPT_HEALTH},
    {"molotov", PORT3DS_SCRIPT_MOLOTOV}, {"place", PORT3DS_SCRIPT_PLACE},
    {"flameshare", PORT3DS_SCRIPT_FLAME_SHARE}, {"carfires", PORT3DS_SCRIPT_CAR_FIRES},
    {"gyrorate", PORT3DS_SCRIPT_GYRO_RATE}, {"locktest", PORT3DS_SCRIPT_LOCK_TEST},
    {"maproads", PORT3DS_SCRIPT_MAP_ROADS}, {"mapupscale", PORT3DS_SCRIPT_MAP_UPSCALE},
    {"cutscenes", PORT3DS_SCRIPT_CUTSCENES},
    {"loadsave", PORT3DS_SCRIPT_LOAD_SAVE},
    {"camfrom", PORT3DS_SCRIPT_CAM_FROM}, {"camlook", PORT3DS_SCRIPT_CAM_LOOK},
    {"campath", PORT3DS_SCRIPT_CAM_PATH}, {"camtrack", PORT3DS_SCRIPT_CAM_TRACK},
    {"camorbit", PORT3DS_SCRIPT_CAM_ORBIT}, {"camoff", PORT3DS_SCRIPT_CAM_OFF},
    {"halt", PORT3DS_SCRIPT_HALT},
    {"clothes", PORT3DS_SCRIPT_CLOTHES}, {"body", PORT3DS_SCRIPT_BODY}, {"rebuild", PORT3DS_SCRIPT_REBUILD},
    {"vehicle", PORT3DS_SCRIPT_VEHICLE}, {"train", PORT3DS_SCRIPT_TRAIN},
    {"soundfile", PORT3DS_SCRIPT_SOUND_FILE},
    {"cutscene", PORT3DS_SCRIPT_CUTSCENE},
    {"hud", PORT3DS_SCRIPT_HUD},
    {"rhythm", PORT3DS_SCRIPT_RHYTHM},
    {"chase", PORT3DS_SCRIPT_CHASE},
    {"missionkey", PORT3DS_SCRIPT_MISSION_KEY},
    {"mvar", PORT3DS_SCRIPT_MISSION_VAR},
    {"await", PORT3DS_SCRIPT_AWAIT},
    {"aimjet", PORT3DS_SCRIPT_AIM_JET},
    {"cue", PORT3DS_SCRIPT_CUE},
    {"gyroaim", PORT3DS_SCRIPT_GYRO_AIM},
    {"airstart", PORT3DS_SCRIPT_AIR_START},
    {"fly", PORT3DS_SCRIPT_FLY},
};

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

bool ParseBottomScreenArg(const char *field, long *value)
{
    if (ParseNumber(field, 0, 4, value))
        return true;
    if (strcasecmp(field, "full") == 0) {
        *value = 0;
        return true;
    }
    if (strcasecmp(field, "split") == 0) {
        *value = 1;
        return true;
    }
    if (strcasecmp(field, "panorama") == 0) {
        *value = 2;
        return true;
    }
    if (strcasecmp(field, "off") == 0) {
        *value = 3;
        return true;
    }
    if (strcasecmp(field, "sticks") == 0) {
        *value = 4;
        return true;
    }
    return false;
}

bool ParseTopHudArg(const char *field, long *value)
{
    if (ParseNumber(field, 0, 2, value))
        return true;
    if (strcasecmp(field, "auto") == 0) {
        *value = 0;
        return true;
    }
    if (strcasecmp(field, "full") == 0) {
        *value = 1;
        return true;
    }
    if (strcasecmp(field, "minimal") == 0) {
        *value = 2;
        return true;
    }
    return false;
}

bool ParseSecondsMs(const char *field, long maxMs, long *msOut)
{
    if (!field || field[0] < '0' || field[0] > '9')
        return false;
    long sec = 0;
    const char *p = field;
    while (*p >= '0' && *p <= '9') {
        if (sec > maxMs / 1000)
            return false;
        sec = sec * 10 + (*p - '0');
        p++;
    }
    long frac = 0;
    if (*p == '.') {
        p++;
        if (*p < '0' || *p > '9')
            return false;
        long scale = 100;
        while (*p >= '0' && *p <= '9') {
            if (scale <= 0)
                return false;
            frac += (*p - '0') * scale;
            scale /= 10;
            p++;
        }
    }
    if (*p != '\0' || sec > maxMs / 1000)
        return false;
    long total = sec * 1000 + frac;
    if (total < 0 || total > maxMs)
        return false;
    *msOut = total;
    return true;
}

// Parse "@X,Y" steering target coordinates in metres.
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

// Parse a snap label consisting of letters, digits, or "_.-".
bool ParseLabel(const char *field, char *label)
{
    size_t length = strlen(field);
    if (length == 0 || length >= PORT3DS_SCRIPT_LABEL)
        return false;
    for (size_t i = 0; i < length; i++) {
        char c = field[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
              c == '-'))
            return false;
    }
    memcpy(label, field, length + 1);
    return true;
}

// Parse a lower-case script display name of one to seven characters.
bool ParseName(const char *field, char *name)
{
    size_t length = strlen(field);
    if (length == 0 || length >= PORT3DS_SCRIPT_NAME_MAX)
        return false;
    for (size_t i = 0; i < length; i++) {
        char c = field[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
            return false;
    }
    memcpy(name, field, length + 1);
    return true;
}

// Pack a cue's instruction text into six values, four characters to each.
bool ParseCueText(const char *field, long *value)
{
    size_t length = strlen(field);
    if (length > PORT3DS_SCRIPT_CUE_TEXT)
        return false;
    for (size_t i = 0; i < length; i++) {
        char c = field[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == ',' ||
              c == '.' || c == '-'))
            return false;
        value[i / 4] |= (long)c << (8 * (i % 4));
    }
    return true;
}

// Parse a cutscene name of letters, digits, or "_", stored in upper case.
bool ParseCutsceneName(const char *field, char *name)
{
    size_t length = strlen(field);
    if (length == 0 || length >= PORT3DS_CUTSCENE_NAME)
        return false;
    for (size_t i = 0; i < length; i++) {
        char c = field[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
        name[i] = c;
    }
    name[length] = '\0';
    return true;
}

// Validate a vertex path stage parameter against its allowed set.
bool VertexPathValue(int part, long value)
{
    switch (part) {
    case PORT_VPATH_ATTRIBUTES:
        return value >= 1 && value <= 5;
    case PORT_VPATH_FIELDS:
        return value >= 0 && value <= 31;
    case PORT_VPATH_INDEX:
        return value == 8 || value == 16;
    case PORT_VPATH_CULL:
        return value >= 0 && value <= 2;
    case PORT_VPATH_TRIS:
        return value == 50 || value == 100 || value == 200;
    default:
        return value == 0 || value == 1;
    }
}

// Parse metres with up to two decimals into hundredths, within low to high metres.
bool ParseMetres(const char *field, long low, long high, long *value)
{
    const char *c = field;
    bool negative = *c == '-';
    if (negative)
        c++;
    if (*c < '0' || *c > '9')
        return false;
    long whole = 0;
    for (; *c >= '0' && *c <= '9'; c++) {
        whole = whole * 10 + (*c - '0');
        if (whole > MAP_MAX)
            return false;
    }
    long part = 0;
    if (*c == '.') {
        int digits = 0;
        for (c++; *c >= '0' && *c <= '9'; c++) {
            if (++digits > 2)
                return false;
            part = part * 10 + (*c - '0');
        }
        if (digits == 0)
            return false;
        if (digits == 1)
            part *= 10;
    }
    if (*c != '\0')
        return false;
    *value = whole * PORT3DS_CAMERA_UNITS + part;
    if (negative)
        *value = -*value;
    return *value >= low * PORT3DS_CAMERA_UNITS && *value <= high * PORT3DS_CAMERA_UNITS;
}

// Parse a camera point of three map coordinates in metres.
bool ParseCameraPoint(char **fields, long *value)
{
    return ParseMetres(fields[0], -MAP_MAX, MAP_MAX, &value[0]) &&
           ParseMetres(fields[1], -MAP_MAX, MAP_MAX, &value[1]) &&
           ParseMetres(fields[2], -HEIGHT_MAX, INTERIOR_HEIGHT_MAX, &value[2]);
}

// Parse the place of a plane, which may lie beyond the map.
bool ParseFlightPlace(char **fields, long *value)
{
    return ParseNumber(fields[0], -FLIGHT_PLACE_MAX, FLIGHT_PLACE_MAX, &value[0]) &&
           ParseNumber(fields[1], -FLIGHT_PLACE_MAX, FLIGHT_PLACE_MAX, &value[1]) &&
           ParseNumber(fields[2], 0, HEIGHT_MAX, &value[2]);
}

// Body part names of the clothes command, as the game's clothing rules spell them.
const char *const clothesPartNames[PORT3DS_CLOTHES_PARTS] = {"torso", "head",    "legs", "feet",  "necklace",
                                                             "watch", "glasses", "hat",  "extra1"};

// Pack a clothing texture name into four values, four characters to each.
bool ParseTextureName(const char *field, long *value)
{
    size_t length = strlen(field);
    if (length == 0 || length > PORT3DS_CLOTHES_TEXTURE)
        return false;
    for (size_t i = 0; i < length; i++) {
        char c = field[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
        value[i / 4] |= (long)c << (8 * (i % 4));
    }
    return true;
}

// Largest starting speeds of a scripted vehicle and a scripted train, in metres per second.
const long VEHICLE_SPEED_MAX = 100;
const long VEHICLE_EXTRA_MAX = 5;
const long TRAIN_SPEED_MAX = 40;
const char *const trainKindNames[] = {"passenger", "freight"};

// Parse "X,Y" or "X,Y,Z" in metres into values 0, 1 and 4.
// A missing Z gives the value that stands for no height.
bool ParsePlace(char *field, long *value)
{
    char *y = strchr(field, ',');
    if (!y)
        return false;
    *y++ = '\0';
    char *z = strchr(y, ',');
    if (z)
        *z++ = '\0';
    value[4] = PORT3DS_SCRIPT_NO_HEIGHT;
    return ParseNumber(field, -MAP_MAX, MAP_MAX, &value[0]) && ParseNumber(y, -MAP_MAX, MAP_MAX, &value[1]) &&
           (!z || ParseNumber(z, -HEIGHT_MAX, HEIGHT_MAX, &value[4]));
}

// Parse gN or lN into value 0 (one for a local) and value 1 (byte offset or number).
bool ParseMissionVariable(const char *field, long *value)
{
    bool local = field[0] == 'l' || field[0] == 'L';
    if (!local && field[0] != 'g' && field[0] != 'G')
        return false;
    value[0] = local;
    if (field[1] < '0' || field[1] > '9' ||
        !ParseNumber(field + 1, 0, local ? MISSION_LOCAL_MAX : MISSION_GLOBAL_MAX, &value[1]))
        return false;
    // Globals are four bytes each.
    return local || value[1] % 4 == 0;
}

bool ParseCommand(int command, char **fields, int count, Port3dsScriptStep *step)
{
    long value[6] = {0, 0, 0, 0, 0, 0};
    switch (command) {
    case PORT3DS_SCRIPT_WARP:
        if (count < 2 || count > 4 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            (count >= 3 && !ParseNumber(fields[2], -HEADING_MAX, HEADING_MAX, &value[2])) ||
            (count == 4 && !ParseNumber(fields[3], -HEIGHT_MAX, HEIGHT_MAX, &value[3])))
            return false;
        value[4] = count == 4;
        break;
    case PORT3DS_SCRIPT_ENEX:
        if ((count != 1 && count != 5) || !ParseLabel(fields[0], step->label))
            return false;
        if (count == 5) {
            if (!ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[0]) ||
                !ParseNumber(fields[2], -MAP_MAX, MAP_MAX, &value[1]) ||
                !ParseNumber(fields[3], -HEADING_MAX, HEADING_MAX, &value[2]) ||
                !ParseNumber(fields[4], -HEIGHT_MAX, INTERIOR_HEIGHT_MAX, &value[3]))
                return false;
            value[4] = 1;
        }
        break;
    case PORT3DS_SCRIPT_BURN:
        if (count != 5 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], -HEIGHT_MAX, HEIGHT_MAX, &value[2]) ||
            !ParseNumber(fields[3], -HEADING_MAX, HEADING_MAX, &value[3]) ||
            !ParseNumber(fields[4], 1, SWEEP_SPEED_MAX, &value[4]))
            return false;
        break;
    case PORT3DS_SCRIPT_DAMAGE:
    case PORT3DS_SCRIPT_TANK:
        if (count != (command == PORT3DS_SCRIPT_DAMAGE ? 5 : 4) ||
            !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], -HEADING_MAX, HEADING_MAX, &value[2]) ||
            !ParseNumber(fields[3], 0, 40, &value[3]))
            return false;
        if (command == PORT3DS_SCRIPT_DAMAGE) {
            if (!ParseNumber(fields[4], 1, 1000, &value[4]))
                return false;
        } else {
            value[4] = 1000;
        }
        break;
    case PORT3DS_SCRIPT_BIKE:
        if (count < 3 || count > 4 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], -HEADING_MAX, HEADING_MAX, &value[2]) ||
            (count == 4 && !ParseNumber(fields[3], -HEIGHT_MAX, HEIGHT_MAX, &value[3])))
            return false;
        value[4] = count == 4;
        break;
    case PORT3DS_SCRIPT_WANTED:
        if (count == 1 && strcasecmp(fields[0], "clean") == 0)
            break;
        value[1] = 6;
        if (count < 1 || count > 2 || !ParseNumber(fields[0], 0, 6, &value[0]) ||
            (count == 2 && !ParseNumber(fields[1], value[0] > 0 ? value[0] : 1, 6, &value[1])))
            return false;
        break;
    case PORT3DS_SCRIPT_HELIS:
        if (count != 1 || !ParseNumber(fields[0], 1, 4, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_FPS_LIMIT:
        if (count != 1 || !ParseNumber(fields[0], 20, 60, &value[0]) ||
            (value[0] != 20 && value[0] != 30 && value[0] != 60))
            return false;
        break;
    case PORT3DS_SCRIPT_FX_CAP:
        if (count != 1 || !ParseNumber(fields[0], 0, 100, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_FX_BUDGET:
        if (count != 1 || !ParseNumber(fields[0], 0, 1000, &value[0]))
            return false;
        break;
    // Protected effect classes cannot be disabled by script commands.
    case PORT3DS_SCRIPT_FX_METER:
        if (count != 1 || !ParseNumber(fields[0], 0, 1, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_FX_CLASS:
        if (count != 2 || !ParseNumber(fields[1], 0, 1, &value[1]))
            return false;
        value[0] = 0;
        while (value[0] < PORT_FX_CLASSES && strcasecmp(fields[0], PORT_FX_CLASS_NAMES[value[0]]) != 0)
            value[0]++;
        if (value[0] == PORT_FX_CLASSES || value[0] == PORT_FX_HUD || value[0] == PORT_FX_WORLD ||
            value[0] == PORT_FX_UNCLASSED)
            return false;
        break;
    case PORT3DS_SCRIPT_LOOK:
        if (count != 1 || !ParseNumber(fields[0], -HEADING_MAX, HEADING_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_SNAP:
    case PORT3DS_SCRIPT_SHOT:
        if (count != 1 || !ParseLabel(fields[0], step->label))
            return false;
        break;
    case PORT3DS_SCRIPT_NAME:
        if (count != 1 || !ParseName(fields[0], step->label))
            return false;
        break;
    case PORT3DS_SCRIPT_CUE:
        if (count < 1 || count > 2 || !ParseName(fields[0], step->label) ||
            (count == 2 && (strcmp(fields[0], "-") == 0 || !ParseCueText(fields[1], value))))
            return false;
        break;
    case PORT3DS_SCRIPT_TIME: {
        char *colon = count == 1 ? strchr(fields[0], ':') : NULL;
        if (!colon)
            return false;
        *colon = '\0';
        if (!ParseNumber(fields[0], 0, 23, &value[0]) || !ParseNumber(colon + 1, 0, 59, &value[1]))
            return false;
        break;
    }
    case PORT3DS_SCRIPT_WEATHER:
        if (count != 1 || !ParseNumber(fields[0], 0, WEATHER_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_VEHICLE_LOD:
        if (count != 1 || !ParseNumber(fields[0], VEHICLE_LOD_MIN, VEHICLE_LOD_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_VEHICLE_WHEELS:
    case PORT3DS_SCRIPT_WHEEL_SETS:
    case PORT3DS_SCRIPT_COMMAND_PARTS:
    case PORT3DS_SCRIPT_COMMAND_CHECKSUM:
    case PORT3DS_SCRIPT_FAR_VERIFY:
    case PORT3DS_SCRIPT_PART_TAIL:
    case PORT3DS_SCRIPT_STREAM_ORDER:
    case PORT3DS_SCRIPT_VIEW_ASPECT:
    case PORT3DS_SCRIPT_HUD_LAYOUT:
    case PORT3DS_SCRIPT_PAUSE:
    case PORT3DS_SCRIPT_TRAFFIC:
    case PORT3DS_SCRIPT_IM2D_LINES:
    case PORT3DS_SCRIPT_CAMERA_COPY:
    case PORT3DS_SCRIPT_VRAM_TEX:
    case PORT3DS_SCRIPT_VEH_BATCH:
    case PORT3DS_SCRIPT_OPAQUE_SORT:
    case PORT3DS_SCRIPT_EARLY_DEPTH:
    case PORT3DS_SCRIPT_REMAP:
    case PORT3DS_SCRIPT_MAP_ROADS:
    case PORT3DS_SCRIPT_MAP_UPSCALE:
        if (count != 1 || !ParseNumber(fields[0], 0, 1, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_POST_FX: {
        static const char *const postFxNames[] = {"off", "nocolor", "speed", "heat",
                                                  "night", "infrared", "cctv", "underwater"};
        if (count != 1)
            return false;
        value[0] = 0;
        while (value[0] < 8 && strcasecmp(fields[0], postFxNames[value[0]]) != 0)
            value[0]++;
        if (value[0] == 8)
            return false;
        break;
    }
    case PORT3DS_SCRIPT_FAR_LIST:
        if (count != 1 || !ParseNumber(fields[0], 0, 2, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_DENSITY:
        if (count != 2 || !ParseNumber(fields[0], 0, 200, &value[0]) ||
            !ParseNumber(fields[1], 0, 200, &value[1]))
            return false;
        break;
    case PORT3DS_SCRIPT_LOCAL_LIGHT:
        if (count < 4 || count > 5)
            return false;
        if (strcasecmp(fields[0], "point") == 0)
            value[0] = 0;
        else if (strcasecmp(fields[0], "spot") == 0)
            value[0] = 1;
        else if (strcasecmp(fields[0], "soft") == 0)
            value[0] = 2;
        else
            return false;
        for (int i = 1; i < 4; i++)
            if (!ParseNumber(fields[i], -MAP_MAX, MAP_MAX, &value[i]))
                return false;
        value[4] = 24;
        if (count == 5 && !ParseNumber(fields[4], 1, 500, &value[4]))
            return false;
        break;
    case PORT3DS_SCRIPT_SWEEP:
        if (count < 3 || count > 4 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], 1, SWEEP_SPEED_MAX, &value[2]) ||
            (count == 4 && !ParseLabel(fields[3], step->label)))
            return false;
        break;
    case PARSE_SWEEP_Z:
        if (count < 4 || count > 5 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], -HEIGHT_MAX, HEIGHT_MAX, &value[3]) ||
            !ParseNumber(fields[3], 1, SWEEP_SPEED_MAX, &value[2]) ||
            (count == 5 && !ParseLabel(fields[4], step->label)))
            return false;
        value[4] = 1;
        command = PORT3DS_SCRIPT_SWEEP;
        break;
    case PORT3DS_SCRIPT_QUIT:
    case PORT3DS_SCRIPT_LOCAL_CLEAR:
    case PORT3DS_SCRIPT_END_MISSION:
    case PORT3DS_SCRIPT_PHOTO:
        if (count != 0)
            return false;
        break;
    case PORT3DS_SCRIPT_FS_PROBE:
        value[0] = 24;
        if (count > 1 || (count == 1 && !ParseNumber(fields[0], 1, 128, &value[0])))
            return false;
        break;
    case PORT3DS_SCRIPT_HEAP_FILL:
        value[1] = 0;
        if (count < 1 || count > 2 || !ParseNumber(fields[0], 0, 65536, &value[0]) ||
            (count == 2 && !ParseNumber(fields[1], 0, 1, &value[1])))
            return false;
        break;
    case PORT3DS_SCRIPT_DRAW_PASS:
        if (count != 2 || !ParseNumber(fields[1], 0, 1, &value[1]))
            return false;
        value[0] = 0;
        while (value[0] < PORT_PASSES && strcasecmp(fields[0], passNames[value[0]]) != 0)
            value[0]++;
        if (value[0] == PORT_PASSES)
            return false;
        break;
    case PORT3DS_SCRIPT_DRAW_DISTANCE:
    case PORT3DS_SCRIPT_MODEL_DETAIL:
    case PORT3DS_SCRIPT_VIEW:
        if (count != 1 || !ParseNumber(fields[0], SCALE_MIN, SCALE_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_FILL:
        if (count != 1 || !ParseNumber(fields[0], 0, FILL_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_WORLD_PROGRAM:
        if (count != 1 || !ParseNumber(fields[0], 0, WORLD_PROGRAM_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_VERTEX_PATH:
        if (count != 2 || !ParseNumber(fields[1], 0, VERTEX_PATH_MAX, &value[1]))
            return false;
        value[0] = 0;
        while (value[0] < PORT_VPATHS && strcasecmp(fields[0], vertexPathNames[value[0]]) != 0)
            value[0]++;
        if (value[0] == PORT_VPATHS || !VertexPathValue((int)value[0], value[1]))
            return false;
        break;
    case PORT3DS_SCRIPT_GRASS_REACH:
        // Start before end, or both zero
        if (count != 2 || !ParseNumber(fields[0], 0, GRASS_REACH_MAX, &value[0]) ||
            !ParseNumber(fields[1], 0, GRASS_REACH_MAX, &value[1]) ||
            (value[0] >= value[1] && (value[0] != 0 || value[1] != 0)))
            return false;
        break;
    case PORT3DS_SCRIPT_VFX:
        if (count != 2)
            return false;
        if (strcasecmp(fields[0], "wide") == 0) {
            if (!ParseNumber(fields[1], PORT_TOP_2D_NORMAL, PORT_TOP_2D_COUNT - 1, &value[0]))
                return false;
            command = PORT3DS_SCRIPT_TOP_2D;
            break;
        }
        if (strcasecmp(fields[0], "bottom") == 0) {
            if (!ParseBottomScreenArg(fields[1], &value[0]))
                return false;
            command = PORT3DS_SCRIPT_BOTTOM_SCREEN;
            break;
        }
        if (strcasecmp(fields[0], "tophud") == 0) {
            if (!ParseTopHudArg(fields[1], &value[0]))
                return false;
            command = PORT3DS_SCRIPT_TOP_HUD;
            break;
        }
        if (!ParseNumber(fields[1], 0, 1, &value[1]))
            return false;
        value[0] = 0;
        while (value[0] < PORT_VFX_COUNT &&
               (!vfxScriptNames[value[0]] || strcasecmp(fields[0], vfxScriptNames[value[0]]) != 0))
            value[0]++;
        if (value[0] == PORT_VFX_COUNT)
            return false;
        break;
    case PORT3DS_SCRIPT_TOP_2D:
        if (count != 1 || !ParseNumber(fields[0], PORT_TOP_2D_NORMAL, PORT_TOP_2D_COUNT - 1, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_BOTTOM_SCREEN:
        if (count != 1 || !ParseBottomScreenArg(fields[0], &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_TOP_HUD:
        if (count != 1 || !ParseTopHudArg(fields[0], &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_TEX_REFUSE:
    case PORT3DS_SCRIPT_TEX_REFUSE_WARP:
        if (count != 1 || !ParseSecondsMs(fields[0], TEX_REFUSE_MAX_MS, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_STEREO:
        if (count < 1 || count > 2 || !ParseNumber(fields[0], 0, 1, &value[0]))
            return false;
        if (count == 2) {
            if (!ParseNumber(fields[1], 0, 100, &value[1]))
                return false;
        } else {
            value[1] = value[0] ? 100 : 0;
        }
        break;
    case PORT3DS_SCRIPT_FIRE_TEST:
        if (count != 1)
            return false;
        if (strcasecmp(fields[0], "clear") == 0)
            value[0] = PORT3DS_FIRE_TEST_CLEAR;
        else if (strcasecmp(fields[0], "corridor") == 0)
            value[0] = PORT3DS_FIRE_TEST_CORRIDOR;
        else if (strcasecmp(fields[0], "cjburn") == 0)
            value[0] = PORT3DS_FIRE_TEST_CJBURN;
        else
            return false;
        break;
    case PORT3DS_SCRIPT_GYRO_LOG:
        if (count != 1 || !ParseNumber(fields[0], 1, PORT_GYRO_CAPTURE_MAX_SECONDS, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_TOUCH:
        if (count == 1 && strcmp(fields[0], "-") == 0)
            break;
        if (count != 2 || !ParseNumber(fields[0], 0, 319, &value[0]) || !ParseNumber(fields[1], 0, 239, &value[1]))
            return false;
        value[2] = 1;
        break;
    case PORT3DS_SCRIPT_AIM_HELI:
        value[1] = PORT3DS_AIM_TILT_DEFAULT;
        if (count < 1 || count > 2 || !ParseNumber(fields[0], 0, 1, &value[0]) ||
            (count == 2 && !ParseNumber(fields[1], 0, PORT3DS_AIM_TILT_MAX, &value[1])))
            return false;
        break;
    case PORT3DS_SCRIPT_DRIVE:
        if (count < 3 || count > 5 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], 1, DRIVE_SPEED_MAX, &value[2]) ||
            (count >= 4 && !ParseLabel(fields[3], step->label)) ||
            (count == 5 && strcasecmp(fields[4], "leg") != 0))
            return false;
        value[3] = count == 5;
        step->steer = true;
        step->targetX = (int)value[0];
        step->targetY = (int)value[1];
        break;
    case PORT3DS_SCRIPT_ROADBLOCK:
        if (count != 4)
            return false;
        for (int i = 0; i < 4; i++)
            if (!ParseNumber(fields[i], -MAP_MAX, MAP_MAX, &value[i]))
                return false;
        if (value[0] == value[2] && value[1] == value[3])
            return false;
        break;
    case PORT3DS_SCRIPT_TALLY:
        if (count != 0)
            return false;
        break;
    case PORT3DS_SCRIPT_MISSION:
        if (count != 1 || !ParseNumber(fields[0], 0, MISSION_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_MISSION_KEY:
        if (count != 1 || strlen(fields[0]) != 1 || !isalnum((unsigned char)fields[0][0]))
            return false;
        value[0] = toupper((unsigned char)fields[0][0]);
        break;
    case PORT3DS_SCRIPT_HEALTH:
        if (count != 1 || !ParseNumber(fields[0], 0, HEALTH_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_FLAME_SHARE:
        if (count != 1 || !ParseNumber(fields[0], -1, FLAME_SHARE_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_CAR_FIRES:
        if (count != 1 || !ParseNumber(fields[0], 0, PORT3DS_CAR_FIRES_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_MOLOTOV:
        if (count != 3 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], -HEIGHT_MAX, INTERIOR_HEIGHT_MAX, &value[2]))
            return false;
        break;
    case PORT3DS_SCRIPT_PLACE:
        if (count != 4 || !ParseNumber(fields[0], -MAP_MAX, MAP_MAX, &value[0]) ||
            !ParseNumber(fields[1], -MAP_MAX, MAP_MAX, &value[1]) ||
            !ParseNumber(fields[2], -HEADING_MAX, HEADING_MAX, &value[2]) ||
            !ParseNumber(fields[3], -HEIGHT_MAX, INTERIOR_HEIGHT_MAX, &value[3]))
            return false;
        break;
    case PORT3DS_SCRIPT_GYRO_RATE:
        if (count != 3)
            return false;
        for (int i = 0; i < 3; i++)
            if (!ParseNumber(fields[i], -GYRO_RATE_MAX, GYRO_RATE_MAX, &value[i]))
                return false;
        break;
    case PORT3DS_SCRIPT_LOCK_TEST:
        if (count != 1)
            return false;
        if (strcasecmp(fields[0], "clear") == 0)
            value[0] = -1;
        else if (!ParseNumber(fields[0], PORT_GYRO_LOCK_BREAK_OFF, PORT_GYRO_LOCK_BREAK_LARGE, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_CUTSCENES:
    case PORT3DS_SCRIPT_GYRO_AIM:
        if (count != 1 || !ParseNumber(fields[0], 0, 1, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_LOAD_SAVE:
        if (count != 1 || !ParseNumber(fields[0], 1, PORT3DS_SAVE_SLOTS, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_CAM_FROM:
        if (count != 3 || !ParseCameraPoint(fields, value))
            return false;
        break;
    case PORT3DS_SCRIPT_CAM_LOOK:
        if (count == 1 && strcasecmp(fields[0], "player") == 0)
            value[3] = 1;
        else if (count != 3 || !ParseCameraPoint(fields, value))
            return false;
        break;
    case PORT3DS_SCRIPT_CAM_PATH:
        if (count < 4 || count > 5 || !ParseCameraPoint(fields, value) ||
            !ParseNumber(fields[3], 1, CAMERA_MS_MAX, &value[3]) || (count == 5 && strcasecmp(fields[4], "ease") != 0))
            return false;
        value[4] = count == 5;
        break;
    case PORT3DS_SCRIPT_CAM_TRACK:
        if (count != 4 || !ParseNumber(fields[3], 1, CAMERA_MS_MAX, &value[3]))
            return false;
        for (int i = 0; i < 3; i++)
            if (!ParseMetres(fields[i], -CAMERA_REACH_MAX, CAMERA_REACH_MAX, &value[i]))
                return false;
        // A camera at the subject's centre has no direction to look in.
        if (value[0] == 0 && value[1] == 0 && value[2] == 0)
            return false;
        break;
    case PORT3DS_SCRIPT_CAM_ORBIT:
        value[4] = 180;
        if (count < 4 || count > 5 || !ParseMetres(fields[0], 1, CAMERA_REACH_MAX, &value[0]) ||
            !ParseMetres(fields[1], -CAMERA_REACH_MAX, CAMERA_REACH_MAX, &value[1]) ||
            !ParseNumber(fields[2], -CAMERA_MS_MAX, CAMERA_MS_MAX, &value[2]) || labs(value[2]) < CAMERA_PERIOD_MIN ||
            !ParseNumber(fields[3], 1, CAMERA_MS_MAX, &value[3]) ||
            (count == 5 && !ParseNumber(fields[4], -HEADING_MAX, HEADING_MAX, &value[4])))
            return false;
        break;
    case PORT3DS_SCRIPT_CAM_OFF:
        if (count > 1 || (count == 1 && strcasecmp(fields[0], "ease") != 0))
            return false;
        value[0] = count == 1;
        break;
    case PORT3DS_SCRIPT_HALT:
        if (count != 0)
            return false;
        break;
    case PORT3DS_SCRIPT_CLOTHES:
        if (count != 3 || !ParseTextureName(fields[1], &value[1]) || !ParseLabel(fields[2], step->label))
            return false;
        while (value[0] < PORT3DS_CLOTHES_PARTS && strcasecmp(fields[0], clothesPartNames[value[0]]) != 0)
            value[0]++;
        if (value[0] == PORT3DS_CLOTHES_PARTS)
            return false;
        break;
    case PORT3DS_SCRIPT_BODY:
        if (count != 2 || !ParseNumber(fields[0], 0, PORT3DS_BODY_STAT_MAX, &value[0]) ||
            !ParseNumber(fields[1], 0, PORT3DS_BODY_STAT_MAX, &value[1]))
            return false;
        break;
    case PORT3DS_SCRIPT_REBUILD:
        if (count != 0)
            return false;
        break;
    case PORT3DS_SCRIPT_VEHICLE:
    case PORT3DS_SCRIPT_TRAIN:
        value[5] = PORT3DS_SCRIPT_ANY_EXTRA;
        if (count < 3 || count > (command == PORT3DS_SCRIPT_VEHICLE ? 5 : 4) || !ParsePlace(fields[1], value) ||
            !ParseNumber(fields[2], -HEADING_MAX, HEADING_MAX, &value[2]) ||
            (count == 5 && !ParseNumber(fields[4], -1, VEHICLE_EXTRA_MAX, &value[5])) ||
            (count >= 4 &&
             !ParseNumber(fields[3], 0, command == PORT3DS_SCRIPT_TRAIN ? TRAIN_SPEED_MAX : VEHICLE_SPEED_MAX,
                          &value[3])))
            return false;
        if (command == PORT3DS_SCRIPT_VEHICLE) {
            if (!ParseLabel(fields[0], step->label))
                return false;
            break;
        }
        // A train kind is kept in lower case, whatever the script's spelling.
        for (unsigned i = 0; i < sizeof(trainKindNames) / sizeof(trainKindNames[0]); i++)
            if (strcasecmp(fields[0], trainKindNames[i]) == 0)
                strcpy(step->label, trainKindNames[i]);
        if (!step->label[0])
            return false;
        break;
    case PORT3DS_SCRIPT_SOUND_FILE:
        if (count != 1 || !ParseLabel(fields[0], step->label))
            return false;
        break;
    case PORT3DS_SCRIPT_CUTSCENE:
        if (count < 1 || count > 2 || !ParseCutsceneName(fields[0], step->label) ||
            (count == 2 && !ParseNumber(fields[1], 0, PORT3DS_CUTSCENE_AREA_MAX, &value[0])))
            return false;
        break;
    case PORT3DS_SCRIPT_HUD:
        if (count < 1 || count > 2 || !ParseNumber(fields[0], 0, 1, &value[0]))
            return false;
        if (count == 2) {
            value[1] = strcasecmp(fields[1], "texts") == 0 ? 1 : strcasecmp(fields[1], "all") == 0 ? 2 : 0;
            if (value[0] != 0 || value[1] == 0)
                return false;
        }
        break;
    case PORT3DS_SCRIPT_RHYTHM:
        if (count < 1 || count > 2 || !ParseNumber(fields[0], 0, 1, &value[0]) ||
            (count == 2 && (!value[0] || !ParseNumber(fields[1], 0, 100, &value[1]))))
            return false;
        break;
    case PORT3DS_SCRIPT_CHASE:
        if (count == 1 && strcmp(fields[0], "-") == 0)
            break;
        if (count != 4 || !ParseLabel(fields[0], step->label) || strcmp(fields[0], "-") == 0 ||
            !ParseNumber(fields[1], -CHASE_RIGHT_MAX, CHASE_RIGHT_MAX, &value[0]) ||
            !ParseNumber(fields[2], -CHASE_FRONT_MAX, CHASE_FRONT_MAX, &value[1]) ||
            !ParseNumber(fields[3], 1, CHASE_SPEED_MAX, &value[2]))
            return false;
        value[3] = 1;
        break;
    case PORT3DS_SCRIPT_MISSION_VAR:
    case PORT3DS_SCRIPT_AWAIT:
        if (count < (command == PORT3DS_SCRIPT_AWAIT ? 2 : 1) || count > 2 ||
            !ParseMissionVariable(fields[0], value) ||
            (count == 2 && !ParseNumber(fields[1], -MISSION_VALUE_MAX, MISSION_VALUE_MAX, &value[2])))
            return false;
        value[3] = count == 2;
        break;
    case PORT3DS_SCRIPT_AIM_JET:
        if (count != 1 || !ParseNumber(fields[0], 0, AIM_JET_RANGE_MAX, &value[0]))
            return false;
        break;
    case PORT3DS_SCRIPT_AIR_START:
        if (count != 5 || !ParseFlightPlace(fields, value) ||
            !ParseNumber(fields[3], -HEADING_MAX, HEADING_MAX, &value[3]) ||
            !ParseNumber(fields[4], 0, FLIGHT_SPEED_MAX, &value[4]))
            return false;
        break;
    case PORT3DS_SCRIPT_FLY:
        if (count == 1 && strcmp(fields[0], "-") == 0)
            break;
        if (count != 4 || !ParseFlightPlace(fields, value) || !ParseNumber(fields[3], 1, FLIGHT_SPEED_MAX, &value[3]))
            return false;
        value[4] = 1;
        break;
    }
    step->command = command;
    for (int i = 0; i < 6; i++)
        step->args[i] = (int)value[i];
    return true;
}

// Angle wrapped to -180..180
// Move small steering outside the Circle Pad deadzone and steepen the rest.
void SharpenSteering(Port3dsInputState *input)
{
    int steer = abs(input->circleX);
    if (steer <= DRIVE_STEER_IDLE)
        return;
    steer = DRIVE_STEER_MIN + steer * 9 / 8;
    steer = steer > STICK_MAX ? (int)STICK_MAX : steer;
    input->circleX = input->circleX < 0 ? -steer : steer;
}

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
        // The text of a cue is one field that runs to the end of the line.
        if (count == 4 && strcasecmp(fields[1], "cue") == 0) {
            char *end = c + strlen(c);
            while (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')
                *--end = '\0';
            break;
        }
        while (*c && *c != ' ' && *c != '\t' && *c != '\r')
            c++;
    }
    if (count == 0)
        return 0;
    if (count < MIN_FIELDS)
        return -1;

    long values[MAX_FIELDS] = {0, 0, 0, 0, 0, 0};
    // Command lines place the command name in field 1 instead of button names.
    memset(step, 0, sizeof(*step));
    if (!ParseNumber(fields[0], 0, TIME_MAX, &values[0]))
        return -1;
    step->time = (unsigned)values[0];
    for (unsigned i = 0; i < sizeof(commandNames) / sizeof(commandNames[0]); i++)
        if (strcasecmp(fields[1], commandNames[i].name) == 0)
            return ParseCommand(commandNames[i].command, fields + 2, count - 2, step) ? count : -1;
    if (count > 6 || !ParseButtons(fields[1], &step->input.buttons))
        return -1;
    step->steer = false;
    step->targetX = step->targetY = 0;
    // A "@X,Y" steering point may appear in field 2 instead of circle X.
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

const char *Port3dsScriptPassName(int pass)
{
    return pass >= 0 && pass < PORT_PASSES ? passNames[pass] : NULL;
}

const char *Port3dsScriptVertexPathName(int part)
{
    return part >= 0 && part < PORT_VPATHS ? vertexPathNames[part] : NULL;
}

const char *Port3dsScriptVfxName(int effect)
{
    return effect >= 0 && effect < PORT_VFX_COUNT ? vfxScriptNames[effect] : NULL;
}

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
        // The saved game is loaded as the run starts, so only the first step names it.
        if (script->count && step.command == PORT3DS_SCRIPT_LOAD_SAVE)
            return Fail(script, lineNumber);
        script->steps[script->count++] = step;
    }
    return 0;
}

void Port3dsInputScriptSteer(const Port3dsScriptStep &step, float x, float y, float heading, float camera,
                             bool vehicle, Port3dsInputState *input, float aside)
{
    if (!step.steer)
        return;
    float dx = step.targetX - x, dy = step.targetY - y;
    if (dx == 0.0f && dy == 0.0f)
        return;
    // Bearing: 0 north, positive to the left
    float bearing = atan2f(-dx, dy) * DEGREES + aside;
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

bool Port3dsInputScriptSweep3D(const Port3dsScriptStep &step, float startX, float startY, float startZ,
                               float travelled, float *x, float *y, float *z, float *heading)
{
    float dx = step.args[0] - startX, dy = step.args[1] - startY;
    float length = sqrtf(dx * dx + dy * dy);
    *heading = length > 0.0f ? atan2f(-dx, dy) * DEGREES : 0.0f;
    if (travelled >= length) {
        *x = (float)step.args[0];
        *y = (float)step.args[1];
        if (z)
            *z = step.args[4] ? (float)step.args[3] : startZ;
        return true;
    }
    float frac = length > 0.0f ? travelled / length : 1.0f;
    *x = startX + dx * frac;
    *y = startY + dy * frac;
    if (z)
        *z = step.args[4] ? startZ + ((float)step.args[3] - startZ) * frac : startZ;
    return false;
}

bool Port3dsInputScriptSweep(const Port3dsScriptStep &step, float startX, float startY, float travelled, float *x,
                             float *y, float *heading)
{
    return Port3dsInputScriptSweep3D(step, startX, startY, 0.0f, travelled, x, y, NULL, heading);
}

float Port3dsInputScriptAside(Port3dsSteerState *state, bool steering, float x, float y, unsigned elapsed)
{
    if (!steering) {
        state->x = x;
        state->y = y;
        state->checked = elapsed;
        state->asideUntil = 0;
        return 0.0f;
    }
    if (state->asideUntil) {
        if (elapsed < state->asideUntil)
            return state->side * PORT3DS_SCRIPT_ASIDE_DEGREES;
        // Progress counts from the side-step's end
        state->asideUntil = 0;
        state->x = x;
        state->y = y;
        state->checked = elapsed;
        return 0.0f;
    }
    if (elapsed - state->checked < PORT3DS_SCRIPT_STALL_MS)
        return 0.0f;
    float dx = x - state->x, dy = y - state->y;
    bool stalled = dx * dx + dy * dy < PORT3DS_SCRIPT_STALL_METRES * PORT3DS_SCRIPT_STALL_METRES;
    state->x = x;
    state->y = y;
    state->checked = elapsed;
    if (!stalled)
        return 0.0f;
    // Left first, then alternate
    state->side = state->side > 0 ? -1 : 1;
    state->asideUntil = elapsed + PORT3DS_SCRIPT_ASIDE_MS;
    return state->side * PORT3DS_SCRIPT_ASIDE_DEGREES;
}

void Port3dsInputScriptPace(bool vehicle, float speed, float ahead, bool stalled, Port3dsInputState *input)
{
    if (!vehicle)
        return;
    // A vehicle cannot step aside
    if (stalled) {
        input->buttons = PORT3DS_BUTTON_Y;
        return;
    }
    if (speed > PORT3DS_SCRIPT_SPEED_MAX || ahead < PORT3DS_SCRIPT_COAST_GAP)
        input->buttons &= ~PORT3DS_BUTTON_A;
    if (ahead < PORT3DS_SCRIPT_BRAKE_GAP && speed > PORT3DS_SCRIPT_BRAKE_SPEED)
        input->buttons |= PORT3DS_BUTTON_X;
}

void Port3dsInputScriptDrive(float speed, float limit, bool stalled, Port3dsInputState *input, bool boat)
{
    input->buttons &= ~(PORT3DS_BUTTON_A | PORT3DS_BUTTON_X);
    // Reversing on opposite lock swings the nose toward the target.
    if (stalled) {
        input->buttons |= PORT3DS_BUTTON_X;
        input->circleX = -input->circleX;
        return;
    }
    if (!boat && abs(input->circleX) > DRIVE_TURN_STICK && limit > PORT3DS_SCRIPT_DRIVE_TURN_SPEED)
        limit = PORT3DS_SCRIPT_DRIVE_TURN_SPEED;
    SharpenSteering(input);
    if (speed < limit)
        input->buttons |= PORT3DS_BUTTON_A;
    else if (speed > limit + PORT3DS_SCRIPT_DRIVE_BRAKE_MARGIN)
        input->buttons |= PORT3DS_BUTTON_X;
}

void Port3dsInputScriptHalt(float speed, Port3dsInputState *input)
{
    input->buttons &= ~(PORT3DS_BUTTON_A | PORT3DS_BUTTON_X | PORT3DS_BUTTON_R);
    // Brake and throttle each stop the opposite motion and would drive on from a stand.
    if (fabsf(speed) <= PORT3DS_SCRIPT_HALT_SPEED) {
        input->buttons |= PORT3DS_BUTTON_R;
        input->circleX = 0;
        return;
    }
    input->buttons |= speed > 0.0f ? PORT3DS_BUTTON_X : PORT3DS_BUTTON_A;
    if (speed < 0.0f)
        input->circleX = -input->circleX;
    SharpenSteering(input);
}

void Port3dsInputScriptFollow(Port3dsScriptStep *step, float startX, float startY, float x, float y, float offset)
{
    float dx = step->targetX - startX, dy = step->targetY - startY;
    float length = sqrtf(dx * dx + dy * dy);
    if (!step->steer || length == 0.0f)
        return;
    dx /= length;
    dy /= length;
    float along = (x - startX) * dx + (y - startY) * dy + PORT3DS_SCRIPT_DRIVE_AHEAD;
    if (along >= length)
        return;
    step->targetX = (int)floorf(startX + along * dx + offset * dy + 0.5f);
    step->targetY = (int)floorf(startY + along * dy - offset * dx + 0.5f);
}

bool Port3dsInputScriptPassed(const Port3dsScriptStep &step, float startX, float startY, float x, float y)
{
    float dx = step.targetX - startX, dy = step.targetY - startY;
    float length = sqrtf(dx * dx + dy * dy);
    if (!step.steer || length == 0.0f)
        return false;
    float along = ((x - step.targetX) * dx + (y - step.targetY) * dy) / length;
    float across = ((x - step.targetX) * dy - (y - step.targetY) * dx) / length;
    return along >= 0.0f && fabsf(across) < PORT3DS_SCRIPT_DRIVE_PASS_WIDTH;
}

void Port3dsChaseTrailAdd(Port3dsChaseTrail *trail, float x, float y)
{
    if (trail->count) {
        int last = (trail->count - 1) % PORT3DS_CHASE_POINTS;
        float dx = x - trail->x[last], dy = y - trail->y[last];
        if (dx * dx + dy * dy < PORT3DS_CHASE_SPACING * PORT3DS_CHASE_SPACING)
            return;
    }
    trail->x[trail->count % PORT3DS_CHASE_POINTS] = x;
    trail->y[trail->count % PORT3DS_CHASE_POINTS] = y;
    trail->count++;
    if (trail->passed < trail->count - PORT3DS_CHASE_POINTS)
        trail->passed = trail->count - PORT3DS_CHASE_POINTS;
}

namespace {

// Return trail point i, or the target itself past the last one.
void ChasePoint(const Port3dsChaseTrail &trail, int i, float targetX, float targetY, float *x, float *y)
{
    bool end = i >= trail.count;
    *x = end ? targetX : trail.x[i % PORT3DS_CHASE_POINTS];
    *y = end ? targetY : trail.y[i % PORT3DS_CHASE_POINTS];
}

}  // namespace

void Port3dsChaseFollow(Port3dsChaseTrail *trail, float x, float y, float targetX, float targetY, float targetHeading,
                        float ahead, float right, Port3dsChasePoint *point)
{
    // The nearest piece at or after the one last passed holds the follower.
    int piece = trail->passed;
    float part = 0.0f, best = -1.0f, fromX, fromY, toX, toY;
    point->right = 0.0f;
    for (int i = trail->passed; i < trail->count && i <= trail->passed + CHASE_SEARCH; i++) {
        ChasePoint(*trail, i, targetX, targetY, &fromX, &fromY);
        ChasePoint(*trail, i + 1, targetX, targetY, &toX, &toY);
        float dx = toX - fromX, dy = toY - fromY;
        float length = dx * dx + dy * dy;
        float t = length > 0.0f ? ((x - fromX) * dx + (y - fromY) * dy) / length : 0.0f;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        float offX = x - fromX - t * dx, offY = y - fromY - t * dy;
        float away = offX * offX + offY * offY;
        if (best >= 0.0f && away >= best)
            continue;
        best = away;
        piece = i;
        part = t;
        point->right = length > 0.0f ? (offX * dy - offY * dx) / sqrtf(length) : 0.0f;
    }
    trail->passed = piece;

    ChasePoint(*trail, piece, targetX, targetY, &fromX, &fromY);
    float lead = piece == 0 && part == 0.0f ? sqrtf(best > 0.0f ? best : 0.0f) : 0.0f;
    bool approaching = lead > CHASE_START_RANGE;
    if (approaching) {
        // The start itself is the point, so its offset is dropped.
        point->right = 0.0f;
        point->x = fromX;
        point->y = fromY;
    } else {
        lead = 0.0f;
    }

    float along = -part, dirX = -sinf(targetHeading / DEGREES), dirY = cosf(targetHeading / DEGREES);
    bool found = approaching;
    point->gap = lead;
    for (int i = piece; i < trail->count; i++) {
        ChasePoint(*trail, i, targetX, targetY, &fromX, &fromY);
        ChasePoint(*trail, i + 1, targetX, targetY, &toX, &toY);
        float dx = toX - fromX, dy = toY - fromY;
        float length = sqrtf(dx * dx + dy * dy);
        if (i == piece)
            along *= length;
        if (length > 0.0f && !found && along + length >= ahead) {
            float t = (ahead - along) / length;
            found = true;
            point->x = fromX + t * dx + right * dy / length;
            point->y = fromY + t * dy - right * dx / length;
        }
        along += length;
    }
    point->gap += along;
    if (found)
        return;
    point->x = targetX + (ahead - along) * dirX + right * dirY;
    point->y = targetY + (ahead - along) * dirY - right * dirX;
}

float Port3dsChaseAhead(float speed)
{
    float ahead = CHASE_AHEAD_MIN + speed * CHASE_AHEAD_TIME;
    return ahead > CHASE_AHEAD_MAX ? CHASE_AHEAD_MAX : ahead;
}

void Port3dsChaseInput(float error, float turnRate, float speed, float targetSpeed, float shortBy, float limit,
                       bool stalled, Port3dsInputState *input)
{
    error = Wrap(error);
    float steer = (turnRate * CHASE_TURN_TIME - error) / CHASE_FULL_STEER;
    steer = steer > 1.0f ? 1.0f : steer < -1.0f ? -1.0f : steer;
    // Steering starts outside the Circle Pad deadzone and grows evenly from there.
    float size = fabsf(steer) < CHASE_STEER_IDLE ? 0.0f : DRIVE_STEER_MIN + fabsf(steer) * (STICK_MAX - DRIVE_STEER_MIN);
    input->circleX = (int)(steer < 0.0f ? -size - 0.5f : size + 0.5f);
    if (stalled) {
        // Reversing on opposite lock swings the nose toward the point.
        input->buttons |= PORT3DS_BUTTON_X;
        input->circleX = -input->circleX;
        return;
    }
    float wanted = targetSpeed + shortBy * CHASE_GAP_GAIN;
    wanted = wanted > limit ? limit : wanted < 0.0f ? 0.0f : wanted;
    if (fabsf(error) > CHASE_TURN_DEGREES && wanted > CHASE_TURN_SPEED)
        wanted = CHASE_TURN_SPEED;
    if (speed < wanted)
        input->buttons |= PORT3DS_BUTTON_A;
    else if (speed > wanted + CHASE_BRAKE_MARGIN)
        input->buttons |= PORT3DS_BUTTON_X;
}

void Port3dsAimSolve(float right, float forward, float up, Port3dsAimSolution *solution)
{
    float flat = sqrtf(right * right + forward * forward);
    float slope = flat > 0.0f ? up / flat : (up < 0.0f ? -1.0f : 1.0f);
    slope = slope > 1.0f ? 1.0f : slope < -1.0f ? -1.0f : slope;
    solution->yaw = flat > 0.0f ? atan2f(-right, forward) * DEGREES : 0.0f;
    solution->elevation = asinf(slope) * DEGREES;
    solution->distance = sqrtf(flat * flat + up * up);
    solution->inRange = flat <= PORT3DS_AIM_RANGE;
    solution->reachable = solution->inRange && solution->elevation <= PORT3DS_AIM_ELEVATION_MAX &&
                          solution->elevation >= PORT3DS_AIM_ELEVATION_MIN;
}

int Port3dsAimSelect(const Port3dsAimSolution *solutions, int count, int current, float gunYaw)
{
    int best = -1;
    float bestCost = 0.0f;
    for (int i = 0; i < count; i++) {
        float cost = solutions[i].distance + fabsf(Wrap(solutions[i].yaw - gunYaw)) * PORT3DS_AIM_TURN_WEIGHT -
                     (i == current ? PORT3DS_AIM_KEEP_BONUS : 0.0f);
        if (best >= 0) {
            if (solutions[best].reachable != solutions[i].reachable) {
                if (solutions[best].reachable)
                    continue;
            } else if (cost >= bestCost) {
                continue;
            }
        }
        best = i;
        bestCost = cost;
    }
    return best;
}

bool Port3dsAimFollows(const Port3dsAimSolution &solution, bool driving, bool current)
{
    float keep = current ? PORT3DS_AIM_KEEP_DEGREES : 0.0f;
    if (cosf(solution.elevation / DEGREES) * solution.distance > PORT3DS_AIM_FOLLOW_RANGE ||
        solution.elevation > PORT3DS_AIM_FOLLOW_ELEVATION + keep)
        return false;
    return !driving || fabsf(solution.yaw) <= PORT3DS_AIM_DRIVING_YAW + keep;
}

float Port3dsAimCeiling(float tilt)
{
    float highest = tilt + PORT3DS_AIM_CAMERA_ELEVATION - PORT3DS_AIM_TILT_MARGIN;
    return highest > PORT3DS_AIM_ELEVATION_MAX ? PORT3DS_AIM_ELEVATION_MAX : highest;
}

float Port3dsAimElevation(const Port3dsAimSolution &solution, float tilt)
{
    float highest = Port3dsAimCeiling(tilt);
    return solution.elevation > highest                     ? highest
           : solution.elevation < PORT3DS_AIM_ELEVATION_MIN ? PORT3DS_AIM_ELEVATION_MIN
                                                            : solution.elevation;
}

bool Port3dsAimAbove(const Port3dsAimSolution &solution, float tilt)
{
    return solution.elevation > tilt + PORT3DS_AIM_CAMERA_ELEVATION;
}

float Port3dsAimRate(float rate, float error, float limit, float ease, float seconds)
{
    error = Wrap(error);
    float size = fabsf(error);
    float wanted = sqrtf(2.0f * ease * AIM_EASE_SHARE * size);
    wanted = wanted > size * AIM_RATE_GAIN ? size * AIM_RATE_GAIN : wanted;
    wanted = wanted > limit ? limit : wanted;
    wanted = error < 0.0f ? -wanted : wanted;
    float step = ease * seconds;
    return wanted > rate + step ? rate + step : wanted < rate - step ? rate - step : wanted;
}

float Port3dsAimSwing(float speed, float offDegrees, float distance)
{
    // The camera stops falling in behind a nearly standing vehicle.
    if (speed < 1.0f || distance < 1.0f)
        return 0.0f;
    float off = Wrap(offDegrees);
    float across = speed * fabsf(sinf(off / DEGREES));
    float swing = across * AIM_SWING_GAIN * fabsf(off);
    swing = swing > AIM_SWING_MAX ? AIM_SWING_MAX : swing;
    // Its place also trails the vehicle, which turns the view by the motion across it.
    swing += across / distance * DEGREES;
    return off < 0.0f ? -swing : swing;
}

float Port3dsAimTrim(float trim, float rateError, float seconds)
{
    trim += rateError * AIM_TRIM_RATE * seconds;
    return trim > AIM_TRIM_MAX ? AIM_TRIM_MAX : trim < -AIM_TRIM_MAX ? -AIM_TRIM_MAX : trim;
}

float Port3dsAimCapTrim(float trim, float rate, float room)
{
    float most = room * AIM_RATE_GAIN - rate;
    return trim > most ? most : trim;
}

void Port3dsAimStick(float yawRate, float elevationRate, const Port3dsStickConfig &config, int *stickX, int *stickY)
{
    *stickX = *stickY = 0;
    // The camera turns with the square of the stick axis.
    float yaw = sqrtf(fabsf(yawRate) / AIM_STICK_YAW);
    float elevation = sqrtf(fabsf(elevationRate) / (elevationRate > 0.0f ? AIM_STICK_UP : AIM_STICK_DOWN));
    float axis = sqrtf(yaw * yaw + elevation * elevation);
    if (axis < AIM_STICK_IDLE)
        return;
    float share = axis > 1.0f ? 1.0f : axis;
    int curve = Port3dsClampStickCurve(config.curveMode);
    if (curve == PORT_3DS_STICK_CURVE_SMOOTH)
        share = powf(share, 2.0f / 3.0f);
    else if (curve == PORT_3DS_STICK_CURVE_FINE)
        share = sqrtf(share);
    float deadzone = Port3dsClampCStickDeadzone(config.deadzonePct) / 100.0f;
    float stick = (deadzone + share * (1.0f - deadzone)) * STICK_MAX / axis;
    // Positive yaw lies to the left, against the stick's right
    *stickX = (int)floorf((yawRate > 0.0f ? -yaw : yaw) * stick + 0.5f);
    *stickY = (int)floorf((elevationRate > 0.0f ? elevation : -elevation) * stick + 0.5f);
}

bool Port3dsAimAligned(float yawError, float elevationError, float distance)
{
    float tolerance = distance > 0.0f ? atanf(AIM_TARGET_RADIUS / distance) * DEGREES : AIM_TOLERANCE_MAX;
    tolerance = tolerance > AIM_TOLERANCE_MAX   ? AIM_TOLERANCE_MAX
                : tolerance < AIM_TOLERANCE_MIN ? AIM_TOLERANCE_MIN
                                                : tolerance;
    return fabsf(Wrap(yawError)) <= tolerance && fabsf(elevationError) <= tolerance;
}

float Port3dsScriptRoadGap(float x, float y, float fromX, float fromY, float toX, float toY, float halfWidth)
{
    float dx = toX - fromX, dy = toY - fromY;
    float square = dx * dx + dy * dy;
    float along = square > 0.0f ? ((x - fromX) * dx + (y - fromY) * dy) / square : 0.0f;
    along = along < 0.0f ? 0.0f : along > 1.0f ? 1.0f : along;
    float awayX = x - fromX - along * dx, awayY = y - fromY - along * dy;
    return sqrtf(awayX * awayX + awayY * awayY) - halfWidth;
}

bool Port3dsScriptRoadSurface(int surface)
{
    for (unsigned i = 0; i < sizeof(groundOffRoad) / sizeof(groundOffRoad[0]); i++)
        if (surface >= groundOffRoad[i][0] && surface <= groundOffRoad[i][1])
            return false;
    return true;
}

void Port3dsPursuitAdd(Port3dsPursuitCount *count, int model)
{
    count->total++;
    int slot = 0;
    while (slot < count->kinds && count->models[slot] < model)
        slot++;
    if (slot < count->kinds && count->models[slot] == model) {
        count->counts[slot]++;
        return;
    }
    if (count->kinds == PORT3DS_PURSUIT_MODELS) {
        count->unlisted++;
        return;
    }
    for (int i = count->kinds; i > slot; i--) {
        count->models[i] = count->models[i - 1];
        count->counts[i] = count->counts[i - 1];
    }
    count->models[slot] = model;
    count->counts[slot] = 1;
    count->kinds++;
}

int Port3dsPursuitText(const Port3dsPursuitCount &count, char *text, int size)
{
    int used = 0;
    if (size > 0)
        text[0] = '\0';
    for (int i = 0; i <= count.kinds; i++) {
        char item[32];
        if (i < count.kinds)
            snprintf(item, sizeof(item), " %d:%d", count.models[i], count.counts[i]);
        else if (count.unlisted)
            snprintf(item, sizeof(item), " other:%d", count.unlisted);
        else
            break;
        int length = (int)strlen(item);
        if (used + length >= size)
            break;
        memcpy(text + used, item, (size_t)length + 1);
        used += length;
    }
    return used;
}

bool Port3dsInputScriptArrived(const Port3dsScriptStep &step, float x, float y)
{
    float dx = step.targetX - x, dy = step.targetY - y;
    return step.steer && dx * dx + dy * dy < (float)(PORT3DS_SCRIPT_ARRIVED * PORT3DS_SCRIPT_ARRIVED);
}

int Port3dsInputScriptStep(const Port3dsInputScript &script, int current, unsigned elapsed, bool arrived)
{
    // Every step lasts at least one frame
    if (current + 1 < script.count && (script.steps[current + 1].time <= elapsed || (current >= 0 && arrived)))
        return current + 1;
    return current;
}

void Port3dsScriptCueText(const Port3dsScriptStep &step, char *text)
{
    for (int i = 0; i < PORT3DS_SCRIPT_CUE_TEXT; i++)
        text[i] = (char)(step.args[i / 4] >> (8 * (i % 4)));
    text[PORT3DS_SCRIPT_CUE_TEXT] = '\0';
}

unsigned Port3dsInputScriptCueEnd(const Port3dsInputScript &script, int step)
{
    for (int i = step + 1; i < script.count; i++)
        if (script.steps[i].command == PORT3DS_SCRIPT_CUE)
            return script.steps[i].time;
    return script.steps[script.count - 1].time;
}

Port3dsInputState Port3dsInputScriptHeld(const Port3dsInputScript &script, int step)
{
    if (step > 0 && script.steps[step].command == PORT3DS_SCRIPT_AWAIT)
        step--;
    return script.steps[step].input;
}

// Turn a stick share of -1..1 into a deflection outside the Circle Pad deadzone.
static int FlightStick(float share)
{
    share = share > 1.0f ? 1.0f : share < -1.0f ? -1.0f : share;
    if (fabsf(share) < AIM_STICK_IDLE)
        return 0;
    int deflection = DRIVE_STEER_MIN + (int)(fabsf(share) * (STICK_MAX - DRIVE_STEER_MIN));
    return share < 0.0f ? -deflection : deflection;
}

void Port3dsFlightSteer(const Port3dsFlightAim &aim, Port3dsInputState *input)
{
    // A nose above the target banks further, so that the turn stops climbing.
    float steeper = aim.elevation < -FLIGHT_BANK_EXTRA ? FLIGHT_BANK_EXTRA : aim.elevation < 0.0f ? -aim.elevation : 0.0f;
    float limit = PORT3DS_FLIGHT_BANK_MAX + steeper;
    float bank = aim.bearing * FLIGHT_BANK_GAIN;
    bank = bank > limit ? limit : bank < -limit ? -limit : bank;
    float roll = (bank - aim.bank) * FLIGHT_ROLL_GAIN - aim.rollRate * FLIGHT_ROLL_DAMPING;
    // In a bank the pull turns the nose sideways as well as up.
    float across = sinf(aim.bank / DEGREES), upright = cosf(aim.bank / DEGREES);
    float pull = (aim.elevation * upright + aim.bearing * across) * FLIGHT_PITCH_GAIN -
                 aim.pitchRate * FLIGHT_PITCH_DAMPING;
    input->circleX = FlightStick(roll);
    // Pulling the Circle Pad down raises the nose.
    input->circleY = -FlightStick(pull);
}

bool Port3dsFlightPoint(const Port3dsScriptStep &step, float startX, float startY, float x, float y, float *pointX,
                        float *pointY)
{
    float dx = (float)step.args[0] - startX, dy = (float)step.args[1] - startY;
    float length = sqrtf(dx * dx + dy * dy);
    *pointX = (float)step.args[0];
    *pointY = (float)step.args[1];
    if (length < 1.0f)
        return true;
    float along = ((x - *pointX) * dx + (y - *pointY) * dy) / length;
    if (along > -PORT3DS_FLIGHT_LEAD) {
        *pointX += dx / length * (along + PORT3DS_FLIGHT_LEAD);
        *pointY += dy / length * (along + PORT3DS_FLIGHT_LEAD);
    }
    return along >= 0.0f;
}

void Port3dsFlightPace(float speed, float wanted, Port3dsInputState *input)
{
    if (speed < wanted)
        input->buttons |= PORT3DS_BUTTON_A;
    else if (speed > wanted + FLIGHT_BRAKE_MARGIN)
        input->buttons |= PORT3DS_BUTTON_X;
}

void Port3dsCameraTrackOffset(const Port3dsScriptStep &step, float heading, float *x, float *y, float *z)
{
    float right = (float)step.args[0] / PORT3DS_CAMERA_UNITS, front = (float)step.args[1] / PORT3DS_CAMERA_UNITS;
    float sine = sinf(heading / DEGREES), cosine = cosf(heading / DEGREES);
    // Heading 0 faces north, and a positive heading turns to the left.
    *x = right * cosine - front * sine;
    *y = right * sine + front * cosine;
    *z = (float)step.args[2] / PORT3DS_CAMERA_UNITS;
}

void Port3dsCameraOrbitOffset(const Port3dsScriptStep &step, float heading, unsigned elapsed, float *x, float *y,
                              float *z)
{
    float radius = (float)step.args[0] / PORT3DS_CAMERA_UNITS;
    // Whole turns are dropped first, so long orbits keep their precision.
    float turn = (float)(elapsed % (unsigned)abs(step.args[2])) / (float)step.args[2];
    float angle = (heading + (float)step.args[4] + 360.0f * turn) / DEGREES;
    *x = -radius * sinf(angle);
    *y = radius * cosf(angle);
    *z = (float)step.args[1] / PORT3DS_CAMERA_UNITS;
}

const char *Port3dsScriptClothesPart(int part)
{
    return part >= 0 && part < PORT3DS_CLOTHES_PARTS ? clothesPartNames[part] : NULL;
}

void Port3dsScriptClothesTexture(const Port3dsScriptStep &step, char *name)
{
    for (int i = 0; i < PORT3DS_CLOTHES_TEXTURE; i++)
        name[i] = (char)(step.args[1 + i / 4] >> (8 * (i % 4)));
    name[PORT3DS_CLOTHES_TEXTURE] = '\0';
}

bool Port3dsRhythmPress(int cue, Port3dsInputState *input)
{
    int x = 0, y = 0;
    switch (cue) {
    case PORT3DS_RHYTHM_DANCE_LEFT:
    case PORT3DS_RHYTHM_LEFT:
        x = -1;
        break;
    case PORT3DS_RHYTHM_DANCE_RIGHT:
    case PORT3DS_RHYTHM_RIGHT:
        x = 1;
        break;
    case PORT3DS_RHYTHM_DANCE_UP:
    case PORT3DS_RHYTHM_UP:
        y = 1;
        break;
    case PORT3DS_RHYTHM_DANCE_DOWN:
    case PORT3DS_RHYTHM_DOWN:
        y = -1;
        break;
    case PORT3DS_RHYTHM_UP_RIGHT:
        x = y = 1;
        break;
    case PORT3DS_RHYTHM_DOWN_LEFT:
        x = y = -1;
        break;
    case PORT3DS_RHYTHM_UP_LEFT:
        x = -1;
        y = 1;
        break;
    case PORT3DS_RHYTHM_DOWN_RIGHT:
        x = 1;
        y = -1;
        break;
    default:
        return false;
    }
    if (cue <= PORT3DS_RHYTHM_DANCE_RIGHT) {
        input->circleX = x * (int)STICK_MAX;
        input->circleY = y * (int)STICK_MAX;
    } else {
        input->cStickX = x * (int)STICK_MAX;
        input->cStickY = y * (int)STICK_MAX;
    }
    return true;
}

bool Port3dsRhythmDue(int timeLeft, int frameMs)
{
    return timeLeft <= frameMs / 2 && timeLeft >= -PORT3DS_RHYTHM_LATE_MS;
}

bool Port3dsRhythmHeld(int timeLeft, int gap)
{
    int hold = gap > 0 && gap / 3 < PORT3DS_RHYTHM_HOLD_MS ? gap / 3 : (int)PORT3DS_RHYTHM_HOLD_MS;
    return timeLeft > -hold;
}

bool Port3dsRhythmMissed(int index, int percent)
{
    return (index + 1) * percent / 100 > index * percent / 100;
}
