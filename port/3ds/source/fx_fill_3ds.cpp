// Particle screen-fill totals
#include "fx_fill_3ds.h"

#include "render_stage_3ds.h"

#include <math.h>
#include <string.h>

namespace {

// Windows: 0 periodic report, 1 snap
PortFxFillTotals fxTotals[2];
float fxFrameDrawn;
float fxHeatHazeDrawn;
// Skip individual particles covering more than 25 percent of screen.
int fxCap = 25;
// Cap total per-frame effect fill to 2.8 screenfuls by default.
int fxBudget = 28;
bool fxStereoActive = false;
// Split large normal quads from small crisp particles at 0.08 screens.
const float FX_NORMAL_SMALL_THRESHOLD = 0.08f;
// Part of the normal particles' room that large quads may use.
const float FX_LARGE_NORMAL_SHARE = 0.64f;

// Share of the frame budget kept free for flames while flames want it.
const float FX_FLAME_SHARE_OUTDOORS = 0.50f;
const float FX_FLAME_SHARE_INDOORS = 0.75f;
const float FX_FLAME_CEILING = 0.88f;
// Test override: one share everywhere without distance weights, negative when off.
float fxFlameFixedShare = -1.0f;
bool fxIndoors = false;
// Flames are near within 6 metres of the player and far beyond 10.
const float FX_FLAME_NEAR = 6.0f;
const float FX_FLAME_FAR = 10.0f;
// Part of the flame room that far flames keep beside a large near fire.
const float FX_FLAME_FAR_SHARE = 0.15f;
float fxPlayerX, fxPlayerY, fxPlayerZ;
// Flames are fitted to part of the share, since smoke overshoots by a quad.
const float FX_FLAME_FIT_SHARE = 0.90f;
// Smallest linear size of flame quads when their demand exceeds the share.
const float FX_FLAME_MIN_FIT = 0.50f;
float fxNormalDrawn;
// Flame demand in screens, predicted from the frames before: 0 far, 1 near.
float fxFlameWanted[2];
float fxFlameFit[2] = {1.0f, 1.0f};
float fxFlameFrameScreens[2];
float fxFlameFarRoom;
float fxFlameFarDrawn;
unsigned fxFlameFrameSeen;
unsigned fxFlameFrameSkipped;

// Part of the frame budget kept for the player's spray while it is used.
const float FX_SPRAY_SHARE = 0.10f;
// Room that normal particles leave for the spray share, and its fill this frame.
float fxSprayReserve;
float fxSprayDrawn;

// Normalized [0, 1] screen bounding box of visible heat-haze mask quads.
unsigned fxHeatHazeCount = 0;
float fxHeatHazeMinX = 1.0f;
float fxHeatHazeMinY = 1.0f;
float fxHeatHazeMaxX = 0.0f;
float fxHeatHazeMaxY = 0.0f;

float EffectiveCapFraction()
{
    if (fxCap <= 0)
        return 0.0f;
    int cap = fxStereoActive ? (fxCap * 18 + 12) / 25 : fxCap;
    if (cap < 1)
        cap = 1;
    return cap / 100.0f;
}

float EffectiveBudgetScreens()
{
    if (fxBudget <= 0)
        return 0.0f;
    float budget = (float)fxBudget / 10.0f;
    return fxStereoActive ? budget * 0.60f : budget;
}

float EffectiveHeatHazeBudget()
{
    if (fxBudget <= 0)
        return 0.0f;
    return fxStereoActive ? 0.30f : 0.45f;
}

float FlameShareScreens()
{
    float share = fxIndoors ? FX_FLAME_SHARE_INDOORS : FX_FLAME_SHARE_OUTDOORS;
    return EffectiveBudgetScreens() * (fxFlameFixedShare < 0.0f ? share : fxFlameFixedShare);
}

// Screens reserved for flames this frame, zero while none are in view.
float FlameReserve()
{
    float share = FlameShareScreens();
    float wanted = fxFlameWanted[0] + fxFlameWanted[1];
    return wanted < share ? wanted : share;
}

float SprayShareScreens()
{
    return EffectiveBudgetScreens() * FX_SPRAY_SHARE;
}

// Part of the spray reserve that the share has not drawn yet this frame.
float SprayReserveLeft()
{
    return fxSprayReserve > fxSprayDrawn ? fxSprayReserve - fxSprayDrawn : 0.0f;
}

// True when smoke and other normal particles reached the flame reserve.
bool NormalShareSpent(bool large)
{
    float budget = EffectiveBudgetScreens();
    float limit = budget * FX_FLAME_CEILING - FlameReserve();
    float drawn = fxNormalDrawn + fxSprayDrawn + SprayReserveLeft();
    return budget > 0.0f && drawn >= (large ? limit * FX_LARGE_NORMAL_SHARE : limit);
}

// Linear size that fits a flame demand into its room.
float FlameFitFor(float wanted, float room)
{
    float fit = wanted > room ? sqrtf(room / wanted) : 1.0f;
    return fit < FX_FLAME_MIN_FIT ? FX_FLAME_MIN_FIT : fit;
}

void ForgetDemand()
{
    for (int i = 0; i < 2; i++) {
        fxFlameWanted[i] = 0.0f;
        fxFlameFit[i] = 1.0f;
        fxFlameFrameScreens[i] = 0.0f;
    }
    fxFlameFarRoom = 0.0f;
    fxFlameFrameSeen = 0;
    fxFlameFrameSkipped = 0;
    fxSprayReserve = 0.0f;
}

// Predict the next frame's flame demand from the frame just drawn.
// - skipped particles count at the average of the examined ones
// - demand rises at once and falls slowly to keep flame sizes steady
// - near flames take the room first, far flames share what is left
void UpdateFlameDemand()
{
    float room = FlameShareScreens() * FX_FLAME_FIT_SHARE;
    float skipped = fxFlameFrameSeen ? 1.0f + (float)fxFlameFrameSkipped / (float)fxFlameFrameSeen : 1.0f;
    for (int i = 0; i < 2; i++) {
        float wanted = fxFlameFrameScreens[i] * skipped;
        if (!fxFlameFrameSeen && fxFlameFrameSkipped)
            wanted = room * 0.5f;
        if (wanted < fxFlameWanted[i])
            wanted = fxFlameWanted[i] + (wanted - fxFlameWanted[i]) * 0.125f;
        fxFlameWanted[i] = wanted > 0.001f ? wanted : 0.0f;
        fxFlameFit[i] = 1.0f;
        fxFlameFrameScreens[i] = 0.0f;
    }
    if (room > 0.0f) {
        float farKept = room * FX_FLAME_FAR_SHARE;
        if (farKept > fxFlameWanted[0])
            farKept = fxFlameWanted[0];
        fxFlameFit[1] = FlameFitFor(fxFlameWanted[1], room - farKept);
        fxFlameFarRoom = room - fxFlameWanted[1] * fxFlameFit[1] * fxFlameFit[1];
        if (fxFlameFarRoom < farKept)
            fxFlameFarRoom = farKept;
        fxFlameFit[0] = FlameFitFor(fxFlameWanted[0], fxFlameFarRoom);
    }
    fxFlameFrameSeen = 0;
    fxFlameFrameSkipped = 0;
}

// Partition total frame fill budget across normal, flame, player-flame, spray, and heat-haze tiers.
float EffectiveBudgetCeiling(int priority)
{
    if (priority == PORT_FX_FILL_HEATHAZE)
        return EffectiveHeatHazeBudget();
    float budget = EffectiveBudgetScreens();
    if (budget <= 0.0f)
        return 0.0f;
    if (priority == PORT_FX_FILL_PLAYER_FLAME)
        return budget;
    if (priority == PORT_FX_FILL_FLAME || priority == PORT_FX_FILL_SPRAY)
        return budget * FX_FLAME_CEILING;
    return budget * 0.78f;
}

// Stop large normal quads earlier so small particles retain dedicated frame budget.
float EffectiveTakeCeiling(int priority, float screens)
{
    if (priority == PORT_FX_FILL_HEATHAZE)
        return EffectiveHeatHazeBudget();
    float budget = EffectiveBudgetScreens();
    if (budget <= 0.0f)
        return 0.0f;
    if (priority == PORT_FX_FILL_PLAYER_FLAME)
        return budget;
    if (priority == PORT_FX_FILL_FLAME || priority == PORT_FX_FILL_SPRAY)
        return budget * FX_FLAME_CEILING;
    return screens < FX_NORMAL_SMALL_THRESHOLD ? budget * 0.78f : budget * 0.50f;
}

// True when the normal tier leaves out a quad of this size.
bool NormalRefuses(float screens)
{
    float cap = EffectiveCapFraction();
    float ceiling = EffectiveTakeCeiling(PORT_FX_FILL_NORMAL, screens);
    return (cap > 0.0f && screens > cap) || (ceiling > 0.0f && fxFrameDrawn + SprayReserveLeft() >= ceiling) ||
           NormalShareSpent(screens >= FX_NORMAL_SMALL_THRESHOLD);
}

// Immediate-mode draw class accounting windows, stack, and toggle mask.
PortFxClassTotals fxClassTotals[2];
PortFxClass fxClassStack[4];
int fxClassDepth;
unsigned fxClassEnabled = (1u << PORT_FX_CLASSES) - 1;
bool fxMeter;

struct FxClipVertex {
    float p[4];
};

struct FxScreenVertex {
    float x;
    float y;
};

int ClipNear(const FxClipVertex *input, int count, FxClipVertex *output)
{
    const float epsilon = 0.0001f;
    int written = 0;
    for (int i = 0; i < count; i++) {
        const FxClipVertex &a = input[i];
        const FxClipVertex &b = input[(i + 1) % count];
        bool aInside = a.p[3] > epsilon;
        bool bInside = b.p[3] > epsilon;
        if (aInside)
            output[written++] = a;
        if (aInside != bInside) {
            float t = (epsilon - a.p[3]) / (b.p[3] - a.p[3]);
            for (int k = 0; k < 4; k++)
                output[written].p[k] = a.p[k] + t * (b.p[k] - a.p[k]);
            written++;
        }
    }
    return written;
}

int ClipScreen(const FxScreenVertex *input, int count, int axis, float edge, bool greater, FxScreenVertex *output)
{
    int written = 0;
    for (int i = 0; i < count; i++) {
        const FxScreenVertex &a = input[i];
        const FxScreenVertex &b = input[(i + 1) % count];
        float av = axis ? a.y : a.x;
        float bv = axis ? b.y : b.x;
        bool aInside = greater ? av >= edge : av <= edge;
        bool bInside = greater ? bv >= edge : bv <= edge;
        if (aInside)
            output[written++] = a;
        if (aInside != bInside) {
            float t = (edge - av) / (bv - av);
            FxScreenVertex &vertex = output[written++];
            vertex.x = a.x + t * (b.x - a.x);
            vertex.y = a.y + t * (b.y - a.y);
            if (axis)
                vertex.y = edge;
            else
                vertex.x = edge;
        }
    }
    return written;
}

// Map each render stage enum value to its effect class.
const PortFxClass fxStageClasses[PORT_RENDER_STAGES] = {
    PORT_FX_UNCLASSED, // other
    PORT_FX_CLOUD,     // sky
    PORT_FX_WORLD,     // lists
    PORT_FX_WORLD,     // detail
    PORT_FX_WORLD,     // far
    PORT_FX_WORLD,     // vehicles
    PORT_FX_WORLD,     // characters
    PORT_FX_WORLD,     // skin
    PORT_FX_WORLD,     // alpha
    PORT_FX_WATER,     // water
    PORT_FX_GROUND,    // shadows
    PORT_FX_WORLD,     // grass
    PORT_FX_LIGHT,     // coronas
    PORT_FX_PARTICLE,  // particles
    PORT_FX_OTHER,     // effects
    PORT_FX_POST,      // post
    PORT_FX_HUD,       // hud
    PORT_FX_HUD,       // radar
    PORT_FX_HUD,       // text
    PORT_FX_UNCLASSED, // end
    PORT_FX_UNCLASSED, // im2d
    PORT_FX_HUD,       // cross
    PORT_FX_HUD,       // info
    PORT_FX_HUD,       // wanted
    PORT_FX_HUD,       // vehicle
    PORT_FX_HUD,       // timers
    PORT_FX_HUD,       // script
    PORT_FX_HUD,       // help
    PORT_FX_HUD,       // big
    PORT_FX_HUD,       // messages
    PORT_FX_HUD,       // after fade
    PORT_FX_UNCLASSED, // frame begin
    PORT_FX_UNCLASSED, // VRAM textures
    PORT_FX_UNCLASSED, // real-time shadows
    PORT_FX_UNCLASSED, // setup
    PORT_FX_UNCLASSED, // skin queue
    PORT_FX_UNCLASSED, // part tail
    PORT_FX_UNCLASSED, // bottom
};

}  // namespace

const char *const PORT_FX_CLASS_NAMES[PORT_FX_CLASSES] = {"particle", "light", "cloud", "weather", "water", "ground",
                                                           "beam", "post", "other", "hud", "world", "unclassed"};

// Compute clipped triangle coverage as a fraction of the screen.
float PortFxTriangleScreens(const float a[4], const float b[4], const float c[4])
{
    FxClipVertex triangle[3];
    FxClipVertex near[4];
    memcpy(triangle[0].p, a, sizeof(triangle[0].p));
    memcpy(triangle[1].p, b, sizeof(triangle[1].p));
    memcpy(triangle[2].p, c, sizeof(triangle[2].p));
    int count = ClipNear(triangle, 3, near);
    if (count < 3)
        return 0.0f;

    FxScreenVertex polygon[12];
    FxScreenVertex clipped[12];
    for (int i = 0; i < count; i++) {
        polygon[i].x = near[i].p[0] / near[i].p[3];
        polygon[i].y = near[i].p[1] / near[i].p[3];
    }
    const float edges[4][2] = {{-1.0f, 1.0f}, {1.0f, 0.0f}, {-1.0f, 1.0f}, {1.0f, 0.0f}};
    for (int edge = 0; edge < 4; edge++) {
        int axis = edge / 2;
        count = ClipScreen(polygon, count, axis, edges[edge][0], edges[edge][1] != 0.0f, clipped);
        memcpy(polygon, clipped, (size_t)count * sizeof(polygon[0]));
        if (count < 3)
            return 0.0f;
    }

    float twiceArea = 0.0f;
    for (int i = 0; i < count; i++) {
        const FxScreenVertex &v = polygon[i];
        const FxScreenVertex &next = polygon[(i + 1) % count];
        twiceArea += v.x * next.y - next.x * v.y;
    }
    float area = twiceArea < 0.0f ? -twiceArea : twiceArea;
    float screens = area / 8.0f;
    if (!(screens > 0.0f))
        return 0.0f;
    return screens < 1.0f ? screens : 1.0f;
}

PortFxClass PortFxClassForStage(int stage)
{
    return stage >= 0 && stage < PORT_RENDER_STAGES ? fxStageClasses[stage] : PORT_FX_UNCLASSED;
}

PortFxClass PortFxClassCurrent(int stage)
{
    return fxClassDepth ? fxClassStack[fxClassDepth - 1] : PortFxClassForStage(stage);
}

bool PortFxClassPush(PortFxClass cls)
{
    if (cls < 0 || cls >= PORT_FX_CLASSES || fxClassDepth == 4)
        return false;
    fxClassStack[fxClassDepth++] = cls;
    return true;
}

void PortFxClassPop()
{
    if (fxClassDepth)
        fxClassDepth--;
}

void PortFxClassSet(PortFxClass cls, bool on)
{
    if (cls < 0 || cls >= PORT_FX_CLASSES)
        return;
    if (on)
        fxClassEnabled |= 1u << cls;
    else
        fxClassEnabled &= ~(1u << cls);
}

bool PortFxClassOn(PortFxClass cls)
{
    return cls >= 0 && cls < PORT_FX_CLASSES && (fxClassEnabled & (1u << cls)) != 0;
}

void PortFxMeterSet(bool on)
{
    fxMeter = on;
}

bool PortFxMeterOn()
{
    return fxMeter;
}

bool PortFxClassDraw(PortFxClass cls, unsigned triangles)
{
    if (cls < 0 || cls >= PORT_FX_CLASSES)
        cls = PORT_FX_UNCLASSED;
    if (!PortFxClassOn(cls)) {
        for (int i = 0; i < 2; i++)
            fxClassTotals[i].classes[cls].dropped++;
        return false;
    }
    for (int i = 0; i < 2; i++) {
        fxClassTotals[i].classes[cls].draws++;
        fxClassTotals[i].classes[cls].triangles += triangles;
    }
    return true;
}

void PortFxClassFill(PortFxClass cls, float screens)
{
    if (!fxMeter || cls < 0 || cls >= PORT_FX_CLASSES)
        return;
    for (int i = 0; i < 2; i++)
        fxClassTotals[i].classes[cls].screens += screens;
}

void PortFxClassWindow(PortFxClassTotals *totals, bool snap)
{
    PortFxClassTotals &window = fxClassTotals[snap ? 1 : 0];
    if (totals)
        *totals = window;
    memset(&window, 0, sizeof(window));
}

float PortFxQuadScreens(float halfWidth, float halfHeight, float depth, float viewWindowX, float viewWindowY)
{
    if (halfWidth <= 0.0f || halfHeight <= 0.0f || viewWindowX <= 0.0f || viewWindowY <= 0.0f)
        return 0.0f;
    if (depth <= 0.05f) {
        float radius = halfWidth > halfHeight ? halfWidth : halfHeight;
        if (depth + radius <= 0.05f)
            return 0.0f;
        depth = 0.05f;
    }

    float horizontal = halfWidth / (viewWindowX * depth);
    float vertical = halfHeight / (viewWindowY * depth);
    if (horizontal > 1.0f)
        horizontal = 1.0f;
    if (vertical > 1.0f)
        vertical = 1.0f;
    return horizontal * vertical;
}

// Project a camera-space billboard and clip its bounds against the viewport.
float PortFxClippedQuadScreens(float offsetRight, float offsetUp, float halfW, float halfH, float depth, float vwX,
                               float vwY)
{
    if (!(halfW > 0.0f) || !(halfH > 0.0f) || !(vwX > 0.0f) || !(vwY > 0.0f))
        return 0.0f;
    if (!(depth > 0.05f)) {
        float radius = halfW > halfH ? halfW : halfH;
        if (!(depth + radius > 0.05f))
            return 0.0f;
        depth = 0.25f;
    }

    float invScaleX = 1.0f / (depth * vwX);
    float invScaleY = 1.0f / (depth * vwY);
    float cx = offsetRight * invScaleX;
    float cy = offsetUp * invScaleY;
    float hx = halfW * invScaleX;
    float hy = halfH * invScaleY;
    float x0 = cx - hx;
    float x1 = cx + hx;
    float y0 = cy - hy;
    float y1 = cy + hy;
    // Pad horizontal NDC bounds in stereo so eye-shifted edge particles remain visible.
    const float stereoMarginX = fxStereoActive ? 0.16f : 0.0f;
    const float minNdcX = -1.0f - stereoMarginX;
    const float maxNdcX = 1.0f + stereoMarginX;
    if (x1 <= minNdcX || x0 >= maxNdcX || y1 <= -1.0f || y0 >= 1.0f)
        return 0.0f;

    if (x0 < minNdcX)
        x0 = minNdcX;
    if (x1 > maxNdcX)
        x1 = maxNdcX;
    if (y0 < -1.0f)
        y0 = -1.0f;
    if (y1 > 1.0f)
        y1 = 1.0f;

    float screens = (x1 - x0) * (y1 - y0) * 0.25f;
    if (!(screens > 0.0f))
        return 0.0f;
    return screens < 1.0f ? screens : 1.0f;
}

// Shrink oversized close flame quads smoothly instead of dropping them entirely.
float PortFxFlameScaleForCap(float unclampedScreens, float depth, bool *clamped)
{
    if (clamped)
        *clamped = false;
    if (!(depth > 0.05f))
        return 0.0f;

    float cap = EffectiveCapFraction();
    if (cap <= 0.0f)
        return 1.0f;

    float limit = fxStereoActive ? 0.12f : 0.18f;
    float flameCap = cap < limit ? cap : limit;
    if (!(unclampedScreens > flameCap))
        return 1.0f;

    if (clamped)
        *clamped = true;
    return sqrtf(flameCap / unclampedScreens);
}

// Compute clipped screen fraction of a rotated 2D billboard quad.
float PortFxScreenQuadScreens(float screenX, float screenY, float halfWidth, float halfHeight, float screenWidth,
                              float screenHeight)
{
    if (halfWidth <= 0.0f || halfHeight <= 0.0f || screenWidth <= 0.0f || screenHeight <= 0.0f)
        return 0.0f;

    const float boundX = halfWidth * 1.41421356f;
    const float boundY = halfHeight * 1.41421356f;
    float minX = screenX - boundX;
    float maxX = screenX + boundX;
    float minY = screenY - boundY;
    float maxY = screenY + boundY;
    if (maxX <= 0.0f || minX >= screenWidth || maxY <= 0.0f || minY >= screenHeight)
        return 0.0f;

    if (minX < 0.0f)
        minX = 0.0f;
    if (maxX > screenWidth)
        maxX = screenWidth;
    if (minY < 0.0f)
        minY = 0.0f;
    if (maxY > screenHeight)
        maxY = screenHeight;

    float clippedArea = (maxX - minX) * (maxY - minY);
    float quadArea = 4.0f * halfWidth * halfHeight;
    float area = clippedArea < quadArea ? clippedArea : quadArea;
    float screens = area / (screenWidth * screenHeight);
    if (!(screens > 0.0f))
        return 0.0f;
    return screens < 1.0f ? screens : 1.0f;
}

void PortFxFillSetCap(int percent)
{
    fxCap = percent < 0 ? 0 : percent > 100 ? 100 : percent;
}

void PortFxFillSetBudget(int tenths)
{
    fxBudget = tenths < 0 ? 0 : tenths;
    ForgetDemand();
}

void PortFxFillSetFlameShare(int percent)
{
    fxFlameFixedShare = percent < 0 ? -1.0f : percent * 0.01f;
    ForgetDemand();
}

void PortFxFillSetStereoActive(bool active)
{
    if (fxStereoActive != active)
        ForgetDemand();
    fxStereoActive = active;
}

void PortFxFillBeginFrame()
{
    for (int i = 0; i < 2; i++)
        fxTotals[i].frames++;
    // Advance frame counters across both effect-class reporting windows.
    for (int i = 0; i < 2; i++)
        fxClassTotals[i].frames++;
    UpdateFlameDemand();
    // The smoke leaves the whole share free while the spray draws from it.
    fxSprayReserve = fxSprayDrawn > 0.0f ? SprayShareScreens() : 0.0f;
    fxFrameDrawn = 0.0f;
    fxNormalDrawn = 0.0f;
    fxFlameFarDrawn = 0.0f;
    fxSprayDrawn = 0.0f;
    fxHeatHazeDrawn = 0.0f;
}

void PortFxFlameSetContext(bool indoors, float playerX, float playerY, float playerZ)
{
    if (fxIndoors != indoors)
        ForgetDemand();
    fxIndoors = indoors;
    fxPlayerX = playerX;
    fxPlayerY = playerY;
    fxPlayerZ = playerZ;
}

float PortFxFlameNearness(float x, float y, float z)
{
    if (fxFlameFixedShare >= 0.0f)
        return 1.0f;
    float dx = x - fxPlayerX, dy = y - fxPlayerY, dz = z - fxPlayerZ;
    float squared = dx * dx + dy * dy + dz * dz;
    if (squared <= FX_FLAME_NEAR * FX_FLAME_NEAR)
        return 1.0f;
    if (squared >= FX_FLAME_FAR * FX_FLAME_FAR)
        return 0.0f;
    return (FX_FLAME_FAR - sqrtf(squared)) / (FX_FLAME_FAR - FX_FLAME_NEAR);
}

float PortFxFlameFit(float nearness)
{
    return fxFlameFit[0] + (fxFlameFit[1] - fxFlameFit[0]) * nearness;
}

int PortFxSprayTier(float screens)
{
    return SprayShareScreens() > 0.0f && NormalRefuses(screens) ? PORT_FX_FILL_SPRAY : PORT_FX_FILL_NORMAL;
}

bool PortFxFillExhausted(int priority)
{
    float ceiling = EffectiveBudgetCeiling(priority);
    if (priority == PORT_FX_FILL_HEATHAZE)
        return ceiling > 0.0f && fxHeatHazeDrawn >= ceiling;
    if (priority == PORT_FX_FILL_NORMAL && NormalShareSpent(false))
        return true;
    float reserve = priority == PORT_FX_FILL_NORMAL ? SprayReserveLeft() : 0.0f;
    return ceiling > 0.0f && fxFrameDrawn + reserve >= ceiling;
}

bool PortFxFillTake(float screens, bool applyCap, int priority, bool flameClamped, float flameNearness)
{
    int sizeClass = screens < 1.0f / 16.0f ? 0 : screens < 1.0f / 4.0f ? 1 : screens < 1.0f / 2.0f ? 2 : 3;
    float capFraction = EffectiveCapFraction();
    float ceiling = EffectiveTakeCeiling(priority, screens);
    float currentDrawn = (priority == PORT_FX_FILL_HEATHAZE) ? fxHeatHazeDrawn : fxFrameDrawn;
    if (priority == PORT_FX_FILL_NORMAL)
        currentDrawn += SprayReserveLeft();
    bool exhausted = ceiling > 0.0f && currentDrawn >= ceiling;
    if (priority == PORT_FX_FILL_NORMAL && NormalShareSpent(screens >= FX_NORMAL_SMALL_THRESHOLD))
        exhausted = true;
    // The spray share draws each quad that fits in what is left of it.
    // The newest quads come first, and they are the small ones.
    if (priority == PORT_FX_FILL_SPRAY && fxSprayDrawn + screens > SprayShareScreens())
        exhausted = true;
    // Far flames past their room are left out, which keeps the room of near ones.
    if (priority == PORT_FX_FILL_FLAME && flameNearness < 0.5f && ceiling > 0.0f && fxFlameWanted[0] > 0.0f &&
        fxFlameFarDrawn >= fxFlameFarRoom)
        exhausted = true;
    bool drawn = !(applyCap && capFraction > 0.0f && screens > capFraction) && !exhausted;
    const bool isFlameTier = (priority == PORT_FX_FILL_FLAME || priority == PORT_FX_FILL_PLAYER_FLAME);
    for (int i = 0; i < 2; i++) {
        PortFxFillTotals &totals = fxTotals[i];
        totals.particles++;
        totals.screens += screens;
        if (screens > totals.largest)
            totals.largest = screens;
        totals.sizeParticles[sizeClass]++;
        totals.sizeScreens[sizeClass] += screens;
        if (drawn) {
            totals.drawnParticles++;
            totals.drawnScreens += screens;
        }
        if (isFlameTier) {
            totals.flameParticles++;
            if (drawn) {
                totals.flameDrawnParticles++;
                totals.flameDrawnScreens += screens;
                if (flameClamped)
                    totals.flameClamped++;
            }
        }
        if (priority == PORT_FX_FILL_SPRAY) {
            totals.sprayParticles++;
            if (drawn) {
                totals.sprayDrawnParticles++;
                totals.sprayDrawnScreens += screens;
            }
        }
    }
    if (drawn) {
        if (priority == PORT_FX_FILL_HEATHAZE)
            fxHeatHazeDrawn += screens;
        else
            fxFrameDrawn += screens;
        if (priority == PORT_FX_FILL_NORMAL)
            fxNormalDrawn += screens;
        if (priority == PORT_FX_FILL_SPRAY)
            fxSprayDrawn += screens;
    }
    if (priority == PORT_FX_FILL_FLAME) {
        float fit = PortFxFlameFit(flameNearness);
        float wanted = screens / (fit * fit);
        fxFlameFrameScreens[1] += wanted * flameNearness;
        fxFlameFrameScreens[0] += wanted * (1.0f - flameNearness);
        fxFlameFrameSeen++;
        if (drawn)
            fxFlameFarDrawn += screens * (1.0f - flameNearness);
    }
    if (isFlameTier && !drawn)
        for (int i = 0; i < 2; i++)
            fxTotals[i].flameLost[PORT_FX_FLAME_BUDGET]++;
    return drawn;
}

void PortFxFlameEmitted()
{
    for (int i = 0; i < 2; i++)
        fxTotals[i].flameEmitted++;
}

void PortFxFlameLost(PortFxFlameLoss reason, unsigned count)
{
    for (int i = 0; i < 2; i++)
        fxTotals[i].flameLost[reason] += count;
    if (reason == PORT_FX_FLAME_BUDGET)
        fxFlameFrameSkipped += count;
    else if (reason == PORT_FX_FLAME_CULLED || reason == PORT_FX_FLAME_ALPHA || reason == PORT_FX_FLAME_CLIPPED)
        fxFlameFrameSeen += count;
}

void PortFxHeatHazeBegin()
{
    fxHeatHazeDrawn = 0.0f;
    fxHeatHazeCount = 0;
    fxHeatHazeMinX = 1.0f;
    fxHeatHazeMinY = 1.0f;
    fxHeatHazeMaxX = 0.0f;
    fxHeatHazeMaxY = 0.0f;
}

void PortFxHeatHazeRecordQuad(float minX, float minY, float maxX, float maxY)
{
    if (minX > maxX) {
        float tmp = minX;
        minX = maxX;
        maxX = tmp;
    }
    if (minY > maxY) {
        float tmp = minY;
        minY = maxY;
        maxY = tmp;
    }
    if (!(maxX > 0.0f) || !(minX < 1.0f) || !(maxY > 0.0f) || !(minY < 1.0f))
        return;
    if (minX < 0.0f)
        minX = 0.0f;
    if (minY < 0.0f)
        minY = 0.0f;
    if (maxX > 1.0f)
        maxX = 1.0f;
    if (maxY > 1.0f)
        maxY = 1.0f;
    if (fxHeatHazeCount == 0) {
        fxHeatHazeMinX = minX;
        fxHeatHazeMinY = minY;
        fxHeatHazeMaxX = maxX;
        fxHeatHazeMaxY = maxY;
    } else {
        if (minX < fxHeatHazeMinX)
            fxHeatHazeMinX = minX;
        if (minY < fxHeatHazeMinY)
            fxHeatHazeMinY = minY;
        if (maxX > fxHeatHazeMaxX)
            fxHeatHazeMaxX = maxX;
        if (maxY > fxHeatHazeMaxY)
            fxHeatHazeMaxY = maxY;
    }
    fxHeatHazeCount++;
}

bool PortFxHeatHazeGetBounds(float *minX, float *minY, float *maxX, float *maxY)
{
    if (fxHeatHazeCount == 0)
        return false;
    if (minX)
        *minX = fxHeatHazeMinX;
    if (minY)
        *minY = fxHeatHazeMinY;
    if (maxX)
        *maxX = fxHeatHazeMaxX;
    if (maxY)
        *maxY = fxHeatHazeMaxY;
    return true;
}

void PortFxFillWindow(PortFxFillTotals *totals, bool snap)
{
    PortFxFillTotals &window = fxTotals[snap ? 1 : 0];
    if (totals)
        *totals = window;
    memset(&window, 0, sizeof(window));
}
