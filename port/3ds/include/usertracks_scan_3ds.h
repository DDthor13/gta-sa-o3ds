#ifndef GTASA_3DS_USERTRACKS_SCAN_H
#define GTASA_3DS_USERTRACKS_SCAN_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <string>
#include <vector>

// Binary record layout matching GTA SA's on-disk sa-utrax.dat entries.
struct PortUserTrackIndexEntry {
    int32_t pathOffset;
    int32_t pathLength;
    int32_t trackType;
};

// Serialize collected track entries into exact sa-utrax.dat byte representation.
inline void PortUserTracksSerializeIndex(const std::vector<PortUserTrackIndexEntry> &entries, std::string *outBytes)
{
    if (!outBytes)
        return;
    outBytes->clear();
    if (entries.empty())
        return;

    const size_t recordBytes = sizeof(PortUserTrackIndexEntry);
    const size_t emitCount = entries.size() == 1 ? 2u : entries.size();
    outBytes->resize(emitCount * recordBytes);
    char *dst = &(*outBytes)[0];
    if (entries.size() == 1) {
        memcpy(dst, &entries[0], recordBytes);
        memcpy(dst + recordBytes, &entries[0], recordBytes);
        return;
    }
    for (size_t i = 0; i < entries.size(); i++)
        memcpy(dst + i * recordBytes, &entries[i], recordBytes);
}

// Return true when existing sa-ufiles.dat and sa-utrax.dat already match the scanned tracks.
inline bool PortUserTracksIndexMatches(const std::string &expectedFiles,
                                       const std::vector<PortUserTrackIndexEntry> &expectedEntries, bool filesExist,
                                       const std::string &diskFiles, bool tracksExist, const std::string &diskTracks)
{
    if (expectedEntries.empty()) {
        // Treat empty folders as already synced unless stale index entries remain on disk.
        const bool filesClean = !filesExist || diskFiles.empty();
        const bool tracksClean = !tracksExist || diskTracks.empty();
        return filesClean && tracksClean;
    }
    if (!filesExist || !tracksExist)
        return false;

    std::string expectedTracksBytes;
    PortUserTracksSerializeIndex(expectedEntries, &expectedTracksBytes);
    return diskFiles == expectedFiles && diskTracks == expectedTracksBytes;
}

#endif
