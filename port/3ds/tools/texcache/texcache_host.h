#ifndef GTASA_3DS_TEXCACHE_HOST_H
#define GTASA_3DS_TEXCACHE_HOST_H

#include <stdint.h>
#include <stdio.h>

#include <string>
#include <vector>

namespace TexCacheHost {

const char CACHE_FILE[] = "textures.cache";

struct Options {
    std::string gameDirectory;
    std::string outputDirectory;
    std::vector<std::string> only;
    unsigned jobs = 0;
    bool rebuild = false;
    FILE *log = stdout;
};

struct SectionSummary {
    std::string path;
    unsigned dictionaries = 0;
    unsigned textures = 0;
    unsigned unsupported = 0;
    uint64_t sourceBytes = 0;
    uint64_t cacheBytes = 0;
    double cpuSeconds = 0;
};

struct Summary {
    std::vector<SectionSummary> sections;
    unsigned dictionaries = 0;
    unsigned converted = 0;
    unsigned reused = 0;
    unsigned unsupported = 0;
    unsigned textures = 0;
    unsigned threads = 0;
    uint64_t cacheBytes = 0;
    uint32_t largestEntrySectors = 0;
    std::string largestEntry;
    bool upToDate = false;
    double seconds = 0;
};

// Builds or refreshes <output>/textures.cache
int Convert(const Options &options, Summary *summary);

// Decodes one entry's source and native levels to PNG
int Dump(const std::string &gameDirectory, const std::string &cacheDirectory, const std::string &section,
         const std::string &entry, const std::string &pngDirectory);

bool WritePng(const std::string &path, const uint8_t *rgba, unsigned width, unsigned height);

}  // namespace TexCacheHost

#endif
