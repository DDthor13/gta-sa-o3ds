#include <stdlib.h>
#include <string.h>

#include <vector>

#include "stubbedgl.h"
#include "emuinternal.h"
#include "emulight.h"
#include "emushader.h"
#include "../rq/RQMatrix.h"
#include "../rq/RQShader.h"
#include "../rq/RQVector.h"
#include "../rq/RenderQueue.h"
#include "../src/plcore/bacolor.h"

#define GL_AMBIENT 0x1200
#define GL_DIFFUSE 0x1201
#define GL_EMISSION 0x1600

// defined elsewhere; which headers declared these isn't in the DWARF
unsigned int HashString(const char *name);  // texdb/batexdb.cpp
RQShader *RQCreateShader(const char *pSource, const char *vSource, unsigned int flags);  // es2/RQES2Shader.cpp
void RQDeleteShader(RQShader *toDelete);  // es2/RQES2Shader.cpp
void InitShaderCache();  // ImplShaderCache.cpp
void RegisterShader(unsigned int flags);  // ImplShaderCache.cpp
const unsigned int *GetPrebuildShaders(unsigned int *count);  // ImplShaderCache.cpp (PC)
bool rwIsDepthWriteOn();  // driver/mbr/barstate.cpp
int GetMobileEffectSetting();  // the game
float GetAlphaModulate();  // EmuLighting.cpp
float emu_GetAlphaTestRef();  // EmuLighting.cpp
const float *emu_PCGetMaterialColor();  // EmuLighting.cpp
GLenum emu_GetColorMaterialMode();  // EmuImmRendering.cpp
EmuLight *GetLightByType(EmuLightType type, unsigned int index);  // EmuLighting.cpp
void SetLightToTypeIndex(EmuLight *light, unsigned int toTypeIndex);  // EmuLighting.cpp
RQVector &GetMaterialParameter(GLenum value);  // EmuLighting.cpp
bool GetMaterialDirty();  // EmuLighting.cpp
void SetMaterialDirty(bool withValue);  // EmuLighting.cpp
const RQVector &GetAmbientLightColor();  // EmuLighting.cpp
bool &GetAmbientLightDirty();  // EmuLighting.cpp
RQVector &GetGlobalColor();  // EmuImmRendering.cpp
bool &GetGlobalColorDirty();  // EmuImmRendering.cpp
void emu_glEndInternal();  // EmuImmRendering.cpp
GLfloat emu_GetEnvMapCoefficient();  // ImplEnvMap.cpp
GLfloat *emu_GetCameraPosition();  // ImplEnvMap.cpp
GLboolean emu_CameraPositionIsDirty();  // ImplEnvMap.cpp
void emu_CameraPositionSetDirty(GLboolean dirty);  // ImplEnvMap.cpp
GLfloat *emu_DistanceFogGetColor();  // ImplEnvMap.cpp
GLfloat *emu_DistanceFogGetParameters();  // ImplEnvMap.cpp
GLboolean emu_DistanceFogIsDirty();  // ImplEnvMap.cpp
void emu_DistanceFogSetDirty(GLboolean dirty);  // ImplEnvMap.cpp
bool emu_InternalSkinMatricesDirty();  // ImplSkinning.cpp
GLfloat *emu_InternalSkinGetMatrices();  // ImplSkinning.cpp
GLint emu_InternalSkinGetVectorCount();  // ImplSkinning.cpp
extern "C" float detailTilingFactor;  // EmuTextureUsage.cpp (PC: C, as it's defined there)
extern float colorInterp;  // EmuCustomShader.cpp
extern RQVector waterVars;  // the game
extern RwRGBAReal DirectionalLightColourFromDay;  // Code/RwStuff/lights.cpp

EmuShader *EmuShader::ShaderCloset[256];
RQShader *EmuShader::curSelectedShader;

EmuShader *curAssignedShader;

bool ShaderClosetInitialized;

void InitializeShaderCloset()
{
    memset(EmuShader::ShaderCloset, 0, sizeof(EmuShader::ShaderCloset));
    curAssignedShader = NULL;
    ShaderClosetInitialized = true;
    InitShaderCache();
}

void EmuShader::AssignShader(bool hasNormals)
{
    if (curCustomShader)
    {
        if (RQHasCap(RQC_AlphaTest))
        {
            EMU_QUEUE2(rqSetAlphaTest, unsigned int, RDF_Never, float, 0.0f)
        }
        return;
    }

    if (!ShaderClosetInitialized)
        InitializeShaderCloset();

    if ((curEmulatorStateFlags & EMUFLAG_LIGHTSCHANGED) || !hasNormals)
        ReevaluateLightingFlags(hasNormals);

    unsigned int origRenderFlags = curShaderStateFlags;
    EvaluateRenderFlags();
    unsigned int newRenderFlags = curShaderStateFlags;
    curShaderStateFlags = origRenderFlags;

    if (RQHasCap(RQC_AlphaTest))
    {
        if (newRenderFlags & SHADERFLAG_ALPHATEST)
        {
            newRenderFlags &= ~SHADERFLAG_ALPHATEST;
            // PC: D3D9's reference (the shader's AlphaTestRef), not Android's fixed thresholds
            float val = emu_GetAlphaTestRef();
            EMU_QUEUE2(rqSetAlphaTest, unsigned int, RDF_GEqual, float, val)
        }
        else
        {
            EMU_QUEUE2(rqSetAlphaTest, unsigned int, RDF_Never, float, 0.0f)
        }
    }

    if (curAssignedShader && curAssignedShader->programFlags == newRenderFlags)
    {
        curAssignedShader->Select(false);
        return;
    }

    unsigned int bucket = newRenderFlags & 0xff;
    EmuShader *shader = ShaderCloset[bucket];
    while (shader)
    {
        if (shader->programFlags == newRenderFlags)
        {
            shader->Select(true);
            curAssignedShader = shader;
            return;
        }
        shader = shader->nextShader;
    }

    shader = new EmuShader(newRenderFlags);
    curAssignedShader = shader;
    shader->nextShader = ShaderCloset[bucket];
    ShaderCloset[bucket] = shader;
    shader->Select(true);
}

void EmuShader::RecompileShaders()
{
    for (int i = 0; i < 256; i++)
    {
        for (EmuShader *shader = ShaderCloset[i]; shader; shader = shader->nextShader)
            shader->Recompile();
    }
}

void EmuShader::EvaluateRenderFlags()
{
    if ((curShaderStateFlags & (SHADERFLAG_ALPHATEST | SHADERFLAG_CAMERANORMALS)) == SHADERFLAG_CAMERANORMALS)
        curShaderStateFlags &= ~SHADERFLAG_CAMERANORMALS;

    // PC: D3D9 tests the alpha whatever the depth writes (Android's skipped the test with them off)

    if ((curShaderStateFlags & (SHADERFLAG_BACKLIGHT | SHADERFLAG_DIRLIGHT1)) == SHADERFLAG_BACKLIGHT)
        curShaderStateFlags &= ~SHADERFLAG_BACKLIGHT;

    if (!(curShaderStateFlags & SHADERFLAG_TEXTURE))
        curShaderStateFlags &= ~(SHADERFLAG_ENHANCEDDETAIL | SHADERFLAG_DETAILTEXTURE | SHADERFLAG_TEXCOORDFIXED);
    if (curShaderStateFlags & (SHADERFLAG_ENVMAP | SHADERFLAG_REFLECTION))
        curShaderStateFlags &= ~SHADERFLAG_DETAILTEXTURE;

    if ((curShaderStateFlags & SHADERFLAG_ALPHAMODULATE) && !emu_InternalGetBlend())
        emu_InternalEnableBlend();

    if (!emu_InternalGetBlend() || !(curEmulatorStateFlags & EMUFLAG_VERTEXCOLORS))
        curShaderStateFlags &= ~SHADERFLAG_ALPHAMODULATE;

    if ((curEmulatorStateFlags & EMUFLAG_COLORMATERIAL) && (curShaderStateFlags & SHADERFLAG_LIGHTING))
    {
        curShaderStateFlags |= SHADERFLAG_COLORMATERIAL;
        curShaderStateFlags &= ~SHADERFLAG_VERTEXCOLOR;
        // PC: the vertex colour as the ambient (D3DMCS_COLOR1 for D3DRS_AMBIENTMATERIALSOURCE, glColorMaterial's
        // GL_AMBIENT) or the emissive term
        if (emu_GetColorMaterialMode() == GL_AMBIENT)
            curShaderStateFlags |= SHADERFLAG_COLORMATERIALAMBIENT;
        else
            curShaderStateFlags &= ~SHADERFLAG_COLORMATERIALAMBIENT;
    }
    else
    {
        curShaderStateFlags |= SHADERFLAG_VERTEXCOLOR;
        curShaderStateFlags &= ~(SHADERFLAG_COLORMATERIAL | SHADERFLAG_COLORMATERIALAMBIENT);
    }

    if (curShaderStateFlags & SHADERFLAG_RENDERSPHERE)
        curShaderStateFlags &=
            ~(SHADERFLAG_ALPHAMODULATE | SHADERFLAG_ENVMAP | SHADERFLAG_CAMERANORMALS | SHADERFLAG_ENHANCEDDETAIL |
              SHADERFLAG_BACKLIGHT | SHADERFLAG_DETAILTEXTURE | SHADERFLAG_REFLECTION);
}

void EmuShader::ReevaluateLightingFlags(bool hasNormals)
{
    if ((curShaderStateFlags & SHADERFLAG_LIGHTING) && hasNormals)
    {
        int numByType[3] = {0, 0, 0};
        for (unsigned int i = 0; i < 8; i++)
        {
            if (GetLight(i)->IsActive())
            {
                unsigned int type = GetLight(i)->GetType();
                SetLightToTypeIndex(GetLight(i), numByType[type]);
                numByType[type]++;
            }
        }

        // PC: every directional light that's on, up to the count's 7 (Android's three, the third only above mobile
        // effect setting 0, which the port's glue answers 0)
        unsigned int numDirectional = numByType[ELT_DIRECTIONAL];
        if (numDirectional > SHADERFLAG_DIRLIGHTMAX)
            numDirectional = SHADERFLAG_DIRLIGHTMAX;
        for (unsigned int i = 0; i < numDirectional; i++)
            GetLightByType(ELT_DIRECTIONAL, i)->SetDirty(true);
        curShaderStateFlags = (curShaderStateFlags & ~SHADERFLAG_DIRLIGHTS) | (numDirectional << SHADERFLAG_DIRLIGHTSHIFT);
    }
    else
        curShaderStateFlags &= ~SHADERFLAG_DIRLIGHTS;

    if (hasNormals)
        curEmulatorStateFlags &= ~EMUFLAG_LIGHTSCHANGED;
}

EmuShader::EmuShader(unsigned int flags)
{
    programFlags = flags;
    nextShader = NULL;
    const char *pixelSource;
    const char *vertexSource;
    RQShader::BuildSource(flags, &pixelSource, &vertexSource);
    pCodeHash = HashString(pixelSource);
    vCodeHash = HashString(vertexSource);
    shader = RQCreateShader(strdup(pixelSource), strdup(vertexSource), flags);
    ownsShader = true;
    RegisterShader(flags);
}

EmuShader::EmuShader(const char *pCode, const char *vCode)
{
    programFlags = 0;
    nextShader = NULL;
    shader = RQCreateShader(strdup(pCode), strdup(vCode), 0xffffffff);
    ownsShader = true;
}

EmuShader::~EmuShader()
{
    RQDeleteShader(shader);
}

void EmuShader::Recompile()
{
    const char *pixelSource;
    const char *vertexSource;
    RQShader::BuildSource(programFlags, &pixelSource, &vertexSource);
    pCodeHash = HashString(pixelSource);
    vCodeHash = HashString(vertexSource);
    shader = RQCreateShader(strdup(pixelSource), strdup(vertexSource), programFlags);
    ownsShader = true;
}

void EmuShader::Select(bool isNewSelection)
{
    curSelectedShader = shader;

    RQMatrix *mat = GetCurrentObjectMatrix();
    if (isNewSelection || mat->dirty)
    {
        shader->SetMatrixConstant(SCM_ObjectMatrix, mat->arr);
        mat->dirty = false;
    }
    mat = GetCurrentViewMatrix();
    if (isNewSelection || mat->dirty)
    {
        shader->SetMatrixConstant(SCM_ViewMatrix, mat->arr);
        mat->dirty = false;
    }
    mat = GetCurrentProjectionMatrix();
    if (isNewSelection || mat->dirty)
    {
        shader->SetMatrixConstant(SCM_ProjectionMatrix, mat->arr);
        mat->dirty = false;
    }

    // the texture matrix goes in the NormalMatrix uniform, which the vertex shader applies to the texture coordinates
    if (programFlags & SHADERFLAG_TEXMATRIX)
    {
        mat = GetCurrentTextureMatrix();
        shader->SetMatrixConstant(SCM_NormalMatrix, mat->arr);
    }

    if (programFlags & (SHADERFLAG_ENVMAP | SHADERFLAG_REFLECTION))
    {
        float val = emu_GetEnvMapCoefficient();
        if (!(programFlags & SHADERFLAG_TEXTURE))
            val *= 0.5f;
        shader->SetVectorConstant(SCV_EnvMapCoefficient, &val, 1);
    }

    // PC: PC's custom pipelines' (ImplPCPipes.cpp)
    if (programFlags & (SHADERFLAG_PCENVMAPS | SHADERFLAG_PCSPECULAR))
        emu_PCApplyShaderConstants(shader, programFlags);

    if (programFlags & SHADERFLAG_ALPHAMODULATE)
    {
        float val = GetAlphaModulate();
        shader->SetVectorConstant(SCV_AlphaModulate, &val, 1);
    }

    // PC: D3D9's TFACTOR on an unlit mesh, and the alpha test's reference
    if (programFlags & SHADERFLAG_PCMATERIALCOLOR)
        shader->SetVectorConstant(SCV_PCMaterialColor, emu_PCGetMaterialColor(), 4);
    if (programFlags & SHADERFLAG_ALPHATEST)
    {
        float ref = emu_GetAlphaTestRef();
        shader->SetVectorConstant(SCV_AlphaTestRef, &ref, 1);
    }

    if (programFlags & SHADERFLAG_DETAILTEXTURE)
        shader->SetVectorConstant(SCV_DetailTilingFactor, &detailTilingFactor, 1);

    if (programFlags & SHADERFLAG_FOG)
    {
        if (isNewSelection || emu_DistanceFogIsDirty())
        {
            shader->SetVectorConstant(SCV_FogDistances, emu_DistanceFogGetParameters(), 3);
            shader->SetVectorConstant(SCV_FogColor, emu_DistanceFogGetColor(), 3);
            emu_DistanceFogSetDirty(GL_FALSE);
        }
    }

    if (programFlags & SHADERFLAG_WATER)
        shader->SetVectorConstant(SCV_WaterSpecs, waterVars.arr, 3);

    if (programFlags & SHADERFLAG_COLOR2)
        shader->SetVectorConstant(SCV_ColorInterp, &colorInterp, 1);

    if (programFlags & (SHADERFLAG_ENVMAP | SHADERFLAG_SKIN | SHADERFLAG_CAMERANORMALS | SHADERFLAG_FOG |
                        SHADERFLAG_WATER | SHADERFLAG_RENDERSPHERE | SHADERFLAG_REFLECTION))
    {
        if (emu_CameraPositionIsDirty() || isNewSelection)
        {
            shader->SetVectorConstant(SCV_CameraPosition, emu_GetCameraPosition(), 3);
            emu_CameraPositionSetDirty(GL_FALSE);
        }
    }

    if (programFlags & SHADERFLAG_SKIN)
    {
        if (isNewSelection || emu_InternalSkinMatricesDirty())
        {
            if (emu_InternalSkinGetVectorCount())
                shader->SetBonesConstant(emu_InternalSkinGetVectorCount(), emu_InternalSkinGetMatrices());
        }
    }

    if (programFlags & SHADERFLAG_LIGHTING)
    {
        // a missing light's colour (black) and direction (+z)
        static RQVector zero(0.0f, 0.0f, 0.0f, 1.0f);
        static RQVector one(0.0f, 0.0f, 1.0f, 1.0f);

        if (isNewSelection || GetAmbientLightDirty())
        {
            shader->SetVectorConstant(SCV_AmbientLightColor, GetAmbientLightColor().arr, 3);
            GetAmbientLightDirty() = false;
        }

        // PC: the directional lights of SHADERFLAG_DIRLIGHTCOUNT (Android's DIRLIGHT1 to 3, and the first's back light)
        static const RQShaderVectorConstantID lightColors[SHADERFLAG_DIRLIGHTMAX] = {
            SCV_DirLightDiffuseColor,  SCV_DirLight2DiffuseColor, SCV_DirLight3DiffuseColor, SCV_DirLight4DiffuseColor,
            SCV_DirLight5DiffuseColor, SCV_DirLight6DiffuseColor, SCV_DirLight7DiffuseColor};
        static const RQShaderVectorConstantID lightDirections[SHADERFLAG_DIRLIGHTMAX] = {
            SCV_DirLightDirection,  SCV_DirLight2Direction, SCV_DirLight3Direction, SCV_DirLight4Direction,
            SCV_DirLight5Direction, SCV_DirLight6Direction, SCV_DirLight7Direction};
        for (unsigned int i = 0; i < SHADERFLAG_DIRLIGHTCOUNT(programFlags); i++)
        {
            EmuLight *light = GetLightByType(ELT_DIRECTIONAL, i);
            if (isNewSelection || (light && light->IsDirty()))
            {
                if (light)
                {
                    shader->SetVectorConstant(lightColors[i], light->diffuseIntensity.arr, 3);
                    shader->SetVectorConstant(lightDirections[i], light->position.arr, 3);
                    light->SetDirty(false);
                }
                else
                {
                    shader->SetVectorConstant(lightColors[i], zero.arr, 3);
                    shader->SetVectorConstant(lightDirections[i], one.arr, 3);
                }
            }
        }

        if (isNewSelection || GetMaterialDirty())
        {
            // PC: the material's emissive unless the vertex colour stands for it (with the vertex colour as the ambient,
            // D3D9's emissive is the material's)
            if ((programFlags & (SHADERFLAG_COLORMATERIAL | SHADERFLAG_COLORMATERIALAMBIENT)) != SHADERFLAG_COLORMATERIAL)
                shader->SetVectorConstant(SCV_MaterialEmissive, GetMaterialParameter(GL_EMISSION).arr, 4);
            shader->SetVectorConstant(SCV_MaterialAmbient, GetMaterialParameter(GL_AMBIENT).arr, 4);
            // PC: always, for its alpha (D3D9's lit alpha is the material's diffuse alpha)
            shader->SetVectorConstant(SCV_MaterialDiffuse, GetMaterialParameter(GL_DIFFUSE).arr, 4);
            SetMaterialDirty(false);
        }
    }

    if (isNewSelection && (programFlags & SHADERFLAG_CAMERANORMALS))
    {
        float ambient[4] = {1.0f, 1.0f, 1.0f, (programFlags & SHADERFLAG_ALPHAMODULATE) ? GetAlphaModulate() : 1.0f};
        shader->SetVectorConstant(SCV_AmbientLightColor, (const float *)&DirectionalLightColourFromDay, 3);
        shader->SetVectorConstant(SCV_MaterialAmbient, ambient, 4);
    }

    if ((isNewSelection || GetGlobalColorDirty()) && !(curEmulatorStateFlags & EMUFLAG_VERTEXCOLORS))
    {
        shader->SetColorAttribute(GetGlobalColor().arr);
        GetGlobalColorDirty() = false;
    }
}

void emu_ShaderGetCurSource(char *pSource, char *vSource)
{
    if (curAssignedShader)
    {
        const char *p, *v;
        RQShader::BuildSource(curAssignedShader->GetFlags(), &p, &v);
        strcpy(pSource, p);
        strcpy(vSource, v);
    }
    else
    {
        strcpy(pSource, "N/A");
        strcpy(vSource, pSource);
    }
}

GLuint *emu_ShaderListGetList(GLuint *outCount)
{
    *outCount = 0;
    for (int i = 0; i < 256; i++)
    {
        for (EmuShader *curShader = EmuShader::ShaderCloset[i]; curShader; curShader = curShader->nextShader)
            (*outCount)++;
    }
    GLuint *ret = (GLuint *)malloc(*outCount * sizeof(GLuint));
    GLuint *cur = ret;
    for (int i = 0; i < 256; i++)
    {
        for (EmuShader *curShader = EmuShader::ShaderCloset[i]; curShader; curShader = curShader->nextShader)
            *cur++ = curShader->programFlags;
    }
    return ret;
}

void emu_ShaderListCompile(GLuint *buffer, GLuint count)
{
    if (!ShaderClosetInitialized)
        InitializeShaderCloset();

    bool wasBlendEnabled = emu_InternalGetBlend();
    for (GLuint i = 0; i < count; i++)
    {
        GLuint flags = buffer[i];
        unsigned int bucket = flags & 0xff;
        EmuShader *shader = EmuShader::ShaderCloset[bucket];
        while (shader)
        {
            if (shader->programFlags == flags)
                break;
            shader = shader->nextShader;
        }
        if (shader == NULL)
        {
            shader = new EmuShader(flags);
            shader->nextShader = EmuShader::ShaderCloset[bucket];
            EmuShader::ShaderCloset[bucket] = shader;
            shader->Select(true);
            for (int j = 0; j < 3; j++)
            {
                switch (j)
                {
                case 0:
                    emu_InternalDisableBlend();
                    break;
                case 1:
                    emu_InternalEnableBlend();
                    EMU_QUEUE2(rqBlendFunc, int, RBF_SrcAlpha, int, RBF_InvSrcAlpha)
                    break;
                case 2:
                    EMU_QUEUE2(rqBlendFunc, int, RBF_One, int, RBF_One)
                    break;
                }
                emu_glBegin(GL_TRIANGLE_STRIP);
                emu_glVertex3f(-1.0f, 0.0f, 0.0f);
                emu_glTexCoord2f(0.0f, 1.0f);
                emu_glVertex3f(1.0f, 0.0f, 0.0f);
                emu_glTexCoord2f(1.0f, 1.0f);
                emu_glVertex3f(-1.0f, 0.0f, 0.0f);
                emu_glTexCoord2f(0.0f, 0.0f);
                emu_glEndInternal();
            }
        }
    }

    if (wasBlendEnabled)
    {
        emu_InternalEnableBlend();
        EMU_QUEUE2(rqBlendFunc, int, RBF_SrcAlpha, int, RBF_InvSrcAlpha)
    }
    else
        emu_InternalDisableBlend();
}

// PC: the shader list's sets (ImplShaderCache.cpp, #4427 pipeA) built as the renderer opens, as Android's
// ProcessShaderCache built scache_small.txt's at the game's start (emu_ShaderListCompile), but without its draws: each
// is only put in the closet, so its program (GL) or modules (Vulkan) are made on the render queue's thread before the
// game asks for it, and AssignShader finds it there. Nothing is selected or drawn, and the state is left as it was
void emu_ShaderListPrebuild()
{
    if (!ShaderClosetInitialized)
        InitializeShaderCloset();

    unsigned int count = 0;
    const unsigned int *listed = GetPrebuildShaders(&count);
    // a copy: each set's EmuShader registers itself in the list (already there: nothing added)
    std::vector<unsigned int> list(listed, listed + count);
    for (unsigned int i = 0; i < count; i++)
    {
        unsigned int flags = list[i];
        unsigned int bucket = flags & 0xff;
        EmuShader *shader = EmuShader::ShaderCloset[bucket];
        while (shader && shader->programFlags != flags)
            shader = shader->nextShader;
        if (shader)
            continue;
        shader = new EmuShader(flags);
        shader->nextShader = EmuShader::ShaderCloset[bucket];
        EmuShader::ShaderCloset[bucket] = shader;
    }
}

void emu_ShutdownShaders()
{
    for (int i = 0; i < 256; i++)
    {
        EmuShader *curShader = EmuShader::ShaderCloset[i];
        while (curShader)
        {
            EmuShader *nextShader = curShader->nextShader;
            delete curShader;
            curShader = nextShader;
        }
        EmuShader::ShaderCloset[i] = NULL;
    }
}
