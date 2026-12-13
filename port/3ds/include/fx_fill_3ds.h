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
};

// task-6.130: blended immediate-mode draw classes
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
// task-59: clipped screen fraction of a rotated 2D billboard
float PortFxScreenQuadScreens(float screenX, float screenY, float halfWidth, float halfHeight, float screenWidth,
                              float screenHeight);
void PortFxFillSetCap(int percent);
void PortFxFillSetBudget(int tenths);
void PortFxFillBeginFrame();
bool PortFxFillTake(float screens);
// task-6.119: superseded, one window
// void PortFxFillWindow(PortFxFillTotals *totals);
// Reads and clears one window
// - snap: the snap's, else the report's
// - totals may be null: clear only
void PortFxFillWindow(PortFxFillTotals *totals, bool snap = false);

#endif
