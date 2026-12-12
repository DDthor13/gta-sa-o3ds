// tools/vkspirv.py's host program (#4724): the Vulkan GLSL of every shader the Windows exe's Vulkan renderer can be
// asked for, made by the same code the renderer runs (rq/es2/RQES2ShaderBuilder.cpp, rq/vulkan/RQVKGLSL.cpp), for the
// host's shaderc (glslc) to compile into the exe's SPIR-V table.
//
// usage: spirv-sources FLAGS OUT
//
// FLAGS lists shader flag sets, one hexadecimal number a line. Each set's two stages, the post effects' four custom
// shaders (EmuRenderTarget.cpp's, flags 0xffffffff as EmuShader gives them) and the swap's pass (RQVKDevice.cpp's,
// flags 0) are written into the folder OUT as <key>.vert and <key>.frag (the key is RQVKGLSL.cpp's SPIRVKey, the
// table's), once each, and OUT/manifest.tsv lists flags, stage and key a line.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <set>
#include <string>

#include "RWMBR/SDK/rq/RenderQueue.h"
#include "RWMBR/SDK/rq/RQShader.h"
#include "RWMBR/SDK/rq/vulkan/RQVKGLSL.h"

// rq/RenderQueue.cpp's, as rq/vulkan's rqInit sets them: no capability the builder asks for (RQC_LowMemory), and 128
// bones
bool RQCaps[RQC_MAXCAP];
int RQMaxBones = 128;

extern const char *contrastVShader, *contrastPShader, *gradingPShader, *blurPShader, *shadowResolvePShader;

namespace {

std::string folder;
FILE *manifest;
std::set<uint64_t> written;

void Write(unsigned flags, const std::string &source, bool vertex)
{
    uint64_t key = vk::SPIRVKey(source, vertex);
    // the key as two 32-bit halves: VC7's printf, which tools/vkspirv.py builds this with on a Windows host without
    // Visual Studio, has no %llx (its 64-bit length is I64)
    unsigned high = (unsigned)(key >> 32), low = (unsigned)key;
    fprintf(manifest, "%08x\t%s\t%08x%08x\n", flags, vertex ? "vert" : "frag", high, low);
    if (!written.insert(key).second)
        return;
    char name[64];
    snprintf(name, sizeof(name), "/%08x%08x.%s", high, low, vertex ? "vert" : "frag");
    FILE *file = fopen((folder + name).c_str(), "wb");
    if (!file || fwrite(source.c_str(), 1, source.size(), file) != source.size() || fclose(file) != 0)
    {
        fprintf(stderr, "spirv-sources: can't write %s%s\n", folder.c_str(), name);
        exit(1);
    }
}

void Shader(unsigned flags, const char *pixel, const char *vertex)
{
    VKGLSL glsl;
    vk::TranslateGLSL(pixel, vertex, glsl);
    Write(flags, glsl.vertex, true);
    Write(flags, glsl.pixel, false);
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        fprintf(stderr, "usage: spirv-sources FLAGS OUT\n");
        return 2;
    }
    FILE *list = fopen(argv[1], "r");
    if (!list)
    {
        fprintf(stderr, "spirv-sources: can't read %s\n", argv[1]);
        return 1;
    }
    folder = argv[2];
    manifest = fopen((folder + "/manifest.tsv").c_str(), "w");
    if (!manifest)
    {
        fprintf(stderr, "spirv-sources: can't write %s/manifest.tsv\n", argv[2]);
        return 1;
    }
    char line[256];
    while (fgets(line, sizeof(line), list))
    {
        char *end;
        unsigned flags = (unsigned)strtoul(line, &end, 16);
        if (end == line)
            continue;
        const char *pixel, *vertex;
        RQShader::BuildSource(flags, &pixel, &vertex);
        Shader(flags, pixel, vertex);
    }
    fclose(list);
    const char *effects[] = {contrastPShader, gradingPShader, blurPShader, shadowResolvePShader};
    for (unsigned i = 0; i < sizeof(effects) / sizeof(effects[0]); i++)
        Shader(0xffffffff, effects[i], contrastVShader);
    Write(0, vk::presentVertex, true);
    Write(0, vk::presentPixel, false);
    Write(0, vk::presentFxaaPixel, false);  // the port's FXAA (docs/linux-port.md#antialiasing)
    Write(0, vk::presentSmoothPixel, false);  // Smooth Gradients' (#5614)
    Write(0, vk::presentSmoothFxaaPixel, false);
    fclose(manifest);
    return 0;
}
