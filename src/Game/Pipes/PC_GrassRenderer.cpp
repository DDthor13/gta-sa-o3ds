#include "PC_GrassRenderer.h"

#include "../Core/General.h"
#include "../Effects/fx.h"
#include "../Maths/Maths.h"
// the original's file works out Camera.h and handlingMgr.h's constants at startup (850800-8508a0, #383)
#include "../Core/Camera.h"
#include "../Vehicles/handlingMgr.h"
#ifdef PLATFORM_3DS
// task-6.53: plants drawn in batches
#include "grass_3ds.h"
#endif

// The file's .bss, from c02db8: the plain globals defined last to first, then the header constants, then
// m_vecCameraPos and PPTriPlantBuffer, dynamically initialised, in the order they're met
CVector CGrassRenderer::m_vecCameraPos;
static RwTexture *_pPlantTexture;
float CGrassRenderer::m_closeDist;
float CGrassRenderer::m_windBending;
float CGrassRenderer::m_farDist = GRASS_DEFAULT_FAR_ALPHA_DIST;
// libGTASA's DWARF has it as this file's static (PC_GrassRenderer.cpp:87, no location: mobile never reads it); the
// exe's .data has it right after m_farDist (8d1330) with 0xFFFF, so it's defined here
static uint16 m_currScanCode = 0xFFFF;

static CPPTriPlantBuffer PPTriPlantBuffer;

CGrassRenderer::CGrassRenderer()
{
}

CGrassRenderer::~CGrassRenderer()
{
}

void CGrassRenderer::Shutdown()
{
}

void CGrassRenderer::SetCurrentScanCode(uint16 currScanCode)
{
    m_currScanCode = currScanCode;
}

void CGrassRenderer::AddTriPlant(PPTriPlant *pSrcPlant, uint32 ePlantModelSet)
{
    PPTriPlantBuffer.ChangeCurrentPlantModelsSet(ePlantModelSet);

    PPTriPlant *pDstPlant = PPTriPlantBuffer.GetPPTriPlantPtr(1);

    *pDstPlant = *pSrcPlant;

    PPTriPlantBuffer.IncreaseBufferIndex(ePlantModelSet, 1);
}

void CGrassRenderer::FlushTriPlantBuffer()
{
    PPTriPlantBuffer.Flush();
}

bool8 CGrassRenderer::SetPlantModelsTab(uint32 index, RpAtomic **plantModels)
{
    return PPTriPlantBuffer.SetPlantModelsTab(index, plantModels);
}

RpAtomic **CGrassRenderer::GetPlantModelsTab(uint32 index)
{
    return PPTriPlantBuffer.GetPlantModelsTab(index);
}

void CGrassRenderer::SetGlobalCameraPos(const CVector &camPos)
{
    m_vecCameraPos = camPos;
}

void CGrassRenderer::SetCloseFarAlphaDist(float closeDist, float farDist)
{
    m_closeDist = closeDist;
    m_farDist = farDist;
}

void CGrassRenderer::SetGlobalWindBending(float bending)
{
    m_windBending = bending;
}

static RpMaterial *setMatColourAndTextureCB(RpMaterial *pMat, void *pData)
{
    RwRGBA *pCol = (RwRGBA *)pData;

    pMat->color = *pCol;

    RwTexture *pOldTexture = pMat->texture;
    if (pOldTexture != _pPlantTexture)
    {
        RpMaterialSetTexture(pMat, _pPlantTexture);
    }

    return pMat;
}

static void SetMaterialColourAndTexture(RpAtomic *pAtomic, RwRGBA color, RwTexture *pTexture)
{
    RpGeometry *pGeom = RpAtomicGetGeometry(pAtomic);

    _pPlantTexture = pTexture;

    RpGeometryForAllMaterials(pGeom, setMatColourAndTextureCB, &color);
}

// Android's body. The alpha is an if/else, as libGTASA's rows have it (the test at 291, the fade at 297; Android stores
// srcAlpha first and then overwrites it, reported as gtasa-android-matching#2423). The history is in the journals,
// 2026-11-07 to 2026-11-18, and the symptoms they cite.
RwBool CGrassRenderer::DrawTriPlants(PPTriPlant *triPlants, RwInt32 numTriPlants, RpAtomic **plantModelsTab,
                                     RwMatrix *pLTM)
{
    int32 TriIdx;

    // TriIdx is stepped in two places, the far test's arm and the end of the body, not in Android's `for` header:
    // libGTASA has the loop's one step (2cd6b2) on the loop's line at the keyword's column (242:3). In r15c splices of
    // Android's file the header's `TriIdx++` keeps its `++` column and a single step at the end of the body its own
    // line; only two steps, merged into one, take the keyword's column (a step-less `for` gives the same rows). On PC
    // the two steps keep the three induction pointers apart, as the original's; Android's `for` merges them
    TriIdx = 0;
#ifdef PLATFORM_3DS
    // task-6.78: view for the kept sets
    // task-6.93: superseded, the drawn plant count for the random state: int32 keptPlants = 0;
    {
        RwV3d camera = {m_vecCameraPos.x, m_vecCameraPos.y, m_vecCameraPos.z};
        PortGrassKeptView(&camera, m_closeDist - 2.0f, m_windBending);
    }
#endif
    while (TriIdx < numTriPlants)
    {
        PPTriPlant *pCurrTriPlant = &triPlants[TriIdx];

        const CVector *v1 = &pCurrTriPlant->V1;
        const CVector *v2 = &pCurrTriPlant->V2;
        const CVector *v3 = &pCurrTriPlant->V3;

        CVector diff = pCurrTriPlant->center - m_vecCameraPos;
        const float dist = diff.Magnitude();

        float farDist = 0.0f;
        if (g_fx.GetFxQuality() >= FX_QUALITY_HIGH)
        {
            farDist = m_farDist;
        }
        else
        {
            farDist = m_farDist * 0.5f;
        }

#ifdef PLATFORM_3DS
        // task-6.115: a test script step's reach
        // task-6.120: else decision-25's; greach 0 0 the game's
        float fadeLength = GRASS_FAR_FADE_DIST;
        PortGrassReach(&farDist, &fadeLength);
        const float farFadeLimit = farDist + fadeLength;
#else
        const float farFadeLimit = farDist + GRASS_FAR_FADE_DIST;
#endif

        if (dist > farFadeLimit)
        {
            TriIdx++;
            continue;
        }

        RpAtomic *pAtomic = plantModelsTab[pCurrTriPlant->model_id];

        RwFrame *pFrame = RpAtomicGetFrame(pAtomic);

        RwMatrix *pRwMatrix = RwFrameGetMatrix(pFrame);

        CGeneral::SetRandomSeed(pCurrTriPlant->seed);

        RwRGBA PCcolour;
        const uint8 srcAlpha = pCurrTriPlant->color.alpha;
        if (dist < farDist)
            PCcolour.alpha = srcAlpha;
        else
        {
#ifdef PLATFORM_3DS
            int32 alpha = CMaths::Floor((farFadeLimit - dist) / fadeLength * srcAlpha);
#else
            int32 alpha = CMaths::Floor((farFadeLimit - dist) / GRASS_FAR_FADE_DIST * srcAlpha);
#endif
            // #4452: the alpha and intensity clamp to a byte's 255
            alpha = CMaths::Min(alpha, 255.0f);
            alpha = CMaths::Max(alpha, 0.0f);
            PCcolour.alpha = alpha;
        }

        const int16 intensityVar = pCurrTriPlant->intensity_var;
        uint16 intensity = pCurrTriPlant->intensity;
        intensity = CMaths::Min(intensity, 255.0f);

        PCcolour.red = (pCurrTriPlant->color.red * intensity) >> 8;
        PCcolour.green = (pCurrTriPlant->color.green * intensity) >> 8;
        PCcolour.blue = (pCurrTriPlant->color.blue * intensity) >> 8;

        SetMaterialColourAndTexture(pAtomic, PCcolour, pCurrTriPlant->texture_ptr);

        const int32 count = pCurrTriPlant->num_plants;
#ifdef PLATFORM_3DS
        // task-6.78: kept vertices drawn, else built once
        // - a build draws the loop's random numbers
        // - kept plants near the camera are cut at the draw
        PortGrassTri tri;
        tri.slot = pCurrTriPlant->kept_slot;
        tri.atomic = pAtomic;
        tri.plants = count;
        tri.seed = pCurrTriPlant->seed;
        tri.center.x = pCurrTriPlant->center.x;
        tri.center.y = pCurrTriPlant->center.y;
        tri.center.z = pCurrTriPlant->center.z;
        tri.bendLimit = CMaths::Abs(pCurrTriPlant->wind_bend_scale) * (1.0f + CMaths::Abs(pCurrTriPlant->wind_bend_var));
        const PortGrassKept kept = PortGrassKeptBegin(tri);
        // task-6.93: superseded keptPlants = kept == PORT_GRASS_KEPT_DRAWN ? count : 0;
        if (kept == PORT_GRASS_KEPT_BUILD)
        {
            for (int32 i = 0; i < count; i++)
            {
                const float s = CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                const float t = CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                CVector posPlant;
                GenPointInTriangle(&posPlant, v1, v2, v3, s, t);
                const float scaleXY = pCurrTriPlant->scale.x + pCurrTriPlant->scale_var_xy * CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                const float scaleZ = pCurrTriPlant->scale.y + pCurrTriPlant->scale_var_z * CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                const float bend = (1.0f + (pCurrTriPlant->wind_bend_var * CGeneral::GetRandomNumberInRange(0.0f, 1.0f))) *
                                   pCurrTriPlant->wind_bend_scale;
                RwV3d position = {posPlant.x, posPlant.y, posPlant.z};
                PortGrassKeptPlant(&position, scaleXY, scaleZ, bend);
            }
            PortGrassKeptEnd();
        }
        if (kept != PORT_GRASS_KEPT_NONE)
        {
            TriIdx++;
            continue;
        }
#endif
        for (int32 i = 0; i < count; i++)
        {
            const float s = CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
            const float t = CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
            CVector posPlant;
            GenPointInTriangle(&posPlant, v1, v2, v3, s, t);

            CVector diff = posPlant - m_vecCameraPos;
            const float dist = diff.Magnitude();

            const float nearFadeLimit = m_closeDist - 2.0f;
            if (dist < nearFadeLimit)
            {
                CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
                continue;
            }

            RwFrameTranslate(pFrame, &posPlant, rwCOMBINEREPLACE);

            const float variationXY = pCurrTriPlant->scale_var_xy;
            const float scaleXY = pCurrTriPlant->scale.x + variationXY * CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
            pRwMatrix->right.x *= scaleXY;
            pRwMatrix->up.y *= scaleXY;

            const float variationZ = pCurrTriPlant->scale_var_z;
            const float scaleZ = pCurrTriPlant->scale.y + variationZ * CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
            pRwMatrix->at.z *= scaleZ;

            const float variationBend = pCurrTriPlant->wind_bend_var;
            // Accepted as readable (maintainer, 2026-11-24; was FAKEMATCH #3136).
            // the bracket round the product makes the left factor the bigger operand, so it's computed
            // first as the original's; with Android's text both are the same size and the hashes put the right first
            const float bending = (1.0f + (variationBend * CGeneral::GetRandomNumberInRange(0.0f, 1.0f))) *
                                  (m_windBending * pCurrTriPlant->wind_bend_scale);
            pRwMatrix->at.x = bending;
            pRwMatrix->at.y = bending;

            RwMatrixUpdate(pRwMatrix);

#ifdef PLATFORM_3DS
            // task-6.53: queued for a batch, else alone
            if (!PortGrassAdd(pAtomic))
                RpAtomicRender(pAtomic);
#else
            RpAtomicRender(pAtomic);
#endif
        }
        TriIdx++;
    }
#ifdef PLATFORM_3DS
    // task-6.93: superseded, Flush restores the seed
    // - the state after the call is the same with or without these draws
    // if (keptPlants)
    // {
    //     for (int32 i = 0; i < keptPlants * 5; i++)
    //         CGeneral::GetRandomNumberInRange(0.0f, 1.0f);
    // }
#endif

    return TRUE;
}

CPPTriPlantBuffer::CPPTriPlantBuffer()
{
    m_currentIndex = 0;
    SetPlantModelsSet(PPPLANTBUF_MODEL_SET0);
    for (int32 i = 0; i < NUM_PPPLANTBUF_MODEL_SETS; i++)
        m_pPlantModelsTab[i] = NULL;
}

CPPTriPlantBuffer::~CPPTriPlantBuffer()
{
}

void CPPTriPlantBuffer::Flush()
{
    if (m_currentIndex > 0)
    {
        RpAtomic **plantModels;

        switch (m_plantModelsSet)
        {
        case PPPLANTBUF_MODEL_SET0:
            plantModels = m_pPlantModelsTab[PPPLANTBUF_MODEL_SET0];
            break;
        case PPPLANTBUF_MODEL_SET1:
            plantModels = m_pPlantModelsTab[PPPLANTBUF_MODEL_SET1];
            break;
        case PPPLANTBUF_MODEL_SET2:
            plantModels = m_pPlantModelsTab[PPPLANTBUF_MODEL_SET2];
            break;
        case PPPLANTBUF_MODEL_SET3:
            plantModels = m_pPlantModelsTab[PPPLANTBUF_MODEL_SET3];
            break;
        default:
            plantModels = NULL;
            break;
        }

        const uint32 nextSeed = CGeneral::GetRandomNumber();

        CGrassRenderer::DrawTriPlants(m_Buffer, m_currentIndex, plantModels, NULL);
        m_currentIndex = 0;

        CGeneral::SetRandomSeed(nextSeed);
    }
}

PPTriPlant *CPPTriPlantBuffer::GetPPTriPlantPtr(int32 amountToAdd)
{
    if (m_currentIndex + amountToAdd > PPTRIPLANT_BUFFER_SIZE)
        Flush();

    return &m_Buffer[m_currentIndex];
}

void CPPTriPlantBuffer::ChangeCurrentPlantModelsSet(int32 newSet)
{
    if (GetPlantModelsSet() != newSet)
    {
        Flush();
        SetPlantModelsSet(newSet);
    }
}

void CPPTriPlantBuffer::IncreaseBufferIndex(int32 pipeMode, int32 amount)
{
    if (GetPlantModelsSet() != pipeMode)
        return;

    m_currentIndex += amount;
    if (m_currentIndex >= PPTRIPLANT_BUFFER_SIZE)
        Flush();
}

bool8 CPPTriPlantBuffer::SetPlantModelsTab(uint32 index, RpAtomic **pPlantModels)
{
    if (index >= NUM_PPPLANTBUF_MODEL_SETS)
        return false;

    m_pPlantModelsTab[index] = pPlantModels;
    return true;
}

RpAtomic **CPPTriPlantBuffer::GetPlantModelsTab(uint32 index)
{
    if (index >= NUM_PPPLANTBUF_MODEL_SETS)
        return NULL;

    RpAtomic **plantModels = m_pPlantModelsTab[index];
    return plantModels;
}
