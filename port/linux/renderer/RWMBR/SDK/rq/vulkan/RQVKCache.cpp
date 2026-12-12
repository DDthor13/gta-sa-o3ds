// PC: the Vulkan backend's caches on disk (#4717), in the port's cache folder (platform.h's PortCacheDirectory:
// $XDG_CACHE_HOME/gtasa-pc or ~/.cache/gtasa-pc), under vulkan/:
//
// - spirv/<key>.spv: each shader's SPIR-V, keyed by a hash of its GLSL source, its stage and kCacheVersion
//   (RQVKGLSL.cpp's SPIRVKey), as ES2's ImplShaderCache keeps GL's (scache.txt). A second start compiles nothing with
//   shaderc. SPIR-V doesn't depend on the device, so it's shared by all of them.
// - pipelines-<vendor>-<device>-<uuid>.bin: the VkPipelineCache's data, for that device and driver build (the
//   pipelineCacheUUID changes with the driver); loaded at the start if its header is the device's, saved when new
//   pipelines were made (at most every 300 frames, and at the end).
//
// - pipelines.txt: the pipelines the draws made (#4427, pipeA), a line each in words that don't change between starts
//   or devices (RQVKState.cpp's PipelineEntry), which a start makes before play, with the compiled-in ones
//   (RQVKPipelineDefaults.h). A line is appended when a draw makes a pipeline the list doesn't have, with a check of
//   it; a line whose check or values are wrong is dropped, and the list holds at most kListMax.
//
// Files are written to a temporary name and renamed, so a crash never leaves half a file under the real one.
// $GTASA_PORT_VULKAN_CACHE=0 turns them off (the pipeline list's compiled-in entries too).
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
// the Windows exe (#4724): the C runtime's names for them
#include <direct.h>
#include <process.h>
#include <io.h>
#define mkdir(path, mode) _mkdir(path)
#define getpid _getpid
#define unlink _unlink
#else
#include <unistd.h>
#endif

#include <algorithm>

#include "RQVK.h"
#include "RQVKPipelineDefaults.h"
#include "../../../../../platform/platform.h"

namespace vk {

VkPipelineCache pipelineCache;

namespace {

bool enabled;
std::string folder, spirvFolder, pipelinePath, listPath;
// version 2: each line "<entry> <check>", the check a hash of the entry (version 1's lines had none)
const char kListHeader[] = "gtasa-pc vulkan pipelines 2";
// at most this many pipelines, the compiled-in ones included (a play-through made 194)
const size_t kListMax = 4096;
std::vector<std::string> pipelineList;  // the list's lines, sorted (CacheNotePipeline looks a line up)

// FNV-1a over the header and the entry, so a line from another list or a changed character doesn't pass
uint32_t ListCheck(const std::string &entry)
{
    uint32_t hash = 2166136261u;
    for (const char *at = kListHeader; *at; at++)
        hash = (hash ^ (unsigned char)*at) * 16777619u;
    for (size_t i = 0; i < entry.size(); i++)
        hash = (hash ^ (unsigned char)entry[i]) * 16777619u;
    return hash;
}

// a file's line: its entry if the check is the entry's and the entry holds only what EntryText writes
bool ListEntry(const char *line, std::string &entry)
{
    size_t length = strlen(line);
    if (length < 10 || line[length - 9] != ' ')
        return false;
    for (size_t i = length - 8; i < length; i++)
        if (!isxdigit((unsigned char)line[i]))
            return false;
    entry.assign(line, length - 9);
    return (uint32_t)strtoul(line + length - 8, NULL, 16) == ListCheck(entry) && PipelineEntryValid(entry.c_str());
}

// the whole list, through a temporary file renamed over it
void WriteList()
{
    std::string temporary = listPath + ".new";
    FILE *file = fopen(temporary.c_str(), "w");
    if (!file)
        return;
    fprintf(file, "%s\n", kListHeader);
    for (size_t i = 0; i < pipelineList.size(); i++)
        fprintf(file, "%s %08x\n", pipelineList[i].c_str(), (unsigned)ListCheck(pipelineList[i]));
    if (fclose(file) != 0 || rename(temporary.c_str(), listPath.c_str()) != 0)
        unlink(temporary.c_str());
}
size_t savedSize;
bool pipelinesDirty;
int lastSaveFrame;

bool ReadFile(const std::string &path, std::vector<unsigned char> &data)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    bool ok = size > 0;
    if (ok)
    {
        data.resize(size);
        ok = fread(Data(data), 1, size, file) == (size_t)size;
    }
    fclose(file);
    return ok;
}

void WriteFile(const std::string &path, const void *data, size_t size)
{
    char temporary[64];
    snprintf(temporary, sizeof(temporary), ".tmp-%d", (int)getpid());
    std::string partial = path + temporary;
    FILE *file = fopen(partial.c_str(), "wb");
    if (!file)
        return;
    bool ok = fwrite(data, 1, size, file) == size;
    ok = fclose(file) == 0 && ok;
    if (!ok || rename(partial.c_str(), path.c_str()) != 0)
        unlink(partial.c_str());
}

}  // namespace

void CacheInit()
{
    const char *setting = getenv("GTASA_PORT_VULKAN_CACHE");
    enabled = !setting || atoi(setting) != 0;
    std::vector<unsigned char> data;
    if (enabled)
    {
        folder = std::string(PortCacheDirectory()) + "/vulkan";
        spirvFolder = folder + "/spirv";
        mkdir(folder.c_str(), 0755);
        mkdir(spirvFolder.c_str(), 0755);
        char name[128];
        snprintf(name, sizeof(name), "/pipelines-%04x-%04x-", properties.vendorID, properties.deviceID);
        pipelinePath = folder + name;
        for (int i = 0; i < VK_UUID_SIZE; i++)
        {
            snprintf(name, sizeof(name), "%02x", properties.pipelineCacheUUID[i]);
            pipelinePath += name;
        }
        pipelinePath += ".bin";
        // VkPipelineCacheHeaderVersionOne: its length, version, vendor, device and UUID must be this device's, or the
        // data is dropped (a driver should, but needn't, check them itself)
        if (ReadFile(pipelinePath, data))
        {
            VkPipelineCacheHeaderVersionOne header;
            bool ok = data.size() >= sizeof(header);
            if (ok)
            {
                memcpy(&header, Data(data), sizeof(header));
                ok = header.headerSize >= sizeof(header) && header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
                     header.vendorID == properties.vendorID && header.deviceID == properties.deviceID &&
                     !memcmp(header.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE);
            }
            if (!ok)
                data.clear();
        }
    }
    VkPipelineCacheCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.empty() ? NULL : Data(data);
    if (vkCreatePipelineCache(device, &info, NULL, &pipelineCache) != VK_SUCCESS)
    {
        info.initialDataSize = 0;
        info.pInitialData = NULL;
        if (vkCreatePipelineCache(device, &info, NULL, &pipelineCache) != VK_SUCCESS)
            pipelineCache = VK_NULL_HANDLE;
    }
    savedSize = data.size();
    if (enabled)
    {
        for (unsigned i = 0; i < sizeof(kDefaultPipelines) / sizeof(kDefaultPipelines[0]); i++)
            if (kDefaultPipelines[i][0])
                pipelineList.push_back(kDefaultPipelines[i]);
        listPath = folder + "/pipelines.txt";
        FILE *file = fopen(listPath.c_str(), "r");
        bool current = false;
        unsigned long lines = 0, dropped = 0;
        if (file)
        {
            char line[512];
            std::string entry;
            // a list of another format is written again from the start
            current = fgets(line, sizeof(line), file) && strncmp(line, kListHeader, strlen(kListHeader)) == 0;
            // a damaged or huge file costs no more than a missing one (fuzzA, #4427): a line that isn't one this unit
            // wrote, or holds a value EntryText can't write, is dropped, and the lines past kListMax aren't read
            while (current && fgets(line, sizeof(line), file))
            {
                size_t length = strlen(line);
                while (length && (line[length - 1] == '\n' || line[length - 1] == '\r'))
                    line[--length] = '\0';
                if (!length)
                    continue;
                lines++;
                // a line longer than the buffer comes in pieces, each dropped
                if (pipelineList.size() < kListMax && ListEntry(line, entry))
                    pipelineList.push_back(entry);
                else
                    dropped++;
            }
            fclose(file);
        }
        std::sort(pipelineList.begin(), pipelineList.end());
        pipelineList.erase(std::unique(pipelineList.begin(), pipelineList.end()), pipelineList.end());
        if (dropped)
            fprintf(stderr, "renderer: %lu of pipelines.txt's %lu lines dropped (damaged, invalid or past %u)\n",
                    dropped, lines, (unsigned)kListMax);
        // written again without them, so the next start reads only good lines
        if (!current || dropped)
            WriteList();
    }
    if (enabled)
        fprintf(stderr, "renderer: Vulkan caches in %s (pipeline cache %lu bytes, %lu pipelines listed)\n",
                folder.c_str(), (unsigned long)data.size(), (unsigned long)pipelineList.size());
}

void CachePipelineMade() { pipelinesDirty = true; }

const std::vector<std::string> &CachePipelineList() { return pipelineList; }

void CacheNotePipeline(const std::string &entry)
{
    if (!enabled || pipelineList.size() >= kListMax)
        return;
    std::vector<std::string>::iterator at = std::lower_bound(pipelineList.begin(), pipelineList.end(), entry);
    if (at != pipelineList.end() && *at == entry)
        return;
    pipelineList.insert(at, entry);
    FILE *file = fopen(listPath.c_str(), "a");
    if (!file)
        return;
    fprintf(file, "%s %08x\n", entry.c_str(), (unsigned)ListCheck(entry));
    fclose(file);
}

void CacheSave(int frame, bool force)
{
    if (!enabled || !pipelineCache || !pipelinesDirty || (!force && frame - lastSaveFrame < 300))
        return;
    size_t size = 0;
    if (vkGetPipelineCacheData(device, pipelineCache, &size, NULL) != VK_SUCCESS || !size)
        return;
    std::vector<unsigned char> data(size);
    if (vkGetPipelineCacheData(device, pipelineCache, &size, Data(data)) != VK_SUCCESS)
        return;
    WriteFile(pipelinePath, Data(data), size);
    pipelinesDirty = false;
    lastSaveFrame = frame;
    if (statsEnabled)
        fprintf(stderr, "vkstats: pipeline cache saved, %lu bytes (was %lu)\n", (unsigned long)size,
                (unsigned long)savedSize);
    savedSize = size;
}

static std::string SPIRVPath(uint64_t key)
{
    char name[32];
    snprintf(name, sizeof(name), "/%08x%08x.spv", (unsigned)(key >> 32), (unsigned)key);
    return spirvFolder + name;
}

bool CacheLoadSPIRV(uint64_t key, std::vector<uint32_t> &code)
{
    std::vector<unsigned char> data;
    if (!enabled || !ReadFile(SPIRVPath(key), data) || data.size() % 4 || data.size() < 20)
        return false;
    code.resize(data.size() / 4);
    memcpy(Data(code), Data(data), data.size());
    return code[0] == 0x07230203;  // SPIR-V's magic number
}

void CacheStoreSPIRV(uint64_t key, const void *code, size_t size)
{
    if (enabled)
        WriteFile(SPIRVPath(key), code, size);
}

void CacheNoteMissingShader(unsigned flags)
{
    if (!enabled)
        return;
    FILE *file = fopen((folder + "/missing-shaders.txt").c_str(), "a");
    if (!file)
        return;
    fprintf(file, "%08x\n", flags);
    fclose(file);
}

}  // namespace vk
