#ifndef GTASA_3DS_FX_FILL_H
#define GTASA_3DS_FX_FILL_H

struct PortFxFillTotals
{
    unsigned frames;
    unsigned particles;
    float screens;
    float largest;
    unsigned drawnParticles;
    float drawnScreens;
    unsigned sizeParticles[4];
    float sizeScreens[4];
    unsigned flameParticles;
    unsigned flameDrawnParticles;
    float flameDrawnScreens;
    unsigned flameClamped;
};

// Priority tiers partitioning the per-frame particle screen-fill budget.
enum PortFxFillPriority {
    PORT_FX_FILL_NORMAL = 0,
    PORT_FX_FILL_FLAME = 1,
    PORT_FX_FILL_PLAYER_FLAME = 2,
    PORT_FX_FILL_HEATHAZE = 3
};

// Categories for blended immediate-mode draw call accounting and toggling.
enum PortFxClass {
    PORT_FX_PARTICLE,
    PORT_FX_LIGHT,
    PORT_FX_CLOUD,
    PORT_FX_WEATHER,
    PORT_FX_WATER,
    PORT_FX_GROUND,
    PORT_FX_BEAM,
    PORT_FX_POST,
    PORT_FX_OTHER,
    PORT_FX_HUD,
    PORT_FX_WORLD,
    PORT_FX_UNCLASSED,
    PORT_FX_CLASSES
};

struct PortFxClassTotal {
    unsigned draws;
    unsigned triangles;
    float screens;
    unsigned dropped;
};

struct PortFxClassTotals {
    unsigned frames;
    PortFxClassTotal classes[PORT_FX_CLASSES];
};

extern const char *const PORT_FX_CLASS_NAMES[PORT_FX_CLASSES];

float PortFxTriangleScreens(const float a[4], const float b[4], const float c[4]);
PortFxClass PortFxClassForStage(int stage);
PortFxClass PortFxClassCurrent(int stage);
bool PortFxClassPush(PortFxClass cls);
void PortFxClassPop();
void PortFxClassSet(PortFxClass cls, bool on);
bool PortFxClassOn(PortFxClass cls);
void PortFxMeterSet(bool on);
bool PortFxMeterOn();
bool PortFxClassDraw(PortFxClass cls, unsigned triangles);
void PortFxClassFill(PortFxClass cls, float screens);
void PortFxClassWindow(PortFxClassTotals *totals, bool snap = false);

class PortFxClassScope {
public:
    explicit PortFxClassScope(PortFxClass cls) : pushed(PortFxClassPush(cls)) {}
    ~PortFxClassScope()
    {
        if (pushed)
            PortFxClassPop();
    }

private:
    bool pushed;
    PortFxClassScope(const PortFxClassScope &);
    PortFxClassScope &operator=(const PortFxClassScope &);
};

#define PORT_FX_CLASS(cls, statement)                                                                                   \
    do {                                                                                                               \
        PortFxClassScope portFxClassScope(cls);                                                                         \
        statement;                                                                                                     \
    } while (0)

// Particle screen-fill totals
float PortFxQuadScreens(float halfWidth, float halfHeight, float depth, float viewWindowX, float viewWindowY);
// Compute viewport-clipped screen fraction of a camera-facing billboard quad.
float PortFxClippedQuadScreens(float offsetRight, float offsetUp, float halfW, float halfH, float depth, float vwX,
                               float vwY);
// Compute soft size scale keeping close flame quads within cap.
float PortFxFlameScaleForCap(float unclampedScreens, float depth, bool *clamped);
// Compute clipped screen fraction of a rotated 2D billboard quad.
float PortFxScreenQuadScreens(float screenX, float screenY, float halfWidth, float halfHeight, float screenWidth,
                              float screenHeight);
void PortFxFillSetCap(int percent);
void PortFxFillSetBudget(int tenths);
// Scale particle fill budget and per-particle cap while stereoscopic rendering is active.
void PortFxFillSetStereoActive(bool active);
void PortFxFillBeginFrame();
bool PortFxFillExhausted(int priority = PORT_FX_FILL_NORMAL);
bool PortFxFillTake(float screens, bool applyCap = true, int priority = PORT_FX_FILL_NORMAL, bool flameClamped = false);
// Track drawn heat-haze particle bounds in normalized screen coordinates for post-processing.
void PortFxHeatHazeBegin();
void PortFxHeatHazeRecordQuad(float minX, float minY, float maxX, float maxY);
bool PortFxHeatHazeGetBounds(float *minX, float *minY, float *maxX, float *maxY);
// Reads and clears one window
// - snap: the snap's, else the report's
// - totals may be null: clear only
void PortFxFillWindow(PortFxFillTotals *totals, bool snap = false);

#endif
