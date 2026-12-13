#include "texcache_host.h"

#include "texcache.h"

#include <stdlib.h>
#include <string.h>

namespace {

int Usage()
{
    fprintf(stderr,
            "usage: texcache-convert [--jobs N] [--rebuild] [--encoder SETTING] [--only PATH]... GAME_DIR OUTPUT_DIR\n"
            "       texcache-convert --dump GAME_DIR CACHE_DIR SECTION ENTRY PNG_DIR\n"
            "       texcache-convert --plan GAME_DIR CACHE_DIR\n"
            "       texcache-convert --verify GAME_DIR CACHE_FILE\n"
            "\n"
            "Converts the PC TXD sources under GAME_DIR (read only) into OUTPUT_DIR/%s.\n"
            "  --jobs N      worker threads (default: every host core)\n"
            "  --rebuild     convert every entry, ignoring an existing cache\n"
            "  --encoder S   ETC1 setting: medium (default and console), low, fast-worst,\n"
            "                fast-none, fast-all\n"
            "  --only PATH   convert only this source, e.g. models/gta3.img (repeatable)\n"
            "  --dump        decode one entry's source and native levels to PNG files\n"
            "  --plan        what the console generator would do with CACHE_DIR (read only)\n"
            "  --verify      compare each committed entry with a fresh conversion at its setting\n",
            TexCacheHost::CACHE_FILE);
    return 2;
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--verify")) {
        if (argc != 4)
            return Usage();
        return TexCacheHost::Verify(argv[2], argv[3], 0, stdout);
    }
    if (argc > 1 && !strcmp(argv[1], "--plan")) {
        if (argc != 4)
            return Usage();
        return TexCacheHost::Plan(argv[2], argv[3], stdout);
    }
    if (argc > 1 && !strcmp(argv[1], "--dump")) {
        if (argc != 7)
            return Usage();
        return TexCacheHost::Dump(argv[2], argv[3], argv[4], argv[5], argv[6]);
    }

    TexCacheHost::Options options;
    std::vector<std::string> positional;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--jobs") && i + 1 < argc) {
            options.jobs = (unsigned)strtoul(argv[++i], NULL, 10);
            if (!options.jobs)
                return Usage();
        } else if (!strcmp(argv[i], "--rebuild")) {
            options.rebuild = true;
        } else if (!strcmp(argv[i], "--encoder") && i + 1 < argc) {
            // Match the console encoder setting when comparing generated caches
            options.encoder = -1;
            for (int e = 0; e < TexCache::ENCODER_COUNT; e++)
                if (!strcmp(argv[i + 1], TexCache::EncoderName(e)))
                    options.encoder = e;
            i++;
            if (options.encoder < 0)
                return Usage();
        } else if (!strcmp(argv[i], "--only") && i + 1 < argc) {
            options.only.push_back(argv[++i]);
        } else if (argv[i][0] == '-') {
            return Usage();
        } else {
            positional.push_back(argv[i]);
        }
    }
    if (positional.size() != 2)
        return Usage();
    options.gameDirectory = positional[0];
    options.outputDirectory = positional[1];
    TexCacheHost::Summary summary;
    return TexCacheHost::Convert(options, &summary);
}
