// PC: the Vulkan backend's shaders (#4687), rq/es2/RQES2Shader.cpp's commands. The sources are the ES2 builder's
// (RQES2ShaderBuilder.cpp, the same feature flags, and the post effects' fixed ones), GLSL ES 1.00, turned into
// Vulkan GLSL 4.50 by RQVKGLSL.cpp, and their SPIR-V found in the precompiled table (RQVKDevice.cpp's CompileGLSL),
// or on Linux compiled with shaderc (glslang) when the table lacks it. Each source is made once: shaders of the same
// flags share their modules and their pipelines.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>

#include "RQVK.h"
#include "../../../../glue/renderer_glue.h"

VKShader *VKShader::activeShader;
float VKShader::colorAttribute[4] = {1.0f, 1.0f, 1.0f, 1.0f};
bool VKShader::colorAttributeDirty = true;

namespace {

// the uniform names of the constants (ES2Shader::InitializeAfterCompile's)
const char *const vectorNames[SCV_MAX] = {
    "AmbientLightColor", "DirLightDiffuseColor", "DirLightDirection", "DirBackLightDirection", "DirLight2DiffuseColor",
    "DirLight2Direction", "DirLight3DiffuseColor", "DirLight3Direction", "MaterialEmissive", "MaterialAmbient",
    "MaterialDiffuse", "EnvMapCoefficient", "CameraPosition", "FogDistances", "FogColor", "ContrastMult",
    "ContrastAdd", "DetailTiling", "AlphaModulate", "ColorInterp", "RedGrade", "GreenGrade", "BlueGrade",
    "WaterSpecs", "PCEnvU", "PCEnvV", "PCEnvW", "PCEnvCombine", "PCSpecDirection", "PCSpecColor", "PCSpecLight",
    "DirLight4DiffuseColor", "DirLight4Direction", "DirLight5DiffuseColor", "DirLight5Direction",
    "DirLight6DiffuseColor", "DirLight6Direction", "DirLight7DiffuseColor", "DirLight7Direction", "PCMaterialColor",
    "AlphaTestRef"};
const char *const matrixNames[SCM_MAX] = {"ProjMatrix", "ViewMatrix", "ObjMatrix", "NormalMatrix"};

struct ModulePair
{
    VkShaderModule vertex, pixel;
    unsigned id;
};

std::map<std::string, VkShaderModule> modules;
std::map<std::pair<VkShaderModule, VkShaderModule>, unsigned> pairIds;

VkShaderModule Module(const std::string &source, bool vertex, unsigned flags)
{
    VkShaderModule &module = modules[source];
    if (!module)
        module = vk::CompileGLSL(source, vertex, vertex ? "rq.vert" : "rq.frag", flags);
    return module;
}

}  // namespace

VKShader::VKShader()
{
    for (int i = 0; i < SCV_MAX; i++)
    {
        vectorOffsets[i] = -2;  // not known yet: sent (ES2's uniformID -2)
        vectorSizes[i] = 0;
    }
    for (int i = 0; i < SCM_MAX; i++)
    {
        matrixOffsets[i] = -2;
        matrixSizes[i] = 0;
    }
}

VKShader::~VKShader()
{
    if (activeShader == this)
        activeShader = NULL;
}

bool VKShader::Build(const char *pCode, const char *vCode)
{
    VKGLSL glsl;
    vk::TranslateGLSL(pCode, vCode, glsl);
    uniforms = glsl.uniforms;
    attributeMask = glsl.attributeMask;
    samplerMask = glsl.samplerMask;
    unsigned offset = glsl.blockSize;
    vertexModule = Module(glsl.vertex, true, flags);
    pixelModule = Module(glsl.pixel, false, flags);
    vertexKey = vk::SPIRVKey(glsl.vertex, true);
    pixelKey = vk::SPIRVKey(glsl.pixel, false);
    if (!vertexModule || !pixelModule)
        return false;
    std::pair<VkShaderModule, VkShaderModule> pair(vertexModule, pixelModule);
    std::map<std::pair<VkShaderModule, VkShaderModule>, unsigned>::iterator found = pairIds.find(pair);
    if (found == pairIds.end())
        found = pairIds.insert(std::make_pair(pair, (unsigned)pairIds.size() + 1)).first;
    id = found->second;

    // the constants' places in the block
    block.assign(offset ? (offset + 15) & ~15u : 0, 0);
    blockDirty = true;
    for (int i = 0; i < SCV_MAX; i++)
    {
        vectorOffsets[i] = -1;
        for (size_t u = 0; u < uniforms.size(); u++)
        {
            if (uniforms[u].name != vectorNames[i] || uniforms[u].arraySize)
                continue;
            const std::string &type = uniforms[u].type;
            vectorSizes[i] = type == "float" ? 1 : type == "vec2" ? 2 : type == "vec3" ? 3 : type == "vec4" ? 4 : 0;
            if (vectorSizes[i])
                vectorOffsets[i] = uniforms[u].offset;
        }
    }
    for (int i = 0; i < SCM_MAX; i++)
    {
        matrixOffsets[i] = -1;
        for (size_t u = 0; u < uniforms.size(); u++)
        {
            if (uniforms[u].name != matrixNames[i] || uniforms[u].arraySize)
                continue;
            matrixSizes[i] = uniforms[u].type == "mat3" ? 9 : uniforms[u].type == "mat4" ? 16 : 0;
            if (matrixSizes[i])
                matrixOffsets[i] = uniforms[u].offset;
        }
    }
    bonesOffset = -1;
    for (size_t u = 0; u < uniforms.size(); u++)
    {
        if (uniforms[u].name == "Bones" && uniforms[u].type == "vec4" && uniforms[u].arraySize)
        {
            bonesOffset = uniforms[u].offset;
            bonesCapacity = uniforms[u].arraySize;
        }
    }
    return true;
}

// ---- the main thread's side: ES2Shader's (RQES2Shader.cpp), the constants sent when they've changed ----

void VKShader::SetVectorConstant(RQShaderVectorConstantID id, const float *val, int numVals)
{
    VKVectorBinding &binding = vBindings[id];
    if (binding.numVals != (unsigned)numVals || memcmp(binding.value, val, numVals * sizeof(float)) != 0)
    {
        memcpy(binding.value, val, numVals * sizeof(float));
        binding.isDirty = true;
    }
    binding.numVals = numVals;
}

void VKShader::SetMatrixConstant(RQShaderMatrixConstantID id, const float *val)
{
    VKMatrixBinding &binding = mBindings[id];
    if (memcmp(binding.value, val, sizeof(binding.value)) != 0)
    {
        memcpy(binding.value, val, sizeof(binding.value));
        binding.isDirty = true;
    }
}

void VKShader::SetColorAttribute(const float *val)
{
    memcpy(colorAttribute, val, sizeof(colorAttribute));
    colorAttributeDirty = true;
}

void VKShader::SetBonesConstant(int boneCount, const float *val)
{
    renderQueue->PrepareFor(boneCount * 4 * sizeof(float) + 64);
    renderQueue->QueueCommand(rqSelectShader);
    {
        const RQShader *send = this;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = RQCT_Bones;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->QueueData(&boneCount, sizeof(boneCount));
    renderQueue->QueueDataAligned(val, boneCount * 4 * sizeof(float));
    {
        const unsigned int send = RQCT_MAX;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

void VKShader::Select()
{
    renderQueue->PrepareFor(1024);
    renderQueue->QueueCommand(rqSelectShader);
    {
        const RQShader *send = this;
        renderQueue->QueueData(&send, sizeof(send));
    }
    // ES2VectorBinding::Apply: what's changed and the shader may have (its offset unknown yet, or known)
    for (unsigned int i = 0; i < SCV_MAX; i++)
    {
        VKVectorBinding &binding = vBindings[i];
        if (!binding.isDirty || vectorOffsets[i] == -1)
            continue;
        const unsigned int send = RQCT_Float + binding.numVals - 1;
        renderQueue->QueueData(&send, sizeof(send));
        renderQueue->QueueData(&i, sizeof(i));
        renderQueue->QueueDataAligned(binding.value, binding.numVals * sizeof(float));
        binding.isDirty = false;
    }
    for (unsigned int i = 0; i < SCM_MAX; i++)
    {
        VKMatrixBinding &binding = mBindings[i];
        if (!binding.isDirty || matrixOffsets[i] == -1)
            continue;
        const unsigned int send = i == SCM_NormalMatrix ? RQCT_Mat33 : RQCT_Mat44;
        renderQueue->QueueData(&send, sizeof(send));
        renderQueue->QueueData(&i, sizeof(i));
        renderQueue->QueueDataAligned(binding.value, sizeof(binding.value));
        binding.isDirty = false;
    }
    if (colorAttributeDirty)
    {
        const unsigned int send = RQCT_Attribute, index = 0;
        renderQueue->QueueData(&send, sizeof(send));
        renderQueue->QueueData(&index, sizeof(index));
        renderQueue->QueueDataAligned(colorAttribute, sizeof(colorAttribute));
        colorAttributeDirty = false;
    }
    {
        const unsigned int send = RQCT_MAX;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

RQShader *RQCreateShader(const char *pSource, const char *vSource, unsigned int flags)
{
    RQShader *ret = new VKShader();
    renderQueue->QueueCommand(rqBuildShader);
    {
        const void *send = ret;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const char *send = pSource;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const char *send = vSource;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = flags;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
    return ret;
}

void RQDeleteShader(RQShader *toDelete)
{
    renderQueue->QueueCommand(rqDeleteShader);
    {
        const RQShader *send = toDelete;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

// ---- the render queue's ----

void RQ_Command_rqBuildShader(char *&qData)
{
    VKShader *shad = RQ_PopFromQueue<VKShader *>(qData);
    const char *p = RQ_PopFromQueue<const char *>(qData);
    const char *v = RQ_PopFromQueue<const char *>(qData);
    unsigned int flags = RQ_PopFromQueue<unsigned int>(qData);
    shad->flags = flags;  // before Build: a module that can't be made names its shader's flags
    // $GTASA_PORT_VULKAN_SHADER_LOG: every flag set built, for tools/vkspirv.py --merge (the Windows exe's table)
    static const char *shaderLog = getenv("GTASA_PORT_VULKAN_SHADER_LOG");
    if (shaderLog && flags != 0xffffffff)
    {
        char logPath[4096 + 256];
        PortRendererFullPath(shaderLog, logPath, sizeof(logPath));
        if (FILE *file = fopen(logPath, "a"))
        {
            fprintf(file, "%08x\n", flags);
            fclose(file);
        }
    }
    if (!shad->Build(p, v))
        fprintf(stderr, "renderer: Vulkan: shader of flags 0x%x not built: its draws are skipped\n", flags);
    else
        vk::WarmPipelines(shad);  // PC: the pipeline list's of this shader, made before its draws (RQVKState.cpp)
    free((void *)p);
    free((void *)v);
}

// the shader and its constants, each a type, an index (none for RQCT_Bones, which has its count) and its data, up to
// RQCT_MAX (VKShader::Select, SetBonesConstant), into the shader's block. As GL's glUniform*, a constant of another
// type than the uniform's is not set
void RQ_Command_rqSelectShader(char *&qData)
{
    VKShader *shad = RQ_PopFromQueue<VKShader *>(qData);
    VKShader::activeShader = shad;
    unsigned char *block = Data(shad->block);
    RQConstantType ct = (RQConstantType)RQ_PopFromQueue<unsigned int>(qData);
    while (ct != RQCT_MAX)
    {
        switch (ct)
        {
        case RQCT_Float:
        case RQCT_Vec2:
        case RQCT_Vec3:
        case RQCT_Vec4:
        {
            unsigned int index = RQ_PopFromQueue<unsigned int>(qData);
            int count = ct - RQCT_Float + 1;
            const float *data = (const float *)RQ_GetDataQueue(qData, count * sizeof(float));
            if (index < SCV_MAX && shad->vectorOffsets[index] >= 0 && shad->vectorSizes[index] == count &&
                memcmp(block + shad->vectorOffsets[index], data, count * sizeof(float)) != 0)
            {
                memcpy(block + shad->vectorOffsets[index], data, count * sizeof(float));
                shad->blockDirty = true;
            }
            break;
        }
        case RQCT_Mat33:
        case RQCT_Mat44:
        {
            unsigned int index = RQ_PopFromQueue<unsigned int>(qData);
            const float *data = (const float *)RQ_GetDataQueue(qData, sizeof(float) * 16);
            int size = ct == RQCT_Mat33 ? 9 : 16;
            if (index < SCM_MAX && shad->matrixOffsets[index] >= 0 && shad->matrixSizes[index] == size)
            {
                float *to = (float *)(block + shad->matrixOffsets[index]);
                if (size == 16)
                    memcpy(to, data, sizeof(float) * 16);
                else
                {
                    // RQES2Shader.cpp's 3x3 of the 4x4, a column a vec4 in std140
                    for (int c = 0; c < 3; c++)
                        for (int r = 0; r < 3; r++)
                            to[c * 4 + r] = data[c * 4 + r];
                }
                shad->blockDirty = true;
            }
            break;
        }
        case RQCT_Bones:
        {
            int boneCount = RQ_PopFromQueue<int>(qData);
            const float *data = (const float *)RQ_GetDataQueue(qData, boneCount * 4 * sizeof(float));
            if (shad->bonesOffset >= 0)
            {
                unsigned count = (unsigned)boneCount < shad->bonesCapacity ? boneCount : shad->bonesCapacity;
                memcpy(block + shad->bonesOffset, data, count * 4 * sizeof(float));
                shad->blockDirty = true;
            }
            break;
        }
        case RQCT_Attribute:
        {
            RQ_PopFromQueue<unsigned int>(qData);
            memcpy(vkConstantColor, RQ_GetDataQueue(qData, sizeof(float) * 4), sizeof(vkConstantColor));
            break;
        }
        default:
            break;
        }
        ct = (RQConstantType)RQ_PopFromQueue<unsigned int>(qData);
    }
}

void RQ_Command_rqDeleteShader(char *&qData)
{
    VKShader *shader = RQ_PopFromQueue<VKShader *>(qData);
    delete shader;
}
