// Stand-ins for what streaming couldn't load (#5711, #5712): MissingAssets.h. Not PC's.
#include "MissingAssets.h"

#include <stdlib.h>
#include <string.h>

#include "../Collision/ColModel.h"
#include "../Core/UserSettings.h"
#include "../ModelInfo/ModelInfo.h"
#include "../RwStuff/MemoryMgr.h"

static int32 gShown = -1;
static RwTexDictionary *gParentTxd;
static RwTexture *gCheckerTexture;
static RwTexture *gMissingTexture;

// the checker: 64 x 64 pixels of 8 x 8 cells, black and magenta (the colours most tools use for a missing texture)
#define MISSING_CHECKER_SIZE 64
#define MISSING_CHECKER_CELL 8
// the label: MISSING in black on magenta, 5 x 7 letters drawn 3 times their size with a column between letters
#define MISSING_LABEL_WIDTH 128
#define MISSING_LABEL_HEIGHT 32
#define MISSING_LABEL_SCALE 3
// the box of a model with no collision bounds, in metres
#define MISSING_BOX_DEFAULT_HALF 1.0f
// the width of one MISSING label on a box's side, in metres
#define MISSING_LABEL_METRES 4.0f
// the least half-size of a side, so a flat model (a LOD plane) still makes a box that's seen
#define MISSING_BOX_LEAST_HALF 0.1f

// the letters of MISSING, each 7 rows of 5 bits (the top row first, the left column the high bit)
static const uint8 gLetters[7][7] = {
    {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11},  // M
    {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f},  // I
    {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e},  // S
    {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e},  // S
    {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f},  // I
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11},  // N
    {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e},  // G
};

bool MissingAssetsShown()
{
    if (gShown < 0)
    {
        char value[16];
        gShown = UserSettingsGetNamed("ShowMissingAssets", value, sizeof(value)) ? atoi(value) != 0 : 1;
    }
    return gShown != 0;
}

static void SetPixel(uint8 *pPixels, int32 width, int32 x, int32 y, bool bBlack)
{
    uint8 *p = &pPixels[(y * width + x) * 4];
    p[0] = bBlack ? 0 : 255;  // red
    p[1] = 0;                 // green
    p[2] = bBlack ? 0 : 255;  // blue
    p[3] = 255;
}

// a texture from 32-bit pixels, as CreateCarColourTexture makes its own
static RwTexture *CreateTexture(uint8 *pPixels, int32 width, int32 height, const char *pName)
{
    RwImage *pImage = RwImageCreate(width, height, 32);
    int32 w, h, d, f;

    RwImageSetPixels(pImage, pPixels);
    RwImageSetStride(pImage, width * 4);
    RwImageFindRasterFormat(pImage, rwRASTERTYPETEXTURE, &w, &h, &d, &f);
    RwRaster *pRaster = RwRasterCreate(w, h, d, f);
    RwRasterSetFromImage(pRaster, pImage);
    RwImageDestroy(pImage);

    RwTexture *pTexture = RwTextureCreate(pRaster);
    RwTextureSetName(pTexture, pName);
    RwTextureSetFilterMode(pTexture, rwFILTERNEAREST);
    RwTextureSetAddressing(pTexture, rwTEXTUREADDRESSWRAP);
    return pTexture;
}

void MissingAssetsInit()
{
    if (!MissingAssetsShown() || gParentTxd)
        return;

    uint8 *pPixels = (uint8 *)CMemoryMgr::Malloc(MISSING_LABEL_WIDTH * MISSING_LABEL_HEIGHT * 4, 0);

    for (int32 y = 0; y < MISSING_CHECKER_SIZE; y++)
        for (int32 x = 0; x < MISSING_CHECKER_SIZE; x++)
            SetPixel(pPixels, MISSING_CHECKER_SIZE, x, y, ((x / MISSING_CHECKER_CELL) + (y / MISSING_CHECKER_CELL)) & 1);
    gCheckerTexture = CreateTexture(pPixels, MISSING_CHECKER_SIZE, MISSING_CHECKER_SIZE, "missing_checker");

    // the label centred: 7 letters of 5 columns and a column between them, 7 rows
    const int32 textWidth = (7 * 6 - 1) * MISSING_LABEL_SCALE;
    const int32 left = (MISSING_LABEL_WIDTH - textWidth) / 2;
    const int32 top = (MISSING_LABEL_HEIGHT - 7 * MISSING_LABEL_SCALE) / 2;
    for (int32 y = 0; y < MISSING_LABEL_HEIGHT; y++)
    {
        for (int32 x = 0; x < MISSING_LABEL_WIDTH; x++)
        {
            int32 col = (x - left) / MISSING_LABEL_SCALE, row = (y - top) / MISSING_LABEL_SCALE;
            bool bInk = x >= left && y >= top && col < 7 * 6 && row < 7 && col % 6 < 5 &&
                        (gLetters[col / 6][row] >> (4 - col % 6)) & 1;
            SetPixel(pPixels, MISSING_LABEL_WIDTH, x, y, bInk);
        }
    }
    gMissingTexture = CreateTexture(pPixels, MISSING_LABEL_WIDTH, MISSING_LABEL_HEIGHT, "missing_label");
    CMemoryMgr::Free(pPixels);

    gParentTxd = RwTexDictionaryCreate();
}

RwTexDictionary *MissingAssetsParentTxd()
{
    return gParentTxd;
}

RwTexture *MissingAssetsCheckerTexture()
{
    return gCheckerTexture;
}

RpAtomic *MissingAssetsCreateAtomic(int32 index)
{
    CBaseModelInfo *pModelInfo = CModelInfo::GetModelInfo(index);
    RwV3d mid = {0.0f, 0.0f, MISSING_BOX_DEFAULT_HALF};
    float half[3] = {MISSING_BOX_DEFAULT_HALF, MISSING_BOX_DEFAULT_HALF, MISSING_BOX_DEFAULT_HALF};

    if (gMissingTexture == NULL)
        return NULL;
    if (pModelInfo && pModelInfo->HasColModel())
    {
        const CVector &min = pModelInfo->GetBoundingBox().GetBoundBoxMin();
        const CVector &max = pModelInfo->GetBoundingBox().GetBoundBoxMax();
        mid.x = (min.x + max.x) / 2.0f;
        mid.y = (min.y + max.y) / 2.0f;
        mid.z = (min.z + max.z) / 2.0f;
        half[0] = (max.x - min.x) / 2.0f;
        half[1] = (max.y - min.y) / 2.0f;
        half[2] = (max.z - min.z) / 2.0f;
    }
    for (int32 i = 0; i < 3; i++)
        if (!(half[i] >= MISSING_BOX_LEAST_HALF))
            half[i] = MISSING_BOX_LEAST_HALF;

    RpGeometry *pGeometry =
        RpGeometryCreate(24, 12, rpGEOMETRYPOSITIONS | rpGEOMETRYTEXTURED | rpGEOMETRYPRELIT | rpGEOMETRYMODULATEMATERIALCOLOR);
    if (pGeometry == NULL)
        return NULL;
    RpMaterial *pMaterial = RpMaterialCreate();
    RpMaterialSetTexture(pMaterial, gMissingTexture);

    RpMorphTarget *pMorphTarget = RpGeometryGetMorphTarget(pGeometry, 0);
    RwV3d *pVerts = RpMorphTargetGetVertices(pMorphTarget);
    RwTexCoords *pTexCoords = RpGeometryGetVertexTexCoords(pGeometry, rwTEXTURECOORDINATEINDEX0);
    RwRGBA *pColours = RpGeometryGetPreLightColors(pGeometry);
    RpTriangle *pTriangles = RpGeometryGetTriangles(pGeometry);

    // each face: its outward axis, its up axis (z for the sides, y for the top and bottom) and its right (forward,
    // the inward axis, crossed with up), so the label reads the right way round from outside. The corners go
    // bottom-left, bottom-right, top-right, top-left: counter-clockwise seen from outside, as the game's models are
    static const int8 faces[6][2][3] = {
        {{1, 0, 0}, {0, 0, 1}},  {{-1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}},
        {{0, -1, 0}, {0, 0, 1}}, {{0, 0, 1}, {0, 1, 0}},  {{0, 0, -1}, {0, 1, 0}},
    };
    static const float cornerU[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    static const float cornerV[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    for (int32 face = 0; face < 6; face++)
    {
        const int8 *n = faces[face][0], *u = faces[face][1];
        // right = (-n) x u
        int8 r[3] = {(int8)-(n[1] * u[2] - n[2] * u[1]), (int8)-(n[2] * u[0] - n[0] * u[2]),
                     (int8)-(n[0] * u[1] - n[1] * u[0])};
        // the label repeats about every MISSING_LABEL_METRES across and a quarter of that up, so it keeps its shape
        // and can be read on a big box (the texture wraps)
        float width = 0.0f, height = 0.0f;
        for (int32 k = 0; k < 3; k++)
        {
            width += r[k] * r[k] * half[k] * 2.0f;
            height += u[k] * u[k] * half[k] * 2.0f;
        }
        float tilesU = (float)(int32)(width / MISSING_LABEL_METRES + 0.5f);
        float tilesV = (float)(int32)(height * 4.0f / MISSING_LABEL_METRES + 0.5f);
        if (tilesU < 1.0f)
            tilesU = 1.0f;
        if (tilesV < 1.0f)
            tilesV = 1.0f;
        for (int32 c = 0; c < 4; c++)
        {
            float sr = c == 0 || c == 3 ? -1.0f : 1.0f, su = c < 2 ? -1.0f : 1.0f;
            float p[3];
            for (int32 k = 0; k < 3; k++)
                p[k] = (n[k] + sr * r[k] + su * u[k]) * half[k];
            RwV3d *pV = &pVerts[face * 4 + c];
            pV->x = mid.x + p[0];
            pV->y = mid.y + p[1];
            pV->z = mid.z + p[2];
            pTexCoords[face * 4 + c].u = cornerU[c] * tilesU;
            pTexCoords[face * 4 + c].v = cornerV[c] * tilesV;
            pColours[face * 4 + c].red = pColours[face * 4 + c].green = pColours[face * 4 + c].blue = 255;
            pColours[face * 4 + c].alpha = 255;
        }
        RpGeometryTriangleSetVertexIndices(pGeometry, &pTriangles[face * 2], face * 4, face * 4 + 1, face * 4 + 2);
        RpGeometryTriangleSetMaterial(pGeometry, &pTriangles[face * 2], pMaterial);
        RpGeometryTriangleSetVertexIndices(pGeometry, &pTriangles[face * 2 + 1], face * 4, face * 4 + 2, face * 4 + 3);
        RpGeometryTriangleSetMaterial(pGeometry, &pTriangles[face * 2 + 1], pMaterial);
    }
    RpMaterialDestroy(pMaterial);

    RwSphere sphere;
    RpMorphTargetCalcBoundingSphere(pMorphTarget, &sphere);
    RpMorphTargetSetBoundingSphere(pMorphTarget, &sphere);
    RpGeometryUnlock(pGeometry);

    RpAtomic *pAtomic = RpAtomicCreate();
    RpAtomicSetGeometry(pAtomic, pGeometry, 0);
    RpGeometryDestroy(pGeometry);
    RwFrame *pFrame = RwFrameCreate();
    RwFrameSetIdentity(pFrame);
    RpAtomicSetFrame(pAtomic, pFrame);
    return pAtomic;
}
