// Host unit tests of the frame path sync: its matrices equal the whole hierarchy sync's bit for bit
#include <rwcore.h>

#include <stdio.h>
#include <string.h>

// The globals of RenderWare's core, which only the dirty list reads
void *RwEngineInstance;

namespace {

int failures;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

const int FRAMES = 8;
// A chain down to a deep frame, a second branch off it, and bones beside it
const int PARENTS[FRAMES] = {-1, 0, 1, 2, 1, 2, 5, 0};
const int DEEP = 3;
const int BRANCH = 4;
const int BONES[] = {5, 6, 7};

struct Tree {
    RwFrame frames[FRAMES];
};

unsigned state = 0x2545F491u;

float Random()
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return (float)(int)state / 1073741824.0f;
}

void RandomMatrix(RwMatrix *matrix, unsigned flags)
{
    RwV3d *rows[4] = {&matrix->right, &matrix->up, &matrix->at, &matrix->pos};
    for (int i = 0; i < 4; i++) {
        rows[i]->x = Random();
        rows[i]->y = Random();
        rows[i]->z = Random() * (i == 3 ? 1000.0f : 1.0f);
    }
    rwMatrixSetFlags(matrix, flags);
}

void Build(Tree *tree)
{
    memset(tree, 0, sizeof(*tree));
    for (int i = 0; i < FRAMES; i++) {
        RwFrame *frame = &tree->frames[i];
        frame->root = &tree->frames[0];
        rwLinkListInitialize(&frame->objectList);
        // One frame is flagged as the identity, which the multiply skips
        RandomMatrix(&frame->modelling, i == 2 ? rwMATRIXTYPEORTHONORMAL | rwMATRIXINTERNALIDENTITY
                                               : rwMATRIXTYPEORTHONORMAL);
        RandomMatrix(&frame->ltm, 0);
        if (PARENTS[i] >= 0) {
            RwFrame *parent = &tree->frames[PARENTS[i]];
            rwObjectSetParent(frame, parent);
            frame->next = parent->child;
            parent->child = frame;
        }
    }
}

bool Same(const RwMatrix &a, const RwMatrix &b)
{
    return !memcmp(&a.right, &b.right, sizeof(RwV3d)) && !memcmp(&a.up, &b.up, sizeof(RwV3d)) &&
           !memcmp(&a.at, &b.at, sizeof(RwV3d)) && !memcmp(&a.pos, &b.pos, sizeof(RwV3d)) &&
           rwMatrixGetFlags(&a) == rwMatrixGetFlags(&b);
}

void Copy(Tree *to, const Tree *from)
{
    Build(to);
    for (int i = 0; i < FRAMES; i++) {
        to->frames[i].modelling = from->frames[i].modelling;
        to->frames[i].ltm = from->frames[i].ltm;
        rwObjectSetPrivateFlags(&to->frames[i], rwObjectGetPrivateFlags(&from->frames[i]));
    }
}

// Marks one frame changed, as RwFrameUpdateObjects does
void Dirty(Tree *tree, int index)
{
    rwObjectSetPrivateFlags(&tree->frames[0],
                            rwObjectGetPrivateFlags(&tree->frames[0]) | rwFRAMEPRIVATEHIERARCHYSYNCLTM);
    rwObjectSetPrivateFlags(&tree->frames[index],
                            rwObjectGetPrivateFlags(&tree->frames[index]) | rwFRAMEPRIVATESUBTREESYNCLTM);
}

}  // namespace

int main()
{
    static Tree path, full, before;
    for (int round = 0; round < 200; round++) {
        // All matrices are current first, then one frame changes
        Build(&path);
        Dirty(&path, 0);
        _rwFrameSyncHierarchyLTM(&path.frames[0]);
        const int changed = round % FRAMES;
        RandomMatrix(&path.frames[changed].modelling, rwMATRIXTYPEORTHONORMAL);
        Dirty(&path, changed);
        Copy(&full, &path);
        Copy(&before, &path);

        const RwInt32 rootFlags = rwObjectGetPrivateFlags(&path.frames[0]) & rwFRAMEPRIVATESUBTREESYNCLTM;
        if (rootFlags)
            path.frames[0].ltm = path.frames[0].modelling;
        CHECK(_rwFramePortSyncPathLTM(&path.frames[0], rootFlags) == rootFlags);
        _rwFramePortSyncPathLTM(&path.frames[DEEP], rootFlags);
        _rwFramePortSyncPathLTM(&path.frames[BRANCH], rootFlags);
        _rwFrameSyncHierarchyLTM(&full.frames[0]);

        for (int i = 0; i <= BRANCH; i++) {
            CHECK(Same(path.frames[i].ltm, full.frames[i].ltm));
            CHECK(rwObjectGetPrivateFlags(&path.frames[i]) == rwObjectGetPrivateFlags(&before.frames[i]));
        }
        // Frames off the paths keep what they had
        for (int i = 0; i < 3; i++)
            CHECK(Same(path.frames[BONES[i]].ltm, before.frames[BONES[i]].ltm));
        if (changed == 0)
            CHECK(!Same(path.frames[BONES[0]].ltm, full.frames[BONES[0]].ltm));
    }
    return failures ? 1 : 0;
}
