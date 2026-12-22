#include "coll_select_3ds.h"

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

const int SECTIONS = 12;
const int PIECES = 240;
const int MODELS = 40;
const int MOVERS = 6;

struct Sphere {
    float x, y, z, radius;
};

// Balls stand for triangles, and a section's box may leave out part of its own.
struct Model {
    Sphere piece[PIECES];
    float low[SECTIONS][3], high[SECTIONS][3];
    int first[SECTIONS + 1];
};

static Model models[MODELS];
static PortCollSelectTable table;
static int used[PORT_COLL_SELECT_REUSE + 1];

static float Random(float low, float high)
{
    return low + (high - low) * (float)(rand() / (double)RAND_MAX);
}

static void MakeModel(Model *model, float spread)
{
    for (int s = 0; s < SECTIONS; s++) {
        model->first[s] = s * PIECES / SECTIONS;
        const float x = Random(-spread, spread), y = Random(-spread, spread), z = Random(-2.0f, 2.0f);
        for (int i = model->first[s]; i < (s + 1) * PIECES / SECTIONS; i++) {
            Sphere piece = {x + Random(-3.0f, 3.0f), y + Random(-3.0f, 3.0f), z + Random(-1.0f, 1.0f),
                            Random(0.0f, 1.0f)};
            model->piece[i] = piece;
        }
        model->low[s][0] = x - 3.0f, model->low[s][1] = y - 3.0f, model->low[s][2] = z - 1.0f;
        model->high[s][0] = x + 3.0f, model->high[s][1] = y + 3.0f, model->high[s][2] = z + 1.0f;
    }
    model->first[SECTIONS] = PIECES;
}

static bool TouchesBox(const Model &model, int s, const Sphere &a)
{
    const float centre[3] = {a.x, a.y, a.z};
    for (int i = 0; i < 3; i++)
        if (centre[i] + a.radius < model.low[s][i] || centre[i] - a.radius > model.high[s][i])
            return false;
    return true;
}

static bool Touches(const Sphere &piece, const Sphere &a)
{
    const float dx = piece.x - a.x, dy = piece.y - a.y, dz = piece.z - a.z;
    return sqrtf(dx * dx + dy * dy + dz * dz) < piece.radius + a.radius;
}

static int Scan(const Model &model, const Sphere &a, int *picked)
{
    int count = 0;
    for (int s = 0; s < SECTIONS; s++)
        if (TouchesBox(model, s, a))
            for (int i = model.first[s]; i < model.first[s + 1]; i++)
                if (Touches(model.piece[i], a))
                    picked[count++] = i;
    return count;
}

static int Listed(const Model &model, const void *mover, const Sphere &a, int *picked)
{
    PortCollSelectEntry *entry;
    PortCollSelectUse use = PortCollSelectFind(&table, mover, &model, &model, a.x, a.y, a.z, a.radius, &entry);
    used[use]++;
    if (use == PORT_COLL_SELECT_SCAN)
        return -1;
    if (use == PORT_COLL_SELECT_FILL) {
        Sphere wide = a;
        wide.radius = entry->reach + PORT_COLL_SELECT_SLACK;
        for (int s = 0; s < SECTIONS; s++)
            if (TouchesBox(model, s, wide))
                for (int i = model.first[s]; i < model.first[s + 1]; i++)
                    if (Touches(model.piece[i], wide) && !PortCollSelectAdd(entry, s, i))
                        return -1;
    }
    int count = 0, next = 0;
    for (int run = 0; run < entry->sections; run++) {
        if (TouchesBox(model, entry->section[run], a))
            for (int i = next; i < entry->end[run]; i++)
                if (Touches(model.piece[entry->triangle[i]], a))
                    picked[count++] = entry->triangle[i];
        next = entry->end[run];
    }
    return count;
}

static void Compare(const Model &model, const void *mover, const Sphere &a)
{
    int scanned[PIECES], listed[PORT_COLL_SELECT_TRIANGLES];
    const int count = Scan(model, a, scanned);
    const int short_ = Listed(model, mover, a, listed);
    if (short_ < 0)
        return;
    CHECK(short_ == count);
    CHECK(short_ != count || !memcmp(scanned, listed, count * sizeof(scanned[0])));
}

// Movers walk, jump and change radius against many models, which change at times.
static void TestSameAsScan()
{
    memset(&table, 0, sizeof(table));
    memset(used, 0, sizeof(used));
    for (int i = 0; i < MODELS; i++)
        MakeModel(&models[i], i % 4 ? 20.0f : 3.0f);
    static char movers[MOVERS][64];
    Sphere at[MOVERS];
    for (int m = 0; m < MOVERS; m++) {
        Sphere start = {Random(-10.0f, 10.0f), Random(-10.0f, 10.0f), 0.0f, m % 2 ? 1.3f : 3.0f};
        at[m] = start;
    }
    for (int frame = 0; frame < 6000; frame++) {
        if (frame % 97 == 0) {
            Model *changed = &models[rand() % MODELS];
            MakeModel(changed, 10.0f);
            PortCollSelectForget(&table, changed);
        }
        for (int m = 0; m < MOVERS; m++) {
            const float step = 0.08f * m;
            at[m].x += Random(-step, step), at[m].y += Random(-step, step), at[m].z = Random(-0.1f, 0.1f);
            if (rand() % 200 == 0)
                at[m].x = Random(-20.0f, 20.0f), at[m].y = Random(-20.0f, 20.0f);
            Sphere a = at[m];
            a.radius += Random(0.0f, 0.1f);
            for (int near = 0; near < 5; near++)
                Compare(models[(m * 5 + near + frame / 500) % MODELS], movers[m], a);
        }
    }
    CHECK(used[PORT_COLL_SELECT_REUSE] > used[PORT_COLL_SELECT_FILL] * 4);
    CHECK(used[PORT_COLL_SELECT_FILL] > 1000);
    CHECK(used[PORT_COLL_SELECT_SCAN] > 1000);
}

static PortCollSelectUse Ask(float x, float radius, PortCollSelectEntry **entry, const void *planes = &models[0])
{
    return PortCollSelectFind(&table, &used, &models[0], planes, x, 0.0f, 0.0f, radius, entry);
}

static void TestUses()
{
    memset(&table, 0, sizeof(table));
    PortCollSelectEntry *entry;
    // A list is taken at the second visit to a place and serves from then on.
    CHECK(Ask(0.0f, 1.0f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(0.5f, 1.0f, &entry) == PORT_COLL_SELECT_FILL);
    CHECK(Ask(1.4f, 1.0f, &entry) == PORT_COLL_SELECT_REUSE);
    // A larger radius leaves less room to move.
    CHECK(Ask(0.6f, 1.8f, &entry) == PORT_COLL_SELECT_REUSE);
    CHECK(Ask(1.4f, 1.8f, &entry) == PORT_COLL_SELECT_FILL);
    // A list left after one use is not worth another at once.
    CHECK(Ask(1.4f, 1.8f, &entry) == PORT_COLL_SELECT_REUSE);
    CHECK(Ask(9.0f, 1.8f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(9.0f, 1.8f, &entry) == PORT_COLL_SELECT_FILL);
    // Other planes, a forgotten model and odd numbers never meet an old list.
    CHECK(Ask(9.0f, 1.8f, &entry, &models[1]) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(9.0f, 1.8f, &entry) == PORT_COLL_SELECT_REUSE);
    PortCollSelectForget(&table, &models[0]);
    CHECK(Ask(9.0f, 1.8f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(9.0f, 1.8f, &entry) == PORT_COLL_SELECT_FILL);
    CHECK(Ask(NAN, 1.8f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(NAN, 1.8f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(9.0f, NAN, &entry) == PORT_COLL_SELECT_SCAN && !entry);
    CHECK(Ask(9.0f, 65.0f, &entry) == PORT_COLL_SELECT_SCAN && !entry);
}

static void TestFull()
{
    memset(&table, 0, sizeof(table));
    PortCollSelectEntry *entry;
    Ask(0.0f, 1.0f, &entry);
    CHECK(Ask(0.0f, 1.0f, &entry) == PORT_COLL_SELECT_FILL);
    for (int i = 0; i < PORT_COLL_SELECT_TRIANGLES; i++)
        CHECK(PortCollSelectAdd(entry, i / 10, i));
    CHECK(entry->sections == 4 && entry->end[0] == 10 && entry->end[3] == PORT_COLL_SELECT_TRIANGLES);
    CHECK(!PortCollSelectAdd(entry, 3, 99));
    // A place with too many triangles stays with the full scan.
    CHECK(Ask(0.0f, 1.0f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(5.0f, 1.0f, &entry) == PORT_COLL_SELECT_SCAN);
    CHECK(Ask(5.0f, 1.0f, &entry) == PORT_COLL_SELECT_FILL);
    for (int i = 0; i < PORT_COLL_SELECT_SECTIONS; i++)
        CHECK(PortCollSelectAdd(entry, i, i));
    CHECK(!PortCollSelectAdd(entry, PORT_COLL_SELECT_SECTIONS, 7));
    CHECK(Ask(5.0f, 1.0f, &entry) == PORT_COLL_SELECT_SCAN);
}

int main()
{
    srand(1);
    TestSameAsScan();
    TestUses();
    TestFull();
    if (failures)
        fprintf(stderr, "%d failures\n", failures);
    return failures ? 1 : 0;
}
