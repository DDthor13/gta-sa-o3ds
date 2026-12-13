// Particle screen-fill totals
#include "fx_fill_3ds.h"

#include "render_stage_3ds.h"

#include <string.h>

namespace {

// task-6.119: superseded, one window
// PortFxFillTotals fxTotals;
// Windows: 0 periodic report, 1 snap
PortFxFillTotals fxTotals[2];
float fxFrameDrawn;
// task-6.128: superseded, cut off
// int fxCap;
// decision-29: skip above a quarter
int fxCap = 25;
int fxBudget;

// task-6.130: class switches, overrides and two windows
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

// task-6.130: render-stage classes, in enum order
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
};

}  // namespace

const char *const PORT_FX_CLASS_NAMES[PORT_FX_CLASSES] = {"particle", "light", "cloud", "weather", "water", "ground",
                                                           "beam", "post", "other", "hud", "world", "unclassed"};

// task-6.130: clipped triangle area as screen fractions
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
        for (PortFxClassTotals &totals : fxClassTotals)
            totals.classes[cls].dropped++;
        return false;
    }
    for (PortFxClassTotals &totals : fxClassTotals) {
        totals.classes[cls].draws++;
        totals.classes[cls].triangles += triangles;
    }
    return true;
}

void PortFxClassFill(PortFxClass cls, float screens)
{
    if (!fxMeter || cls < 0 || cls >= PORT_FX_CLASSES)
        return;
    for (PortFxClassTotals &totals : fxClassTotals)
        totals.classes[cls].screens += screens;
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
    // task-59: superseded, near-plane straddling quads bypassed fxCap
    // if (depth <= 0.05f || viewWindowX <= 0.0f || viewWindowY <= 0.0f)
    //     return 0.0f;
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

// task-59: clipped screen fraction of a rotated 2D billboard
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
}

void PortFxFillBeginFrame()
{
    // task-6.119: superseded
    // fxTotals.frames++;
    for (PortFxFillTotals &totals : fxTotals)
        totals.frames++;
    // task-6.130: class windows share the frame count
    for (PortFxClassTotals &totals : fxClassTotals)
        totals.frames++;
    fxFrameDrawn = 0.0f;
}

// task-6.119: superseded, one window
// bool PortFxFillTake(float screens)
// {
//     fxTotals.particles++;
//     fxTotals.screens += screens;
//     if (screens > fxTotals.largest)
//         fxTotals.largest = screens;
//     int sizeClass = screens < 1.0f / 16.0f ? 0 : screens < 1.0f / 4.0f ? 1 : screens < 1.0f / 2.0f ? 2 : 3;
//     fxTotals.sizeParticles[sizeClass]++;
//     fxTotals.sizeScreens[sizeClass] += screens;
//
//     if (fxCap && screens > fxCap / 100.0f)
//         return false;
//     if (fxBudget && fxFrameDrawn >= fxBudget / 10.0f)
//         return false;
//     fxTotals.drawnParticles++;
//     fxTotals.drawnScreens += screens;
//     fxFrameDrawn += screens;
//     return true;
// }
bool PortFxFillTake(float screens)
{
    int sizeClass = screens < 1.0f / 16.0f ? 0 : screens < 1.0f / 4.0f ? 1 : screens < 1.0f / 2.0f ? 2 : 3;
    bool drawn = !(fxCap && screens > fxCap / 100.0f) && !(fxBudget && fxFrameDrawn >= fxBudget / 10.0f);
    for (PortFxFillTotals &totals : fxTotals) {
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
    }
    if (drawn)
        fxFrameDrawn += screens;
    return drawn;
}

// task-6.119: superseded
// void PortFxFillAdd(float screens)
// {
//     fxParticles++;
//     fxScreens += screens;
//     if (screens > fxLargest)
//         fxLargest = screens;
// }

// task-6.119: superseded, one window
// void PortFxFillWindow(PortFxFillTotals *totals)
// {
//     *totals = fxTotals;
//     memset(&fxTotals, 0, sizeof(fxTotals));
// }
void PortFxFillWindow(PortFxFillTotals *totals, bool snap)
{
    PortFxFillTotals &window = fxTotals[snap ? 1 : 0];
    if (totals)
        *totals = window;
    memset(&window, 0, sizeof(window));
}

// task-6.119: superseded
// void PortFxFillFrame(unsigned *particles, float *screens, float *largest)
// {
//     if (particles)
//         *particles = fxParticles;
//     if (screens)
//         *screens = fxScreens;
//     if (largest)
//         *largest = fxLargest;
//     fxParticles = 0;
//     fxScreens = 0.0f;
//     fxLargest = 0.0f;
// }
