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
const int FIT_MAX_BANDS = 3;
// Distance within which a knot already marks the edge of an empty band.
const int FIT_BAND_SNAP = 2;
// Tallest part above a band that is fitted whole, as an accent is.
const int FIT_ACCENT_HEIGHT = 32;
// Most dots one part above a band can hold.
const int FIT_MAX_DOTS = 4;
// Share of its box a round dot fills at least; a slanted accent fills less.
const int FIT_ROUND_FILL_PERCENT = 65;
// Columns kept left of the cell origin for strokes that snap outwards.
const int FIT_CELL_PAD = 4;
const int FIT_CELL_COLS = MAX_CELL_W + 2 * FIT_CELL_PAD;
const int FIT_FAR = 1000;
const int FIT_NO_ANCHOR = -FIT_FAR;
// Background labels of the mask: ink, the outside, each counter, then each bay.
// - a counter is background the ink encloses
// - a bay is open background with ink on all four sides of it
const uint8_t FIT_REGION_INK = 0u;
const uint8_t FIT_REGION_OUTSIDE = 1u;
const uint8_t FIT_REGION_COUNTER = 2u;
const int FIT_MAX_COUNTERS = 6;
const uint8_t FIT_REGION_BAY = FIT_REGION_COUNTER + FIT_MAX_COUNTERS;
const int FIT_MAX_BAYS = 8;
const int FIT_REGION_COUNT = FIT_REGION_BAY + FIT_MAX_BAYS;
// Fewest samples that make a counter, and that make a bay.
const int FIT_COUNTER_MIN = 6;
const int FIT_BAY_MIN = 16;
// The rendered cell inside a border of background, where shapes are compared with the mask.
// - one more border of guard entries stops a flood without a bounds test
const int FIT_GRID_BORDER = 2;
const int FIT_GRID_W = FIT_CELL_COLS + 2 * FIT_GRID_BORDER;
const int FIT_GRID_H = MAX_CELL_H + 2 * FIT_GRID_BORDER;
const int FIT_GRID = FIT_GRID_W * FIT_GRID_H;
const uint8_t FIT_GRID_OPEN = 255u;
const int FIT_GRID_FAR = 0xFFFF;
// Alpha from which a pixel walls a gap in: half ink, a quarter, then any.
const int FIT_WALL_PASSES = 3;
const int FIT_WALL_ALPHA[FIT_WALL_PASSES] = {128, 64, 1};
// A pixel shows a counter or bay that fills one part in this many.
const int FIT_CARVE_SHARE = 4;
// Tenths of an ink pixel a bay must fill to have it cleared.
const int FIT_BAY_TENTHS = 4;
const int FIT_MAX_REPAIRS = 8;
const int FIT_MAX_CARVE = 8;
const int FIT_MAX_CELL_REGIONS = 8;
// Largest enclosed part of a cell that is compared with the mask sample by sample.
const int FIT_EXACT_PIXELS = 4;
// Most mask samples under one pixel that a walk through its background covers.
const int FIT_PROBE_AREA = 1024;
const uint8_t FIT_WALL_SOLID = 255u;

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

// Rows of the mask left empty across the whole glyph, between two ink parts.
struct FitBand {
    int16_t lo;
    int16_t hi;
};

// Mask rectangle that holds one counter or one bay.
struct FitBox {
    int16_t u0;
    int16_t v0;
    int16_t u1;
    int16_t v1;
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
    FitBand bands[FIT_MAX_BANDS];
    int stemCount;
    int barCount;
    int bandCount;
    int minU;
    int maxU;
    int minV;
    int maxV;
    int satStride;
    // Label of every mask sample, and where each counter and bay lies.
    uint8_t region[FIT_MASK_H * FIT_MASK_W];
    FitBox counters[FIT_MAX_COUNTERS];
    FitBox bays[FIT_MAX_BAYS];
    int counterCount;
    int bayCount;
    bool labelled;
    uint8_t cell[MAX_CELL_H * FIT_CELL_COLS];
    // Scratch grids of the shape repair, one entry per bordered cell pixel.
    uint8_t cellRegion[FIT_GRID];
    uint8_t cellPart[FIT_GRID];
    uint8_t cellWall[FIT_GRID];
    uint16_t cellCost[FIT_GRID];
    uint16_t cellFrom[FIT_GRID];
    uint16_t cellStack[FIT_GRID];
    uint8_t probeSeen[FIT_PROBE_AREA];
    uint16_t probeStack[FIT_PROBE_AREA];
};

// Pixel rectangle of a rendered glyph and the mask lines bounding each pixel.
struct FitRaster {
    int x0;
    int y0;
    int x1;
    int y1;
    int edgeU[FIT_CELL_COLS + 1];
    int edgeV[MAX_CELL_H + 1];
    // Number of rendered pixels from each wall alpha up to the one before.
    int between[FIT_WALL_PASSES];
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

void GrowBox(FitBox *box, int u, int v)
{
    if (u < (int)box->u0)
        box->u0 = (int16_t)u;
    if (u >= (int)box->u1)
        box->u1 = (int16_t)(u + 1);
    if (v < (int)box->v0)
        box->v0 = (int16_t)v;
    if (v >= (int)box->v1)
        box->v1 = (int16_t)(v + 1);
}

// Label the mask background: the outside, every counter and every bay.
// - background with no ink on one of its four sides is the outside
// - the rest forms parts: one that touches the outside is a bay, another a counter
// - returns false for a shape too intricate to label
bool LabelBackground(FitWork *work)
{
    // First and last ink of every row and column of the mask.
    // An empty line keeps its first entry past its last.
    uint8_t rowLo[FIT_MASK_H];
    uint8_t rowHi[FIT_MASK_H];
    uint8_t colLo[FIT_MASK_W];
    uint8_t colHi[FIT_MASK_W];
    memset(rowLo, 255, sizeof(rowLo));
    memset(rowHi, 0, sizeof(rowHi));
    memset(colLo, 255, sizeof(colLo));
    memset(colHi, 0, sizeof(colHi));
    for (int v = work->minV; v <= work->maxV; v++) {
        const uint8_t *maskRow = work->mask + v * FIT_MASK_W;
        int lo = work->minU;
        int hi = work->maxU;
        while (lo <= hi && !maskRow[lo])
            lo++;
        while (hi > lo && !maskRow[hi])
            hi--;
        if (lo <= hi) {
            rowLo[v] = (uint8_t)lo;
            rowHi[v] = (uint8_t)hi;
        }
    }
    for (int u = work->minU; u <= work->maxU; u++) {
        const uint8_t *maskColumn = work->columns + u * FIT_MASK_H;
        int lo = work->minV;
        int hi = work->maxV;
        while (lo <= hi && !maskColumn[lo])
            lo++;
        while (hi > lo && !maskColumn[hi])
            hi--;
        if (lo <= hi) {
            colLo[u] = (uint8_t)lo;
            colHi[u] = (uint8_t)hi;
        }
    }

    uint8_t parent[256];
    uint16_t samples[256];
    uint8_t final[256];
    bool open[256];
    int next = 2;
    work->counterCount = 0;
    work->bayCount = 0;
    // Samples beyond the ink box stay outside.
    memset(work->region, FIT_REGION_OUTSIDE, sizeof(work->region));
    for (int v = work->minV; v <= work->maxV; v++) {
        const uint8_t *maskRow = work->mask + v * FIT_MASK_W;
        uint8_t *row = work->region + v * FIT_MASK_W;
        // Only samples between the first and last ink of a row can be enclosed.
        for (int u = (int)rowLo[v]; u <= (int)rowHi[v]; u++) {
            if (maskRow[u]) {
                row[u] = FIT_REGION_INK;
                continue;
            }
            int left = (int)row[u - 1];
            int up = (int)row[u - FIT_MASK_W];
            while (left > 1 && (int)parent[left] != left)
                left = (int)parent[left];
            while (up > 1 && (int)parent[up] != up)
                up = (int)parent[up];
            if (v <= (int)colLo[u] || v >= (int)colHi[u]) {
                if (left > 1)
                    open[left] = true;
                if (up > 1)
                    open[up] = true;
                continue;
            }
            int label = left > 1 ? left : up;
            if (left > 1 && up > 1 && left != up) {
                label = left < up ? left : up;
                const int other = left < up ? up : left;
                parent[other] = (uint8_t)label;
                open[label] = open[label] || open[other];
            } else if (label <= 1) {
                if (next > 255)
                    return false;
                label = next++;
                parent[label] = (uint8_t)label;
                samples[label] = 0;
                open[label] = false;
            }
            // The row below may end before this sample, which is then open downwards.
            if (left == 1 || up == 1 || u < (int)rowLo[v + 1] || u > (int)rowHi[v + 1])
                open[label] = true;
            row[u] = (uint8_t)label;
            if (samples[label] < 0xFFFFu)
                samples[label]++;
        }
    }

    // A set is rooted at its lowest label, so roots resolve before members.
    for (int label = next - 1; label >= 2; label--) {
        const int root = (int)parent[label];
        if (root != label)
            samples[root] = (uint16_t)ClampInt((int)samples[root] + (int)samples[label], 0, 0xFFFF);
    }
    for (int label = 2; label < next; label++) {
        final[label] = FIT_REGION_OUTSIDE;
        if ((int)parent[label] != label) {
            final[label] = final[parent[label]];
        } else if (!open[label]) {
            if ((int)samples[label] < FIT_COUNTER_MIN) {
                final[label] = FIT_REGION_INK;
                continue;
            }
            if (work->counterCount >= FIT_MAX_COUNTERS)
                return false;
            final[label] = (uint8_t)(FIT_REGION_COUNTER + work->counterCount++);
        } else if ((int)samples[label] >= FIT_BAY_MIN && work->bayCount < FIT_MAX_BAYS) {
            final[label] = (uint8_t)(FIT_REGION_BAY + work->bayCount++);
        }
    }
    const FitBox empty = {(int16_t)FIT_MASK_W, (int16_t)FIT_MASK_H, 0, 0};
    for (int k = 0; k < FIT_MAX_COUNTERS; k++)
        work->counters[k] = empty;
    for (int k = 0; k < FIT_MAX_BAYS; k++)
        work->bays[k] = empty;
    for (int v = work->minV; v <= work->maxV; v++) {
        uint8_t *row = work->region + v * FIT_MASK_W;
        for (int u = (int)rowLo[v]; u <= (int)rowHi[v]; u++) {
            if (row[u] <= FIT_REGION_OUTSIDE)
                continue;
            row[u] = final[row[u]];
            if (row[u] >= FIT_REGION_BAY)
                GrowBox(&work->bays[row[u] - FIT_REGION_BAY], u, v);
            else if (row[u] >= FIT_REGION_COUNTER)
                GrowBox(&work->counters[row[u] - FIT_REGION_COUNTER], u, v);
        }
    }
    return true;
}

// Tell whether a mask label is background that reaches the outside.
bool OpenRegion(uint8_t region)
{
    return region == FIT_REGION_OUTSIDE || region >= FIT_REGION_BAY;
}

// Count the open background samples inside a mask rectangle.
int OpenArea(const FitWork *work, int u0, int v0, int u1, int v1)
{
    u0 = ClampInt(u0, 0, FIT_MASK_W);
    u1 = ClampInt(u1, 0, FIT_MASK_W);
    v0 = ClampInt(v0, 0, FIT_MASK_H);
    v1 = ClampInt(v1, 0, FIT_MASK_H);
    int area = 0;
    for (int v = v0; v < v1; v++) {
        const uint8_t *row = work->region + v * FIT_MASK_W;
        for (int u = u0; u < u1; u++)
            area += OpenRegion(row[u]);
    }
    return area;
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

// Find the empty bands between an accent or dot and its letter.
int FindBands(const FitWork *work, FitBand *out)
{
    int count = 0;
    for (int v = work->minV + 1; v < work->maxV && count < FIT_MAX_BANDS; v++) {
        if (MaskArea(work, work->minU, v, work->maxU + 1, v + 1) > 0)
            continue;
        int end = v + 1;
        while (end < work->maxV && MaskArea(work, work->minU, end, work->maxU + 1, end + 1) == 0)
            end++;
        out[count].lo = (int16_t)v;
        out[count].hi = (int16_t)end;
        count++;
        v = end;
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

// Add a shared zone line unless a fitted stroke leaves it no source to span.
// - rows squeezed onto a sliver of the mask would come out empty or doubled
void MapAddZone(FitMap *map, int src, int dst)
{
    for (int k = 0; k < map->knotCount; k++) {
        const int apart = AbsInt(src - (int)map->knots[k].src);
        const int rows = AbsInt(dst - (int)map->knots[k].dst);
        if (rows >= 2 && (float)apart * map->scale * 3.0f < (float)rows)
            return;
    }
    MapAddKnot(map, src, dst, -1);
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

// Tell whether two bars face each other across background somewhere along them.
// - the spans of two bars can miss each other where one ends in a stub
bool BarsFace(const FitWork *work, const FitFeature &a, const FitFeature &b)
{
    const FitFeature &upper = a.lo < b.lo ? a : b;
    const FitFeature &lower = a.lo < b.lo ? b : a;
    if ((int)lower.lo - (int)upper.hi < 2)
        return false;
    const int from = a.spanLo < b.spanLo ? (int)a.spanLo : (int)b.spanLo;
    const int to = a.spanHi > b.spanHi ? (int)a.spanHi : (int)b.spanHi;
    const int middle = ((int)upper.hi + (int)lower.lo) / 2;
    int facing = 0;
    for (int u = from; u < to; u++) {
        if (MaskArea(work, u, (int)upper.hi - 2, u + 1, (int)upper.hi - 1) > 0 &&
            MaskArea(work, u, middle, u + 1, middle + 1) == 0 &&
            MaskArea(work, u, (int)lower.lo + 1, u + 1, (int)lower.lo + 2) > 0)
            facing++;
    }
    return facing >= FIT_EDGE_MIN;
}

// Snap one stroke onto whole pixels with the given thickness.
// - anchor fixes its low edge; without one the stroke centre is rounded
// - a stacked neighbour keeps one clear pixel, any other neighbour may touch
// - bars given with their mask are also stacked where they face across background
void MapPlaceFeature(FitMap *map, const FitFeature *features, int index, int thickness, int anchor,
                     const FitWork *faces)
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
        const bool stacked = knot.owner >= 0 && (FeaturesShareSpan(features[knot.owner], feature) ||
                                                 (faces != NULL && BarsFace(faces, features[knot.owner], feature)));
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
            MapPlaceFeature(map, work->stems, next, width, FIT_NO_ANCHOR, NULL);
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

// Find a knot inside a range of source lines.
int MapFindKnot(const FitMap *map, int from, int to)
{
    for (int k = 0; k < map->knotCount; k++) {
        if ((int)map->knots[k].src >= from && (int)map->knots[k].src <= to)
            return k;
    }
    return -1;
}

// Find the round dots that make up the ink between two mask rows, left to right.
// - a dot is about as wide as tall and fills most of its box
// - returns 0 when some of that ink is no dot, or the dots are too many
int FindDots(const FitWork *work, int top, int bottom, FitBox *out)
{
    const int limit = 2 * (bottom - top);
    const int v = (top + bottom) / 2;
    const uint8_t *maskRow = work->mask + v * FIT_MASK_W;
    int dots = 0;
    for (int u = work->minU; u <= work->maxU; u++) {
        if (!maskRow[u])
            continue;
        int u0 = u;
        int v0 = v;
        int u1 = u + 1;
        int v1 = v + 1;
        if (dots >= FIT_MAX_DOTS || !GrowBlob(work, limit, &u0, &v0, &u1, &v1))
            return 0;
        const int width = u1 - u0;
        const int height = v1 - v0;
        if (width * 10 >= height * FIT_DOT_ASPECT_TENTHS || height * 10 >= width * FIT_DOT_ASPECT_TENTHS ||
            MaskArea(work, u0, v0, u1, v1) * 100 < width * height * FIT_ROUND_FILL_PERCENT)
            return 0;
        out[dots].u0 = (int16_t)u0;
        out[dots].v0 = (int16_t)v0;
        out[dots].u1 = (int16_t)u1;
        out[dots].v1 = (int16_t)v1;
        dots++;
        u = u1;
    }
    return dots;
}

// Give an empty band whole rows, so the parts beside it stay apart.
// - the part above keeps its height and rises when its zone is too small
// - dots stay inside their zone, as the dot of an i does
// - top is the first ink row of the part above the band
void MapFitBand(FitMap *map, const FitWork *work, const FitZone *zones, int zoneCount, int tier, int top,
                const FitBand &band)
{
    const FitFeature *bars = work->bars;
    // A stroke fitted inside an accent would pin it against the letter.
    // A dot inside the part keeps the fit it already has.
    const bool accent = (int)band.lo - top <= FIT_ACCENT_HEIGHT;
    for (int k = map->knotCount - 1; accent && k >= 0; k--) {
        const FitKnot &knot = map->knots[k];
        if ((int)knot.src <= (int)band.lo && (knot.owner < 0 || !bars[knot.owner].dot))
            MapRemoveKnot(map, k);
    }
    const int below = MapFindKnot(map, (int)band.lo + 1, (int)band.hi + FIT_BAND_SNAP);
    const int above = MapFindKnot(map, (int)band.lo - FIT_BAND_SNAP, (int)band.lo);
    if (below >= 0 && above >= 0)
        return;

    int belowRow = RoundInt(MapRef(map, (float)band.hi));
    if (below >= 0)
        belowRow = (int)map->knots[below].dst;
    int topZone = -1;
    for (int z = 0; z < zoneCount; z++) {
        if (!zones[z].top)
            continue;
        if (below < 0 && AbsInt((int)zones[z].src - (int)band.hi) <= FIT_ZONE_OVERSHOOT)
            belowRow = (int)zones[z].dst[tier];
        if (AbsInt((int)zones[z].src - top) <= FIT_ZONE_OVERSHOOT)
            topZone = z;
    }
    if (above >= 0) {
        if (below < 0 && belowRow > (int)map->knots[above].dst)
            MapAddKnot(map, (int)band.hi, belowRow, -1);
        return;
    }

    int gapRows = RoundInt((float)((int)band.hi - (int)band.lo) * map->scale);
    if (gapRows < 1)
        gapRows = 1;
    const int aboveRow = belowRow - gapRows;
    const bool fitted = MapFindKnot(map, top - FIT_BAND_SNAP, (int)band.lo) >= 0;
    if (!fitted) {
        int rows = RoundInt((float)((int)band.lo - top) * map->scale);
        if (rows < 1)
            rows = 1;
        int topRow = aboveRow - rows;
        if (topZone >= 0) {
            const int room = aboveRow - (int)zones[topZone].dst[tier];
            FitBox dots[FIT_MAX_DOTS];
            if (room >= 1 && (room * 2 > rows || FindDots(work, top, (int)band.lo, dots) > 0))
                topRow = (int)zones[topZone].dst[tier];
        }
        if (topRow < 0)
            topRow = 0;
        if (aboveRow <= topRow)
            return;
        MapAddKnot(map, top, topRow, -1);
    }
    MapAddKnot(map, (int)band.lo, aboveRow, -1);
    if (below < 0)
        MapAddKnot(map, (int)band.hi, belowRow, -1);
}

// Fit one edge of a bar that finds no free row between its neighbours.
// - the bar then shares a row with one gap, and the other gap stays clear
// - a gap open to the outside is kept before an enclosed one, then the taller
void MapShareRow(FitMap *map, const FitWork *work, int index)
{
    const FitFeature &bar = work->bars[index];
    int before = -1;
    int after = -1;
    for (int k = 0; k < map->knotCount; k++) {
        const int src = (int)map->knots[k].src;
        if (src >= (int)bar.lo && src <= (int)bar.hi)
            return;
        if (src < (int)bar.lo)
            before = k;
        else if (after < 0)
            after = k;
    }
    if (before < 0 || after < 0 || (int)map->knots[after].dst - (int)map->knots[before].dst < 2)
        return;

    const int beforeSrc = (int)map->knots[before].src;
    const int afterSrc = (int)map->knots[after].src;
    int openBefore = 0;
    int openAfter = 0;
    if (work->labelled) {
        openBefore = OpenArea(work, bar.spanLo, beforeSrc, bar.spanHi, bar.lo);
        openAfter = OpenArea(work, bar.spanLo, bar.hi, bar.spanHi, afterSrc);
    }
    bool keepAfter = afterSrc - (int)bar.hi >= (int)bar.lo - beforeSrc;
    if ((openBefore > 0) != (openAfter > 0))
        keepAfter = openAfter > 0;
    if (keepAfter)
        MapAddKnot(map, (int)bar.hi, (int)map->knots[after].dst - 1, index);
    else
        MapAddKnot(map, (int)bar.lo, (int)map->knots[before].dst + 1, index);
}

// Fit the horizontal bars of a glyph onto whole rows between the shared zones.
// - a bar that finds no room at all stays unfitted and is drawn by coverage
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
            MapPlaceFeature(map, work->bars, k, rows, anchor, work);
            tried[k] = true;
            break;
        }
    }
    for (int k = 0; k < work->barCount; k++) {
        if (tried[k])
            continue;
        MapPlaceFeature(map, work->bars, k, dotRows[k], FIT_NO_ANCHOR, work);
        if (!work->bars[k].dot)
            MapShareRow(map, work, k);
    }
    for (int b = 0; b < work->bandCount; b++)
        MapFitBand(map, work, zones, zoneCount, tier, b > 0 ? (int)work->bands[b - 1].hi : work->minV,
                   work->bands[b]);
    for (int z = 0; z < zoneCount; z++)
        MapAddZone(map, (int)zones[z].src, (int)zones[z].dst[tier]);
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

// Render the fitted glyph into the work cell, noting each pixel's mask lines.
// - column FIT_CELL_PAD of the cell is the glyph origin
void RenderFittedGlyph(FitWork *work, const FitMap *columns, const FitMap *rows, int dstH, FitRaster *raster)
{
    const int x0 = ClampInt((int)floorf(MapForward(columns, (float)work->minU)), -FIT_CELL_PAD,
                            FIT_CELL_COLS - FIT_CELL_PAD - 1);
    const int x1 = ClampInt((int)ceilf(MapForward(columns, (float)(work->maxU + 1))), x0 + 1,
                            FIT_CELL_COLS - FIT_CELL_PAD);
    const int y0 = ClampInt((int)floorf(MapForward(rows, (float)work->minV)), 0, dstH - 1);
    const int y1 = ClampInt((int)ceilf(MapForward(rows, (float)(work->maxV + 1))), y0 + 1, dstH);
    int *edgeU = raster->edgeU;
    int *edgeV = raster->edgeV;
    raster->x0 = x0;
    raster->y0 = y0;
    raster->x1 = x1;
    raster->y1 = y1;
    // Every pixel reads at least one line of the mask, whatever the knots say.
    for (int x = x0; x <= x1; x++) {
        edgeU[x - x0] = ClampInt(RoundInt(MapInverse(columns, x)), 0, FIT_MASK_W);
        if (x > x0 && edgeU[x - x0] <= edgeU[x - x0 - 1])
            edgeU[x - x0] = edgeU[x - x0 - 1] + 1;
    }
    for (int y = y0; y <= y1; y++) {
        edgeV[y - y0] = ClampInt(RoundInt(MapInverse(rows, y)), 0, FIT_MASK_H);
        if (y > y0 && edgeV[y - y0] <= edgeV[y - y0 - 1])
            edgeV[y - y0] = edgeV[y - y0 - 1] + 1;
    }

    for (int pass = 0; pass < FIT_WALL_PASSES; pass++)
        raster->between[pass] = 0;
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
            for (int pass = 1; pass < FIT_WALL_PASSES; pass++)
                raster->between[pass] += alpha >= FIT_WALL_ALPHA[pass] && alpha < FIT_WALL_ALPHA[pass - 1];
        }
    }
}

int GridIndex(int x, int y)
{
    return (y + FIT_GRID_BORDER) * FIT_GRID_W + x + FIT_CELL_PAD + FIT_GRID_BORDER;
}

int GridX(int at)
{
    return at % FIT_GRID_W - FIT_CELL_PAD - FIT_GRID_BORDER;
}

int GridY(int at)
{
    return at / FIT_GRID_W - FIT_GRID_BORDER;
}

uint8_t *CellPixel(FitWork *work, int x, int y)
{
    return work->cell + y * FIT_CELL_COLS + x + FIT_CELL_PAD;
}

// Flood the grid entries holding one value, from a start entry, with another value.
// - guard entries that hold neither value bound the flood
void FloodGrid(FitWork *work, uint8_t *grid, int start, uint8_t to, bool diagonal)
{
    static const int kStep[8] = {1,              -1,             FIT_GRID_W,      -FIT_GRID_W,
                                 FIT_GRID_W + 1, FIT_GRID_W - 1, -FIT_GRID_W + 1, -FIT_GRID_W - 1};
    const uint8_t from = grid[start];
    const int steps = diagonal ? 8 : 4;
    int top = 0;
    grid[start] = to;
    work->cellStack[top++] = (uint16_t)start;
    while (top > 0) {
        const int at = (int)work->cellStack[--top];
        for (int k = 0; k < steps; k++) {
            const int next = at + kStep[k];
            if (grid[next] != from)
                continue;
            grid[next] = to;
            work->cellStack[top++] = (uint16_t)next;
        }
    }
}

// Mark every grid entry as ink or not, the background border and the guards included.
// - an ink entry takes one value, a background entry the other, a guard entry zero
void MarkGrid(FitWork *work, uint8_t *grid, const FitRaster &raster, int wallAlpha, uint8_t ink, uint8_t background)
{
    const int width = raster.x1 - raster.x0;
    for (int y = raster.y0 - 2; y <= raster.y1 + 1; y++) {
        uint8_t *row = grid + GridIndex(raster.x0 - 2, y);
        if (y < raster.y0 - 1 || y > raster.y1) {
            memset(row, 0, (size_t)(width + 4));
            continue;
        }
        row[0] = 0u;
        row[1] = background;
        row[width + 2] = background;
        row[width + 3] = 0u;
        if (y < raster.y0 || y >= raster.y1) {
            memset(row + 2, background, (size_t)width);
            continue;
        }
        const uint8_t *pixels = CellPixel(work, raster.x0, y);
        for (int k = 0; k < width; k++)
            row[k + 2] = (int)pixels[k] >= wallAlpha ? ink : background;
    }
}

// Label the rendered background: 0 ink, 1 open to the outside, 2 and up enclosed.
// - returns the number of enclosed parts
int LabelCell(FitWork *work, const FitRaster &raster, int wallAlpha)
{
    uint8_t *grid = work->cellRegion;
    // Ink and guards share the zero, which no flood ever enters.
    MarkGrid(work, grid, raster, wallAlpha, FIT_REGION_INK, FIT_GRID_OPEN);
    FloodGrid(work, grid, GridIndex(raster.x0 - 1, raster.y0 - 1), FIT_REGION_OUTSIDE, false);
    int enclosed = 0;
    for (int y = raster.y0; y < raster.y1; y++) {
        const int rowAt = GridIndex(raster.x0, y);
        for (int k = 0; k < raster.x1 - raster.x0; k++) {
            if (grid[rowAt + k] != FIT_GRID_OPEN)
                continue;
            // Parts beyond the tracked few join the last label.
            if (enclosed < FIT_MAX_CELL_REGIONS)
                enclosed++;
            FloodGrid(work, grid, rowAt + k, (uint8_t)(FIT_REGION_OUTSIDE + enclosed), false);
        }
    }
    return enclosed;
}

// Count the separate ink parts of the rendered glyph, joined across corners.
int CountInkParts(FitWork *work, const FitRaster &raster, int wallAlpha)
{
    uint8_t *grid = work->cellPart;
    MarkGrid(work, grid, raster, wallAlpha, FIT_GRID_OPEN, 0u);
    int parts = 0;
    for (int y = raster.y0; y < raster.y1; y++) {
        const int rowAt = GridIndex(raster.x0, y);
        for (int k = 0; k < raster.x1 - raster.x0; k++) {
            if (grid[rowAt + k] != FIT_GRID_OPEN)
                continue;
            parts++;
            FloodGrid(work, grid, rowAt + k, 1u, true);
        }
    }
    return parts;
}

// Count the mask samples of every background label under one pixel.
// - returns the number of samples the pixel covers
int PixelRegions(const FitWork *work, const FitRaster &raster, int x, int y, int *counts)
{
    const int u0 = ClampInt(raster.edgeU[x - raster.x0], 0, FIT_MASK_W);
    const int u1 = ClampInt(raster.edgeU[x - raster.x0 + 1], 0, FIT_MASK_W);
    const int v0 = ClampInt(raster.edgeV[y - raster.y0], 0, FIT_MASK_H);
    const int v1 = ClampInt(raster.edgeV[y - raster.y0 + 1], 0, FIT_MASK_H);
    for (int k = 0; k < FIT_REGION_COUNT; k++)
        counts[k] = 0;
    for (int v = v0; v < v1; v++) {
        const uint8_t *row = work->region + v * FIT_MASK_W;
        for (int u = u0; u < u1; u++)
            counts[row[u]]++;
    }
    return (u1 - u0) * (v1 - v0);
}

// Add the mask label under the middle of one pixel to a tally.
void PixelCentre(const FitWork *work, const FitRaster &raster, int x, int y, int *counts)
{
    const int u = (raster.edgeU[x - raster.x0] + raster.edgeU[x - raster.x0 + 1]) / 2;
    const int v = (raster.edgeV[y - raster.y0] + raster.edgeV[y - raster.y0 + 1]) / 2;
    if (u >= 0 && u < FIT_MASK_W && v >= 0 && v < FIT_MASK_H)
        counts[work->region[v * FIT_MASK_W + u]]++;
}

// Sum the open background in the label counts of one pixel.
int OpenCount(const int *counts)
{
    int open = counts[FIT_REGION_OUTSIDE];
    for (int k = FIT_REGION_BAY; k < FIT_REGION_COUNT; k++)
        open += counts[k];
    return open;
}

// Cost of clearing an ink pixel to let a sealed gap out through it.
// - a pixel with no open background in the mask is solid
uint8_t WallCost(FitWork *work, const FitRaster &raster, int x, int y)
{
    uint8_t *cached = work->cellWall + GridIndex(x, y);
    if (*cached)
        return *cached;
    int counts[FIT_REGION_COUNT];
    const int total = PixelRegions(work, raster, x, y, counts);
    const int open = OpenCount(counts);
    *cached = FIT_WALL_SOLID;
    if (open > 0)
        *cached = (uint8_t)(4 + (total - open) * 16 / total);
    return *cached;
}

bool OutsideSample(const FitWork *work, int u, int v)
{
    if (u < 0 || u >= FIT_MASK_W || v < 0 || v >= FIT_MASK_H)
        return true;
    return OpenRegion(work->region[v * FIT_MASK_W + u]);
}

// Tell whether open mask background runs on from one pixel into the next.
// - two open samples must touch across the line the pixels share
bool BorderOpen(const FitWork *work, const FitRaster &raster, int x, int y, int nx, int ny)
{
    if (nx != x) {
        const int u = raster.edgeU[(nx > x ? nx : x) - raster.x0];
        const int v0 = raster.edgeV[ClampInt(y, raster.y0, raster.y1) - raster.y0];
        const int v1 = raster.edgeV[ClampInt(y + 1, raster.y0, raster.y1) - raster.y0];
        for (int v = v0; v < v1; v++) {
            if (OutsideSample(work, u - 1, v) && OutsideSample(work, u, v))
                return true;
        }
        return false;
    }
    const int v = raster.edgeV[(ny > y ? ny : y) - raster.y0];
    const int u0 = raster.edgeU[ClampInt(x, raster.x0, raster.x1) - raster.x0];
    const int u1 = raster.edgeU[ClampInt(x + 1, raster.x0, raster.x1) - raster.x0];
    for (int u = u0; u < u1; u++) {
        if (OutsideSample(work, u, v - 1) && OutsideSample(work, u, v))
            return true;
    }
    return false;
}

// Tell whether a mask sample meets open background across one side of its pixel.
bool MeetsAcross(const FitWork *work, int u, int v, int u0, int v0, int u1, int v1, int dx, int dy)
{
    if (dx < 0)
        return u == u0 && OutsideSample(work, u - 1, v);
    if (dx > 0)
        return u == u1 - 1 && OutsideSample(work, u + 1, v);
    if (dy < 0)
        return v == v0 && OutsideSample(work, u, v - 1);
    return v == v1 - 1 && OutsideSample(work, u, v + 1);
}

// Tell whether the open background under one pixel links two of its neighbours.
// - a pixel can hold two pockets of background that a stroke keeps apart
bool PixelJoins(FitWork *work, const FitRaster &raster, int at, int from, int to)
{
    const int x = GridX(at);
    const int y = GridY(at);
    const int fromX = GridX(from) - x;
    const int fromY = GridY(from) - y;
    const int toX = GridX(to) - x;
    const int toY = GridY(to) - y;
    const int u0 = ClampInt(raster.edgeU[x - raster.x0], 0, FIT_MASK_W);
    const int u1 = ClampInt(raster.edgeU[x - raster.x0 + 1], 0, FIT_MASK_W);
    const int v0 = ClampInt(raster.edgeV[y - raster.y0], 0, FIT_MASK_H);
    const int v1 = ClampInt(raster.edgeV[y - raster.y0 + 1], 0, FIT_MASK_H);
    const int width = u1 - u0;
    if (width <= 0 || v1 <= v0 || width * (v1 - v0) > FIT_PROBE_AREA)
        return true;

    int top = 0;
    memset(work->probeSeen, 0, (size_t)(width * (v1 - v0)));
    for (int v = v0; v < v1; v++) {
        for (int u = u0; u < u1; u++) {
            if (!OutsideSample(work, u, v) || !MeetsAcross(work, u, v, u0, v0, u1, v1, fromX, fromY))
                continue;
            work->probeSeen[(v - v0) * width + u - u0] = 1u;
            work->probeStack[top++] = (uint16_t)((v - v0) * width + u - u0);
        }
    }
    while (top > 0) {
        const int sample = (int)work->probeStack[--top];
        const int u = u0 + sample % width;
        const int v = v0 + sample / width;
        if (MeetsAcross(work, u, v, u0, v0, u1, v1, toX, toY))
            return true;
        for (int k = 0; k < 4; k++) {
            const int nu = u + (k == 0) - (k == 1);
            const int nv = v + (k == 2) - (k == 3);
            if (nu < u0 || nu >= u1 || nv < v0 || nv >= v1 || !OutsideSample(work, nu, nv))
                continue;
            const int next = (nv - v0) * width + nu - u0;
            if (work->probeSeen[next])
                continue;
            work->probeSeen[next] = 1u;
            work->probeStack[top++] = (uint16_t)next;
        }
    }
    return false;
}

// Find the cheapest run of pixels from a sealed gap to the outside.
// - a run follows the open background of the mask from pixel to pixel
// - a run may cross other sealed gaps, never a counter
// - returns the grid entry where the run reaches the outside, or -1
int TraceSealedGap(FitWork *work, const FitRaster &raster, int label, const bool *sealed)
{
    static const int kStepX[4] = {1, -1, 0, 0};
    static const int kStepY[4] = {0, 0, 1, -1};
    const uint8_t *grid = work->cellRegion;
    for (int y = raster.y0 - 1; y <= raster.y1; y++) {
        for (int x = raster.x0 - 1; x <= raster.x1; x++) {
            const int at = GridIndex(x, y);
            work->cellCost[at] = (uint16_t)((int)grid[at] == label ? 0 : FIT_GRID_FAR);
            work->cellFrom[at] = (uint16_t)at;
        }
    }
    bool changed = true;
    for (int sweep = 0; changed && sweep < FIT_GRID; sweep++) {
        changed = false;
        for (int y = raster.y0; y < raster.y1; y++) {
            for (int x = raster.x0; x < raster.x1; x++) {
                const int at = GridIndex(x, y);
                const int cost = (int)work->cellCost[at];
                // The outside ends a run, so nothing spreads on from it.
                if (cost == FIT_GRID_FAR || grid[at] == FIT_REGION_OUTSIDE)
                    continue;
                for (int k = 0; k < 4; k++) {
                    const int nx = x + kStepX[k];
                    const int ny = y + kStepY[k];
                    const int next = GridIndex(nx, ny);
                    int step = 0;
                    if (grid[next] == FIT_REGION_INK) {
                        const uint8_t wall = WallCost(work, raster, nx, ny);
                        if (wall == FIT_WALL_SOLID)
                            continue;
                        step = (int)wall;
                    } else if (grid[next] != FIT_REGION_OUTSIDE && !sealed[grid[next]]) {
                        continue;
                    }
                    if (cost + step < (int)work->cellCost[next] && BorderOpen(work, raster, x, y, nx, ny)) {
                        work->cellCost[next] = (uint16_t)(cost + step);
                        work->cellFrom[next] = (uint16_t)at;
                        changed = true;
                    }
                }
            }
        }
    }

    int best = -1;
    for (int y = raster.y0 - 1; y <= raster.y1; y++) {
        for (int x = raster.x0 - 1; x <= raster.x1; x++) {
            const int at = GridIndex(x, y);
            if (grid[at] != FIT_REGION_OUTSIDE || (int)work->cellCost[at] == FIT_GRID_FAR)
                continue;
            if (best < 0 || work->cellCost[at] < work->cellCost[best])
                best = at;
        }
    }
    return best;
}

// Clear the ink pixels that keep a sealed gap from the outside.
// - a run that only links two separate pockets of one pixel is dropped for another
// - a run that would cut the ink into more parts is put back
bool OpenSealedGap(FitWork *work, const FitRaster &raster, int wallAlpha, int label, const bool *sealed)
{
    const uint8_t *grid = work->cellRegion;
    for (int y = raster.y0 - 1; y <= raster.y1; y++) {
        for (int x = raster.x0 - 1; x <= raster.x1; x++)
            work->cellWall[GridIndex(x, y)] = 0u;
    }

    int carved[FIT_MAX_CARVE];
    int count = 0;
    for (int attempt = 0;; attempt++) {
        const int end = TraceSealedGap(work, raster, label, sealed);
        if (end < 0 || attempt >= FIT_MAX_REPAIRS)
            return false;
        int blocked = -1;
        int ahead = end;
        count = 0;
        for (int at = (int)work->cellFrom[end]; (int)grid[at] != label; at = (int)work->cellFrom[at]) {
            if (grid[at] == FIT_REGION_INK) {
                if (count >= FIT_MAX_CARVE)
                    return false;
                if (!PixelJoins(work, raster, at, (int)work->cellFrom[at], ahead))
                    blocked = at;
                carved[count++] = at;
            }
            ahead = at;
        }
        if (blocked < 0)
            break;
        work->cellWall[blocked] = FIT_WALL_SOLID;
    }

    uint8_t before[FIT_MAX_CARVE];
    const int parts = CountInkParts(work, raster, wallAlpha);
    for (int k = 0; k < count; k++) {
        uint8_t *pixel = CellPixel(work, GridX(carved[k]), GridY(carved[k]));
        before[k] = *pixel;
        *pixel = 0u;
    }
    if (CountInkParts(work, raster, wallAlpha) > parts) {
        for (int k = 0; k < count; k++)
            *CellPixel(work, GridX(carved[k]), GridY(carved[k])) = before[k];
        return false;
    }
    // The gap itself loses the faint ink left inside it.
    for (int y = raster.y0; y < raster.y1; y++) {
        for (int x = raster.x0; x < raster.x1; x++) {
            if ((int)grid[GridIndex(x, y)] == label)
                *CellPixel(work, x, y) = 0u;
        }
    }
    return true;
}

// Clear the pixel that holds most of a counter the rendering filled in.
// - the pixel must stay walled in by ink on all four sides
void OpenFilledCounter(FitWork *work, const FitRaster &raster, int wallAlpha, int index)
{
    const FitBox &box = work->counters[index];
    const uint8_t *grid = work->cellRegion;
    int bestX = 0;
    int bestY = 0;
    int bestShare = 0;
    for (int y = raster.y0; y < raster.y1; y++) {
        if (raster.edgeV[y - raster.y0 + 1] <= (int)box.v0 || raster.edgeV[y - raster.y0] >= (int)box.v1)
            continue;
        for (int x = raster.x0; x < raster.x1; x++) {
            if (raster.edgeU[x - raster.x0 + 1] <= (int)box.u0 || raster.edgeU[x - raster.x0] >= (int)box.u1)
                continue;
            int counts[FIT_REGION_COUNT];
            const int total = PixelRegions(work, raster, x, y, counts);
            const int inside = counts[FIT_REGION_COUNTER + index];
            if (total <= 0 || inside * FIT_CARVE_SHARE < total)
                continue;
            const int share = inside * 256 / total;
            if (share > bestShare) {
                bestShare = share;
                bestX = x;
                bestY = y;
            }
        }
    }
    if (bestShare == 0 || (int)*CellPixel(work, bestX, bestY) < wallAlpha)
        return;
    if (grid[GridIndex(bestX + 1, bestY)] != FIT_REGION_INK || grid[GridIndex(bestX - 1, bestY)] != FIT_REGION_INK ||
        grid[GridIndex(bestX, bestY + 1)] != FIT_REGION_INK || grid[GridIndex(bestX, bestY - 1)] != FIT_REGION_INK)
        return;
    *CellPixel(work, bestX, bestY) = 0u;
}

// Clear a pixel for a bay that the rendering filled in with ink.
// - a bay some background pixel already shows is left alone
// - the pixel beside open background goes first, then the one holding most of the bay
// - the cell labels match the cell again on return, whatever the outcome
bool OpenFilledBay(FitWork *work, const FitRaster &raster, int wallAlpha, int index, int enclosed)
{
    static const int kStepX[4] = {1, -1, 0, 0};
    static const int kStepY[4] = {0, 0, 1, -1};
    const FitBox &box = work->bays[index];
    const uint8_t *grid = work->cellRegion;
    int bestX = 0;
    int bestY = 0;
    int bestScore = 0;
    for (int y = raster.y0; y < raster.y1; y++) {
        if (raster.edgeV[y - raster.y0 + 1] <= (int)box.v0 || raster.edgeV[y - raster.y0] >= (int)box.v1)
            continue;
        for (int x = raster.x0; x < raster.x1; x++) {
            if (raster.edgeU[x - raster.x0 + 1] <= (int)box.u0 || raster.edgeU[x - raster.x0] >= (int)box.u1)
                continue;
            int counts[FIT_REGION_COUNT];
            const int total = PixelRegions(work, raster, x, y, counts);
            const int inside = counts[FIT_REGION_BAY + index];
            if (total <= 0 || inside * FIT_CARVE_SHARE < total)
                continue;
            if ((int)*CellPixel(work, x, y) < wallAlpha)
                return false;
            if (inside * 10 < total * FIT_BAY_TENTHS)
                continue;
            int score = inside * 256 / total;
            for (int k = 0; k < 4; k++) {
                const int nx = x + kStepX[k];
                const int ny = y + kStepY[k];
                if (grid[GridIndex(nx, ny)] == FIT_REGION_OUTSIDE && BorderOpen(work, raster, x, y, nx, ny)) {
                    score += 256;
                    break;
                }
            }
            if (score > bestScore) {
                bestScore = score;
                bestX = x;
                bestY = y;
            }
        }
    }
    if (bestScore == 0)
        return false;
    // Neither a stroke may be cut in two nor a counter let out.
    uint8_t *pixel = CellPixel(work, bestX, bestY);
    const uint8_t before = *pixel;
    const int parts = CountInkParts(work, raster, wallAlpha);
    *pixel = 0u;
    if (CountInkParts(work, raster, wallAlpha) > parts) {
        *pixel = before;
        return false;
    }
    if (LabelCell(work, raster, wallAlpha) >= enclosed)
        return true;
    *pixel = before;
    LabelCell(work, raster, wallAlpha);
    return false;
}

// Make the rendered glyph hold the same gaps, bays and counters as its mask.
// - an enclosed part that is mostly open background is a sealed gap, and is opened
// - a bay with no background pixel of its own is cleared one
// - a counter with no enclosed part of its own is cleared one
void RepairShape(FitWork *work, const FitRaster &raster, int wallAlpha)
{
    if (!work->labelled)
        return;
    int failed[FIT_MAX_REPAIRS];
    int failedCount = 0;
    bool counterTried[FIT_MAX_COUNTERS];
    bool bayTried[FIT_MAX_BAYS];
    for (int k = 0; k < FIT_MAX_COUNTERS; k++)
        counterTried[k] = false;
    for (int k = 0; k < FIT_MAX_BAYS; k++)
        bayTried[k] = false;

    for (int pass = 0; pass < FIT_MAX_REPAIRS; pass++) {
        const int enclosed = LabelCell(work, raster, wallAlpha);
        if (enclosed == 0 && work->counterCount == 0 && work->bayCount == 0)
            return;

        // Small parts are tallied sample by sample, larger ones by pixel centres.
        int tally[FIT_MAX_CELL_REGIONS][FIT_REGION_COUNT];
        int first[FIT_MAX_CELL_REGIONS];
        int size[FIT_MAX_CELL_REGIONS];
        for (int r = 0; r < enclosed; r++) {
            first[r] = -1;
            size[r] = 0;
            for (int k = 0; k < FIT_REGION_COUNT; k++)
                tally[r][k] = 0;
        }
        for (int exact = 0; exact < 2 && enclosed > 0; exact++) {
            for (int y = raster.y0; y < raster.y1; y++) {
                for (int x = raster.x0; x < raster.x1; x++) {
                    const int at = GridIndex(x, y);
                    const int r = (int)work->cellRegion[at] - FIT_REGION_OUTSIDE - 1;
                    if (r < 0)
                        continue;
                    if (!exact) {
                        size[r]++;
                        if (first[r] < 0)
                            first[r] = at;
                    } else if (size[r] > FIT_EXACT_PIXELS) {
                        PixelCentre(work, raster, x, y, tally[r]);
                    } else {
                        int counts[FIT_REGION_COUNT];
                        PixelRegions(work, raster, x, y, counts);
                        for (int k = 0; k < FIT_REGION_COUNT; k++)
                            tally[r][k] += counts[k];
                    }
                }
            }
        }

        bool sealed[FIT_MAX_CELL_REGIONS + 2];
        bool counterFound[FIT_MAX_COUNTERS];
        for (int k = 0; k < FIT_MAX_COUNTERS; k++)
            counterFound[k] = false;
        sealed[FIT_REGION_INK] = false;
        sealed[FIT_REGION_OUTSIDE] = false;
        for (int r = 0; r < enclosed; r++) {
            int best = 0;
            for (int k = 1; k < work->counterCount; k++) {
                if (tally[r][FIT_REGION_COUNTER + k] > tally[r][FIT_REGION_COUNTER + best])
                    best = k;
            }
            const int inside = work->counterCount > 0 ? tally[r][FIT_REGION_COUNTER + best] : 0;
            sealed[FIT_REGION_OUTSIDE + 1 + r] = OpenCount(tally[r]) > inside;
            if (!sealed[FIT_REGION_OUTSIDE + 1 + r] && inside > 0)
                counterFound[best] = true;
        }

        bool changed = false;
        for (int r = 0; r < enclosed && !changed; r++) {
            if (!sealed[FIT_REGION_OUTSIDE + 1 + r])
                continue;
            bool skip = false;
            for (int k = 0; k < failedCount; k++)
                skip = skip || failed[k] == first[r];
            if (skip)
                continue;
            if (OpenSealedGap(work, raster, wallAlpha, FIT_REGION_OUTSIDE + 1 + r, sealed))
                changed = true;
            else if (failedCount < FIT_MAX_REPAIRS)
                failed[failedCount++] = first[r];
        }
        for (int k = 0; k < work->bayCount && !changed; k++) {
            if (bayTried[k])
                continue;
            bayTried[k] = true;
            changed = OpenFilledBay(work, raster, wallAlpha, k, enclosed);
        }
        if (changed)
            continue;

        int lost = -1;
        for (int k = 0; k < work->counterCount && lost < 0; k++) {
            if (!counterFound[k] && !counterTried[k])
                lost = k;
        }
        if (lost < 0)
            return;
        counterTried[lost] = true;
        OpenFilledCounter(work, raster, wallAlpha, lost);
    }
}

// Redraw the dots above a band as whole pixels where the rendering lost or joined them.
// - every dot must show as a run of its own that holds a solid pixel
// - a redrawn dot keeps its rounded width and one clear pixel from the next
void RestoreDots(FitWork *work, const FitMap *columns, const FitRaster &raster, int top, const FitBand &band)
{
    FitBox dots[FIT_MAX_DOTS];
    if ((int)band.lo - top > FIT_ACCENT_HEIGHT)
        return;
    const int count = FindDots(work, top, (int)band.lo, dots);
    // The rows that hold nothing but the part above the band.
    int rowLo = -1;
    int rowHi = -1;
    for (int y = raster.y0; y < raster.y1 && count > 0; y++) {
        if (raster.edgeV[y - raster.y0] < top - FIT_BAND_SNAP ||
            raster.edgeV[y - raster.y0 + 1] > (int)band.lo + FIT_BAND_SNAP)
            continue;
        if (rowLo < 0)
            rowLo = y;
        rowHi = y + 1;
    }
    if (rowLo < 0)
        return;

    int runs = 0;
    int solidRuns = 0;
    bool inRun = false;
    bool solid = false;
    for (int x = raster.x0; x <= raster.x1; x++) {
        int strength = 0;
        for (int y = rowLo; y < rowHi && x < raster.x1; y++) {
            if ((int)*CellPixel(work, x, y) > strength)
                strength = (int)*CellPixel(work, x, y);
        }
        if (strength >= FIT_WALL_ALPHA[1]) {
            inRun = true;
            solid = solid || strength >= FIT_WALL_ALPHA[0];
            continue;
        }
        if (inRun) {
            runs++;
            solidRuns += solid ? 1 : 0;
        }
        inRun = false;
        solid = false;
    }
    if (runs == count && solidRuns == count)
        return;

    int place[FIT_MAX_DOTS];
    int widths[FIT_MAX_DOTS];
    int next = raster.x0;
    for (int k = 0; k < count; k++) {
        widths[k] = RoundInt((float)((int)dots[k].u1 - (int)dots[k].u0) * columns->scale);
        if (widths[k] < 1)
            widths[k] = 1;
        const float centre = MapForward(columns, (float)((int)dots[k].u0 + (int)dots[k].u1) * 0.5f);
        place[k] = RoundInt(centre - (float)widths[k] * 0.5f);
        if (place[k] < next)
            place[k] = next;
        if (place[k] + widths[k] > raster.x1)
            return;
        next = place[k] + widths[k] + 1;
    }
    for (int y = rowLo; y < rowHi; y++) {
        memset(CellPixel(work, raster.x0, y), 0, (size_t)(raster.x1 - raster.x0));
        for (int k = 0; k < count; k++)
            memset(CellPixel(work, place[k], y), 255, (size_t)widths[k]);
    }
}

// Find the pixel bounds of the rendered glyph and of its strokes, in cell columns.
bool MeasureCell(const FitWork *work, const FitRaster &raster, int *minX, int *maxX, int *minY, int *maxY,
                 int *strokeMaxX)
{
    *minX = FIT_CELL_COLS;
    *maxX = -1;
    *minY = MAX_CELL_H;
    *maxY = -1;
    *strokeMaxX = -1;
    for (int y = raster.y0; y < raster.y1; y++) {
        const uint8_t *cellRow = work->cell + y * FIT_CELL_COLS;
        for (int cx = raster.x0 + FIT_CELL_PAD; cx < raster.x1 + FIT_CELL_PAD; cx++) {
            if (!cellRow[cx])
                continue;
            if (cellRow[cx] >= BAKE_STROKE_ALPHA && cx > *strokeMaxX)
                *strokeMaxX = cx;
            if (cx < *minX)
                *minX = cx;
            if (cx > *maxX)
                *maxX = cx;
            if (y < *minY)
                *minY = y;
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
        work->bandCount = FindBands(work, work->bands);
        work->labelled = LabelBackground(work);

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

            FitRaster raster;
            RenderFittedGlyph(work, &columns, &rows, dstH, &raster);
            for (int b = 0; b < work->bandCount; b++)
                RestoreDots(work, &columns, raster, b > 0 ? (int)work->bands[b - 1].hi : work->minV, work->bands[b]);
            // A later pass can only differ where a pixel is a wall to it alone.
            for (int pass = 0; pass < FIT_WALL_PASSES; pass++) {
                if (pass == 0 || raster.between[pass] > 0)
                    RepairShape(work, raster, FIT_WALL_ALPHA[pass]);
            }
            int minX, maxX, minY, maxY, strokeMaxX;
            if (!MeasureCell(work, raster, &minX, &maxX, &minY, &maxY, &strokeMaxX))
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
