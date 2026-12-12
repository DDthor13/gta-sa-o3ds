#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../../../Code/Core/fileMgr.h"
#include "../../../../platform/platform.h"
#include "../rq/RQShader.h"
#include "ImplShaderDefaults.h"

// rq/RQBackend.cpp's (rq/RQBackend.h's headers clash with the game's, whose flags this unit has)
bool RQBackendWantsMetalWindow();

void InternalRegisterShader(unsigned int flags);

#define MAX_REGISTERED_SHADERS 1200  // name ours, not the original's (unconfirmed)

unsigned int regShaders[MAX_REGISTERED_SHADERS];
bool dirtyCache;
int curNumShaders;

void InitShaderCache()
{
    u_native shaderFile = CFileMgr::OpenFile("scache.txt", "r");
    if (shaderFile)
    {
        char buffer[256];
        while (CFileMgr::ReadLine(shaderFile, buffer, 256))
        {
            unsigned int flag = 0;
            sscanf(buffer, "%x", &flag);
            InternalRegisterShader(flag);
        }
        CFileMgr::CloseFile(shaderFile);
        dirtyCache = false;
    }
}

void InternalRegisterShader(unsigned int flags)
{
    for (unsigned int i = 0; i < MAX_REGISTERED_SHADERS; i++)
    {
        if (regShaders[i] == flags)
            return;
        if (regShaders[i] == 0)
        {
            regShaders[i] = flags;
            dirtyCache = true;
            curNumShaders++;
            return;
        }
    }
}

// PC: the port's own list of the shader flag sets built (#4427, pipeA), which Android kept in scache.txt (its
// UpdateShaderCache wrote it, ProcessShaderCache built its sets at the start). A set is built the first time a draw
// asks for it, and on a cold start that's in play: GL's compile and link, Vulkan's SPIR-V and pipelines, frames of
// 23-100 ms on radeonsi and RADV where a kind of scene is first met. So every set built is kept in the port's cache
// folder (PortCacheDirectory()'s shader-flags.txt, never the data folder), and as the renderer opens
// (emu_ShaderListPrebuild, glue/rwmbr_os.cpp's PortRendererOpen) the sets of that list and the compiled-in ones
// (ImplShaderDefaults.h, those a play-through met) are built before the game asks for them. The sets are the builder's
// flags, so the list holds whatever the shaders' sources become; a set no longer built is only a shader made early.
namespace {

// version 2: each line "<flags> <check>", the check a hash of the flags (version 1's lines had none)
const char kListHeader[] = "gtasa-pc shader flags 2";
// at most this many sets, the compiled-in ones included: Android's scache.txt's MAX_REGISTERED_SHADERS above. A play
// of the whole game meets a few hundred
const size_t kListMax = MAX_REGISTERED_SHADERS;
// the bits no PC draw sets (RQES2ShaderBuilder.cpp: no detail textures, no water shader, no 2D gamma boost)
const unsigned int kNeverSet = SHADERFLAG_DETAILTEXTURE | SHADERFLAG_WATER | SHADERFLAG_GAMMA;
bool listLoaded;
std::vector<unsigned int> listFlags;  // sorted: the compiled-in sets and the file's
std::string listPath;

bool ListEnabled()
{
    // $GTASA_PORT_SHADER_PREBUILD=0: neither the list nor the build at the start (a set is built where it's met). The
    // Metal backend compiles every set in the background itself (rq/metal/RQMTLShader.mm, #5171): no list
    const char *setting = getenv("GTASA_PORT_SHADER_PREBUILD");
    return (!setting || atoi(setting) != 0) && !RQBackendWantsMetalWindow();
}

// a set the builder can be asked for: not the custom shaders' 0xffffffff, none of the bits PC never sets
bool Buildable(unsigned int flags) { return flags != 0xffffffff && !(flags & kNeverSet); }

unsigned int Check(unsigned int flags)
{
    // FNV-1a over the flags' bytes and the header's, so a line from another list or a changed digit doesn't pass
    unsigned int hash = 2166136261u;
    for (const char *at = kListHeader; *at; at++)
        hash = (hash ^ (unsigned char)*at) * 16777619u;
    for (int i = 0; i < 4; i++)
        hash = (hash ^ ((flags >> (i * 8)) & 0xff)) * 16777619u;
    return hash;
}

// "%08x %08x" exactly: anything else (a damaged line, another list's) is no set
bool ParseLine(const char *line, unsigned int &flags)
{
    for (int i = 0; i < 17; i++)
        if (i == 8 ? line[i] != ' ' : !isxdigit((unsigned char)line[i]))
            return false;
    for (const char *at = line + 17; *at; at++)
        if (*at != '\n' && *at != '\r')
            return false;
    flags = (unsigned int)strtoul(std::string(line, 8).c_str(), NULL, 16);
    unsigned int check = (unsigned int)strtoul(std::string(line + 9, 8).c_str(), NULL, 16);
    return check == Check(flags) && Buildable(flags);
}

// the whole list, through a temporary file renamed over it
void WriteList()
{
    std::string temporary = listPath + ".new";
    FILE *file = fopen(temporary.c_str(), "w");
    if (!file)
        return;
    fprintf(file, "%s\n", kListHeader);
    for (size_t i = 0; i < listFlags.size(); i++)
        fprintf(file, "%08x %08x\n", listFlags[i], Check(listFlags[i]));
    if (fclose(file) != 0 || rename(temporary.c_str(), listPath.c_str()) != 0)
        remove(temporary.c_str());
}

void LoadList()
{
    if (listLoaded)
        return;
    listLoaded = true;
    if (!ListEnabled())
        return;
    for (unsigned int i = 0; i < sizeof(kDefaultShaderFlags) / sizeof(kDefaultShaderFlags[0]); i++)
        if (Buildable(kDefaultShaderFlags[i]))
            listFlags.push_back(kDefaultShaderFlags[i]);
    listPath = std::string(PortCacheDirectory()) + "/shader-flags.txt";
    FILE *file = fopen(listPath.c_str(), "r");
    bool current = false;
    unsigned long dropped = 0, lines = 0;
    if (file)
    {
        char line[64];
        // a list of another format is written again from the start
        current = fgets(line, sizeof(line), file) && strncmp(line, kListHeader, strlen(kListHeader)) == 0;
        // a damaged or huge file costs no more than a missing one: a line that isn't one this unit wrote is dropped,
        // and the sets past kListMax aren't read
        while (current && fgets(line, sizeof(line), file))
        {
            lines++;
            // a line longer than the buffer comes in pieces, each dropped
            unsigned int flags;
            if (listFlags.size() < kListMax && ParseLine(line, flags))
                listFlags.push_back(flags);
            else
                dropped++;
        }
        fclose(file);
    }
    std::sort(listFlags.begin(), listFlags.end());
    listFlags.erase(std::unique(listFlags.begin(), listFlags.end()), listFlags.end());
    if (dropped)
        fprintf(stderr, "renderer: %lu of shader-flags.txt's %lu lines dropped (damaged, unknown or past %u sets)\n",
                dropped, lines, (unsigned)kListMax);
    // written again without them, so the next start reads only good lines
    if (!current || dropped)
        WriteList();
}

}  // namespace

// Android's was empty here; PC: a set not in the list yet is added to it, and to the file (a line appended), up to
// kListMax
void RegisterShader(unsigned int flags)
{
    LoadList();
    if (listPath.empty() || !Buildable(flags) || listFlags.size() >= kListMax)
        return;
    std::vector<unsigned int>::iterator at = std::lower_bound(listFlags.begin(), listFlags.end(), flags);
    if (at != listFlags.end() && *at == flags)
        return;
    listFlags.insert(at, flags);
    FILE *file = fopen(listPath.c_str(), "a");
    if (file)
    {
        fprintf(file, "%08x %08x\n", flags, Check(flags));
        fclose(file);
    }
}

// the sets to build at the start: the compiled-in ones and the file's (none with $GTASA_PORT_SHADER_PREBUILD=0)
const unsigned int *GetPrebuildShaders(unsigned int *count)
{
    LoadList();
    *count = (unsigned int)listFlags.size();
    return listFlags.empty() ? NULL : &listFlags[0];
}

unsigned int *GetRegisteredShaders()
{
    return regShaders;
}

int GetRegisteredShaderCount()
{
    return curNumShaders;
}

int ShaderSort(const void *A, const void *B)
{
    return *(const unsigned int *)A - *(const unsigned int *)B;
}

void UpdateShaderCache()
{
}
