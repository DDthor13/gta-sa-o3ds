#ifndef GTASA_INPUT_SCRIPT_3DS_H
#define GTASA_INPUT_SCRIPT_3DS_H

#include "input_3ds.h"

enum
{
    PORT3DS_SCRIPT_MAX_STEPS = 256,
    PORT3DS_SCRIPT_MAX_LINE = 128,
    // Maximum snap label length including terminating NUL byte.
    PORT3DS_SCRIPT_LABEL = 16,
    // Maximum script display name length including terminating NUL byte.
    PORT3DS_SCRIPT_NAME_MAX = 8,
    // Longest instruction text of a cue, which its six arguments hold packed.
    PORT3DS_SCRIPT_CUE_TEXT = 24,
    // Distance threshold in metres considered arrived at a steering target.
    PORT3DS_SCRIPT_ARRIVED = 6,
};

// Scripted commands that modify game state or runtime settings.
enum Port3dsScriptCommand
{
    PORT3DS_SCRIPT_INPUT,
    // warp X Y [H [Z]]: place the player, load the scene
    // - ground searched down from Z, else from 1000
    PORT3DS_SCRIPT_WARP,
    // burn X Y Z H SPEED: spawn and hold burning level flight.
    PORT3DS_SCRIPT_BURN,
    // damage X Y H SPEED HEALTH: spawn car with fixed damage.
    PORT3DS_SCRIPT_DAMAGE,
    // tank X Y H SPEED: spawn Rhino tank with fixed forward speed.
    PORT3DS_SCRIPT_TANK,
    // wanted LEVEL [MAX]: set and hold minimum wanted level (0..6), capped at MAX (6 by default).
    // wanted clean: clear the wanted level and allow none until the next wanted step.
    PORT3DS_SCRIPT_WANTED,
    // helis COUNT: spawn pursuing police helicopters (1..4).
    PORT3DS_SCRIPT_HELIS,
    // fpslimit FPS: override gameplay frame cap (20, 30, or 60).
    PORT3DS_SCRIPT_FPS_LIMIT,
    // fxcap PERCENT: skip particles above this fraction
    PORT3DS_SCRIPT_FX_CAP,
    // fxbudget TENTHS: limit each frame's drawn fill
    PORT3DS_SCRIPT_FX_BUDGET,
    // fxmeter 0|1: toggle particle fill triangle metering.
    PORT3DS_SCRIPT_FX_METER,
    // fxclass NAME 0|1: one effect class
    PORT3DS_SCRIPT_FX_CLASS,
    // look H: player heading, camera behind
    PORT3DS_SCRIPT_LOOK,
    // snap LABEL: counters since the last snap
    PORT3DS_SCRIPT_SNAP,
    // name TEXT: set bottom-screen overlay script name.
    PORT3DS_SCRIPT_NAME,
    // time HH:MM: set the game clock and hold it
    PORT3DS_SCRIPT_TIME,
    // weather N: force a weather type and hold it
    PORT3DS_SCRIPT_WEATHER,
    // vlod N: set vehicle low-detail switch scale in thousandths.
    PORT3DS_SCRIPT_VEHICLE_LOD,
    // vwheels 0|1: toggle wheels on low-detail vehicles.
    PORT3DS_SCRIPT_VEHICLE_WHEELS,
    // sweep X Y SPEED [LABEL] and sweepz X Y Z SPEED [LABEL]: move player or vehicle:
    // - moves along a straight segment from the current pose at constant speed
    // - guided Z constrains ground probing around interpolated elevation inside tunnels and bridges
    // - optional LABEL logs snap counters at the destination
    PORT3DS_SCRIPT_SWEEP,
    // wsets 0|1: draw vehicle wheels as combined sets or separately.
    PORT3DS_SCRIPT_WHEEL_SETS,
    // parts 0|1: submit GPU command list in parts or whole.
    PORT3DS_SCRIPT_COMMAND_PARTS,
    // cmdsum 0|1: toggle GPU command-word checksum verification.
    PORT3DS_SCRIPT_COMMAND_CHECKSUM,
    // farverify 0|1: toggle far-list replay comparison verification.
    PORT3DS_SCRIPT_FAR_VERIFY,
    // farlist 0|1|2: select recorded far-list drawing mode.
    PORT3DS_SCRIPT_FAR_LIST,
    // GPU cost session switches:
    // - draw PASS 0|1: far, alpha, grass, fx, fog, fogtex, blend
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
    // order 0|1: alternate stream channels or prioritize earlier reads.
    PORT3DS_SCRIPT_STREAM_ORDER,
    // greach START END: set grass fade range in metres (0 0 restores default).
    PORT3DS_SCRIPT_GRASS_REACH,
    // aspect 0|1: select 4:3 game aspect or screen aspect.
    PORT3DS_SCRIPT_VIEW_ASPECT,
    // layout 0|1: select stretched or 4:3 HUD layout.
    PORT3DS_SCRIPT_HUD_LAYOUT,
    // quit: exit cleanly through the game's shutdown path.
    PORT3DS_SCRIPT_QUIT,
    // ptail 0|1: toggle command-list parts at tail points.
    PORT3DS_SCRIPT_PART_TAIL,
    // vpath PART N: configure one stage of the vertex submission path.
    PORT3DS_SCRIPT_VERTEX_PATH,
    // traffic 0|1: no ambient cars or peds, area cleared
    // - 0 removes random and parked vehicles within 400 m, then makes no more
    // - mission vehicles, the player's own and those of other commands stay
    // - trains, aircraft, roadblocks and emergency services can still appear
    // - each snap logs the vehicles near the player, his own left out
    PORT3DS_SCRIPT_TRAFFIC,
    // density PEDS CARS: set ambient population density percentages.
    PORT3DS_SCRIPT_DENSITY,
    // pause 0|1: close or open the pause menu.
    PORT3DS_SCRIPT_PAUSE,
    // Scripted local-light test fixture commands.
    PORT3DS_SCRIPT_LOCAL_LIGHT,
    PORT3DS_SCRIPT_LOCAL_CLEAR,
    // Scripted Im2D line and point overlay toggle.
    PORT3DS_SCRIPT_IM2D_LINES,
    // Scripted post-effect modes and camera-copy switch.
    PORT3DS_SCRIPT_POST_FX,
    PORT3DS_SCRIPT_CAMERA_COPY,
    // fsprobe [COUNT]: probe open handle limits (default 24, max 128).
    PORT3DS_SCRIPT_FS_PROBE,
    // vfx <bloom|shadow|fraglight|stencil|matfx|gpuskin> <0|1>: toggle runtime visual effects.
    PORT3DS_SCRIPT_VFX,
    // vfx wide <0|1|2> / top2d <0|1|2>: set top-screen 2D mode (0 = 400x240, 1 = 2x AA, 2 = 800x240 wide).
    PORT3DS_SCRIPT_TOP_2D,
    // heapfill KIB [0|1]: take all heap except KIB KiB, once or before every frame:
    // - the next failures are real ones, down to the message that ends the game
    PORT3DS_SCRIPT_HEAP_FILL,
    // texrefuse SECONDS: refuse ETC texture allocations for SECONDS (0 clears).
    PORT3DS_SCRIPT_TEX_REFUSE,
    // texrefuse_warp SECONDS: arm ETC texture refusal for SECONDS on each warp (0 disables).
    PORT3DS_SCRIPT_TEX_REFUSE_WARP,
    // stereo 0|1 [SLIDER]: override stereoscopic 3D enable and optional 0..100 slider.
    PORT3DS_SCRIPT_STEREO,
    // bottom <0-4|full|split|panorama|off|sticks> / vfx bottom <...>: select bottom-screen layout.
    PORT3DS_SCRIPT_BOTTOM_SCREEN,
    // tophud <0|1|2|auto|full|minimal> / vfx tophud <...>: select top HUD declutter mode.
    PORT3DS_SCRIPT_TOP_HUD,
    // vramtex 0|1: toggle hot texture promotion into VRAM.
    PORT3DS_SCRIPT_VRAM_TEX,
    // vehbatch 0|1: toggle intact vehicle panel batching with chassis.
    PORT3DS_SCRIPT_VEH_BATCH,
    // enex NAME [X Y H Z]: enter interior via entry-exit, optionally repositioning inside.
    PORT3DS_SCRIPT_ENEX,
    // endmission: terminate active mission scripts and clear mission state.
    PORT3DS_SCRIPT_END_MISSION,
    // opaque_sort 0|1: toggle front-to-back opaque draw sorting.
    PORT3DS_SCRIPT_OPAQUE_SORT,
    // early_depth 0|1: toggle hardware early depth testing.
    PORT3DS_SCRIPT_EARLY_DEPTH,
    // bike X Y H [Z]: spawn an NRG-500 motorcycle with the player seated.
    PORT3DS_SCRIPT_BIKE,
    // photo: trigger a camera photograph capture through the game shutter flag.
    PORT3DS_SCRIPT_PHOTO,
    // firetest <corridor|cjburn|clear>: manage fire visibility smoke and flame fixtures.
    PORT3DS_SCRIPT_FIRE_TEST,
    // gyrolog SECONDS: log raw motion sensor samples and aim filter output (1..150).
    PORT3DS_SCRIPT_GYRO_LOG,
    // shot LABEL: write the presented top and bottom screens as picture files.
    PORT3DS_SCRIPT_SHOT,
    // touch X Y / touch -: hold or move the bottom-screen touch, or release it.
    PORT3DS_SCRIPT_TOUCH,
    // remap 0|1: drive the game through the default or the stored control map.
    PORT3DS_SCRIPT_REMAP,
    // aimheli 0|1 [TILT]: aim the Rhino cannon at police helicopters by C-Stick and fire:
    // - TILT is the highest camera pitch in degrees above level (0..20), 4 by default
    // - the steering stops one degree below it, which the camera's easing takes up
    // - a helicopter that needs a higher pitch is followed sideways, but not fired at
    PORT3DS_SCRIPT_AIM_HELI,
    // drive X Y SPEED [LABEL [leg]]: drive the player's vehicle to a point by pad input:
    // - ends on arrival, moving the clock to the next step's time, which is the time limit
    // - optional LABEL logs snap counters, and leg closes a driven leg
    PORT3DS_SCRIPT_DRIVE,
    // roadblock X1 Y1 X2 Y2: register a police roadblock between two points.
    PORT3DS_SCRIPT_ROADBLOCK,
    // tally: log shots, helicopter hits, roadblocks, legs and aiming geometry.
    PORT3DS_SCRIPT_TALLY,
    // mission N: launch a main.scm mission by table index while no mission runs.
    PORT3DS_SCRIPT_MISSION,
    // health N: hold the player's health at N or above, 0 releases it.
    PORT3DS_SCRIPT_HEALTH,
    // molotov X Y Z: release a live molotov owned by the player at a point.
    PORT3DS_SCRIPT_MOLOTOV,
    // place X Y H Z: move the player within the current area without scene loading.
    PORT3DS_SCRIPT_PLACE,
    // flameshare PERCENT: fixed part of the particle fill budget kept for flames:
    // - 0 draws as before flames had a share, -1 restores the built-in rule
    PORT3DS_SCRIPT_FLAME_SHARE,
    // carfires COUNT: hold COUNT parked cars burning ahead of the camera, 0 removes them.
    PORT3DS_SCRIPT_CAR_FIRES,
    // gyrorate X Y Z: add a rotation rate in deg/s on the sensor axes to each motion sample (0 0 0 ends).
    PORT3DS_SCRIPT_GYRO_RATE,
    // locktest 0|1|2|3|clear: arm the player before a standing pedestrian and log the weapon lock-on:
    // - the number is the lock release setting used with gyro aiming on
    // - holds the aim button from two seconds later until it is cleared or started again
    PORT3DS_SCRIPT_LOCK_TEST,
    // maproads 0|1: toggle the bottom map's vector road overlay.
    PORT3DS_SCRIPT_MAP_ROADS,
    // mapupscale 0|1: toggle 2x upscaled map tiles and reload the resident tiles.
    PORT3DS_SCRIPT_MAP_UPSCALE,
    // cutscenes 0|1: keep cutscenes and scripted scenes playing, or skip them as a run does at first.
    PORT3DS_SCRIPT_CUTSCENES,
    // loadsave SLOT: start the run from saved game SLOT (1..8) in place of a new game:
    // - accepted only as the first step of a script
    // - the run then refuses to write or delete any saved game
    PORT3DS_SCRIPT_LOAD_SAVE,
    // Scripted camera moves; lengths are metres with up to two decimals:
    // - camfrom X Y Z: start of the next campath, else the camera's present place
    // - camlook X Y Z / camlook player: what a campath looks at, the player by default
    // - campath X Y Z MS [ease]: travel there in MS milliseconds, ease slows both ends
    // - camtrack RIGHT FRONT UP MS: stay beside the subject, level and turned with its heading
    // - camorbit RADIUS HEIGHT PERIOD MS [START]: circle the subject, one turn each PERIOD milliseconds:
    //   - a negative PERIOD turns clockwise seen from above
    //   - START is degrees to the left of the subject's heading, 180 by default
    // - camoff [ease]: give the game camera back now, by a cut or eased
    // The subject is the player's vehicle, or the player on foot.
    // A move ends after MS milliseconds, and the game camera is back by a cut.
    PORT3DS_SCRIPT_CAM_FROM,
    PORT3DS_SCRIPT_CAM_LOOK,
    PORT3DS_SCRIPT_CAM_PATH,
    PORT3DS_SCRIPT_CAM_TRACK,
    PORT3DS_SCRIPT_CAM_ORBIT,
    PORT3DS_SCRIPT_CAM_OFF,
    // halt: brake the driven vehicle on the line of the last drive step and hold it there.
    PORT3DS_SCRIPT_HALT,
    // clothes PART TEXTURE MODEL: put a clothing item on a body part, - for none:
    // - PART is torso, head, legs, feet, necklace, watch, glasses, hat or extra1
    // - TEXTURE and MODEL are the item's names in the player image
    // - the player model shows it after the next rebuild
    PORT3DS_SCRIPT_CLOTHES,
    // body FAT MUSCLE: set the fat and muscle statistics (0..1000), shown after the next rebuild.
    PORT3DS_SCRIPT_BODY,
    // rebuild: rebuild the player model from its clothes and body statistics, on foot only.
    PORT3DS_SCRIPT_REBUILD,
    // vehicle MODEL X,Y[,Z] H [SPEED [EXTRA]]: create a vehicle with the player driving it:
    // - MODEL is a vehicle model name or number, but no train
    // - X,Y stands it on the ground, X,Y,Z starts it in the air at that height
    // - SPEED is its forward speed in metres per second, 0 by default
    // - EXTRA picks its optional part 0 to 5, such as a roof, -1 none; the game picks by default
    PORT3DS_SCRIPT_VEHICLE,
    // train KIND X,Y[,Z] H [SPEED]: place a train on the track nearest the point, the player driving it:
    // - KIND is passenger or freight, and H picks the track direction nearest that heading
    // - Z picks between tracks that cross above each other
    // - SPEED is its speed in metres per second, 0 by default
    // - other trains are removed, and random trains stay off while it exists
    PORT3DS_SCRIPT_TRAIN,
    // soundfile LABEL / soundfile -: write the mixed sound to a WAV file, or complete that file:
    // - a new label completes the running file first, and so does the end of the run
    PORT3DS_SCRIPT_SOUND_FILE,
    // cutscene NAME [AREA]: load and play the cutscene NAME the way a mission script does:
    // - AREA is the interior area its mission makes visible first, 0 by default
    // - the screen fades out, the cutscene plays, and play resumes where the player stood
    // - it turns cutscenes 1 on; cutscenes 0 while it plays skips the rest of it
    // - a name the cutscene archive does not hold is refused with a log line
    PORT3DS_SCRIPT_CUTSCENE,
    // hud 0 [texts|all] / hud 1: hide the top screen HUD and help texts for a shot, or put them back:
    // - 0 holds the game's script switches for player info, radar, names and markers off
    // - the crosshair, mission timers and frame rate counter are left out as well
    // - markers and race checkpoints standing in the world are not drawn either
    // - a help text on screen or coming up meanwhile is dropped
    // - mission text lines, subtitles, titles and the radio station name stay
    // - 0 texts leaves out every text of the top screen as well, and 0 alone draws them again
    // - 0 all also leaves out the help box and what a mission script draws over the screen
    //   - those are its sprites, boxes and rectangles, a script's own black cover included
    // - a text left out runs its time as if it were seen, and the pause menu keeps its texts
    // - 1 puts the switches back as they stood; the bottom screen is never changed
    PORT3DS_SCRIPT_HUD,
    // rhythm 0|1 [MISS]: play the lowrider or dance challenge by stick input until switched off:
    // - each cue comes from the beat window that the challenge itself asks the game for
    // - it presses only while the challenge shows its score counter
    // - MISS is the percentage of cues left without a press, 0 by default
    // - logs each cue as hit or missed by the score, and a tally at the end
    PORT3DS_SCRIPT_RHYTHM,
    // chase TARGET RIGHT FRONT SPEED / chase -: ride with a moving target by pad input, or stop doing so:
    // - TARGET is a vehicle model name or number, the nearest such train or driven vehicle
    // - the player's vehicle follows the trail the target leaves from this step on
    // - RIGHT is metres right of that trail, FRONT metres ahead of the target, both negative the other way
    // - SPEED is the highest speed in metres per second
    // - it lasts over later steps, whose own buttons are pressed as well
    // - a drive step takes the pad over while the trail goes on
    // - a line each second logs the gap, the passenger's shots and the target
    PORT3DS_SCRIPT_CHASE,
    // missionkey KEY: hold a keyboard key for one frame for the mission scripts that read it:
    // - KEY is one letter or digit, and only scripts see the key
    // - many missions keep their stage skip on Q, races move the player to the next checkpoint on S
    // - S in other missions passes the mission
    PORT3DS_SCRIPT_MISSION_KEY,
    // mvar NAME [VALUE]: watch a main.scm integer variable, setting it first when a value is given:
    // - NAME is gN for the global at byte offset N, or lN for local N of the running mission
    // - the value is logged at once and at every later change, for eight variables at most
    PORT3DS_SCRIPT_MISSION_VAR,
    // await NAME VALUE: wait until a variable named as for mvar is VALUE or more:
    // - then the clock moves to the next step's time, which is the time limit
    // - pad input of the step just before it stays held meanwhile
    PORT3DS_SCRIPT_AWAIT,
    // aimjet RANGE: steer the player's plane at the nearest hostile plane by Circle Pad:
    // - the lock button is held, and a missile is fired at a locked plane ahead within RANGE metres
    // - throttle and nozzles stay with the step's own input, and 0 ends it
    PORT3DS_SCRIPT_AIM_JET,
    // cue WORD [TEXT...] / cue -: show a person holding the console what to do, or stop showing it:
    // - WORD is drawn large on the top screen until the next cue, TEXT small below it
    // - beside it the whole seconds count down to the next cue step, else to the script's last step
    // - the last second changes the colours
    // - WORD follows the rules of name and becomes the script name too
    // - TEXT is up to 24 letters, digits, spaces and ",.-"
    // - hud 0 leaves a cue on screen
    PORT3DS_SCRIPT_CUE,
    // gyroaim 0|1: switch gyro aiming off or on for this run, leaving the stored setting alone:
    // - from then on logs the player's vehicle, its gun and the camera twice a second
    PORT3DS_SCRIPT_GYRO_AIM,
    // airstart X Y Z H SPEED: move the player's plane to a point in the air:
    // - level, facing H and moving ahead at SPEED metres per second
    PORT3DS_SCRIPT_AIR_START,
    // fly X Y Z SPEED / fly -: fly the player's plane to a point by pad input, or stop doing so:
    // - Circle Pad steers, A and X keep it near SPEED metres per second
    // - passing the point moves the clock to the next step's time, which is the time limit
    // - it lasts over later steps, past the point on the same line at height Z
    // - a line each second logs place, height and speed
    PORT3DS_SCRIPT_FLY,
};

// Cue types of the beat window that name a stick direction:
// - the dance reads the left stick, the lowrider challenge the right one
enum Port3dsRhythmCue
{
    PORT3DS_RHYTHM_DANCE_DOWN = 1,
    PORT3DS_RHYTHM_DANCE_LEFT = 2,
    PORT3DS_RHYTHM_DANCE_UP = 3,
    PORT3DS_RHYTHM_DANCE_RIGHT = 4,
    PORT3DS_RHYTHM_LEFT = 9,
    PORT3DS_RHYTHM_RIGHT = 10,
    PORT3DS_RHYTHM_UP_RIGHT = 11,
    PORT3DS_RHYTHM_DOWN_LEFT = 12,
    PORT3DS_RHYTHM_UP = 13,
    PORT3DS_RHYTHM_DOWN = 14,
    PORT3DS_RHYTHM_UP_LEFT = 15,
    PORT3DS_RHYTHM_DOWN_RIGHT = 16,
};

// Milliseconds after a cue at which a press no longer counts, and the longest press.
enum
{
    PORT3DS_RHYTHM_LATE_MS = 60,
    PORT3DS_RHYTHM_HOLD_MS = 200,
};

// Camera command lengths are stored in hundredths of a metre.
enum
{
    PORT3DS_CAMERA_UNITS = 100,
};

// Cars that the carfires command can hold.
enum
{
    PORT3DS_CAR_FIRES_MAX = 12,
};

// Saved game slots that the loadsave command can name.
enum
{
    PORT3DS_SAVE_SLOTS = 8,
};

// Limits of the cutscene command: its name's storage and the last interior area.
enum
{
    PORT3DS_CUTSCENE_NAME = 8,
    PORT3DS_CUTSCENE_AREA_MAX = 18,
};

// Subcommands accepted by the firetest script command.
enum
{
    PORT3DS_FIRE_TEST_CLEAR = 0,
    PORT3DS_FIRE_TEST_CORRIDOR = 1,
    PORT3DS_FIRE_TEST_CJBURN = 2,
};

struct Port3dsScriptStep
{
    unsigned time;
    Port3dsInputState input;
    // Target coordinates in metres when steering is enabled.
    bool steer;
    int targetX, targetY;
    // Command identifier, numeric arguments, and optional label string.
    int command;
    // warp: X, Y, H, Z, Z given
    // enex: X, Y, H, Z, position given
    // burn: X, Y, Z, H, SPEED
    // damage: X, Y, H, SPEED, HEALTH
    // tank: X, Y, H, SPEED, HEALTH (1000)
    // bike: X, Y, H, Z, Z given
    // sweep / sweepz: X, Y, SPEED, Z, Z given
    // wanted: LEVEL, MAX
    // helis: COUNT
    // fpslimit: FPS
    // touch: X, Y, held
    // drive: X, Y, SPEED, leg end
    // roadblock: X1, Y1, X2, Y2
    // mission: N
    // health: N
    // molotov: X, Y, Z
    // place: X, Y, H, Z
    // flameshare: PERCENT
    // carfires: COUNT
    // gyrorate: X, Y, Z
    // locktest: lock release setting, or -1 to clear
    // gyroaim: on
    // loadsave: SLOT
    // camfrom: X, Y, Z
    // camlook: X, Y, Z, player
    // campath: X, Y, Z, MS, ease
    // camtrack: RIGHT, FRONT, UP, MS
    // camorbit: RADIUS, HEIGHT, PERIOD, MS, START
    // camoff: ease
    // clothes: part, then the texture name packed four characters to an argument, model name as label
    // body: FAT, MUSCLE
    // vehicle and train: X, Y, H, SPEED, Z or PORT3DS_SCRIPT_NO_HEIGHT, model or kind as label
    // vehicle: EXTRA or PORT3DS_SCRIPT_ANY_EXTRA last
    // cutscene: AREA
    // hud: shown, 1 for texts hidden or 2 for all
    // rhythm: on, MISS
    // chase: RIGHT, FRONT, SPEED, started, target as label
    // missionkey: key code
    // mvar and await: local, index or byte offset, VALUE, value given
    // aimjet: RANGE
    // cue: TEXT packed four characters to an argument, WORD as label
    // airstart: X, Y, Z, H, SPEED
    // fly: X, Y, Z, SPEED, started
    int args[6];
    char label[PORT3DS_SCRIPT_LABEL];
};

struct Port3dsInputScript
{
    int count;
    Port3dsScriptStep steps[PORT3DS_SCRIPT_MAX_STEPS];
};

// Returns 0, or the first bad line number.
int Port3dsParseInputScript(const char *text, Port3dsInputScript *script);
// Return draw step pass name, or NULL if out of range.
const char *Port3dsScriptPassName(int pass);
// Return vertex path part name, or NULL if out of range.
const char *Port3dsScriptVertexPathName(int part);
// Return visual effect toggle name, or NULL if out of range.
const char *Port3dsScriptVfxName(int effect);
// Advance script step on time expiry or target arrival, returning at most current + 1.
int Port3dsInputScriptStep(const Port3dsInputScript &script, int current, unsigned elapsed, bool arrived = false);
// Copy a cue step's text, PORT3DS_SCRIPT_CUE_TEXT characters at most and a terminator.
void Port3dsScriptCueText(const Port3dsScriptStep &step, char *text);
// Return the time of the next cue step after a step, or of the last step when none follows.
unsigned Port3dsInputScriptCueEnd(const Port3dsInputScript &script, int step);
// Return the pad input a step holds, which for a wait is the input of the step before it.
Port3dsInputState Port3dsInputScriptHeld(const Port3dsInputScript &script, int step);
// Return true when position is within PORT3DS_SCRIPT_ARRIVED metres of the steering target.
bool Port3dsInputScriptArrived(const Port3dsScriptStep &step, float x, float y);
// Compute circle-pad steering inputs toward target; aside adds a left-positive bearing offset in degrees.
void Port3dsInputScriptSteer(const Port3dsScriptStep &step, float x, float y, float heading, float camera,
                             bool vehicle, Port3dsInputState *input, float aside = 0.0f);

// Interpolate sweep position and heading along the line toward target, returning true on arrival.
bool Port3dsInputScriptSweep(const Port3dsScriptStep &step, float startX, float startY, float travelled, float *x,
                             float *y, float *heading);
// Interpolate 3D sweep coordinates and heading along a guided segment, returning true on arrival.
bool Port3dsInputScriptSweep3D(const Port3dsScriptStep &step, float startX, float startY, float startZ,
                               float travelled, float *x, float *y, float *z, float *heading);

// Progress tracker detecting stalled movement during steering steps.
struct Port3dsSteerState
{
    float x, y;
    unsigned checked;
    unsigned asideUntil;
    int side;
};

// Stall detection thresholds in milliseconds, metres, and degrees.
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

// Return alternating side-step angle in degrees when stalled during steering, or 0 otherwise.
float Port3dsInputScriptAside(Port3dsSteerState *state, bool steering, float x, float y, unsigned elapsed);
// Adjust throttle and brake inputs for vehicles based on speed, ahead traffic, and stall state.
void Port3dsInputScriptPace(bool vehicle, float speed, float ahead, bool stalled, Port3dsInputState *input);

// Scripted driving speeds in metres per second and the lateral pass width in metres.
const float PORT3DS_SCRIPT_DRIVE_TURN_SPEED = 6.0f;
const float PORT3DS_SCRIPT_DRIVE_BRAKE_MARGIN = 2.0f;
const float PORT3DS_SCRIPT_DRIVE_PASS_WIDTH = 15.0f;
// Rolling speed in metres per second below which a halt changes to the handbrake.
const float PORT3DS_SCRIPT_HALT_SPEED = 1.0f;
// Distance ahead steered to on the driven line, in metres.
const float PORT3DS_SCRIPT_DRIVE_AHEAD = 18.0f;

// Set throttle, brake or reverse and sharpen the steering computed for a drive step.
// A boat keeps its speed in a sharp turn, because its rudder needs the throttle.
void Port3dsInputScriptDrive(float speed, float limit, bool stalled, Port3dsInputState *input, bool boat = false);
// Bring a vehicle rolling either way to a stop on its line, then hold it on the handbrake.
void Port3dsInputScriptHalt(float speed, Port3dsInputState *input);
// Retarget a drive step to the point ahead on its line, shifted right by offset metres.
void Port3dsInputScriptFollow(Port3dsScriptStep *step, float startX, float startY, float x, float y, float offset);
// Return true once a vehicle has crossed the line through the target, square to its approach.
bool Port3dsInputScriptPassed(const Port3dsScriptStep &step, float startX, float startY, float x, float y);

// Trail points kept behind a chased vehicle, two kilobytes, and their spacing in metres.
enum
{
    PORT3DS_CHASE_POINTS = 256,
};
const float PORT3DS_CHASE_SPACING = 3.0f;

struct Port3dsChaseTrail
{
    // Points added so far, and the number of the one last passed; older points are overwritten.
    int count, passed;
    float x[PORT3DS_CHASE_POINTS], y[PORT3DS_CHASE_POINTS];
};

struct Port3dsChasePoint
{
    // Point to steer to, and how far the target is ahead along its trail.
    float x, y, gap;
    // Distance right of the trail, 0 before its start is reached.
    float right;
};

// Add the target's place to its trail once it has moved on by the point spacing.
void Port3dsChaseTrailAdd(Port3dsChaseTrail *trail, float x, float y);
// Find the point ahead metres along the trail and right metres beside it, for a follower at x, y:
// - past the trail's end the line runs on through the target along its heading in degrees
// - a follower far from the trail's start is led there first
void Port3dsChaseFollow(Port3dsChaseTrail *trail, float x, float y, float targetX, float targetY, float targetHeading,
                        float ahead, float right, Port3dsChasePoint *point);
// Return the distance ahead steered to at a speed in metres per second.
float Port3dsChaseAhead(float speed);
// Set stick, throttle and brake for a chase:
// - error is the bearing to the point off the heading, turnRate the present turn, both positive to the left
// - shortBy is how many metres the follower still lags behind its place
void Port3dsChaseInput(float error, float turnRate, float speed, float targetSpeed, float shortBy, float limit,
                       bool stalled, Port3dsInputState *input);

// Reach of the Rhino cannon in its own frame:
// - the shot is a line of fixed horizontal length whose rise is the sine of the gun elevation
const float PORT3DS_AIM_RANGE = 60.0f;
const float PORT3DS_AIM_ELEVATION_MAX = 35.0f;
const float PORT3DS_AIM_ELEVATION_MIN = -7.0f;
// Range bonus in metres that keeps the current target selected.
const float PORT3DS_AIM_KEEP_BONUS = 10.0f;
// Metres each degree of gun turn counts for when choosing between targets.
const float PORT3DS_AIM_TURN_WEIGHT = 0.4f;
// Camera turn limits in degrees per second, with their easing in degrees per second squared:
// - both lie just under the Rhino turret's own rates of 43 and 14, so the gun keeps up
// - a C-Stick held full over turns the car camera at about 140 sideways
const float PORT3DS_AIM_YAW_RATE = 40.0f;
const float PORT3DS_AIM_YAW_EASE = 60.0f;
const float PORT3DS_AIM_ELEVATION_RATE = 12.0f;
const float PORT3DS_AIM_ELEVATION_EASE = 24.0f;
// Horizontal distance in metres beyond which a target is not followed.
const float PORT3DS_AIM_FOLLOW_RANGE = 90.0f;
// Gun elevation in degrees that the turret takes above the chase camera's pitch.
const float PORT3DS_AIM_CAMERA_ELEVATION = 15.0f;
// Camera pitch caps of the aimheli command in degrees above level:
// - at the highest the gun comes within a degree of its own limit
// - the default keeps the chase camera above the turret top, which it passes near 6
enum
{
    PORT3DS_AIM_TILT_MAX = 20,
    PORT3DS_AIM_TILT_DEFAULT = 4,
};
// Degrees the steering stays below the cap, as the camera eases on past its goal.
const float PORT3DS_AIM_TILT_MARGIN = 1.0f;
// Bounds in degrees of the targets followed, and what is added to them for the current one:
// - off the bow while a drive step runs, any direction otherwise
// - elevation, as a target near overhead would spin the camera
const float PORT3DS_AIM_DRIVING_YAW = 70.0f;
const float PORT3DS_AIM_FOLLOW_ELEVATION = 50.0f;
const float PORT3DS_AIM_KEEP_DEGREES = 15.0f;

struct Port3dsAimSolution
{
    // Gun angles in degrees relative to the hull, yaw positive to the left.
    float yaw, elevation;
    float distance;
    bool inRange;
    bool reachable;
};

// Solve gun angles for a target offset in hull axes: right, forward, up.
void Port3dsAimSolve(float right, float forward, float up, Port3dsAimSolution *solution);
// Pick a reachable target before others, near and little turned from gunYaw, or -1 without targets.
int Port3dsAimSelect(const Port3dsAimSolution *solutions, int count, int current, float gunYaw);
// Return true for a target worth turning to; the current one is kept longer.
bool Port3dsAimFollows(const Port3dsAimSolution &solution, bool driving, bool current);
// Return the highest gun elevation steered to under a camera pitch cap.
float Port3dsAimCeiling(float tilt);
// Return the gun elevation steered to for a target under a camera pitch cap.
float Port3dsAimElevation(const Port3dsAimSolution &solution, float tilt);
// Return true for a target above the gun elevation that this camera pitch gives.
bool Port3dsAimAbove(const Port3dsAimSolution &solution, float tilt);
// Ease a turn rate toward the one that closes an angle error, within a limit and slowing before the target.
float Port3dsAimRate(float rate, float error, float limit, float ease, float seconds);
// Return the turn rate the car camera adds itself to fall in behind a moving vehicle:
// - speed in metres per second, the direction of motion off the camera's in degrees, camera distance in metres
float Port3dsAimSwing(float speed, float offDegrees, float distance);
// Add up the gap between wanted and measured turn rates, which cancels what the swing misses.
float Port3dsAimTrim(float trim, float rateError, float seconds);
// Limit an upward trim so that rate and trim slow down into a ceiling:
// - room is the number of degrees left below the ceiling
// - past the ceiling they turn the camera back down
float Port3dsAimCapTrim(float trim, float rate, float room);
// Convert camera turn rates in degrees per second to the C-Stick deflection that gives them.
void Port3dsAimStick(float yawRate, float elevationRate, const Port3dsStickConfig &config, int *stickX, int *stickY);
// Return true when both angle errors place the shot on the target body.
bool Port3dsAimAligned(float yawError, float elevationError, float distance);

// Direction to a point as seen by a plane, and the plane's own attitude, all in degrees:
// - bearing and bank are positive to the right, elevation and the rates' signs follow them
// - elevation is the climb to the point less the climb of the nose
struct Port3dsFlightAim
{
    float bearing, elevation, bank;
    float rollRate, pitchRate;
};
// Steepest bank in degrees that scripted flight turns with.
const float PORT3DS_FLIGHT_BANK_MAX = 65.0f;
// Bank toward a point and pull the nose onto it by Circle Pad.
void Port3dsFlightSteer(const Port3dsFlightAim &aim, Port3dsInputState *input);
// Metres short of the target from which the plane aims that far ahead along its line.
const float PORT3DS_FLIGHT_LEAD = 200.0f;
// Find the point to fly at on the way to a fly step's target, returning true past the target.
bool Port3dsFlightPoint(const Port3dsScriptStep &step, float startX, float startY, float x, float y, float *pointX,
                        float *pointY);
// Hold a plane near its wanted speed by throttle and brake.
void Port3dsFlightPace(float speed, float wanted, Port3dsInputState *input);

// Offset in metres of a camtrack camera from a subject with this heading in degrees.
void Port3dsCameraTrackOffset(const Port3dsScriptStep &step, float heading, float *x, float *y, float *z);
// Offset of a camorbit camera after elapsed milliseconds, given the subject's heading at its start.
void Port3dsCameraOrbitOffset(const Port3dsScriptStep &step, float heading, unsigned elapsed, float *x, float *y,
                              float *z);
// Return how far a point lies beyond half the width of a straight road piece, negative inside it.
float Port3dsScriptRoadGap(float x, float y, float fromX, float fromY, float toX, float toY, float halfWidth);
// Return false for ground that lies beside a carriageway:
// - tarmac kinds, road markings and unnamed ground count as road
// - so do a lifted wheel, and wreck or barrier parts under the tracks
bool Port3dsScriptRoadSurface(int surface);
// Vehicles of one pursuit log line counted by model, kept in rising model order.
enum
{
    PORT3DS_PURSUIT_MODELS = 12,
};
struct Port3dsPursuitCount
{
    int models[PORT3DS_PURSUIT_MODELS];
    int counts[PORT3DS_PURSUIT_MODELS];
    int kinds;
    // All vehicles counted, and those of models that found no slot.
    int total, unlisted;
};
// Count one more vehicle of a model.
void Port3dsPursuitAdd(Port3dsPursuitCount *count, int model);
// Write " MODEL:COUNT" for each listed model and " other:COUNT" for the rest:
// - an item that does not fit whole is left out
// - returns the length written
int Port3dsPursuitText(const Port3dsPursuitCount &count, char *text, int size);
// Body parts of the clothes command and the longest texture name it carries.
enum
{
    PORT3DS_CLOTHES_PARTS = 9,
    PORT3DS_CLOTHES_TEXTURE = 16,
};
// Highest value of the fat and muscle statistics.
const int PORT3DS_BODY_STAT_MAX = 1000;

// Return the clothes command's body part name, or NULL if out of range.
const char *Port3dsScriptClothesPart(int part);
// Copy a clothes step's texture name, at most PORT3DS_CLOTHES_TEXTURE characters and a NUL.
void Port3dsScriptClothesTexture(const Port3dsScriptStep &step, char *name);

// Push the stick a cue asks for all the way, returning false for a beat that is no cue.
bool Port3dsRhythmPress(int cue, Port3dsInputState *input);
// Return true for the frame nearest a cue timeLeft milliseconds away, negative once it has passed.
bool Port3dsRhythmDue(int timeLeft, int frameMs);
// Return true while a press stays held, ending well before the next cue is the nearest:
// - gap is the time from the pressed cue to the next one, 0 when none follows
bool Port3dsRhythmHeld(int timeLeft, int gap);
// Return true for the cues to miss, spread evenly over a track counted from 0.
bool Port3dsRhythmMissed(int index, int percent);

// Height argument of a vehicle or train step whose point names no height.
const int PORT3DS_SCRIPT_NO_HEIGHT = -10000;
// Vehicle steps with this extra leave its optional part to the game.
const int PORT3DS_SCRIPT_ANY_EXTRA = -2;

#endif
