// PC: the Vulkan backend's shader sources (#4687), apart from Vulkan (RQVKGLSL.h): the ES2 builder's GLSL ES 1.00
// (RQES2ShaderBuilder.cpp, the same feature flags, and the post effects' fixed ones) as Vulkan GLSL 4.50: the
// uniforms of both stages become one std140 block (binding 0, which the draw pushes from the frame's ring), the
// samplers the texture units' bindings (Diffuse unit 0, EnvMap unit 1, as ES2Shader::InitializeAfterCompile sets them), the attributes the
// VAT_ locations (ES2Shader::Build's glBindAttribLocation), the varyings matched by name, and gl_Position's depth GL's
// -w..w mapped to Vulkan's 0..w. Moved out of RQVKShader.cpp for #4724: tools/vkspirv.py's host program compiles this
// file too, so the SPIR-V the Windows exe carries is of the same sources.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "RQVKGLSL.h"
#include "../../../../glue/fxaa_glsl.h"
#include "../../../../glue/smooth_glsl.h"
#include "../RQEnums.h"

namespace vk {

namespace {

// a change to how the GLSL is made or compiled (shaderc's options) that doesn't change the source starts a new cache
const char kCacheVersion[] = "rq-vulkan-1 vulkan1.3";

uint64_t Hash(const void *data, size_t size, uint64_t hash = 14695981039346656037ull)
{
    const unsigned char *bytes = (const unsigned char *)data;
    for (size_t i = 0; i < size; i++)
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    return hash;
}

// ES2Shader::Build's glBindAttribLocation
const char *const attributeNames[VAT_MAX] = {"Position",    "TexCoord0",   "Normal", "GlobalColor",
                                             "BoneWeight", "BoneIndices", "Color2", "TexCoord1"};

struct Declaration
{
    std::string qualifier, type, name;
    unsigned arraySize;
};

struct Parsed
{
    std::vector<Declaration> declarations;
    std::string other;  // the header's other statements
    std::string body;  // from main on
};

bool IsIdentifier(char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

// every whole-identifier `from` as `to`
std::string ReplaceWord(const std::string &s, const char *from, const char *to)
{
    std::string out;
    size_t length = strlen(from), at = 0;
    while (true)
    {
        size_t found = s.find(from, at);
        if (found == std::string::npos)
            break;
        bool whole = (found == 0 || !IsIdentifier(s[found - 1])) &&
                     (found + length >= s.size() || !IsIdentifier(s[found + length]));
        out.append(s, at, found - at);
        out.append(whole ? to : from);
        at = found + length;
    }
    out.append(s, at, std::string::npos);
    return out;
}

// GLSL ES's precision qualifiers, which mean nothing to a desktop GL (Mesa's llvmpipe computes everything at 32 bits,
// and so does this)
std::string StripPrecision(std::string s)
{
    s = ReplaceWord(s, "lowp", "");
    s = ReplaceWord(s, "mediump", "");
    return ReplaceWord(s, "highp", "");
}

std::string Trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

Parsed Parse(const char *source)
{
    Parsed parsed;
    std::string s = source;
    size_t version = s.find("#version");
    if (version != std::string::npos)
        s.erase(version, s.find('\n', version) - version + 1);
    size_t main = s.find("void main");
    std::string header = main == std::string::npos ? s : s.substr(0, main);
    parsed.body = main == std::string::npos ? std::string() : StripPrecision(s.substr(main));
    size_t at = 0;
    while (at < header.size())
    {
        size_t end = header.find(';', at);
        if (end == std::string::npos)
            end = header.size();
        std::string statement = Trim(StripPrecision(header.substr(at, end - at)));
        at = end + 1;
        if (statement.empty() || statement.compare(0, 9, "precision") == 0)
            continue;
        std::vector<std::string> tokens;
        size_t t = 0;
        while (t < statement.size())
        {
            size_t a = statement.find_first_not_of(" \t\r\n", t);
            if (a == std::string::npos)
                break;
            size_t b = statement.find_first_of(" \t\r\n", a);
            if (b == std::string::npos)
                b = statement.size();
            tokens.push_back(statement.substr(a, b - a));
            t = b;
        }
        if (tokens.size() >= 3 && (tokens[0] == "uniform" || tokens[0] == "attribute" || tokens[0] == "varying"))
        {
            Declaration declaration;
            declaration.qualifier = tokens[0];
            declaration.type = tokens[1];
            declaration.name = tokens[2];
            declaration.arraySize = 0;
            size_t bracket = declaration.name.find('[');
            if (bracket != std::string::npos)
            {
                declaration.arraySize = atoi(declaration.name.c_str() + bracket + 1);
                declaration.name.erase(bracket);
            }
            parsed.declarations.push_back(declaration);
        }
        else
            parsed.other += statement + ";\n";
    }
    return parsed;
}

// std140's alignment and size of a uniform
void Std140(const std::string &type, unsigned arraySize, unsigned &align, unsigned &size)
{
    unsigned base = 16, baseAlign = 16;
    if (type == "float" || type == "int" || type == "bool")
        base = baseAlign = 4;
    else if (type == "vec2" || type == "ivec2")
        base = baseAlign = 8;
    else if (type == "vec3" || type == "ivec3")
        base = 12;
    else if (type == "mat3")
        base = 48;
    else if (type == "mat4")
        base = 64;
    if (arraySize)
    {
        unsigned stride = (base + 15) & ~15u;
        align = 16;
        size = stride * arraySize;
    }
    else
    {
        align = baseAlign;
        size = base;
    }
}

int SamplerSlot(const std::string &name) { return name == "EnvMap" ? 1 : 0; }

}  // namespace

void TranslateGLSL(const char *pCode, const char *vCode, VKGLSL &out)
{
    Parsed vertex = Parse(vCode), pixel = Parse(pCode);
    // the uniforms of both stages, in one block of the vertex stage's order then the pixel stage's
    std::string block, samplers;
    unsigned offset = 0;
    out.uniforms.clear();
    out.samplerMask = 0;
    out.attributeMask = 0;
    for (int stage = 0; stage < 2; stage++)
    {
        const Parsed &parsed = stage ? pixel : vertex;
        for (size_t i = 0; i < parsed.declarations.size(); i++)
        {
            const Declaration &d = parsed.declarations[i];
            if (d.qualifier != "uniform")
                continue;
            if (d.type == "sampler2D")
            {
                int slot = SamplerSlot(d.name);
                if (!(out.samplerMask & (1u << slot)) || samplers.find(" " + d.name + ";") == std::string::npos)
                {
                    char line[128];
                    snprintf(line, sizeof(line), "layout(set = 0, binding = %d) uniform sampler2D %s;\n", 1 + slot,
                             d.name.c_str());
                    samplers += line;
                }
                out.samplerMask |= 1u << slot;
                continue;
            }
            bool seen = false;
            for (size_t u = 0; u < out.uniforms.size() && !seen; u++)
                seen = out.uniforms[u].name == d.name;
            if (seen)
                continue;
            unsigned align, size;
            Std140(d.type, d.arraySize, align, size);
            offset = (offset + align - 1) & ~(align - 1);
            VKUniform uniform = {d.name, d.type, d.arraySize, offset};
            out.uniforms.push_back(uniform);
            offset += size;
            block += "    " + d.type + " " + d.name;
            if (d.arraySize)
            {
                char count[16];
                snprintf(count, sizeof(count), "[%u]", d.arraySize);
                block += count;
            }
            block += ";\n";
        }
    }
    std::string common = "#version 450\n";
    if (!out.uniforms.empty())
        common += "layout(std140, set = 0, binding = 0) uniform RQUniforms\n{\n" + block + "};\n";
    common += samplers;

    // the varyings by name, at the vertex stage's locations
    std::map<std::string, int> varyings;
    std::string vertexSource = common, pixelSource = common;
    for (size_t i = 0; i < vertex.declarations.size(); i++)
    {
        const Declaration &d = vertex.declarations[i];
        char line[160];
        if (d.qualifier == "attribute")
        {
            int location = -1;
            for (int a = 0; a < VAT_MAX; a++)
                if (d.name == attributeNames[a])
                    location = a;
            if (location < 0)
            {
                fprintf(stderr, "renderer: Vulkan: attribute %s has no location\n", d.name.c_str());
                location = VAT_MAX;
            }
            else
                out.attributeMask |= 1u << location;
            snprintf(line, sizeof(line), "layout(location = %d) in %s %s;\n", location, d.type.c_str(), d.name.c_str());
            vertexSource += line;
        }
        else if (d.qualifier == "varying")
        {
            int location = (int)varyings.size();
            varyings[d.name] = location;
            snprintf(line, sizeof(line), "layout(location = %d) out %s %s;\n", location, d.type.c_str(),
                     d.name.c_str());
            vertexSource += line;
        }
    }
    for (size_t i = 0; i < pixel.declarations.size(); i++)
    {
        const Declaration &d = pixel.declarations[i];
        if (d.qualifier != "varying")
            continue;
        std::map<std::string, int>::iterator found = varyings.find(d.name);
        int location = found != varyings.end() ? found->second : (int)varyings.size() + 16;
        char line[160];
        snprintf(line, sizeof(line), "layout(location = %d) in %s %s;\n", location, d.type.c_str(), d.name.c_str());
        pixelSource += line;
    }
    pixelSource += "layout(location = 0) out vec4 out_FragColor;\n";
    vertexSource += vertex.other;
    pixelSource += pixel.other;

    // GL's clip space depth (-w..w) as Vulkan's (0..w), at the end of main
    std::string vertexBody = ReplaceWord(vertex.body, "texture2D", "texture");
    size_t last = vertexBody.rfind('}');
    if (last != std::string::npos)
        vertexBody.insert(last, "gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n");
    vertexSource += vertexBody;
    pixelSource += ReplaceWord(ReplaceWord(pixel.body, "texture2D", "texture"), "gl_FragColor", "out_FragColor");

    out.vertex = vertexSource;
    out.pixel = pixelSource;
    out.blockSize = offset;
}

// the swap's pass: a triangle over the viewport, the back buffer upside down (its first row is the bottom one), each
// channel through the gamma ramp's table at its 8-bit value's texel (rwmbr_gl.cpp's ramp shader)
extern const char presentVertex[] = "#version 450\n"
                                    "layout(location = 0) out vec2 uv;\n"
                                    "void main()\n"
                                    "{\n"
                                    "    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
                                    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
                                    "    uv = vec2(p.x, 1.0 - p.y);\n"
                                    "}\n";
extern const char presentPixel[] = "#version 450\n"
                                   "layout(set = 0, binding = 1) uniform sampler2D scene;\n"
                                   "layout(set = 0, binding = 2) uniform sampler2D table;\n"
                                   "layout(location = 0) in vec2 uv;\n"
                                   "layout(location = 0) out vec4 color;\n"
                                   "void main()\n"
                                   "{\n"
                                   "    vec3 c = texture(scene, uv).rgb * (255.0 / 256.0) + 0.5 / 256.0;\n"
                                   "    color = vec4(texture(table, vec2(c.r, 0.5)).r,\n"
                                   "                 texture(table, vec2(c.g, 0.5)).g,\n"
                                   "                 texture(table, vec2(c.b, 0.5)).b, 1.0);\n"
                                   "}\n";

// the same with the port's FXAA first (../../../../glue/fxaa_glsl.h, docs/linux-port.md#antialiasing): the scene
// sampled bilinear, its texel's size from its own
extern const char presentFxaaPixel[] = "#version 450\n"
                                       "layout(set = 0, binding = 1) uniform sampler2D scene;\n"
                                       "layout(set = 0, binding = 2) uniform sampler2D table;\n"
                                       "layout(location = 0) in vec2 uv;\n"
                                       "layout(location = 0) out vec4 color;\n"
                                       "#define FXAA_TEX(p) texture(scene, p)\n" PORT_FXAA_GLSL
                                       "void main()\n"
                                       "{\n"
                                       "    vec3 c = Fxaa(uv, 1.0 / vec2(textureSize(scene, 0))) * (255.0 / 256.0) +\n"
                                       "             0.5 / 256.0;\n"
                                       "    color = vec4(texture(table, vec2(c.r, 0.5)).r,\n"
                                       "                 texture(table, vec2(c.g, 0.5)).g,\n"
                                       "                 texture(table, vec2(c.b, 0.5)).b, 1.0);\n"
                                       "}\n";

// Smooth Gradients' (#5614, ../../../../glue/smooth_glsl.h): the ramp read at 16 bits from its 256x2 table, between its
// entries, and the output dithered by up to a level; without and with the port's FXAA first
extern const char presentSmoothPixel[] = "#version 450\n"
                                         "layout(set = 0, binding = 1) uniform sampler2D scene;\n"
                                         "layout(set = 0, binding = 2) uniform sampler2D table;\n"
                                         "layout(location = 0) in vec2 uv;\n"
                                         "layout(location = 0) out vec4 color;\n"
                                         "#define TABLE_TEX(p) texture(table, p)\n" PORT_SMOOTH_GLSL
                                         "void main()\n"
                                         "{\n"
                                         "    color = vec4(PortSmoothOutput(texture(scene, uv).rgb, gl_FragCoord.xy), "
                                         "1.0);\n"
                                         "}\n";
extern const char presentSmoothFxaaPixel[] = "#version 450\n"
                                             "layout(set = 0, binding = 1) uniform sampler2D scene;\n"
                                             "layout(set = 0, binding = 2) uniform sampler2D table;\n"
                                             "layout(location = 0) in vec2 uv;\n"
                                             "layout(location = 0) out vec4 color;\n"
                                             "#define FXAA_TEX(p) texture(scene, p)\n" PORT_FXAA_GLSL
                                             "#define TABLE_TEX(p) texture(table, p)\n" PORT_SMOOTH_GLSL
                                             "void main()\n"
                                             "{\n"
                                             "    color = vec4(PortSmoothOutput(Fxaa(uv, 1.0 / "
                                             "vec2(textureSize(scene, 0))), gl_FragCoord.xy), 1.0);\n"
                                             "}\n";

uint64_t SPIRVKey(const std::string &source, bool vertex)
{
    uint64_t hash = Hash(kCacheVersion, sizeof(kCacheVersion));
    hash = Hash(vertex ? "v" : "f", 1, hash);
    return Hash(source.data(), source.size(), hash);
}

}  // namespace vk
