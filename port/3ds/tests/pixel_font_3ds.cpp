#include "pixel_font_3ds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static bool Near(float value, float expected)
{
    float diff = value - expected;
    if (diff < 0.0f)
        diff = -diff;
    return diff < 0.0005f;
}

static bool IsInteger(float value)
{
    return Near(value, floorf(value + 0.5f));
}

// Synthesize a realistic 512x512 font1 alpha sheet (16x12.8 grid of 32x40 bold cells).
static void BuildSyntheticFont1(uint8_t *srcAlpha, int width, int height, uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT])
{
    memset(srcAlpha, 0, (size_t)width * (size_t)height);
    for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        propWidths[slot] = (slot == 0) ? 12u : (slot == 63 ? 12u : 22u);
        if (slot == 0 || slot == 63)
            continue;
        int row = slot >> 4;
        int col = slot & 15;
        int x0 = col * 32;
        int y0 = row * 40;
        // Draw bold 6px vertical stems and 5px crossbars with smooth anti-aliased fringes.
        for (int py = 6; py <= 30; py++) {
            for (int px = 3; px <= 21; px++) {
                bool solid = (px >= 4 && px <= 9) || (px >= 15 && px <= 20) || (py >= 16 && py <= 20);
                bool fringe = !solid && ((px == 3 || px == 10 || px == 14 || px == 21) || py == 6 || py == 30);
                uint8_t a = solid ? 255u : (fringe ? 128u : 0u);
                if (a)
                    srcAlpha[(size_t)(y0 + py) * (size_t)width + (size_t)(x0 + px)] = a;
            }
        }
    }
}

// Add the coverage of a rectangle given in fractional texels of one cell.
static void DrawCoverageBox(uint8_t *srcAlpha, int width, int cellX, int cellY, float x0, float y0, float x1, float y1)
{
    for (int py = (int)floorf(y0); py < (int)ceilf(y1); py++) {
        for (int px = (int)floorf(x0); px < (int)ceilf(x1); px++) {
            const float left = x0 > (float)px ? x0 : (float)px;
            const float right = x1 < (float)(px + 1) ? x1 : (float)(px + 1);
            const float top = y0 > (float)py ? y0 : (float)py;
            const float bottom = y1 < (float)(py + 1) ? y1 : (float)(py + 1);
            const int alpha = (int)floorf((right - left) * (bottom - top) * 255.0f + 0.5f);
            uint8_t *texel = srcAlpha + (size_t)(cellY + py) * (size_t)width + (size_t)(cellX + px);
            if (alpha > (int)*texel)
                *texel = (uint8_t)alpha;
        }
    }
}

// Add the coverage of a ring, four by four samples per texel.
static void DrawCoverageRing(uint8_t *srcAlpha, int width, int cellX, int cellY, float cx, float cy, float outer,
                             float inner)
{
    for (int py = 0; py < 40; py++) {
        for (int px = 0; px < 32; px++) {
            int hits = 0;
            for (int sy = 0; sy < 4; sy++) {
                for (int sx = 0; sx < 4; sx++) {
                    const float dx = (float)px + ((float)sx + 0.5f) * 0.25f - cx;
                    const float dy = (float)py + ((float)sy + 0.5f) * 0.25f - cy;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 <= outer * outer && d2 >= inner * inner)
                        hits++;
                }
            }
            if (hits)
                srcAlpha[(size_t)(cellY + py) * (size_t)width + (size_t)(cellX + px)] = (uint8_t)(hits * 255 / 16);
        }
    }
}

static bool IsLowercaseForm(int slot)
{
    return slot == 'x' - ' ' || slot == 'z' - ' ' || slot == 'v' - ' ' || slot == 'n' - ' ' || slot == 'u' - ' ';
}

static bool IsDescenderForm(int slot)
{
    return slot == 'p' - ' ' || slot == 'q' - ' ' || slot == 'g' - ' ';
}

// The slots of e and its four accented forms cover every phase.
static bool IsApertureForm(int slot)
{
    return slot == 'e' - ' ' || (slot >= 125 && slot <= 128);
}

// The slots of a and its four accented forms cover every phase.
static bool IsStoreyForm(int slot)
{
    return slot == 'a' - ' ' || (slot >= 119 && slot <= 122);
}

// The slots of four dotted letters cover every phase.
static bool IsDottedForm(int slot)
{
    return slot >= 136 && slot <= 139;
}

// Draw a lowercase form of five stacked parts between two stems.
// - an 'e': top bar, eye, crossbar, a gap open to the right, bottom bar
// - turned half a turn it is a two storey 'a', open to the left
// - the mouth of the gap is 1.25 texels high, the pocket behind it 3
static void DrawStackedForm(uint8_t *srcAlpha, int width, int cellX, int cellY, float left, float right, bool storey)
{
    const float top = 15.4f;
    const float bottom = 30.0f;
    const float end = right + 5.5f;
    // The boxes of the 'e': closed stem, three bars, open stem above and below the mouth.
    const float boxes[6][4] = {{left, top, left + 5.5f, bottom}, {left, top, end, top + 3.0f},
                               {left, 21.0f, end, 24.0f},        {left, bottom - 3.0f, end, bottom},
                               {right, top, end, 24.0f},         {right, 25.25f, end, bottom}};
    for (int k = 0; k < 6; k++) {
        if (storey)
            DrawCoverageBox(srcAlpha, width, cellX, cellY, left + end - boxes[k][2], top + bottom - boxes[k][3],
                            left + end - boxes[k][0], top + bottom - boxes[k][1]);
        else
            DrawCoverageBox(srcAlpha, width, cellX, cellY, boxes[k][0], boxes[k][1], boxes[k][2], boxes[k][3]);
    }
}

// Synthesize a font of straight strokes whose cells sit at four sub-texel phases.
// - capitals: two 5.5 texel stems from row 9 to row 30 and a crossbar
// - lowercase: the same stems from row 15.4 with a top bar; descenders reach row 36
// - 'l' is one stem, 'o' a ring between the lowercase rows
// - 'e' and 'a' forms stack an eye and an open gap between the lowercase rows
// - a dotted form is a lowercase form under two round dots
static void BuildPhasedFont1(uint8_t *srcAlpha, int width, int height, uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT])
{
    memset(srcAlpha, 0, (size_t)width * (size_t)height);
    for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        propWidths[slot] = (slot == 0) ? 12u : 24u;
        if (slot == 0)
            continue;
        const int cellX = (slot & 15) * 32;
        const int cellY = (slot >> 4) * 40;
        const float phase = (float)(slot & 3) * 0.25f;
        const float left = 4.0f + phase;
        const float right = 15.0f + phase;
        if (slot == 'o' - ' ') {
            DrawCoverageRing(srcAlpha, width, cellX, cellY, 12.0f + phase, 22.7f, 7.3f, 2.0f);
        } else if (slot == 'l' - ' ') {
            DrawCoverageBox(srcAlpha, width, cellX, cellY, left, 9.0f, left + 5.5f, 30.0f);
        } else if (IsApertureForm(slot) || IsStoreyForm(slot)) {
            DrawStackedForm(srcAlpha, width, cellX, cellY, left, right, IsStoreyForm(slot));
        } else if (IsLowercaseForm(slot) || IsDescenderForm(slot) || IsDottedForm(slot)) {
            const float bottom = IsDescenderForm(slot) ? 36.0f : 30.0f;
            DrawCoverageBox(srcAlpha, width, cellX, cellY, left, 15.4f, left + 5.5f, bottom);
            DrawCoverageBox(srcAlpha, width, cellX, cellY, right, 15.4f, right + 5.5f, 30.0f);
            DrawCoverageBox(srcAlpha, width, cellX, cellY, left, 15.4f, right + 5.5f, 20.4f);
            if (IsDescenderForm(slot))
                DrawCoverageBox(srcAlpha, width, cellX, cellY, left, 25.0f, right + 5.5f, 30.0f);
            if (IsDottedForm(slot)) {
                DrawCoverageRing(srcAlpha, width, cellX, cellY, left + 4.75f, 11.5f, 2.0f, 0.0f);
                DrawCoverageRing(srcAlpha, width, cellX, cellY, left + 11.75f, 11.5f, 2.0f, 0.0f);
            }
        } else {
            DrawCoverageBox(srcAlpha, width, cellX, cellY, left, 9.0f, left + 5.5f, 30.0f);
            DrawCoverageBox(srcAlpha, width, cellX, cellY, right, 9.0f, right + 5.5f, 30.0f);
            DrawCoverageBox(srcAlpha, width, cellX, cellY, left, 17.0f, right + 5.5f, 22.0f);
        }
    }
}

static uint8_t GlyphPixel(const uint8_t *atlas, const PortPixelFontGlyph &g, int x, int y)
{
    return atlas[(size_t)((int)g.atlasY + y) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH + (size_t)((int)g.atlasX + x)];
}

// Measure the runs of one glyph row: their count and common width, or 0.
static int RowRunWidth(const uint8_t *atlas, const PortPixelFontGlyph &g, int y, int *runs)
{
    int width = -1;
    *runs = 0;
    for (int x = 0; x < (int)g.width;) {
        if (GlyphPixel(atlas, g, x, y) == 0u) {
            x++;
            continue;
        }
        int length = 0;
        while (x < (int)g.width && GlyphPixel(atlas, g, x, y) != 0u) {
            length++;
            x++;
        }
        (*runs)++;
        if (width < 0)
            width = length;
        else if (width != length)
            width = 0;
    }
    return width < 0 ? 0 : width;
}

// Prove the fit: one stem width per tier, hard shared rows, no phase trace.
static void CheckGridFit()
{
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildPhasedFont1(srcAlpha, srcW, srcH, propWidths);
    CHECK(PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     tiers));

    const int slotH = 'H' - ' ';
    const int slotX = 'x' - ' ';
    const int slotP = 'p' - ' ';
    const int slotO = 'o' - ' ';
    int baseStem[PORT_PIXEL_FONT_BASE_TIER_COUNT];
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier &tier = tiers[t];
        const int capRow = (int)tier.capTop;
        const int baseRow = (int)tier.capTop + (int)tier.capHeight;
        const PortPixelFontGlyph &refH = tier.glyphs[slotH];
        const PortPixelFontGlyph &refX = tier.glyphs[slotX];
        const PortPixelFontGlyph &refP = tier.glyphs[slotP];
        CHECK(refH.width > 0 && refX.width > 0 && refP.width > 0);

        // The stem width is whole, and a wide tier has its own finer grid.
        int runs = 0;
        const int stem = RowRunWidth(atlas, refH, 0, &runs);
        CHECK(runs == 2 && stem >= 1);
        if (t < PORT_PIXEL_FONT_BASE_TIER_COUNT) {
            baseStem[t] = stem;
        } else {
            const int base = baseStem[t - PORT_PIXEL_FONT_BASE_TIER_COUNT];
            CHECK(stem > base && stem <= 2 * base + 1);
        }

        // The lowercase row lies between the cap row and the baseline; descenders end below it.
        const int xRow = (int)refX.offsetY;
        const int descRow = (int)refP.offsetY + (int)refP.height;
        CHECK(xRow > capRow && xRow < baseRow - 1);
        CHECK(descRow > baseRow && descRow <= (int)tier.cellHeight);

        int barRows = -1;
        for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            const PortPixelFontGlyph &g = tier.glyphs[slot];
            CHECK(g.width > 0 && g.height > 0);
            if (slot == slotO) {
                // A ring keeps soft pixels on its curve and still sits on the shared rows.
                int soft = 0;
                for (int y = 0; y < (int)g.height; y++)
                    for (int x = 0; x < (int)g.width; x++)
                        if (GlyphPixel(atlas, g, x, y) != 0u && GlyphPixel(atlas, g, x, y) != 255u)
                            soft++;
                CHECK(soft > 0);
                CHECK((int)g.offsetY == xRow && (int)g.offsetY + (int)g.height == baseRow);
                continue;
            }
            if (IsDottedForm(slot)) {
                // The dots rise above the lowercase row and are checked apart.
                CHECK((int)g.offsetY < xRow && (int)g.offsetY + (int)g.height == baseRow);
                continue;
            }
            if (IsApertureForm(slot) || IsStoreyForm(slot)) {
                // A stacked form sits on the lowercase rows; its shape is checked apart.
                CHECK((int)g.offsetY == xRow && (int)g.offsetY + (int)g.height == baseRow);
                CHECK((int)g.offsetX + (int)g.width + (int)tier.horizScale <= (int)g.advance);
                continue;
            }

            // Straight strokes bake to solid pixels only.
            bool hard = true;
            for (int y = 0; y < (int)g.height; y++)
                for (int x = 0; x < (int)g.width; x++)
                    if (GlyphPixel(atlas, g, x, y) != 0u && GlyphPixel(atlas, g, x, y) != 255u)
                        hard = false;
            CHECK(hard);

            // One free column separates the last stroke from the next glyph.
            CHECK((int)g.offsetX + (int)g.width + (int)tier.horizScale <= (int)g.advance);

            if (slot == 'l' - ' ') {
                CHECK((int)g.width == stem && (int)g.offsetY == capRow && (int)g.offsetY + (int)g.height == baseRow);
                continue;
            }

            // Every form starts and ends on its shared rows whatever the phase of its cell.
            const bool lower = IsLowercaseForm(slot) || IsDescenderForm(slot);
            CHECK((int)g.offsetY == (lower ? xRow : capRow));
            CHECK((int)g.offsetY + (int)g.height == (IsDescenderForm(slot) ? descRow : baseRow));

            // Each row is either a bar across the glyph or stems of the tier width.
            int bars = 0;
            for (int y = 0; y < (int)g.height; y++) {
                const int width = RowRunWidth(atlas, g, y, &runs);
                if (runs == 1 && width == (int)g.width) {
                    bars++;
                    continue;
                }
                const bool tail = IsDescenderForm(slot) && (int)g.offsetY + y >= baseRow;
                CHECK(runs == (tail ? 1 : 2) && width == stem);
            }
            // Bars are one whole thickness in every form; a descender form has two.
            if (barRows < 0)
                barRows = bars;
            CHECK(barRows >= 1 && bars == (IsDescenderForm(slot) ? 2 * barRows : barRows));

            // Capitals are one bitmap: the source phase moves the glyph origin only.
            if (lower)
                continue;
            CHECK(g.width == refH.width && g.height == refH.height);
            for (int y = 0; y < (int)g.height && g.width == refH.width && g.height == refH.height; y++)
                for (int x = 0; x < (int)g.width; x++)
                    CHECK(GlyphPixel(atlas, g, x, y) == GlyphPixel(atlas, refH, x, y));
        }
    }

    free(atlas);
    free(srcAlpha);
}

// One bitmap with a clear border, for counting the parts of its background.
const int SHAPE_W = 32 + 2;
const int SHAPE_H = 40 + 2;
const uint8_t SHAPE_CLEAR = 0u;
const uint8_t SHAPE_INK = 1u;
const uint8_t SHAPE_OUTSIDE = 2u;
const uint8_t SHAPE_HOLE = 3u;

struct Shape {
    int width;
    int height;
    uint8_t at[SHAPE_W * SHAPE_H];
};

// Flood the clear entries joined to a start entry, side to side.
static void FloodShape(Shape *shape, int start, uint8_t to)
{
    static int stack[SHAPE_W * SHAPE_H];
    int top = 0;
    shape->at[start] = to;
    stack[top++] = start;
    while (top > 0) {
        const int at = stack[--top];
        const int x = at % SHAPE_W;
        const int y = at / SHAPE_W;
        for (int k = 0; k < 4; k++) {
            const int nx = x + (k == 0) - (k == 1);
            const int ny = y + (k == 2) - (k == 3);
            if (nx < 0 || nx > shape->width + 1 || ny < 0 || ny > shape->height + 1)
                continue;
            const int next = ny * SHAPE_W + nx;
            if (shape->at[next] != SHAPE_CLEAR)
                continue;
            shape->at[next] = to;
            stack[top++] = next;
        }
    }
}

// Mark the background that reaches the border, then count the parts that do not.
static int CountHoles(Shape *shape)
{
    FloodShape(shape, 0, SHAPE_OUTSIDE);
    int holes = 0;
    for (int y = 1; y <= shape->height; y++) {
        for (int x = 1; x <= shape->width; x++) {
            if (shape->at[y * SHAPE_W + x] != SHAPE_CLEAR)
                continue;
            holes++;
            FloodShape(shape, y * SHAPE_W + x, SHAPE_HOLE);
        }
    }
    return holes;
}

// The mask of a source cell: a texel is ink from half coverage up.
static int SourceHoles(const uint8_t *srcAlpha, int width, int slot, Shape *shape)
{
    const int cellX = (slot & 15) * 32;
    const int cellY = (slot >> 4) * 40;
    shape->width = 32;
    shape->height = 40;
    memset(shape->at, SHAPE_CLEAR, sizeof(shape->at));
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < 32; x++)
            if (srcAlpha[(size_t)(cellY + y) * (size_t)width + (size_t)(cellX + x)] >= 128u)
                shape->at[(y + 1) * SHAPE_W + x + 1] = SHAPE_INK;
    return CountHoles(shape);
}

// The fitted bitmap of a glyph: a pixel is ink from the wall alpha up.
static int GlyphHoles(const uint8_t *atlas, const PortPixelFontGlyph &g, int wall, Shape *shape)
{
    shape->width = (int)g.width;
    shape->height = (int)g.height;
    memset(shape->at, SHAPE_CLEAR, sizeof(shape->at));
    for (int y = 0; y < (int)g.height; y++)
        for (int x = 0; x < (int)g.width; x++)
            if ((int)GlyphPixel(atlas, g, x, y) >= wall)
                shape->at[(y + 1) * SHAPE_W + x + 1] = SHAPE_INK;
    return CountHoles(shape);
}

// Tell whether a gap inside the letter reaches the outside through background.
// - the gap has ink above, below and on the closed side
// - the shape must hold the marks left by a count of its holes
static bool GapOpen(const Shape &shape, bool closedLeft)
{
    for (int y = 1; y <= shape.height; y++) {
        for (int x = 1; x <= shape.width; x++) {
            if (shape.at[y * SHAPE_W + x] != SHAPE_OUTSIDE)
                continue;
            bool above = false;
            bool below = false;
            bool beside = false;
            for (int k = 1; k <= shape.height; k++) {
                if (shape.at[k * SHAPE_W + x] == SHAPE_INK)
                    (k < y ? above : below) = true;
            }
            for (int k = 1; k <= shape.width; k++) {
                if (shape.at[y * SHAPE_W + k] == SHAPE_INK && (closedLeft ? k < x : k > x))
                    beside = true;
            }
            if (above && below && beside)
                return true;
        }
    }
    return false;
}

// Prove the fit keeps the shape: no counter lost, no open gap sealed or filled.
// - a glyph holds as many enclosed background parts as its source mask
// - the gap of an 'e' or 'a' form stays clear and reaches the outside
// - ink is taken at half tone, at quarter tone and at any alpha
static void CheckShapesKept()
{
    static const int kWalls[3] = {128, 64, 1};
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildPhasedFont1(srcAlpha, srcW, srcH, propWidths);
    CHECK(PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     tiers));

    static Shape shape;
    for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        const bool stacked = IsApertureForm(slot) || IsStoreyForm(slot);
        const int sourceHoles = SourceHoles(srcAlpha, srcW, slot, &shape);
        const bool ring = slot == 'o' - ' ';
        CHECK(sourceHoles == ((stacked || ring || IsDescenderForm(slot)) ? 1 : 0));
        if (stacked)
            CHECK(GapOpen(shape, IsApertureForm(slot)));

        for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
            const PortPixelFontTier &tier = tiers[t];
            const PortPixelFontGlyph &g = tier.glyphs[slot];
            CHECK(g.width > 0 && (int)g.width <= 32 && g.height > 0 && (int)g.height <= 40);
            if (g.width == 0 || (int)g.width > 32 || g.height == 0 || (int)g.height > 40)
                continue;
            // Five stacked parts need five rows; with fewer the eye gives way to the gap.
            const bool cramped = stacked && (int)g.height < 5;
            for (int w = 0; w < 3; w++) {
                const int holes = GlyphHoles(atlas, g, kWalls[w], &shape);
                if (holes != sourceHoles && !(cramped && holes < sourceHoles)) {
                    fprintf(stderr, "slot %d tier %d ink from %d: %d enclosed parts, source has %d\n", slot, t,
                            kWalls[w], holes, sourceHoles);
                    failures++;
                }
                if (stacked && !GapOpen(shape, IsApertureForm(slot))) {
                    fprintf(stderr, "slot %d tier %d ink from %d: the open gap is sealed or filled\n", slot, t,
                            kWalls[w]);
                    failures++;
                }
            }
        }
    }

    free(atlas);
    free(srcAlpha);
}

// Count the ink runs in the rows above the letter of a dotted form.
// - a column holds ink when a pixel of those rows reaches the wall alpha
// - solidRuns counts the runs that hold a pixel of at least half tone
static int CountDotRuns(const uint8_t *atlas, const PortPixelFontGlyph &g, int rows, int wall, int *solidRuns)
{
    int runs = 0;
    bool inRun = false;
    bool solid = false;
    *solidRuns = 0;
    for (int x = 0; x <= (int)g.width; x++) {
        int strength = 0;
        for (int y = 0; y < rows && x < (int)g.width; y++) {
            if ((int)GlyphPixel(atlas, g, x, y) > strength)
                strength = (int)GlyphPixel(atlas, g, x, y);
        }
        if (strength >= wall) {
            inRun = true;
            solid = solid || strength >= 128;
            continue;
        }
        if (inRun) {
            runs++;
            *solidRuns += solid ? 1 : 0;
        }
        inRun = false;
        solid = false;
    }
    return runs;
}

// Prove that two dots above a letter stay two dots, clear of the letter.
// - each dot shows as an ink run of its own that holds a solid pixel
// - a clear row parts the dots from the letter below them
static void CheckDotsKept()
{
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildPhasedFont1(srcAlpha, srcW, srcH, propWidths);
    CHECK(PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     tiers));

    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier &tier = tiers[t];
        const int xRow = (int)tier.glyphs['x' - ' '].offsetY;
        for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            if (!IsDottedForm(slot))
                continue;
            const PortPixelFontGlyph &g = tier.glyphs[slot];
            const int rows = xRow - (int)g.offsetY;
            CHECK(rows >= 2 && rows < (int)g.height);
            if (rows < 2 || rows >= (int)g.height)
                continue;
            int solidRuns = 0;
            int gapRuns = 0;
            const int runs = CountDotRuns(atlas, g, rows - 1, 64, &solidRuns);
            if (runs != 2 || solidRuns != 2) {
                fprintf(stderr, "slot %d tier %d: %d dot runs, %d of them solid, source has 2 dots\n", slot, t, runs,
                        solidRuns);
                failures++;
            }
            // The last row above the letter holds no ink at all.
            for (int x = 0; x < (int)g.width; x++)
                gapRuns += GlyphPixel(atlas, g, x, rows - 1) != 0u ? 1 : 0;
            CHECK(gapRuns == 0);
        }
    }

    free(atlas);
    free(srcAlpha);
}

static void CheckTierSelection()
{
    // Non-STANDARD styles and slanted text must stay on fonts.txd.
    CHECK(PortPixelFontSelectTier(false, 0.0f, 0.30f, 0.60f, 1.0f) == -1);
    CHECK(PortPixelFontSelectTier(true, 0.15f, 0.30f, 0.60f, 1.0f) == -1);
    // Tiny shrunk text (< 7.5px) and large titles (> 18px) stay on fonts.txd.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.18f, 0.35f, 1.0f) == -1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.55f, 1.00f, 1.0f) == -1);
    // Extreme aspect squishing falls back to fonts.txd.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.10f, 0.60f, 1.0f) == -1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.70f, 0.60f, 1.0f) == -1);

    // Tier 0: aircraft telemetry (0.42), bottom badge pills (0.48), bottom radio (0.50).
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.21f, 0.42f, 1.0f) == 0);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.25f, 0.48f, 1.0f) == 0);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.27f, 0.52f, 1.0f) == 0);

    // Tier 1: bottom map zoom (0.55), menu descriptions (0.62), top footer (0.589), subtitles (0.643), SUBTITLE_BODY.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.28f, 0.55f, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.32f, 0.62f, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.40f, 0.589f, 0.8f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.3625f, 0.643f, 1.0f) == 1);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.475f, 0.696f, 0.8f) == 1);

    // Tier 2: medium STANDARD labels (0.72..0.90).
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.42f, 0.75f, 1.0f) == 2);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.48f, 0.88f, 1.0f) == 2);

    // Wide 800x240 mode maps the same visual scales to 2x-wide tiers 3..5.
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.25f, 0.48f, 1.0f, true) == 3);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.32f, 0.62f, 1.0f, true) == 4);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.40f, 0.589f, 0.8f, true) == 4);
    CHECK(PortPixelFontSelectTier(true, 0.0f, 0.42f, 0.75f, 1.0f, true) == 5);
    CHECK(PortPixelFontSelectTier(false, 0.0f, 0.30f, 0.60f, 1.0f, true) == -1);
}

static void CheckRuntimeBakeAndAtlasPacking()
{
    CHECK(PORT_PIXEL_FONT_GLYPH_COUNT == 156);
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildSyntheticFont1(srcAlpha, srcW, srcH, propWidths);

    // Uninitialized state reports NULL tiers.
    PortPixelFontSetTestTiers(NULL, false);
    CHECK(PortPixelFontGetTier(0) == NULL);

    // Invalid inputs must fail cleanly without writing out of bounds.
    CHECK(!PortPixelFontBakeFromFont1(NULL, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                      PORT_PIXEL_FONT_ATLAS_WIDTH * PORT_PIXEL_FONT_ATLAS_HEIGHT, tiers));
    CHECK(!PortPixelFontBakeFromFont1(srcAlpha, 32, 32, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                      PORT_PIXEL_FONT_ATLAS_WIDTH * PORT_PIXEL_FONT_ATLAS_HEIGHT, tiers));
    CHECK(!PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas, 1024u,
                                      tiers));

    // Bake all 6 tiers (3 normal 1x + 3 wide 2x) from synthetic 512x512 font1 alpha sheet.
    const bool baked =
        PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                   (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT, tiers);
    CHECK(baked);
    PortPixelFontSetTestTiers(tiers, true);

    // Track pixel occupancy to verify zero overlapping glyph boxes in the packed atlas.
    uint8_t *occupied = (uint8_t *)calloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT, 1);
    CHECK(occupied != NULL);

    int peakAlpha = 0;
    int prevNormalCapH = 0;
    int prevWideCapH = 0;
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier *tier = PortPixelFontGetTier(t);
        CHECK(tier != NULL);
        const int expectedHScale = (t < PORT_PIXEL_FONT_BASE_TIER_COUNT) ? 1 : 2;
        CHECK((int)tier->horizScale == expectedHScale);
        if (expectedHScale == 1) {
            CHECK(tier->capHeight > prevNormalCapH);
            prevNormalCapH = tier->capHeight;
        } else {
            CHECK(tier->capHeight > prevWideCapH);
            prevWideCapH = tier->capHeight;
            const PortPixelFontTier *base = PortPixelFontGetTier(t - PORT_PIXEL_FONT_BASE_TIER_COUNT);
            CHECK(base != NULL);
            CHECK(tier->capHeight == base->capHeight);
            CHECK(tier->cellHeight == base->cellHeight);
        }

        for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            const PortPixelFontGlyph &g = tier->glyphs[slot];
            CHECK(g.advance >= 2 * expectedHScale && g.advance <= 24 * expectedHScale);
            if (slot == 0 || slot == 63) {
                CHECK(g.width == 0 && g.height == 0);
                continue;
            }
            CHECK(g.width > 0 && g.height > 0);
            CHECK((int)g.atlasX >= 1 && (int)g.atlasY >= 1);
            CHECK((int)g.atlasX + (int)g.width < PORT_PIXEL_FONT_ATLAS_WIDTH);
            CHECK((int)g.atlasY + (int)g.height < PORT_PIXEL_FONT_ATLAS_HEIGHT);
            if (expectedHScale == 2) {
                const PortPixelFontGlyph &baseG = PortPixelFontGetTier(t - PORT_PIXEL_FONT_BASE_TIER_COUNT)->glyphs[slot];
                CHECK(g.width > baseG.width);
            }

            int glyphLit = 0;
            for (int py = 0; py < (int)g.height; py++) {
                for (int px = 0; px < (int)g.width; px++) {
                    size_t idx = (size_t)((int)g.atlasY + py) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH +
                                 (size_t)((int)g.atlasX + px);
                    CHECK(occupied[idx] == 0u);
                    occupied[idx] = 1u;
                    uint8_t a = atlas[idx];
                    if (a > peakAlpha)
                        peakAlpha = a;
                    if (a >= 200u)
                        glyphLit++;
                }
            }
            CHECK(glyphLit > 0);
        }

        // Edge tracking adds +horizScale physical pixels to visible glyphs and leaves spaces unchanged.
        CHECK(PortPixelFontAdvancePx(t, 33, true, 0) + expectedHScale == PortPixelFontAdvancePx(t, 33, true, 1));
        CHECK(PortPixelFontAdvancePx(t, 0, true, 0) == PortPixelFontAdvancePx(t, 0, true, 1));
        CHECK(PortPixelFontAdvancePx(t, 33, false, 0) == (int)tier->monoAdvance);
    }

    // Stems bake to full white whatever the tier is.
    CHECK(peakAlpha == 255);
    CHECK(PortPixelFontGetTier(-1) == NULL);
    CHECK(PortPixelFontGetTier(PORT_PIXEL_FONT_TIER_COUNT) == NULL);

    free(occupied);
    free(atlas);
    free(srcAlpha);
}

// Verify a glyph whose game width is narrower than its strokes still gets a free column.
static void CheckFreeColumnAfterStrokes()
{
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *srcAlpha = (uint8_t *)malloc((size_t)srcW * (size_t)srcH);
    uint8_t *atlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t propWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier tiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(srcAlpha != NULL && atlas != NULL);

    BuildSyntheticFont1(srcAlpha, srcW, srcH, propWidths);
    // The synthetic ink ends at column 21, so widths from 8 to 40 cover tight and loose glyphs.
    for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++)
        if (slot != 63)
            propWidths[slot] = (uint8_t)(8 + (slot % 9) * 4);
    CHECK(PortPixelFontBakeFromFont1(srcAlpha, srcW, srcH, propWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 24u, atlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     tiers));

    int widened = 0;
    int kept = 0;
    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier &tier = tiers[t];
        const int hScale = (int)tier.horizScale;
        const float scaleX = tier.baseScaleX * (float)hScale;
        for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            if (slot == 63)
                continue;
            const PortPixelFontGlyph &g = tier.glyphs[slot];
            CHECK(g.width > 0);
            // A stroke is a pixel at half opacity or more; softer pixels are edges.
            int lastStroke = -1;
            for (int y = 0; y < (int)g.height; y++) {
                const uint8_t *row = atlas + (size_t)((int)g.atlasY + y) * (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH;
                for (int x = 0; x < (int)g.width; x++)
                    if (row[(int)g.atlasX + x] >= 128u && x > lastStroke)
                        lastStroke = x;
            }
            const int strokeEnd = (int)g.offsetX + (lastStroke >= 0 ? lastStroke + 1 : (int)g.width);
            const int scaled = (int)floorf((float)propWidths[slot] * scaleX + 0.5f);
            CHECK((int)g.advance >= strokeEnd + hScale);
            if (scaled >= strokeEnd + hScale) {
                // A width that already clears the strokes is kept as the game gives it.
                CHECK((int)g.advance == scaled);
                kept++;
            } else {
                CHECK((int)g.advance == strokeEnd + hScale);
                widened++;
            }
        }
    }
    CHECK(widened > 0 && kept > 0);

    free(atlas);
    free(srcAlpha);
}

static void CheckExactPixelQuadsAcrossModes()
{
    PortPixelFontQuadCoords q;
    const uint8_t slotA = (uint8_t)('A' - ' ');
    const PortPixelFontTier *t1 = PortPixelFontGetTier(1);
    CHECK(t1 != NULL);
    const PortPixelFontGlyph &gA = t1->glyphs[slotA];

    // 400x240 gameplay (physScaleX = 1.0, visualScaleX = 1.0): exact 1:1 texel-to-pixel.
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.3f, 100.4f, 0.62f, true, 1.0f, 1.0f, 0.0f, &q));
    CHECK(IsInteger(q.x0) && IsInteger(q.y0) && IsInteger(q.x1) && IsInteger(q.y1));
    CHECK(Near(q.x1 - q.x0, (float)gA.width));
    CHECK(Near(q.y1 - q.y0, (float)gA.height));

    // 800x240 wide squeezed frontend (physScaleX = 1.6, visualScaleX = 0.8, originX = -50): exact 1:1 800px wide tier.
    const PortPixelFontTier *t4 = PortPixelFontGetTier(4);
    CHECK(t4 != NULL);
    const PortPixelFontGlyph &gWideA = t4->glyphs[slotA];
    CHECK(PortPixelFontComputeQuad(4, slotA, 117.3f, 100.4f, 0.62f, true, 1.6f, 0.8f, -50.0f, &q));
    float physX0 = (q.x0 - (-50.0f)) * 1.6f;
    float physX1 = (q.x1 - (-50.0f)) * 1.6f;
    CHECK(IsInteger(physX0) && IsInteger(physX1));
    CHECK(Near(physX1 - physX0, (float)gWideA.width));
    CHECK(IsInteger(q.y0) && IsInteger(q.y1));

    // 800x240 full-width HUD (physScaleX = 2.0, visualScaleX = 1.0, originX = 0): exact 1:1 800px quad and advance.
    CHECK(PortPixelFontComputeQuad(4, slotA, 40.3f, 100.4f, 0.62f, true, 2.0f, 1.0f, 0.0f, &q));
    CHECK(IsInteger(q.x0 * 2.0f) && IsInteger(q.x1 * 2.0f));
    CHECK(Near((q.x1 - q.x0) * 2.0f, (float)gWideA.width));
    float advNormal = PortPixelFontAdvanceLogical(1, slotA, true, 1, 1.0f);
    float advWide = PortPixelFontAdvanceLogical(4, slotA, true, 1, 1.0f);
    CHECK(fabsf(advWide - advNormal) <= 0.6f);

    // Symmetric +/- 1px edge passes shift quad bounds by exact +/- 1 physical pixel.
    PortPixelFontQuadCoords qBase, qLeft, qRight, qUp, qDown;
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qBase));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f - 1.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qLeft));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f + 1.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qRight));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f, 100.0f - 1.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qUp));
    CHECK(PortPixelFontComputeQuad(1, slotA, 40.0f, 100.0f + 1.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qDown));
    CHECK(Near(qBase.x0 - qLeft.x0, 1.0f) && Near(qRight.x0 - qBase.x0, 1.0f));
    CHECK(Near(qBase.y0 - qUp.y0, 1.0f) && Near(qDown.y0 - qBase.y0, 1.0f));

    // Space returns false (emits no quad).
    CHECK(!PortPixelFontComputeQuad(1, 0, 40.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &q));
}

static void CheckEuropeanScalingAndFallback()
{
    const uint8_t slotA = (uint8_t)('A' - ' ');

    // Text the game does not narrow stays at exact 1:1 width in a narrowing language.
    CHECK(Near(PortPixelFontHorizRatio(0, 0.25f, 0.48f, 1.0f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(1, 0.32f, 0.62f, 1.0f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(1, 0.40f, 0.589f, 0.8f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(1, 0.3625f, 0.643f, 1.0f, true, 1.0f), 1.0f));
    CHECK(Near(PortPixelFontHorizRatio(4, 0.40f, 0.589f, 0.8f, true, 1.0f), 1.0f));

    // European 0.8x SetScaleLang shrinks horizontal advance and quad width without altering height.
    const float euroRatioT0 = PortPixelFontHorizRatio(0, 0.25f * 0.8f, 0.48f, 1.0f, true, 1.0f);
    const float euroRatioT3 = PortPixelFontHorizRatio(3, 0.25f * 0.8f, 0.48f, 1.0f, true, 1.0f);
    CHECK(Near(euroRatioT0, 0.8f));
    CHECK(Near(euroRatioT3, 0.8f));

    const float euroFooterRatio = PortPixelFontHorizRatio(1, 0.40f * 0.8f, 0.589f, 0.8f, true, 1.0f);
    CHECK(euroFooterRatio > 0.75f && euroFooterRatio < 0.88f);
    const float euroSubRatio = PortPixelFontHorizRatio(1, 0.3625f * 0.8f, 0.643f, 1.0f, true, 1.0f);
    CHECK(euroSubRatio > 0.78f && euroSubRatio < 0.90f);

    // Help text and subtitle scales of the 400x240 screen: full-width HUD, then the 4:3 box.
    const float helpFullX = 0.52f * 0.625f;
    const float helpY = 1.1f * 240.0f / 448.0f;
    const float subFullX = 0.58f * 0.625f;
    const float subY = 1.22f * 240.0f / 448.0f;
    const float box = 0.8f;

    // A language the game does not narrow draws 1:1 glyphs in both layouts.
    CHECK(PortPixelFontHorizRatio(1, helpFullX, helpY, 1.0f, false, 1.0f) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, helpFullX * box, helpY, 1.0f, false, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, subFullX, subY, 1.0f, false, 1.0f) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, subFullX * box, subY, 1.0f, false, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(4, helpFullX * box, helpY, 1.0f, false, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(0, 0.25f * 0.8f, 0.48f, 1.0f, false, 1.0f) == 1.0f);

    // The 4:3 box alone never narrows text, whatever the language.
    CHECK(PortPixelFontHorizRatio(1, helpFullX * box, helpY, 1.0f, true, box) == 1.0f);
    CHECK(PortPixelFontHorizRatio(1, subFullX * box, subY, 1.0f, true, box) == 1.0f);

    // Narrowed text gets one ratio in both layouts.
    const float euroHelpFull = PortPixelFontHorizRatio(1, helpFullX * 0.8f, helpY, 1.0f, true, 1.0f);
    const float euroHelpBox = PortPixelFontHorizRatio(1, helpFullX * 0.8f * box, helpY, 1.0f, true, box);
    CHECK(euroHelpFull > 0.78f && euroHelpFull < 0.90f);
    CHECK(Near(euroHelpBox, euroHelpFull));
    const float euroSubBox = PortPixelFontHorizRatio(1, subFullX * 0.8f * box, subY, 1.0f, true, box);
    CHECK(Near(euroSubBox, PortPixelFontHorizRatio(1, subFullX * 0.8f, subY, 1.0f, true, 1.0f)));

    const float advEn = PortPixelFontAdvanceLogical(0, slotA, true, 1, 1.0f, 1.0f);
    const float advEu = PortPixelFontAdvanceLogical(0, slotA, true, 1, 1.0f, euroRatioT0);
    CHECK(Near(advEu, advEn * 0.8f));

    PortPixelFontQuadCoords qEn, qEu;
    CHECK(PortPixelFontComputeQuad(0, slotA, 40.0f, 100.0f, 0.48f, true, 1.0f, 1.0f, 0.0f, &qEn, 1.0f));
    CHECK(PortPixelFontComputeQuad(0, slotA, 40.0f, 100.0f, 0.48f, true, 1.0f, 1.0f, 0.0f, &qEu, euroRatioT0));
    CHECK(Near(qEu.x1 - qEu.x0, (qEn.x1 - qEn.x0) * 0.8f));
    CHECK(Near(qEu.y1 - qEu.y0, qEn.y1 - qEn.y0));

    // Pack all 155 full-width non-space slots across all 6 tiers without overflowing the 512x512 atlas.
    const int srcW = 512;
    const int srcH = 512;
    uint8_t *fullSrc = (uint8_t *)calloc((size_t)srcW * (size_t)srcH, 1);
    uint8_t *fullAtlas = (uint8_t *)malloc((size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT);
    uint8_t fullWidths[PORT_PIXEL_FONT_GLYPH_COUNT];
    PortPixelFontTier fullTiers[PORT_PIXEL_FONT_TIER_COUNT];
    CHECK(fullSrc != NULL && fullAtlas != NULL);

    const uint8_t unbakedSlot = 100u;
    for (int slot = 0; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
        fullWidths[slot] = (slot == 0) ? 12u : 30u;
        if (slot == 0 || slot == 63 || slot == (int)unbakedSlot)
            continue;
        int row = slot >> 4;
        int col = slot & 15;
        int x0 = col * 32;
        int y0 = row * 40;
        for (int py = 2; py < 38; py++) {
            for (int px = 1; px < 31; px++) {
                fullSrc[(size_t)(y0 + py) * (size_t)srcW + (size_t)(x0 + px)] = 255u;
            }
        }
    }

    CHECK(PortPixelFontBakeFromFont1(fullSrc, srcW, srcH, fullWidths, PORT_PIXEL_FONT_GLYPH_COUNT, 28u, fullAtlas,
                                     (size_t)PORT_PIXEL_FONT_ATLAS_WIDTH * (size_t)PORT_PIXEL_FONT_ATLAS_HEIGHT,
                                     fullTiers));
    PortPixelFontSetTestTiers(fullTiers, true);

    for (int t = 0; t < PORT_PIXEL_FONT_TIER_COUNT; t++) {
        const PortPixelFontTier *tier = PortPixelFontGetTier(t);
        CHECK(tier != NULL);
        for (int slot = 1; slot < PORT_PIXEL_FONT_GLYPH_COUNT; slot++) {
            if (slot == 63 || slot == (int)unbakedSlot)
                continue;
            const PortPixelFontGlyph &g = tier->glyphs[slot];
            CHECK(g.width > 0 && g.height > 0);
            CHECK((int)g.atlasX + (int)g.width < PORT_PIXEL_FONT_ATLAS_WIDTH);
            CHECK((int)g.atlasY + (int)g.height < PORT_PIXEL_FONT_ATLAS_HEIGHT);
        }
    }

    // Space slots stay eligible, while unbaked non-space and out-of-range slots fall back to fonts.txd.
    CHECK(PortPixelFontCanRenderSlot(1, 0));
    CHECK(PortPixelFontCanRenderSlot(1, 63));
    CHECK(PortPixelFontCanRenderSlot(1, slotA));
    CHECK(!PortPixelFontCanRenderSlot(1, unbakedSlot));
    CHECK(!PortPixelFontCanRenderSlot(1, PORT_PIXEL_FONT_GLYPH_COUNT));
    CHECK(!PortPixelFontComputeQuad(1, unbakedSlot, 40.0f, 100.0f, 0.62f, true, 1.0f, 1.0f, 0.0f, &qEu));

    free(fullAtlas);
    free(fullSrc);
}

int main()
{
    CheckTierSelection();
    CheckRuntimeBakeAndAtlasPacking();
    CheckFreeColumnAfterStrokes();
    CheckGridFit();
    CheckShapesKept();
    CheckDotsKept();
    CheckExactPixelQuadsAcrossModes();
    CheckEuropeanScalingAndFallback();
    if (failures)
        return 1;
    printf("pixel font ok\n");
    return 0;
}
