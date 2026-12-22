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
    // Flame particles lost per reason, indexed by PortFxFlameLoss.
    unsigned flameLost[6];
    unsigned flameEmitted;
    unsigned sprayParticles;
    unsigned sprayDrawnParticles;
    float sprayDrawnScreens;
};

// Reasons a flame particle is not created or not drawn.
enum PortFxFlameLoss {
    PORT_FX_FLAME_NO_POOL,   // no free particle at creation
    PORT_FX_FLAME_EVICTED,   // freed early for another effect
    PORT_FX_FLAME_CULLED,    // outside the view frustum
    PORT_FX_FLAME_ALPHA,     // fully transparent
    PORT_FX_FLAME_CLIPPED,   // no screen coverage
    PORT_FX_FLAME_BUDGET,    // frame fill budget exhausted
    PORT_FX_FLAME_LOSSES
};

// Priority tiers partitioning the per-frame particle screen-fill budget.
enum PortFxFillPriority {
    PORT_FX_FILL_NORMAL = 0,
    PORT_FX_FILL_FLAME = 1,
    PORT_FX_FILL_PLAYER_FLAME = 2,
    PORT_FX_FILL_HEATHAZE = 3,
    PORT_FX_FILL_SPRAY = 4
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
// Set the player's place, since flames keep a larger share indoors and near the player.
void PortFxFlameSetContext(bool indoors, float playerX, float playerY, float playerZ);
// Weight of a flame by player distance, one when near and zero when far.
float PortFxFlameNearness(float x, float y, float z);
// Return the size factor that fits this frame's flames into their reserved share.
float PortFxFlameFit(float nearness = 1.0f);
// Return the tier that draws one quad of the player's spray of this size.
// The normal tier draws it while it has room, else the spray share.
int PortFxSprayTier(float screens);
// Compute clipped screen fraction of a rotated 2D billboard quad.
float PortFxScreenQuadScreens(float screenX, float screenY, float halfWidth, float halfHeight, float screenWidth,
                              float screenHeight);
void PortFxFillSetCap(int percent);
void PortFxFillSetBudget(int tenths);
// Fix one flame share in percent for tests, negative for the built-in rule.
void PortFxFillSetFlameShare(int percent);
// Scale particle fill budget and per-particle cap while stereoscopic rendering is active.
void PortFxFillSetStereoActive(bool active);
void PortFxFillBeginFrame();
bool PortFxFillExhausted(int priority = PORT_FX_FILL_NORMAL);
// Take a particle's fill from the budget; flames weigh their demand by nearness.
bool PortFxFillTake(float screens, bool applyCap = true, int priority = PORT_FX_FILL_NORMAL, bool flameClamped = false,
                    float flameNearness = 1.0f);
// Count flame particles emitted, and flame particles lost for one reason.
void PortFxFlameEmitted();
void PortFxFlameLost(PortFxFlameLoss reason, unsigned count = 1);
// Track drawn heat-haze particle bounds in normalized screen coordinates for post-processing.
void PortFxHeatHazeBegin();
void PortFxHeatHazeRecordQuad(float minX, float minY, float maxX, float maxY);
bool PortFxHeatHazeGetBounds(float *minX, float *minY, float *maxX, float *maxY);
// Reads and clears one window
// - snap: the snap's, else the report's
// - totals may be null: clear only
void PortFxFillWindow(PortFxFillTotals *totals, bool snap = false);

#endif
