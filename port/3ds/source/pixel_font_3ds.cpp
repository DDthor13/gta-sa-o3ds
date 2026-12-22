#include "pixel_font_3ds.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
#include <3ds.h>
#include <stdio.h>
#include <rwcore.h>
#include "diag_hooks_3ds.h"
#include "render_hooks_3ds.h"
#endif

namespace {

struct TierSpec {
    float scaleX;
    uint8_t dstHeight;
    uint8_t fallbackCapTop;
    uint8_t fallbackCapHeight;
    uint8_t horizScale;
    // Whole-pixel width of every vertical stem in this tier.
    uint8_t stemWidth;
};

// Native 3DS 1x (400px/320px) and 2x-wide (800px) tier targets matching font1 proportions.
const TierSpec kTierSpecs[PORT_PIXEL_FONT_TIER_COUNT] = {
    {0.25f, 10, 2, 6, 1, 1},
    {0.30f, 12, 2, 7, 1, 2},
    {0.37f, 15, 3, 9, 1, 2},
    {0.50f, 10, 2, 6, 2, 3},
    {0.60f, 12, 2, 7, 2, 3},
    {0.74f, 15, 3, 9, 2, 4},
};

// Coverage at or below the first leaves a pixel empty.
// Coverage at or above the second makes the pixel solid.
const float BAKE_COVER_LO = 0.25f;
const float BAKE_COVER_HI = 0.75f;
// Largest disagreement between pixel quarters that still reads as one straight edge.
const float BAKE_EDGE_TOLERANCE = 0.10f;
// Rows every horizontal bar takes; the rows of a tier are too few for more.
const int BAKE_BAR_ROWS = 1;
// Alpha from which a baked pixel reads as part of a stroke, not as its soft edge.
const uint8_t BAKE_STROKE_ALPHA = 128u;
const int MAX_CELL_W = 24;
const int MAX_CELL_H = 18;

// The glyph mask holds FIT_SUB samples per texel of a 32 by 40 reference cell.
const int FIT_SUB = 4;
const int FIT_MASK_W = 32 * FIT_SUB;
const int FIT_MASK_H = 40 * FIT_SUB;
// Cell margins the tiers leave out, as the texture path insets its quads.
const int FIT_CROP_TOP = 2 * FIT_SUB;
const int FIT_CROP_BOTTOM = 38 * FIT_SUB;
const int FIT_CROP_LEFT = FIT_SUB / 2;
const int FIT_CROP_RIGHT = FIT_MASK_W - FIT_SUB / 2;
const int FIT_MAX_SRC_CELL_W = 64;
const int FIT_MAX_SRC_CELL_H = 80;
// Stroke thickness in mask units: the default and the range a measured one may take.
const int FIT_STROKE_DEFAULT = 22;
const int FIT_STROKE_MIN = 12;
const int FIT_STROKE_MAX = 36;
// Shortest flat run of an outline that counts as a stroke edge.
const int FIT_EDGE_MIN = 4;
// Two distances past an edge end where the outline is probed for a slope.
const int FIT_PROBE_AHEAD = 3;
const int FIT_PROBE_BEYOND = 10;
// Reach across an edge line within which the outline still belongs to it.
const int FIT_PROBE_REACH = 5;
// Largest sideways gap between the two edges of one stroke.
const int FIT_PAIR_GAP = 4;
// Edge distance under which two stroke pieces belong to one stem or bar.
const int FIT_MERGE_DISTANCE = 3;
// Reach above and below a zone line within which a bar edge snaps to it.
const int FIT_ZONE_OVERSHOOT = 5;
const int FIT_ZONE_UNDERSHOOT = 3;
// An isolated blob is a dot when neither side exceeds the other by this ratio.
const int FIT_DOT_ASPECT_TENTHS = 15;
const int FIT_MAX_FEATURES = 8;
const int FIT_MAX_EDGES = 64;
const int FIT_MAX_FOUND = 32;
const int FIT_MAX_KNOTS = 2 * FIT_MAX_FEATURES + 8;
const int FIT_MAX_REFS = FIT_MAX_FEATURES + 4;
const int FIT_MAX_ZONES = 4;
// Columns kept left of the cell origin for strokes that snap outwards.
const int FIT_CELL_PAD = 4;
const int FIT_CELL_COLS = MAX_CELL_W + 2 * FIT_CELL_PAD;
const int FIT_FAR = 1000;
const int FIT_NO_ANCHOR = -FIT_FAR;

// A stem or bar: its two edges along the fitted axis, in mask units.
struct FitFeature {
    int16_t lo;
    int16_t hi;
    // Extent across the fitted axis, used to tell stacked strokes from separate ones.
    int16_t spanLo;
    int16_t spanHi;
    int16_t weight;
    bool dot;
};

// A flat outline run where ink begins (rising) or ends along the fitted axis.
struct FitEdge {
    int16_t at;
    int16_t lo;
    int16_t hi;
    bool rising;
};

// A row every glyph shares: cap top, x-height top, baseline or descender bottom.
struct FitZone {
    int16_t src;
    bool top;
    uint8_t dst[PORT_PIXEL_FONT_TIER_COUNT];
};

struct FitKnot {
    int16_t src;
    int16_t dst;
    int8_t owner;
};

// Piecewise linear map of one axis from mask units to whole tier pixels.
struct FitMap {
    FitKnot knots[FIT_MAX_KNOTS];
    int knotCount;
    // Stroke centres and zone lines, which place the strokes still to be fitted.
    float refSrc[FIT_MAX_REFS];
    float refDst[FIT_MAX_REFS];
    int refCount;
    float origin;
    float scale;
};

// Scratch state of the glyph being fitted; allocated once for the whole bake.
struct FitWork {
    uint8_t mask[FIT_MASK_H * FIT_MASK_W];
    // The same mask stored by column, so either axis reads its lines in order.
    uint8_t columns[FIT_MASK_W * FIT_MASK_H];
    uint16_t sat[(FIT_MASK_H + 1) * (FIT_MASK_W + 1)];
    FitEdge edges[FIT_MAX_EDGES];
    FitFeature found[FIT_MAX_FOUND];
    FitFeature stems[FIT_MAX_FEATURES];
    FitFeature bars[FIT_MAX_FEATURES];
    int stemCount;
    int barCount;
    int minU;
    int maxU;
    int minV;
    int maxV;
    int satStride;
    uint8_t cell[MAX_CELL_H * FIT_CELL_COLS];
};

struct TierShelf {
    int x;
    int y;
};

PortPixelFontTier g_tiers[PORT_PIXEL_FONT_TIER_COUNT];
bool g_tiersReady = false;

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
RwTexture *g_pixelFontTexture = NULL;
uint8_t *g_sourceAlpha = NULL;
int g_sourceWidth = 0;
int g_sourceHeight = 0;

void FreeSourceAlpha()
{
    free(g_sourceAlpha);
    g_sourceAlpha = NULL;
    g_sourceWidth = 0;
    g_sourceHeight = 0;
}
#endif

int ClampInt(int v, int lo, int hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

int RoundInt(float v)
{
    return (int)floorf(v + 0.5f);
}

int AbsInt(int v)
{
    return v < 0 ? -v : v;
}

// Sample one glyph cell into the binary mask and its summed-area table.
// - a mask sample is set where the bilinear source alpha reaches one half
bool BuildGlyphMask(const uint8_t *srcAlpha, int srcWidth, int srcHeight, int slot, FitWork *work)
{
    const float cellW = (float)srcWidth / 16.0f;
    const float cellH = (float)srcHeight / 12.8f;
    const float cellX0 = (float)(slot & 15) * cellW;
    const float cellY0 = (float)(slot >> 4) * cellH;
    const int tx0 = ClampInt((int)ceilf(cellX0 - 0.001f), 0, srcWidth - 1);
    const int tx1 = ClampInt((int)floorf(cellX0 + cellW + 0.001f) - 1, tx0, srcWidth - 1);
    const int ty0 = ClampInt((int)ceilf(cellY0 - 0.001f), 0, srcHeight - 1);
    const int ty1 = ClampInt((int)floorf(cellY0 + cellH + 0.001f) - 1, ty0, srcHeight - 1);
    const int cols = tx1 - tx0 + 1;
    const int rows = ty1 - ty0 + 1;

    work->minU = FIT_MASK_W;
    work->maxU = -1;
    work->minV = FIT_MASK_H;
    work->maxV = -1;
    work->satStride = 0;
    if (cols > FIT_MAX_SRC_CELL_W || rows > FIT_MAX_SRC_CELL_H)
        return false;

    // Only rows and columns with a texel at half alpha can set a sample.
    bool rowInk[FIT_MAX_SRC_CELL_H];
    int inkX0 = cols;
    int inkX1 = -1;
    for (int y = 0; y < rows; y++) {
        const uint8_t *srcRow = srcAlpha + (size_t)(ty0 + y) * (size_t)srcWidth + (size_t)tx0;
        int first = 0;
        while (first < cols && srcRow[first] < 128u)
            first++;
        rowInk[y] = first < cols;
        if (!rowInk[y])
            continue;
        int last = cols - 1;
        while (srcRow[last] < 128u)
            last--;
        if (first < inkX0)
            inkX0 = first;
        if (last > inkX1)
            inkX1 = last;
    }
    if (inkX1 < 0)
        return false;

    uint8_t texA[FIT_MASK_W];
    uint8_t texB[FIT_MASK_W];
    uint16_t texWeight[FIT_MASK_W];
    for (int i = 0; i < FIT_MASK_W; i++) {
        const float fx = cellX0 + ((float)i + 0.5f) * cellW / (float)FIT_MASK_W - 0.5f;
        const int x0 = (int)floorf(fx);
        texA[i] = (uint8_t)(ClampInt(x0, tx0, tx1) - tx0);
        texB[i] = (uint8_t)(ClampInt(x0 + 1, tx0, tx1) - tx0);
        texWeight[i] = (uint16_t)ClampInt(RoundInt((fx - (float)x0) * 256.0f), 0, 256);
    }

    int sampleLo = FIT_CROP_LEFT;
    while (sampleLo < FIT_CROP_RIGHT && (int)texB[sampleLo] < inkX0)
        sampleLo++;
    int sampleHi = FIT_CROP_RIGHT;
    while (sampleHi > sampleLo && (int)texA[sampleHi - 1] > inkX1)
        sampleHi--;

    memset(work->mask, 0, sizeof(work->mask));
    memset(work->columns, 0, sizeof(work->columns));
    uint16_t blended[FIT_MAX_SRC_CELL_W];
    for (int j = FIT_CROP_TOP; j < FIT_CROP_BOTTOM; j++) {
        const float fy = cellY0 + ((float)j + 0.5f) * cellH / (float)FIT_MASK_H - 0.5f;
        const int y0 = (int)floorf(fy);
        const int ya = ClampInt(y0, ty0, ty1);
        const int yb = ClampInt(y0 + 1, ty0, ty1);
        if (!rowInk[ya - ty0] && !rowInk[yb - ty0])
            continue;
        const int wy = ClampInt(RoundInt((fy - (float)y0) * 256.0f), 0, 256);
        const uint8_t *rowA = srcAlpha + (size_t)ya * (size_t)srcWidth + (size_t)tx0;
        const uint8_t *rowB = srcAlpha + (size_t)yb * (size_t)srcWidth + (size_t)tx0;
        for (int x = 0; x < cols; x++)
            blended[x] = (uint16_t)((int)rowA[x] * (256 - wy) + (int)rowB[x] * wy);

        uint8_t *maskRow = work->mask + j * FIT_MASK_W;
        for (int i = sampleLo; i < sampleHi; i++) {
            const int wx = (int)texWeight[i];
            const int v = (int)blended[texA[i]] * (256 - wx) + (int)blended[texB[i]] * wx;
            if (v < (128 << 16))
                continue;
            maskRow[i] = 1u;
            work->columns[i * FIT_MASK_H + j] = 1u;
            if (i < work->minU)
                work->minU = i;
            if (i > work->maxU)
                work->maxU = i;
            if (j < work->minV)
                work->minV = j;
            work->maxV = j;
        }
    }
    if (work->maxU < work->minU)
        return false;

    const int boxW = work->maxU - work->minU + 1;
    const int boxH = work->maxV - work->minV + 1;
    const int stride = boxW + 1;
    work->satStride = stride;
    memset(work->sat, 0, sizeof(uint16_t) * (size_t)stride);
    for (int y = 0; y < boxH; y++) {
        const uint8_t *maskRow = work->mask + (work->minV + y) * FIT_MASK_W + work->minU;
        const uint16_t *above = work->sat + y * stride;
        uint16_t *below = work->sat + (y + 1) * stride;
        int rowSum = 0;
        below[0] = 0u;
        for (int x = 0; x < boxW; x++) {
            rowSum += maskRow[x];
            below[x + 1] = (uint16_t)((int)above[x + 1] + rowSum);
        }
    }
    return true;
}

// Count the set mask samples inside a rectangle given in mask units.
int MaskArea(const FitWork *work, int u0, int v0, int u1, int v1)
{
    u0 = ClampInt(u0, work->minU, work->maxU + 1) - work->minU;
    u1 = ClampInt(u1, work->minU, work->maxU + 1) - work->minU;
    v0 = ClampInt(v0, work->minV, work->maxV + 1) - work->minV;
    v1 = ClampInt(v1, work->minV, work->maxV + 1) - work->minV;
    if (u1 <= u0 || v1 <= v0)
        return 0;
    const uint16_t *top = work->sat + v0 * work->satStride;
    const uint16_t *bottom = work->sat + v1 * work->satStride;
    return (int)bottom[u1] - (int)bottom[u0] - (int)top[u1] + (int)top[u0];
}

// Share of a mask rectangle that is set, from 0 to 1.
float MaskCover(const FitWork *work, int u0, int v0, int u1, int v1)
{
    if (u1 <= u0 || v1 <= v0)
        return 0.0f;
    return (float)MaskArea(work, u0, v0, u1, v1) / (float)((u1 - u0) * (v1 - v0));
}

bool FeaturesOverlap(const FitFeature &a, const FitFeature &b, int margin)
{
    return (int)a.lo - margin < (int)b.hi && (int)b.lo - margin < (int)a.hi;
}

bool FeaturesShareSpan(const FitFeature &a, const FitFeature &b)
{
    return a.spanLo < b.spanHi && b.spanLo < a.spanHi;
}

// Mask access along either axis: a line of the fitted axis, a position across it.
struct FitAxis {
    const uint8_t *mask;
    int lineStride;
    int lineLo;
    int lineHi;
    int posLo;
    int posHi;
};

bool AxisInk(const FitAxis &axis, int line, int pos)
{
    if (line < axis.lineLo || line > axis.lineHi || pos < axis.posLo || pos > axis.posHi)
        return false;
    return axis.mask[line * axis.lineStride + pos] != 0u;
}

// Signed distance from an edge line to the outline at a position beside it.
// - FIT_FAR when no outline of the same kind lies within reach
int ProbeEdge(const FitAxis &axis, int at, int pos, bool rising)
{
    if (pos < axis.posLo || pos > axis.posHi)
        return FIT_FAR;
    int nearest = FIT_FAR;
    for (int line = at - 1 - FIT_PROBE_REACH; line <= at + 1 + FIT_PROBE_REACH; line++) {
        const bool here = AxisInk(axis, line, pos);
        const bool before = AxisInk(axis, line - 1, pos);
        if (here == before || here != rising)
            continue;
        if (AbsInt(line - at) < AbsInt(nearest))
            nearest = line - at;
    }
    return nearest;
}

// Tell which way the outline slopes away from one end of a flat run.
// - a tip or a notch turns back a little further on and counts as level
int ProbeSlope(const FitAxis &axis, int at, int from, int direction, bool rising)
{
    const int near = ProbeEdge(axis, at, from + direction * FIT_PROBE_AHEAD, rising);
    if (near == FIT_FAR)
        return 0;
    const int far = ProbeEdge(axis, at, from + direction * FIT_PROBE_BEYOND, rising);
    // A shallow slope shows only further on.
    if (AbsInt(near) <= 1)
        return far == FIT_FAR || AbsInt(far) <= 1 ? 0 : (far < 0 ? -1 : 1);
    if (far != FIT_FAR && (AbsInt(far) <= 1 || (far < 0) != (near < 0)))
        return 0;
    return near < 0 ? -1 : 1;
}

// Follow the outline from both ends of an edge to a round tip.
// - a counter corner keeps climbing and a crossing stroke jumps: both leave the edge alone
int EdgeTip(const FitAxis &axis, const FitEdge &edge)
{
    const int out = edge.rising ? -1 : 1;
    int best = edge.at;
    for (int side = -1; side <= 1; side += 2) {
        int cur = edge.at;
        bool turned = false;
        const int first = side < 0 ? (int)edge.lo : (int)edge.hi - 1;
        for (int pos = first; pos >= axis.posLo && pos <= axis.posHi; pos += side) {
            int inner = edge.rising ? cur : cur - 1;
            if (!AxisInk(axis, inner, pos)) {
                turned = true;
                break;
            }
            int steps = 0;
            while (steps <= FIT_PROBE_AHEAD && AxisInk(axis, inner + out, pos)) {
                inner += out;
                cur += out;
                steps++;
            }
            if (steps > FIT_PROBE_AHEAD || AbsInt(cur - (int)edge.at) > FIT_PROBE_REACH)
                break;
        }
        if (turned && (cur - best) * out > 0)
            best = cur;
    }
    return best;
}

uint32_t LoadWord(const uint8_t *bytes)
{
    uint32_t word;
    memcpy(&word, bytes, sizeof(word));
    return word;
}

// Collect the flat runs of the outline across one axis.
// - a run may wander one line either way, so a bowl extreme counts as flat
// - a run whose ends slope opposite ways belongs to a diagonal and is dropped
int DetectEdges(const FitAxis &axis, FitEdge *edges)
{
    const int width = axis.posHi - axis.posLo + 1;
    // Exact transitions of three neighbouring lines: bit 0 rising, bit 1 falling.
    uint8_t exact[3][FIT_MASK_H];
    unsigned kinds[3] = {0u, 0u, 0u};
    memset(exact, 0, sizeof(exact));
    int count = 0;
    for (int at = axis.lineLo - 1; at <= axis.lineHi + 1; at++) {
        // Four positions at a time; the cropped margins keep every read on empty samples.
        uint8_t *incoming = exact[(at + 1 + 3) % 3];
        const uint8_t *before = axis.mask + at * axis.lineStride + axis.posLo;
        const uint8_t *here = before + axis.lineStride;
        uint32_t seen = 0u;
        for (int k = 0; k < width; k += 4) {
            const uint32_t a = LoadWord(before + k);
            const uint32_t b = LoadWord(here + k);
            const uint32_t both = (b & ~a) | ((a & ~b) << 1);
            memcpy(incoming + k, &both, sizeof(both));
            seen |= both;
        }
        kinds[(at + 1 + 3) % 3] = (unsigned)((seen | (seen >> 8) | (seen >> 16) | (seen >> 24)) & 3u);
        if (at < axis.lineLo)
            continue;
        const uint8_t *below = exact[(at - 1 + 3) % 3];
        const uint8_t *level = exact[(at + 3) % 3];
        const uint8_t *above = exact[(at + 1 + 3) % 3];
        for (int kind = 1; kind <= 2; kind++) {
            if (((kinds[0] | kinds[1] | kinds[2]) & (unsigned)kind) == 0u)
                continue;
            const uint32_t kindWord = (uint32_t)kind * 0x01010101u;
            int start = -1;
            int onBelow = 0, onLevel = 0, onAbove = 0;
            for (int k = 0; k <= width; k++) {
                // Most positions hold no transition: skip them four at a time.
                while (start < 0 && k + 4 <= width &&
                       ((LoadWord(below + k) | LoadWord(level + k) | LoadWord(above + k)) & kindWord) == 0u)
                    k += 4;
                const bool inRun = k < width && ((below[k] | level[k] | above[k]) & kind) != 0;
                if (inRun) {
                    if (start < 0) {
                        start = k;
                        onBelow = onLevel = onAbove = 0;
                    }
                    onBelow += (below[k] & kind) ? 1 : 0;
                    onLevel += (level[k] & kind) ? 1 : 0;
                    onAbove += (above[k] & kind) ? 1 : 0;
                    continue;
                }
                if (start < 0)
                    continue;
                const int runLo = axis.posLo + start;
                const int runHi = axis.posLo + k;
                start = -1;
                // Of the overlapping runs of neighbouring lines keep the fullest one.
                if (runHi - runLo < FIT_EDGE_MIN || onLevel < onBelow || onLevel <= onAbove ||
                    count >= FIT_MAX_EDGES)
                    continue;
                const bool rising = kind == 1;
                const int left = ProbeSlope(axis, at, runLo - 1, -1, rising);
                const int right = ProbeSlope(axis, at, runHi, 1, rising);
                if (left * right < 0)
                    continue;
                FitEdge &edge = edges[count++];
                edge.at = (int16_t)at;
                edge.lo = (int16_t)runLo;
                edge.hi = (int16_t)runHi;
                edge.rising = rising;
            }
        }
    }
    return count;
}

// Measure how far two lines of a stroke both hold ink around a position.
// - a slanted stroke shifts between its two sides and shares little
int SharedExtent(const FitAxis &axis, int lineA, int lineB, int start)
{
    if (!AxisInk(axis, lineA, start) || !AxisInk(axis, lineB, start))
        return 0;
    int first = start;
    while (AxisInk(axis, lineA, first - 1) && AxisInk(axis, lineB, first - 1))
        first--;
    int last = start + 1;
    while (AxisInk(axis, lineA, last) && AxisInk(axis, lineB, last))
        last++;
    return last - first;
}

// Grow a box until no ink touches its border or it passes the size limit.
// - returns true for an isolated blob no larger than the limit either way
bool GrowBlob(const FitWork *work, int limit, int *u0, int *v0, int *u1, int *v1)
{
    for (;;) {
        if (*u1 - *u0 > limit || *v1 - *v0 > limit)
            return false;
        bool grown = false;
        if (MaskArea(work, *u0 - 1, *v0, *u0, *v1) > 0) {
            (*u0)--;
            grown = true;
        }
        if (MaskArea(work, *u1, *v0, *u1 + 1, *v1) > 0) {
            (*u1)++;
            grown = true;
        }
        if (MaskArea(work, *u0, *v0 - 1, *u1, *v0) > 0) {
            (*v0)--;
            grown = true;
        }
        if (MaskArea(work, *u0, *v1, *u1, *v1 + 1) > 0) {
            (*v1)++;
            grown = true;
        }
        if (!grown)
            return true;
    }
}

// Find the stems or bars of the mask along one axis, heaviest first.
// - alongRows fits rows and finds horizontal bars; otherwise columns and vertical stems
// - a stroke is a rising and a falling edge with solid ink between
// - a dot is an isolated blob and may be thicker than a stroke
int DetectFeatures(FitWork *work, bool alongRows, int stroke, FitFeature *out)
{
    FitAxis axis;
    axis.mask = alongRows ? work->mask : work->columns;
    axis.lineStride = alongRows ? FIT_MASK_W : FIT_MASK_H;
    axis.lineLo = alongRows ? work->minV : work->minU;
    axis.lineHi = alongRows ? work->maxV : work->maxU;
    axis.posLo = alongRows ? work->minU : work->minV;
    axis.posHi = alongRows ? work->maxU : work->maxV;
    const int thinnest = stroke / 2;
    const int thickest = stroke + stroke / 2;
    const int thickestDot = 2 * stroke;

    FitEdge *edges = work->edges;
    const int edgeCount = DetectEdges(axis, edges);
    FitFeature *found = work->found;
    int foundCount = 0;
    for (int r = 0; r < edgeCount; r++) {
        const FitEdge &rise = edges[r];
        if (!rise.rising)
            continue;
        for (int f = 0; f < edgeCount && foundCount < FIT_MAX_FOUND; f++) {
            const FitEdge &fall = edges[f];
            const int thickness = (int)fall.at - (int)rise.at;
            if (fall.rising || thickness < thinnest || thickness > thickestDot)
                continue;
            int lo = rise.lo > fall.lo ? rise.lo : fall.lo;
            int hi = rise.hi < fall.hi ? rise.hi : fall.hi;
            if (lo - hi > FIT_PAIR_GAP)
                continue;
            if (hi <= lo) {
                const int swap = lo + 1;
                lo = hi - 1;
                hi = swap;
            }
            // The ink between the edges is solid, their wandering lines aside.
            const int coreLo = (int)rise.at + 2;
            const int coreHi = (int)fall.at - 2;
            const int area = alongRows ? MaskArea(work, lo, coreLo, hi, coreHi)
                                       : MaskArea(work, coreLo, lo, coreHi, hi);
            if (area * 10 < (hi - lo) * (coreHi - coreLo) * 9)
                continue;

            // A dot is an isolated blob about as long as it is thick.
            // - round or square, so it fills most of its box, unlike a comma
            int boxLo = lo, boxHi = hi, edgeLo = rise.at, edgeHi = fall.at;
            const bool blob = hi - lo <= thickestDot &&
                              (alongRows ? GrowBlob(work, thickestDot, &boxLo, &edgeLo, &boxHi, &edgeHi)
                                         : GrowBlob(work, thickestDot, &edgeLo, &boxLo, &edgeHi, &boxHi));
            const int boxArea = (boxHi - boxLo) * (edgeHi - edgeLo);
            const int boxInk = alongRows ? MaskArea(work, boxLo, edgeLo, boxHi, edgeHi)
                                         : MaskArea(work, edgeLo, boxLo, edgeHi, boxHi);
            const bool dot = blob && (boxHi - boxLo) * 10 < (edgeHi - edgeLo) * FIT_DOT_ASPECT_TENTHS &&
                             (edgeHi - edgeLo) * 10 < (boxHi - boxLo) * FIT_DOT_ASPECT_TENTHS &&
                             boxInk * 10 >= boxArea * 7;
            if (!dot) {
                // Any other stroke is no thicker than a stem and runs straight across.
                if (thickness > thickest ||
                    SharedExtent(axis, (int)rise.at + 2, (int)fall.at - 3, (lo + hi) / 2) * 3 < thickness * 2)
                    continue;
                boxLo = lo;
                boxHi = hi;
                edgeLo = EdgeTip(axis, rise);
                edgeHi = EdgeTip(axis, fall);
            }
            FitFeature &feature = found[foundCount++];
            feature.lo = (int16_t)edgeLo;
            feature.hi = (int16_t)edgeHi;
            feature.spanLo = (int16_t)boxLo;
            feature.spanHi = (int16_t)boxHi;
            feature.weight = (int16_t)(((int)rise.hi - (int)rise.lo) + ((int)fall.hi - (int)fall.lo));
            feature.dot = dot;
        }
    }

    // Join the pieces of one stroke that a crossing stroke or a taper separates.
    for (int a = 0; a < foundCount; a++) {
        if (found[a].weight == 0)
            continue;
        for (int b = a + 1; b < foundCount; b++) {
            if (found[b].weight == 0 || AbsInt((int)found[a].lo - (int)found[b].lo) > FIT_MERGE_DISTANCE ||
                AbsInt((int)found[a].hi - (int)found[b].hi) > FIT_MERGE_DISTANCE)
                continue;
            const int wa = (int)found[a].weight;
            const int wb = (int)found[b].weight;
            found[a].lo = (int16_t)(((int)found[a].lo * wa + (int)found[b].lo * wb + (wa + wb) / 2) / (wa + wb));
            found[a].hi = (int16_t)(((int)found[a].hi * wa + (int)found[b].hi * wb + (wa + wb) / 2) / (wa + wb));
            if (found[b].spanLo < found[a].spanLo)
                found[a].spanLo = found[b].spanLo;
            if (found[b].spanHi > found[a].spanHi)
                found[a].spanHi = found[b].spanHi;
            found[a].weight = (int16_t)(wa + wb);
            found[a].dot = found[a].dot && found[b].dot;
            found[b].weight = 0;
        }
    }

    // Keep the heaviest strokes and drop any that overlaps a heavier one.
    int count = 0;
    for (;;) {
        int best = -1;
        for (int a = 0; a < foundCount; a++) {
            if (found[a].weight > 0 && (best < 0 || found[a].weight > found[best].weight))
                best = a;
        }
        if (best < 0 || count >= FIT_MAX_FEATURES)
            break;
        const FitFeature feature = found[best];
        found[best].weight = 0;
        bool overlaps = false;
        for (int k = 0; k < count; k++) {
            if (FeaturesOverlap(out[k], feature, 1)) {
                overlaps = true;
                break;
            }
        }
        if (!overlaps)
            out[count++] = feature;
    }
    return count;
}

float MapRef(const FitMap *map, float src)
{
    const int n = map->refCount;
    if (n == 0)
        return (src - map->origin) * map->scale;
    if (src <= map->refSrc[0])
        return map->refDst[0] + (src - map->refSrc[0]) * map->scale;
    if (src >= map->refSrc[n - 1])
        return map->refDst[n - 1] + (src - map->refSrc[n - 1]) * map->scale;
    int k = 0;
    while (k + 2 < n && src >= map->refSrc[k + 1])
        k++;
    const float span = map->refSrc[k + 1] - map->refSrc[k];
    const float t = span > 0.0f ? (src - map->refSrc[k]) / span : 0.0f;
    return map->refDst[k] + t * (map->refDst[k + 1] - map->refDst[k]);
}

void MapAddRef(FitMap *map, float src, float dst)
{
    if (map->refCount >= FIT_MAX_REFS)
        return;
    int at = 0;
    while (at < map->refCount && map->refSrc[at] < src)
        at++;
    if (at < map->refCount && map->refSrc[at] == src) {
        map->refDst[at] = dst;
        return;
    }
    for (int k = map->refCount; k > at; k--) {
        map->refSrc[k] = map->refSrc[k - 1];
        map->refDst[k] = map->refDst[k - 1];
    }
    map->refSrc[at] = src;
    map->refDst[at] = dst;
    map->refCount++;
}

void MapRemoveKnot(FitMap *map, int at)
{
    for (int k = at; k + 1 < map->knotCount; k++)
        map->knots[k] = map->knots[k + 1];
    map->knotCount--;
}

// Insert a knot when it keeps both source and target strictly increasing.
bool MapAddKnot(FitMap *map, int src, int dst, int owner)
{
    if (map->knotCount >= FIT_MAX_KNOTS)
        return false;
    int at = 0;
    while (at < map->knotCount && (int)map->knots[at].src < src)
        at++;
    if (at < map->knotCount && ((int)map->knots[at].src == src || (int)map->knots[at].dst <= dst))
        return false;
    if (at > 0 && (int)map->knots[at - 1].dst >= dst)
        return false;
    for (int k = map->knotCount; k > at; k--)
        map->knots[k] = map->knots[k - 1];
    map->knots[at].src = (int16_t)src;
    map->knots[at].dst = (int16_t)dst;
    map->knots[at].owner = (int8_t)owner;
    map->knotCount++;
    return true;
}

// Map a source position through the knots; beyond them the tier scale applies.
float MapForward(const FitMap *map, float src)
{
    const int n = map->knotCount;
    if (n == 0)
        return (src - map->origin) * map->scale;
    if (src <= (float)map->knots[0].src)
        return (float)map->knots[0].dst + (src - (float)map->knots[0].src) * map->scale;
    if (src >= (float)map->knots[n - 1].src)
        return (float)map->knots[n - 1].dst + (src - (float)map->knots[n - 1].src) * map->scale;
    int k = 0;
    while (k + 2 < n && src >= (float)map->knots[k + 1].src)
        k++;
    const float t = (src - (float)map->knots[k].src) / (float)(map->knots[k + 1].src - map->knots[k].src);
    return (float)map->knots[k].dst + t * (float)(map->knots[k + 1].dst - map->knots[k].dst);
}

// Source position of a whole target pixel boundary.
float MapInverse(const FitMap *map, int dst)
{
    const int n = map->knotCount;
    if (n == 0)
        return map->origin + (float)dst / map->scale;
    if (dst <= (int)map->knots[0].dst)
        return (float)map->knots[0].src - (float)((int)map->knots[0].dst - dst) / map->scale;
    if (dst >= (int)map->knots[n - 1].dst)
        return (float)map->knots[n - 1].src + (float)(dst - (int)map->knots[n - 1].dst) / map->scale;
    int k = 0;
    while (k + 2 < n && dst >= (int)map->knots[k + 1].dst)
        k++;
    const float t = (float)(dst - (int)map->knots[k].dst) / (float)(map->knots[k + 1].dst - map->knots[k].dst);
    return (float)map->knots[k].src + t * (float)(map->knots[k + 1].src - map->knots[k].src);
}

// Snap one stroke onto whole pixels with the given thickness.
// - anchor fixes its low edge; without one the stroke centre is rounded
// - a stacked neighbour keeps one clear pixel, any other neighbour may touch
void MapPlaceFeature(FitMap *map, const FitFeature *features, int index, int thickness, int anchor)
{
    const FitFeature &feature = features[index];
    for (int k = map->knotCount - 1; k >= 0; k--) {
        const FitKnot &knot = map->knots[k];
        if (knot.src < feature.lo || knot.src > feature.hi)
            continue;
        if (knot.owner >= 0)
            return;
        MapRemoveKnot(map, k);
    }

    int lower = -FIT_FAR;
    int upper = FIT_FAR;
    for (int k = 0; k < map->knotCount; k++) {
        const FitKnot &knot = map->knots[k];
        const bool stacked = knot.owner >= 0 && FeaturesShareSpan(features[knot.owner], feature);
        if (knot.src < feature.lo) {
            const int bound = (int)knot.dst + (stacked ? 1 : 0);
            if (bound > lower)
                lower = bound;
        } else {
            const int bound = (int)knot.dst - (stacked ? 1 : 0) - thickness;
            if (bound < upper)
                upper = bound;
        }
    }
    if (lower > upper)
        return;

    const float centre = ((float)feature.lo + (float)feature.hi) * 0.5f;
    int dst = anchor;
    if (anchor == FIT_NO_ANCHOR)
        dst = ClampInt(RoundInt(MapRef(map, centre) - (float)thickness * 0.5f), lower, upper);
    else if (dst < lower || dst > upper)
        return;
    if (!MapAddKnot(map, feature.lo, dst, index) || !MapAddKnot(map, feature.hi, dst + thickness, index))
        return;
    MapAddRef(map, centre, (float)dst + (float)thickness * 0.5f);
}

// Add a knot where the ink reaches a whole pixel past the outer knot.
void MapAddExtent(FitMap *map, int src, bool low)
{
    if (map->knotCount == 0)
        return;
    const FitKnot &outer = low ? map->knots[0] : map->knots[map->knotCount - 1];
    const int reach = low ? (int)outer.src - src : src - (int)outer.src;
    const int pixels = RoundInt((float)reach * map->scale);
    if (reach < 2 || pixels < 1)
        return;
    MapAddKnot(map, src, low ? (int)outer.dst - pixels : (int)outer.dst + pixels, -1);
}

// Fit the vertical stems of a glyph onto whole columns of one tier.
void FitColumns(const FitWork *work, const TierSpec &spec, FitMap *map)
{
    map->knotCount = 0;
    map->refCount = 0;
    map->origin = 0.0f;
    map->scale = spec.scaleX / (float)FIT_SUB;

    // Fit the main stems left to right, then the lighter ones between them.
    int heaviest = 0;
    for (int k = 0; k < work->stemCount; k++) {
        if ((int)work->stems[k].weight > heaviest)
            heaviest = (int)work->stems[k].weight;
    }
    for (int pass = 0; pass < 2; pass++) {
        int last = -1;
        for (;;) {
            int next = -1;
            for (int k = 0; k < work->stemCount; k++) {
                const FitFeature &stem = work->stems[k];
                const bool main = (int)stem.weight * 2 >= heaviest;
                if (main != (pass == 0) || (int)stem.lo <= last)
                    continue;
                if (next < 0 || stem.lo < work->stems[next].lo)
                    next = k;
            }
            if (next < 0)
                break;
            last = (int)work->stems[next].lo;
            const FitFeature &stem = work->stems[next];
            int width = (int)spec.stemWidth;
            // A dot keeps its own rounded width when that is the wider.
            if (stem.dot) {
                const int natural = RoundInt((float)((int)stem.hi - (int)stem.lo) * map->scale);
                if (natural > width)
                    width = natural;
            }
            MapPlaceFeature(map, work->stems, next, width, FIT_NO_ANCHOR);
        }
    }

    const int inkLo = work->minU;
    const int inkHi = work->maxU + 1;
    if (map->knotCount == 0) {
        int width = RoundInt((float)(inkHi - inkLo) * map->scale);
        if (width < 1)
            width = 1;
        MapAddKnot(map, inkLo, 0, -1);
        MapAddKnot(map, inkHi, width, -1);
    } else {
        MapAddExtent(map, inkLo, true);
        MapAddExtent(map, inkHi, false);
    }

    // Start the ink on the whole column its left bearing reaches, never later.
    const int start = (int)floorf(((float)map->knots[0].src - map->origin) * map->scale);
    const int shift = start - (int)map->knots[0].dst;
    for (int k = 0; k < map->knotCount; k++)
        map->knots[k].dst = (int16_t)((int)map->knots[k].dst + shift);
}

// Fit the horizontal bars of a glyph onto whole rows between the shared zones.
// - a bar that finds no room stays unfitted and is drawn by coverage
void FitRows(const FitWork *work, const TierSpec &spec, const FitZone *zones, int zoneCount, int tier, FitMap *map)
{
    const int thickness = BAKE_BAR_ROWS;
    map->knotCount = 0;
    map->refCount = 0;
    map->origin = (float)FIT_CROP_TOP;
    map->scale = (float)spec.dstHeight / (float)(FIT_CROP_BOTTOM - FIT_CROP_TOP);
    for (int z = 0; z < zoneCount; z++)
        MapAddRef(map, (float)zones[z].src, (float)zones[z].dst[tier]);

    bool tried[FIT_MAX_FEATURES];
    int dotRows[FIT_MAX_FEATURES];
    for (int k = 0; k < work->barCount; k++) {
        const FitFeature &bar = work->bars[k];
        // A square dot is as tall as its fitted width.
        // A taller tick keeps its own rounded height instead.
        const int across = (int)bar.spanHi - (int)bar.spanLo;
        const int along = (int)bar.hi - (int)bar.lo;
        int natural = RoundInt((float)along * map->scale);
        if (AbsInt(across - along) * 5 <= along) {
            natural = RoundInt((float)across * spec.scaleX / (float)FIT_SUB);
            if (natural < (int)spec.stemWidth)
                natural = (int)spec.stemWidth;
            natural = (natural + (int)spec.horizScale / 2) / (int)spec.horizScale;
        }
        dotRows[k] = bar.dot && natural > thickness ? natural : thickness;
        tried[k] = false;
        for (int z = 0; z < zoneCount; z++) {
            const FitZone &zone = zones[z];
            const int edge = zone.top ? (int)bar.lo : (int)bar.hi;
            const int above = (int)zone.src - edge;
            const int reachUp = zone.top ? FIT_ZONE_OVERSHOOT : FIT_ZONE_UNDERSHOOT;
            const int reachDown = zone.top ? FIT_ZONE_UNDERSHOOT : FIT_ZONE_OVERSHOOT;
            if (above > reachUp || -above > reachDown)
                continue;
            int rows = thickness;
            if (bar.dot && natural > rows) {
                // Ink past the dot before the next zone needs one clear row.
                const int beyond = zone.top ? z + 1 : z - 1;
                int room = natural;
                if (beyond >= 0 && beyond < zoneCount) {
                    const int from = zone.top ? (int)bar.hi : (int)zones[beyond].src;
                    const int to = zone.top ? (int)zones[beyond].src : (int)bar.lo;
                    if (MaskArea(work, 0, from + 1, FIT_MASK_W, to + FIT_ZONE_OVERSHOOT) > 0)
                        room = AbsInt((int)zones[beyond].dst[tier] - (int)zone.dst[tier]) - 1;
                }
                rows = natural < room ? natural : room;
                if (rows < thickness)
                    rows = thickness;
            }
            const int anchor = zone.top ? (int)zone.dst[tier] : (int)zone.dst[tier] - rows;
            MapPlaceFeature(map, work->bars, k, rows, anchor);
            tried[k] = true;
            break;
        }
    }
    for (int k = 0; k < work->barCount; k++) {
        if (!tried[k])
            MapPlaceFeature(map, work->bars, k, dotRows[k], FIT_NO_ANCHOR);
    }
    for (int z = 0; z < zoneCount; z++)
        MapAddKnot(map, (int)zones[z].src, (int)zones[z].dst[tier], -1);
    if (map->knotCount == 0) {
        const int inkLo = work->minV;
        const int inkHi = work->maxV + 1;
        const int dst = RoundInt(((float)inkLo - map->origin) * map->scale);
        int height = RoundInt((float)(inkHi - inkLo) * map->scale);
        if (height < 1)
            height = 1;
        MapAddKnot(map, inkLo, dst, -1);
        MapAddKnot(map, inkHi, dst + height, -1);
    }
}

// Round a pixel that one straight edge crosses to empty or solid.
// - the pixel quarters agree along a straight edge and differ across it
float SnapStraightEdge(const FitWork *work, int u0, int v0, int u1, int v1, float cover)
{
    if (u1 - u0 < 2 || v1 - v0 < 2)
        return cover;
    const int um = (u0 + u1) / 2;
    const int vm = (v0 + v1) / 2;
    const float q00 = MaskCover(work, u0, v0, um, vm);
    const float q10 = MaskCover(work, um, v0, u1, vm);
    const float q01 = MaskCover(work, u0, vm, um, v1);
    const float q11 = MaskCover(work, um, vm, u1, v1);
    const float tol = BAKE_EDGE_TOLERANCE;
    bool straight = false;
    if (fabsf(q00 - q01) <= tol && fabsf(q10 - q11) <= tol) {
        const float left = (q00 + q01) * 0.5f;
        const float right = (q10 + q11) * 0.5f;
        const float low = left < right ? left : right;
        const float high = left < right ? right : left;
        straight = low <= tol || high >= 1.0f - tol;
    }
    if (!straight && fabsf(q00 - q10) <= tol && fabsf(q01 - q11) <= tol) {
        const float top = (q00 + q10) * 0.5f;
        const float bottom = (q01 + q11) * 0.5f;
        const float low = top < bottom ? top : bottom;
        const float high = top < bottom ? bottom : top;
        straight = low <= tol || high >= 1.0f - tol;
    }
    if (!straight)
        return cover;
    return cover >= 0.5f ? 1.0f : 0.0f;
}

// Render the fitted glyph into the work cell and return its pixel bounds.
// - column FIT_CELL_PAD of the cell is the glyph origin
bool RenderFittedGlyph(FitWork *work, const FitMap *columns, const FitMap *rows, int dstH, int *minX, int *maxX,
                       int *minY, int *maxY, int *strokeMaxX)
{
    int edgeU[FIT_CELL_COLS + 1];
    int edgeV[MAX_CELL_H + 1];
    const int x0 = ClampInt((int)floorf(MapForward(columns, (float)work->minU)), -FIT_CELL_PAD,
                            FIT_CELL_COLS - FIT_CELL_PAD - 1);
    const int x1 = ClampInt((int)ceilf(MapForward(columns, (float)(work->maxU + 1))), x0 + 1,
                            FIT_CELL_COLS - FIT_CELL_PAD);
    const int y0 = ClampInt((int)floorf(MapForward(rows, (float)work->minV)), 0, dstH - 1);
    const int y1 = ClampInt((int)ceilf(MapForward(rows, (float)(work->maxV + 1))), y0 + 1, dstH);
    for (int x = x0; x <= x1; x++)
        edgeU[x - x0] = ClampInt(RoundInt(MapInverse(columns, x)), 0, FIT_MASK_W);
    for (int y = y0; y <= y1; y++)
        edgeV[y - y0] = ClampInt(RoundInt(MapInverse(rows, y)), 0, FIT_MASK_H);

    *minX = FIT_CELL_COLS;
    *maxX = -1;
    *minY = dstH;
    *maxY = -1;
    *strokeMaxX = -1;
    memset(work->cell, 0, sizeof(work->cell));
    for (int y = y0; y < y1; y++) {
        const int v0 = edgeV[y - y0];
        const int v1 = edgeV[y - y0 + 1];
        uint8_t *cellRow = work->cell + y * FIT_CELL_COLS + FIT_CELL_PAD;
        for (int x = x0; x < x1; x++) {
            const int u0 = edgeU[x - x0];
            const int u1 = edgeU[x - x0 + 1];
            float cover = MaskCover(work, u0, v0, u1, v1);
            if (cover > BAKE_COVER_LO && cover < BAKE_COVER_HI)
                cover = SnapStraightEdge(work, u0, v0, u1, v1, cover);
            if (cover <= BAKE_COVER_LO)
                continue;
            int alpha = 255;
            if (cover < BAKE_COVER_HI)
                alpha = ClampInt(RoundInt((cover - BAKE_COVER_LO) / (BAKE_COVER_HI - BAKE_COVER_LO) * 255.0f), 1, 255);
            cellRow[x] = (uint8_t)alpha;
            const int cx = x + FIT_CELL_PAD;
            if (alpha >= (int)BAKE_STROKE_ALPHA && cx > *strokeMaxX)
                *strokeMaxX = cx;
            if (cx < *minX)
                *minX = cx;
            if (cx > *maxX)
                *maxX = cx;
            if (y < *minY)
                *minY = y;
            if (y > *maxY)
                *maxY = y;
        }
    }
    return *maxX >= *minX && *maxY >= *minY;
}

// Median thickness of the runs of a reference glyph, in mask units.
int MeasureStroke(const uint8_t *srcAlpha, int srcWidth, int srcHeight, FitWork *work)
{
    if (!BuildGlyphMask(srcAlpha, srcWidth, srcHeight, 'l' - ' ', work))
        return FIT_STROKE_DEFAULT;
    uint8_t lengths[FIT_MASK_H];
    int count = 0;
    for (int v = work->minV; v <= work->maxV; v++) {
        const uint8_t *maskRow = work->mask + v * FIT_MASK_W;
        int u = work->minU;
        while (u <= work->maxU && !maskRow[u])
            u++;
        int length = 0;
        while (u + length <= work->maxU && maskRow[u + length])
            length++;
        if (length > 0)
            lengths[count++] = (uint8_t)length;
    }
    if (count == 0)
        return FIT_STROKE_DEFAULT;
    for (int a = 1; a < count; a++) {
        const uint8_t value = lengths[a];
        int b = a;
        for (; b > 0 && lengths[b - 1] > value; b--)
            lengths[b] = lengths[b - 1];
        lengths[b] = value;
    }
    return ClampInt((int)lengths[count / 2], FIT_STROKE_MIN, FIT_STROKE_MAX);
}

// Middle value of the top or bottom ink extent of three reference glyphs.
int MedianExtent(const uint8_t *srcAlpha, int srcWidth, int srcHeight, FitWork *work, const char *glyphs, bool top)
{
    int values[3];
    int count = 0;
    for (int k = 0; k < 3; k++) {
        if (BuildGlyphMask(srcAlpha, srcWidth, srcHeight, glyphs[k] - ' ', work))
            values[count++] = top ? work->minV : work->maxV + 1;
    }
    if (count == 0)
        return -1;
    for (int a = 1; a < count; a++) {
        const int value = values[a];
        int b = a;
        for (; b > 0 && values[b - 1] > value; b--)
            values[b] = values[b - 1];
        values[b] = value;
    }
    return values[count / 2];
}

// Find the rows all glyphs share and give each a whole row in every tier.
int BuildZones(const uint8_t *srcAlpha, int srcWidth, int srcHeight, FitWork *work, FitZone *zones)
{
    const int capTop = MedianExtent(srcAlpha, srcWidth, srcHeight, work, "HET", true);
    const int baseline = MedianExtent(srcAlpha, srcWidth, srcHeight, work, "HET", false);
    const int xTop = MedianExtent(srcAlpha, srcWidth, srcHeight, work, "xzv", true);
    const int descender = MedianExtent(srcAlpha, srcWidth, srcHeight, work, "pqg", false);
    if (capTop < 0 || baseline - capTop < 2 * FIT_SUB)
        return 0;

    const bool hasX = xTop - capTop >= 2 * FIT_SUB && baseline - xTop >= 2 * FIT_SUB;
    const bool hasDescender = descender - baseline >= 2 * FIT_SUB;
    int count = 0;
    zones[count].src = (int16_t)capTop;
    zones[count++].top = true;
    if (hasX) {
        zones[count].src = (int16_t)xTop;
        zones[count++].top = true;
    }
    zones[count].src = (int16_t)baseline;
    zones[count++].top = false;
    if (hasDescender) {
        zones[count].src = (int16_t)descender;
        zones[count++].top = false;
    }

    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const int dstH = ClampInt((int)kTierSpecs[t].dstHeight, 6, MAX_CELL_H);
        const float scale = (float)dstH / (float)(FIT_CROP_BOTTOM - FIT_CROP_TOP);
        int capRow = ClampInt(RoundInt((float)(capTop - FIT_CROP_TOP) * scale), 0, dstH - 2);
        int capRows = RoundInt((float)(baseline - capTop) * scale);
        if (capRows < 2)
            capRows = 2;
        if (capRow + capRows > dstH)
            capRows = dstH - capRow;
        const int baseRow = capRow + capRows;
        int index = 0;
        zones[index++].dst[t] = (uint8_t)capRow;
        if (hasX) {
            const int xRows = ClampInt(RoundInt((float)(baseline - xTop) * scale), 1, capRows - 1);
            zones[index++].dst[t] = (uint8_t)(baseRow - xRows);
        }
        zones[index++].dst[t] = (uint8_t)baseRow;
        if (hasDescender) {
            int depth = RoundInt((float)(descender - baseline) * scale);
            if (depth < 1)
                depth = 1;
            zones[index++].dst[t] = (uint8_t)ClampInt(baseRow + depth, baseRow, dstH);
        }
    }
    // A descender zone squeezed onto the baseline row cannot be a knot of its own.
    if (hasDescender) {
        bool usable = true;
        for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
            if (zones[count - 1].dst[t] <= zones[count - 2].dst[t])
                usable = false;
        }
        if (!usable)
            count--;
    }
    return count;
}

}  // namespace

bool PortPixelFontBakeFromFont1(const uint8_t *srcAlpha, int srcWidth, int srcHeight, const uint8_t *propWidths,
                                int propWidthCount, uint8_t unpropWidth, uint8_t *outAtlas, size_t outAtlasBytes,
                                PortPixelFontTier outTiers[PORT_PIXEL_FONT_TIER_COUNT])
{
    const size_t expectedBytes = (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    if (!srcAlpha || !propWidths || !outAtlas || !outTiers)
        return false;
    if (srcWidth < 64 || srcHeight < 64 || srcWidth > 16 * FIT_MAX_SRC_CELL_W ||
        srcHeight > 1024 || propWidthCount < PORT_PIXEL_FONT_GLYPH_COUNT || outAtlasBytes < expectedBytes)
        return false;

    FitWork *work = (FitWork *)malloc(sizeof(FitWork));
    if (!work)
        return false;

    memset(outAtlas, 0, expectedBytes);
    memset(outTiers, 0, sizeof(PortPixelFontTier) * PORT_PIXEL_FONT_TIER_COUNT);

    const int stroke = MeasureStroke(srcAlpha, srcWidth, srcHeight, work);
    FitZone zones[FIT_MAX_ZONES];
    const int zoneCount = BuildZones(srcAlpha, srcWidth, srcHeight, work, zones);

    TierShelf shelves[PORT_PIXEL_FONT_TIER_COUNT];
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const TierSpec &spec = kTierSpecs[t];
        PortPixelFontTier &tier = outTiers[t];
        const int hScale = (int)spec.horizScale;
        tier.cellHeight = (uint8_t)ClampInt((int)spec.dstHeight, 6, MAX_CELL_H);
        tier.capTop = spec.fallbackCapTop;
        tier.capHeight = spec.fallbackCapHeight;
        if (zoneCount >= 2) {
            const int baseZone = zones[1].top ? 2 : 1;
            tier.capTop = zones[0].dst[t];
            tier.capHeight = (uint8_t)(zones[baseZone].dst[t] - zones[0].dst[t]);
        }
        tier.horizScale = spec.horizScale;
        tier.baseScaleX = spec.scaleX / (float)spec.horizScale;
        const int monoPx = (int)floorf((float)(unpropWidth ? unpropWidth : 24u) * spec.scaleX + 0.5f);
        tier.monoAdvance = (uint8_t)ClampInt(monoPx, 4 * hScale, 48);
        for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            const int advPx = (int)floorf((float)propWidths[slot] * spec.scaleX + 0.5f);
            tier.glyphs[slot].advance = (uint8_t)ClampInt(advPx, (slot == 0) ? (2 * hScale) : hScale, 48);
        }
        shelves[t].x = 1;
        shelves[t].y = -1;
    }

    int nextShelfY = 1;
    int packedTotal = 0;
    for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        if (!BuildGlyphMask(srcAlpha, srcWidth, srcHeight, slot, work))
            continue;
        work->stemCount = DetectFeatures(work, false, stroke, work->stems);
        work->barCount = DetectFeatures(work, true, stroke, work->bars);

        for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
            const TierSpec &spec = kTierSpecs[t];
            PortPixelFontTier &tier = outTiers[t];
            PortPixelFontGlyph &glyph = tier.glyphs[slot];
            const int hScale = (int)spec.horizScale;
            const int dstH = (int)tier.cellHeight;

            FitMap columns;
            FitMap rows;
            FitColumns(work, spec, &columns);
            FitRows(work, spec, zones, zoneCount, t, &rows);

            int minX, maxX, minY, maxY, strokeMaxX;
            if (!RenderFittedGlyph(work, &columns, &rows, dstH, &minX, &maxX, &minY, &maxY, &strokeMaxX))
                continue;

            const int gw = maxX - minX + 1;
            const int gh = maxY - minY + 1;
            TierShelf &shelf = shelves[t];
            if (shelf.y < 0 || shelf.x + gw + 1 > PORT_PIXEL_FONT_ATLAS_WIDTH) {
                if (nextShelfY + dstH + 1 > PORT_PIXEL_FONT_ATLAS_HEIGHT)
                    continue;
                shelf.x = 1;
                shelf.y = nextShelfY;
                nextShelfY += dstH + 1;
            }

            for (int y = 0; y < gh; y++) {
                uint8_t *dstRow =
                    outAtlas + (size_t)(shelf.y + y) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH + (size_t)shelf.x;
                const uint8_t *srcRow = work->cell + (minY + y) * FIT_CELL_COLS + minX;
                memcpy(dstRow, srcRow, (size_t)gw);
            }

            glyph.atlasX = (uint16_t)shelf.x;
            glyph.atlasY = (uint16_t)shelf.y;
            glyph.width = (uint8_t)gw;
            glyph.height = (uint8_t)gh;
            glyph.offsetX = (int8_t)(minX - FIT_CELL_PAD);
            glyph.offsetY = (int8_t)minY;
            // Leave one column after the last stroke so neighbouring strokes never touch.
            // - a soft edge may sit in that column; a glyph of soft pixels only counts in full
            const int strokeEnd = (strokeMaxX >= 0 ? strokeMaxX : maxX) + 1 - FIT_CELL_PAD;
            const int inkAdvance = strokeEnd + hScale;
            if ((int)glyph.advance < inkAdvance)
                glyph.advance = (uint8_t)ClampInt(inkAdvance, 2 * hScale, 48);

            shelf.x += gw + 1;
            packedTotal++;
        }
    }

    free(work);
    return packedTotal > 0;
}

const PortPixelFontTier *PortPixelFontGetTier(int tier)
{
    if (!g_tiersReady || tier < 0 || tier >= PORT_PIXEL_FONT_TIER_COUNT)
        return NULL;
    return &g_tiers[tier];
}

#if defined(GTASA_3DS_HOST_TEST)
void PortPixelFontSetTestTiers(const PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT], bool ready)
{
    if (tiers && ready) {
        memcpy(g_tiers, tiers, sizeof(g_tiers));
        g_tiersReady = true;
    } else {
        memset(g_tiers, 0, sizeof(g_tiers));
        g_tiersReady = false;
    }
}
#endif

#if defined(PLATFORM_3DS) && !defined(GTASA_3DS_HOST_TEST)
void PortPixelFontCacheSourceAlpha(const uint8_t *alpha, int width, int height)
{
    FreeSourceAlpha();
    if (!alpha || width < 64 || height < 64 || width > 1024 || height > 1024)
        return;
    const size_t bytes = (size_t)width * (size_t)height;
    g_sourceAlpha = (uint8_t *)malloc(bytes);
    if (!g_sourceAlpha)
        return;
    memcpy(g_sourceAlpha, alpha, bytes);
    g_sourceWidth = width;
    g_sourceHeight = height;
}

void PortPixelFontInit(const uint8_t *propWidths, int propWidthCount, uint8_t unpropWidth)
{
    if (g_pixelFontTexture) {
        FreeSourceAlpha();
        return;
    }
    if (!g_sourceAlpha)
        return;

    const size_t atlasBytes = (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT;
    const size_t tiersBytes = sizeof(PortPixelFontTier) * PORT_PIXEL_FONT_TIER_COUNT;
    uint8_t *atlas = (uint8_t *)malloc(atlasBytes);
    PortPixelFontTier *bakedTiers = (PortPixelFontTier *)malloc(tiersBytes);
    if (!atlas || !bakedTiers) {
        free(bakedTiers);
        free(atlas);
        FreeSourceAlpha();
        return;
    }

    const u64 bakeStartMs = osGetTime();
    const bool baked = PortPixelFontBakeFromFont1(g_sourceAlpha, g_sourceWidth, g_sourceHeight, propWidths,
                                                  propWidthCount, unpropWidth, atlas, atlasBytes, bakedTiers);
    char bakeDetail[64];
    snprintf(bakeDetail, sizeof(bakeDetail), "%s in %u ms, %u byte scratch", baked ? "fitted" : "failed",
             (unsigned)(osGetTime() - bakeStartMs), (unsigned)sizeof(FitWork));
    PortDiagEvent("pixel font bake", bakeDetail);
    FreeSourceAlpha();
    if (!baked) {
        free(bakedTiers);
        free(atlas);
        return;
    }

    RwRaster *raster =
        PortRenderCreateAlphaFontRaster(PORT_PIXEL_FONT_ATLAS_WIDTH, PORT_PIXEL_FONT_ATLAS_HEIGHT, atlas, true);
    free(atlas);
    if (!raster) {
        free(bakedTiers);
        return;
    }
    RwTexture *texture = RwTextureCreate(raster);
    if (!texture) {
        RwRasterDestroy(raster);
        free(bakedTiers);
        return;
    }
    RwTextureSetName(texture, "font1_px");
    RwTextureSetFilterMode(texture, rwFILTERNEAREST);
    RwTextureSetAddressingU(texture, rwTEXTUREADDRESSCLAMP);
    RwTextureSetAddressingV(texture, rwTEXTUREADDRESSCLAMP);
    memcpy(g_tiers, bakedTiers, tiersBytes);
    free(bakedTiers);
    g_tiersReady = true;
    g_pixelFontTexture = texture;
}

void PortPixelFontShutdown()
{
    FreeSourceAlpha();
    g_tiersReady = false;
    if (!g_pixelFontTexture)
        return;
    RwTextureDestroy(g_pixelFontTexture);
    g_pixelFontTexture = NULL;
}

bool PortPixelFontReady()
{
    return g_pixelFontTexture != NULL && g_tiersReady;
}

void PortPixelFontSetRenderState()
{
    if (!g_pixelFontTexture)
        return;
    // Rely on per-raster nearestOnly clamping to avoid leaking global filter state.
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void *)RwTextureGetRaster(g_pixelFontTexture));
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
}
#endif
