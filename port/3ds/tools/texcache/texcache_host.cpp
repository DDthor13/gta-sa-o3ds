#include "texcache_host.h"

#include "texcache.h"
#include "texcache_generate.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <direct.h>
#include <io.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>

namespace TexCacheHost {

namespace {

const size_t WINDOW = 256;
const uint32_t MAX_SECTORS = 1u << 24;

int CompareNoCase(const char *left, const char *right)
{
#ifdef _WIN32
    return _stricmp(left, right);
#else
    return strcasecmp(left, right);
#endif
}

int CompareNoCaseN(const char *left, const char *right, size_t count)
{
#ifdef _WIN32
    return _strnicmp(left, right, count);
#else
    return strncasecmp(left, right, count);
#endif
}

bool IsSeparator(char value)
{
#ifdef _WIN32
    return value == '/' || value == '\\';
#else
    return value == '/';
#endif
}

#ifdef _WIN32
std::string WinError(DWORD code)
{
    char *buffer = nullptr;
    DWORD length = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                      FORMAT_MESSAGE_IGNORE_INSERTS,
                                  nullptr, code, 0, (LPSTR)&buffer, 0, nullptr);
    std::string message;
    if (length && buffer) {
        message.assign(buffer, length);
        while (!message.empty() && (message.back() == '\r' || message.back() == '\n' || message.back() == ' '))
            message.pop_back();
    } else {
        message = "error " + std::to_string((unsigned long)code);
    }
    if (buffer)
        LocalFree(buffer);
    return message;
}

std::string StripTrailingSeparators(std::string path)
{
    while (path.size() > 1 && IsSeparator(path.back())) {
        if (path.size() == 3 && isalpha((unsigned char)path[0]) && path[1] == ':')
            break;
        path.pop_back();
    }
    return path;
}
#endif

class MappedFile {
public:
    ~MappedFile() { Close(); }

    bool Open(const std::string &path, std::string *error)
    {
        Close();
#ifdef _WIN32
        file_ = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) {
            *error = path + ": " + WinError(GetLastError());
            return false;
        }
        LARGE_INTEGER info;
        if (!GetFileSizeEx(file_, &info) || info.QuadPart < 0) {
            *error = path + ": " + WinError(GetLastError());
            Close();
            return false;
        }
        if ((uint64_t)info.QuadPart > (uint64_t)~(size_t)0) {
            *error = path + ": file too large to map";
            Close();
            return false;
        }
        size = (size_t)info.QuadPart;
        if (size) {
            mapping_ = CreateFileMappingA(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
            if (!mapping_) {
                *error = path + ": " + WinError(GetLastError());
                Close();
                return false;
            }
            view_ = MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0);
            if (!view_) {
                *error = path + ": " + WinError(GetLastError());
                Close();
                return false;
            }
            data = (const uint8_t *)view_;
        }
        return true;
#else
        fd_ = open(path.c_str(), O_RDONLY);
        if (fd_ < 0) {
            *error = path + ": " + strerror(errno);
            return false;
        }
        struct stat info;
        if (fstat(fd_, &info) != 0) {
            *error = path + ": " + strerror(errno);
            return false;
        }
        size = (size_t)info.st_size;
        if (size) {
            map_ = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd_, 0);
            if (map_ == MAP_FAILED) {
                map_ = nullptr;
                *error = path + ": " + strerror(errno);
                return false;
            }
            data = (const uint8_t *)map_;
        }
        return true;
#endif
    }

    void Close()
    {
#ifdef _WIN32
        if (view_)
            UnmapViewOfFile(view_);
        if (mapping_)
            CloseHandle(mapping_);
        if (file_ != INVALID_HANDLE_VALUE)
            CloseHandle(file_);
        view_ = nullptr;
        mapping_ = nullptr;
        file_ = INVALID_HANDLE_VALUE;
#else
        if (map_)
            munmap(map_, size);
        if (fd_ >= 0)
            close(fd_);
        map_ = nullptr;
        fd_ = -1;
#endif
        data = nullptr;
        size = 0;
    }

    const uint8_t *data = nullptr;
    size_t size = 0;

private:
#ifdef _WIN32
    HANDLE file_ = INVALID_HANDLE_VALUE;
    HANDLE mapping_ = nullptr;
    void *view_ = nullptr;
#else
    int fd_ = -1;
    void *map_ = nullptr;
#endif
};

struct Source {
    std::string path;
    std::string fullPath;
    uint32_t kind = 0;
    MappedFile file;
    uint32_t entries = 0;
    uint64_t directoryHash = 0;
    size_t firstItem = 0;
    size_t itemCount = 0;
};

struct Item {
    size_t source = 0;
    TexCache::PackSlot slot;
    const uint8_t *data = nullptr;
    size_t bytes = 0;
    bool inRange = true;
    bool reuse = false;
    const uint8_t *reuseData = nullptr;
    TexCache::Buffer native;
    TexCache::ConvertStats stats;
    double seconds = 0;
    bool done = false;
};

typedef std::tuple<uint32_t, uint32_t, std::string> SlotKey;

struct OldSection {
    TexCache::PackSection section;
    std::vector<TexCache::PackSlot> slots;
    std::map<SlotKey, size_t> index;
};

struct OldPack {
    MappedFile file;
    TexCache::PackHeader header;
    std::map<std::string, OldSection> sections;
    bool valid = false;
};

std::string Join(const std::string &folder, const std::string &name)
{
    if (folder.empty())
        return name;
    if (name.empty())
        return folder;
    return IsSeparator(folder.back()) ? folder + name : folder + "/" + name;
}

std::string Lowercase(std::string text)
{
    for (size_t i = 0; i < text.size(); i++)
        if (text[i] >= 'A' && text[i] <= 'Z')
            text[i] = (char)(text[i] - 'A' + 'a');
    return text;
}

std::string Normalize(const std::string &path)
{
    std::vector<char> output(path.size() + 1);
    TexCache::NormalizePath(path.c_str(), output.data(), output.size());
    return output.data();
}

#ifdef _WIN32
bool IsDirectory(const std::string &path)
{
    DWORD attrs = GetFileAttributesA(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool IsFile(const std::string &path)
{
    DWORD attrs = GetFileAttributesA(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool PathExists(const std::string &path)
{
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::vector<std::string> ListDirectory(const std::string &path)
{
    std::vector<std::string> names;
    if (path.empty())
        return names;
    std::string pattern = IsSeparator(path.back()) ? path + "*" : path + "\\*";
    WIN32_FIND_DATAA entry;
    HANDLE handle = FindFirstFileA(pattern.c_str(), &entry);
    if (handle == INVALID_HANDLE_VALUE)
        return names;
    do {
        if (strcmp(entry.cFileName, ".") && strcmp(entry.cFileName, ".."))
            names.push_back(entry.cFileName);
    } while (FindNextFileA(handle, &entry));
    FindClose(handle);
    std::sort(names.begin(), names.end());
    return names;
}
#else
bool IsDirectory(const std::string &path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

bool IsFile(const std::string &path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

bool PathExists(const std::string &path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

std::vector<std::string> ListDirectory(const std::string &path)
{
    std::vector<std::string> names;
    DIR *directory = opendir(path.c_str());
    if (!directory)
        return names;
    while (struct dirent *entry = readdir(directory))
        if (strcmp(entry->d_name, ".") && strcmp(entry->d_name, ".."))
            names.push_back(entry->d_name);
    closedir(directory);
    std::sort(names.begin(), names.end());
    return names;
}
#endif

std::vector<std::string> SplitPath(const std::string &path)
{
    std::vector<std::string> parts;
    std::string part;
    for (size_t i = 0; i <= path.size(); i++) {
        if (i == path.size() || path[i] == '/' || path[i] == '\\') {
            if (!part.empty())
                parts.push_back(part);
            part.clear();
        } else {
            part += path[i];
        }
    }
    return parts;
}

// Relative path with on-disk spelling, or empty
std::string ResolveCase(const std::string &root, const std::string &relative)
{
    std::string resolved;
    for (const std::string &part : SplitPath(relative)) {
        std::string direct = Join(resolved, part);
        if (PathExists(Join(root, direct))) {
            resolved = direct;
            continue;
        }
        bool found = false;
        for (const std::string &name : ListDirectory(Join(root, resolved))) {
            if (!CompareNoCase(name.c_str(), part.c_str())) {
                resolved = Join(resolved, name);
                found = true;
                break;
            }
        }
        if (!found)
            return std::string();
    }
    return resolved;
}

std::string RealPath(const std::string &path)
{
#ifdef _WIN32
    if (path.empty())
        return std::string();
    char *resolved = _fullpath(nullptr, path.c_str(), 0);
    if (!resolved)
        return std::string();
    std::string result = StripTrailingSeparators(resolved);
    free(resolved);
    return PathExists(result) ? result : std::string();
#else
    char buffer[PATH_MAX];
    return realpath(path.c_str(), buffer) ? std::string(buffer) : std::string();
#endif
}

bool Inside(const std::string &path, const std::string &root)
{
#ifdef _WIN32
    if (root.empty() || path.size() < root.size())
        return false;
    if (_strnicmp(path.c_str(), root.c_str(), root.size()) != 0)
        return false;
    return path.size() == root.size() || IsSeparator(root.back()) || IsSeparator(path[root.size()]);
#else
    return path == root || (path.size() > root.size() && path.compare(0, root.size(), root) == 0 &&
                            (root.back() == '/' || path[root.size()] == '/'));
#endif
}

// Absolute path through the deepest existing ancestor
std::string ProspectivePath(const std::string &path)
{
#ifdef _WIN32
    if (path.empty()) {
        char *cwd = _getcwd(nullptr, 0);
        if (!cwd)
            return std::string();
        std::string result = StripTrailingSeparators(cwd);
        free(cwd);
        return result;
    }
    char *resolved = _fullpath(nullptr, path.c_str(), 0);
    if (!resolved)
        return std::string();
    std::string result = StripTrailingSeparators(resolved);
    free(resolved);
    return result;
#else
    std::string absolute = path;
    if (absolute.empty() || absolute[0] != '/') {
        char cwd[PATH_MAX];
        if (!getcwd(cwd, sizeof(cwd)))
            return std::string();
        absolute = Join(cwd, absolute);
    }
    std::vector<std::string> parts;
    for (const std::string &part : SplitPath(absolute)) {
        if (part == ".")
            continue;
        if (part == "..") {
            if (!parts.empty())
                parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    for (size_t count = parts.size() + 1; count-- > 0;) {
        std::string prefix = "/";
        for (size_t i = 0; i < count; i++)
            prefix = Join(prefix, parts[i]);
        std::string real = RealPath(prefix);
        if (real.empty())
            continue;
        for (size_t i = count; i < parts.size(); i++)
            real = Join(real, parts[i]);
        return real;
    }
    return std::string();
#endif
}

bool MakeDirectories(const std::string &path)
{
    if (path.empty())
        return false;
#ifdef _WIN32
    if (IsDirectory(path))
        return true;
    std::string current;
    size_t pos = 0;
    if (path.size() >= 2 && IsSeparator(path[0]) && IsSeparator(path[1])) {
        // Skip the UNC server and share root before creating subdirectories.
        pos = 2;
        while (pos < path.size() && !IsSeparator(path[pos]))
            pos++;
        while (pos < path.size() && IsSeparator(path[pos]))
            pos++;
        while (pos < path.size() && !IsSeparator(path[pos]))
            pos++;
        current = path.substr(0, pos);
    } else if (path.size() >= 2 && isalpha((unsigned char)path[0]) && path[1] == ':') {
        pos = 2;
        if (pos < path.size() && IsSeparator(path[pos]))
            pos++;
        current = path.substr(0, pos);
    } else if (IsSeparator(path[0])) {
        pos = 1;
        current = path.substr(0, 1);
    }
    while (pos < path.size()) {
        while (pos < path.size() && IsSeparator(path[pos]))
            pos++;
        if (pos >= path.size())
            break;
        size_t start = pos;
        while (pos < path.size() && !IsSeparator(path[pos]))
            pos++;
        std::string part = path.substr(start, pos - start);
        if (part == ".")
            continue;
        if (!current.empty() && !IsSeparator(current.back()) && current.back() != ':')
            current += '\\';
        current += part;
        if (!IsDirectory(current) && _mkdir(current.c_str()) != 0 && errno != EEXIST)
            return false;
    }
    return IsDirectory(path);
#else
    std::string current = path[0] == '/' ? "/" : "";
    for (const std::string &part : SplitPath(path)) {
        current = Join(current, part);
        if (mkdir(current.c_str(), 0755) != 0 && errno != EEXIST)
            return false;
    }
    return IsDirectory(path);
#endif
}

#ifdef _WIN32
bool WriteAll(FILE *file, const void *data, size_t bytes)
{
    return !bytes || fwrite(data, 1, bytes, file) == bytes;
}

bool WriteAllAt(FILE *file, const void *data, size_t bytes, int64_t offset)
{
    return _fseeki64(file, offset, SEEK_SET) == 0 && WriteAll(file, data, bytes);
}
#else
bool WriteAll(int file, const void *data, size_t bytes)
{
    const uint8_t *cursor = (const uint8_t *)data;
    while (bytes) {
        ssize_t written = write(file, cursor, bytes);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return false;
        cursor += written;
        bytes -= (size_t)written;
    }
    return true;
}

bool WriteAllAt(int file, const void *data, size_t bytes, off_t offset)
{
    const uint8_t *cursor = (const uint8_t *)data;
    while (bytes) {
        ssize_t written = pwrite(file, cursor, bytes, offset);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            return false;
        cursor += written;
        bytes -= (size_t)written;
        offset += written;
    }
    return true;
}
#endif

uint32_t Sectors(uint64_t bytes)
{
    return (uint32_t)((bytes + TexCache::SECTOR_BYTES - 1) / TexCache::SECTOR_BYTES);
}

double Seconds(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

std::vector<std::string> ImgCandidates(const std::string &game)
{
    std::vector<std::string> candidates;
    candidates.push_back("models/gta3.img");
    candidates.push_back("models/gta_int.img");
    std::string dat = ResolveCase(game, "data/gta.dat");
    if (!dat.empty()) {
        FILE *file = fopen(Join(game, dat).c_str(), "rb");
        char line[512];
        while (file && fgets(line, sizeof(line), file)) {
            if (strncmp(line, "IMG", 3) != 0 || (line[3] != ' ' && line[3] != '\t'))
                continue;
            std::string path(line + 4);
            while (!path.empty() && (path.back() == '\r' || path.back() == '\n' || path.back() == ' '))
                path.pop_back();
            if (!path.empty())
                candidates.push_back(path);
        }
        if (file)
            fclose(file);
    }
    candidates.push_back("models/player.img");
    std::vector<std::string> unique;
    for (const std::string &candidate : candidates) {
        bool seen = false;
        for (const std::string &existing : unique)
            seen = seen || Normalize(existing) == Normalize(candidate);
        if (!seen)
            unique.push_back(candidate);
    }
    return unique;
}

void WalkTxd(const std::string &game, const std::string &relative, std::vector<std::string> *files)
{
    for (const std::string &name : ListDirectory(Join(game, relative))) {
        std::string child = Join(relative, name);
        std::string full = Join(game, child);
        if (IsDirectory(full)) {
            WalkTxd(game, child, files);
        } else if (name.size() > 4 && !CompareNoCase(name.c_str() + name.size() - 4, ".txd") && IsFile(full)) {
            files->push_back(child);
        }
    }
}

bool Selected(const Options &options, const std::string &path, FILE *log)
{
    if (TexCache::IsExcludedSource(path.c_str())) {
        fprintf(log, "texcache: %s excluded: locked for CPU reads\n", path.c_str());
        return false;
    }
    if (options.only.empty())
        return true;
    for (const std::string &only : options.only)
        if (Normalize(only) == path)
            return true;
    return false;
}

void SetName(TexCache::PackSlot *slot, const char *name)
{
    memset(slot->name, 0, sizeof(slot->name));
    strncpy(slot->name, name, sizeof(slot->name));
}

bool AddImg(const std::string &game, const std::string &candidate, std::vector<std::unique_ptr<Source>> *sources,
            std::vector<std::unique_ptr<Item>> *items, FILE *log)
{
    std::string relative = ResolveCase(game, candidate);
    if (relative.empty())
        return true;
    std::unique_ptr<Source> source(new Source);
    source->path = Normalize(candidate);
    source->fullPath = Join(game, relative);
    source->kind = TexCache::SECTION_IMG;
    std::string error;
    if (!source->file.Open(source->fullPath, &error)) {
        fprintf(log, "texcache: %s\n", error.c_str());
        return false;
    }
    uint32_t count;
    int status = TexCache::ReadImgCount(source->file.data, source->file.size, &count);
    std::vector<TexCache::ImgEntry> entries(count);
    if (status == TexCache::OK)
        status = TexCache::ParseImgDirectory(source->file.data, source->file.size, entries.data(), count);
    if (status != TexCache::OK) {
        fprintf(log, "texcache: %s: %s\n", source->path.c_str(), TexCache::StatusText(status));
        return false;
    }
    source->entries = count;
    source->directoryHash =
        TexCache::Fnv1a64(TexCache::FNV_OFFSET, source->file.data, TexCache::ImgDirectoryBytes(count));

    std::vector<size_t> order;
    for (size_t i = 0; i < entries.size(); i++)
        if (TexCache::IsTxdName(entries[i].name))
            order.push_back(i);
    if (order.empty())
        return true;
    std::sort(order.begin(), order.end(), [&](size_t left, size_t right) {
        if (entries[left].sector != entries[right].sector)
            return entries[left].sector < entries[right].sector;
        int names = CompareNoCase(entries[left].name, entries[right].name);
        return names ? names < 0 : left < right;
    });
    source->firstItem = items->size();
    source->itemCount = order.size();
    for (size_t index : order) {
        const TexCache::ImgEntry &entry = entries[index];
        std::unique_ptr<Item> item(new Item);
        item->source = sources->size();
        memset(&item->slot, 0, sizeof(item->slot));
        SetName(&item->slot, entry.name);
        item->slot.sourceSector = entry.sector;
        item->slot.sourceSectors = entry.sectors;
        uint64_t end = ((uint64_t)entry.sector + entry.sectors) * TexCache::SECTOR_BYTES;
        item->inRange = end <= source->file.size;
        if (item->inRange) {
            item->data = source->file.data + (size_t)entry.sector * TexCache::SECTOR_BYTES;
            item->bytes = (size_t)entry.sectors * TexCache::SECTOR_BYTES;
        }
        items->push_back(std::move(item));
    }
    sources->push_back(std::move(source));
    return true;
}

bool AddLoose(const std::string &game, const std::string &relative, std::vector<std::unique_ptr<Source>> *sources,
              std::vector<std::unique_ptr<Item>> *items, FILE *log)
{
    std::unique_ptr<Source> source(new Source);
    source->path = Normalize(relative);
    source->fullPath = Join(game, relative);
    source->kind = TexCache::SECTION_LOOSE;
    source->entries = 1;
    std::string error;
    if (!source->file.Open(source->fullPath, &error)) {
        fprintf(log, "texcache: %s\n", error.c_str());
        return false;
    }
    source->firstItem = items->size();
    source->itemCount = 1;
    std::unique_ptr<Item> item(new Item);
    item->source = sources->size();
    memset(&item->slot, 0, sizeof(item->slot));
#ifdef _WIN32
    size_t slash = relative.find_last_of("/\\");
#else
    size_t slash = relative.find_last_of('/');
#endif
    SetName(&item->slot, relative.c_str() + (slash == std::string::npos ? 0 : slash + 1));
    item->slot.sourceSectors = Sectors(source->file.size);
    item->data = source->file.data;
    item->bytes = source->file.size;
    items->push_back(std::move(item));
    sources->push_back(std::move(source));
    return true;
}

void LoadOldPack(const std::string &path, OldPack *old, FILE *log)
{
    if (!IsFile(path))
        return;
    std::string error;
    if (!old->file.Open(path, &error)) {
        fprintf(log, "texcache: existing cache ignored: %s\n", error.c_str());
        return;
    }
    int status = TexCache::ReadHeader(old->file.data, old->file.size, &old->header);
    if (status != TexCache::OK) {
        fprintf(log, "texcache: existing cache ignored: %s\n", TexCache::StatusText(status));
        return;
    }
    const TexCache::PackHeader &header = old->header;
    if (header.conversionMajor != TexCache::CONVERSION_MAJOR || header.conversionMinor != TexCache::CONVERSION_MINOR ||
        header.conversionPatch != TexCache::CONVERSION_PATCH) {
        fprintf(log, "texcache: existing cache ignored: conversion %u.%u.%u, converter %u.%u.%u\n",
                header.conversionMajor, header.conversionMinor, header.conversionPatch, TexCache::CONVERSION_MAJOR,
                TexCache::CONVERSION_MINOR, TexCache::CONVERSION_PATCH);
        return;
    }
    uint64_t sectionEnd = (uint64_t)header.sectionTableSector * TexCache::SECTOR_BYTES +
                          (uint64_t)header.sectionCount * TexCache::SECTION_BYTES;
    uint64_t slotEnd =
        (uint64_t)header.slotTableSector * TexCache::SECTOR_BYTES + (uint64_t)header.slotCount * TexCache::SLOT_BYTES;
    if (sectionEnd > old->file.size || slotEnd > old->file.size) {
        fprintf(log, "texcache: existing cache ignored: %s\n", TexCache::StatusText(TexCache::ERR_TRUNCATED));
        return;
    }
    const uint8_t *slots = old->file.data + (size_t)header.slotTableSector * TexCache::SECTOR_BYTES;
    for (uint32_t i = 0; i < header.sectionCount; i++) {
        OldSection entry;
        const uint8_t *data =
            old->file.data + (size_t)header.sectionTableSector * TexCache::SECTOR_BYTES + i * TexCache::SECTION_BYTES;
        if (TexCache::ReadSection(data, &entry.section) != TexCache::OK ||
            (uint64_t)entry.section.firstSlot + entry.section.slotCount > header.slotCount)
            continue;
        for (uint32_t s = 0; s < entry.section.slotCount; s++) {
            TexCache::PackSlot slot;
            if (TexCache::ReadSlot(slots + (size_t)(entry.section.firstSlot + s) * TexCache::SLOT_BYTES, &slot) !=
                TexCache::OK)
                continue;
            char name[25];
            memcpy(name, slot.name, 24);
            name[24] = '\0';
            entry.index[SlotKey(slot.sourceSector, slot.sourceSectors, Lowercase(name))] = entry.slots.size();
            entry.slots.push_back(slot);
        }
        old->sections[entry.section.path] = entry;
    }
    old->valid = true;
}

// Reuse only verified entries matching the requested encoder setting
void CheckReuse(const OldPack &old, const Source &source, Item *item, int encoder)
{
    if (!old.valid)
        return;
    std::map<std::string, OldSection>::const_iterator found = old.sections.find(source.path);
    if (found == old.sections.end() || found->second.section.kind != source.kind)
        return;
    if (source.kind == TexCache::SECTION_LOOSE && found->second.section.sourceBytes != source.file.size)
        return;
    char name[25];
    memcpy(name, item->slot.name, 24);
    name[24] = '\0';
    std::map<SlotKey, size_t>::const_iterator match =
        found->second.index.find(SlotKey(item->slot.sourceSector, item->slot.sourceSectors, Lowercase(name)));
    if (match == found->second.index.end())
        return;
    const TexCache::PackSlot &slot = found->second.slots[match->second];
    if (slot.sourceHash != item->slot.sourceHash)
        return;
    if (slot.state == TexCache::SLOT_UNSUPPORTED) {
        item->slot.state = slot.state;
        item->slot.status = slot.status;
        item->reuse = true;
        return;
    }
    if (!TexCache::SlotUsable(slot) || slot.nativeSector < old.header.dataSector || slot.status != encoder)
        return;
    uint64_t start = (uint64_t)slot.nativeSector * TexCache::SECTOR_BYTES;
    if (start + slot.nativeBytes > old.file.size)
        return;
    const uint8_t *data = old.file.data + start;
    if (TexCache::Crc32(0, data, slot.nativeBytes) != slot.nativeCrc)
        return;
    item->slot.state = slot.state;
    item->slot.status = slot.status;
    item->slot.textureCount = slot.textureCount;
    item->slot.nativeBytes = slot.nativeBytes;
    item->slot.nativeCrc = slot.nativeCrc;
    item->reuseData = data;
    item->reuse = true;
}

template <typename Work> void RunParallel(size_t count, unsigned threads, Work work)
{
    std::mutex lock;
    size_t next = 0;
    std::vector<std::thread> workers;
    for (unsigned t = 0; t < threads; t++) {
        workers.emplace_back([&]() {
            for (;;) {
                size_t index;
                {
                    std::lock_guard<std::mutex> guard(lock);
                    if (next >= count)
                        return;
                    index = next++;
                }
                work(index);
            }
        });
    }
    for (std::thread &worker : workers)
        worker.join();
}

void BuildTables(const std::vector<std::unique_ptr<Source>> &sources, const std::vector<std::unique_ptr<Item>> &items,
                 const TexCache::PackHeader &header, std::vector<uint8_t> *tables)
{
    tables->assign((size_t)header.dataSector * TexCache::SECTOR_BYTES, 0);
    TexCache::WriteHeader(header, tables->data());
    for (size_t i = 0; i < sources.size(); i++) {
        const Source &source = *sources[i];
        TexCache::PackSection section;
        memset(&section, 0, sizeof(section));
        strncpy(section.path, source.path.c_str(), sizeof(section.path) - 1);
        section.kind = source.kind;
        section.firstSlot = (uint32_t)source.firstItem;
        section.slotCount = (uint32_t)source.itemCount;
        section.sourceEntries = source.entries;
        section.sourceBytes = source.file.size;
        section.sourceDirectoryHash = source.directoryHash;
        TexCache::WriteSection(section, tables->data() + (size_t)header.sectionTableSector * TexCache::SECTOR_BYTES +
                                            i * TexCache::SECTION_BYTES);
    }
    for (size_t i = 0; i < items.size(); i++)
        TexCache::WriteSlot(items[i]->slot,
                            tables->data() + (size_t)header.slotTableSector * TexCache::SECTOR_BYTES +
                                i * TexCache::SLOT_BYTES);
}

void AddStats(TexCache::ConvertStats *total, const TexCache::ConvertStats &stats)
{
    total->textures += stats.textures;
    total->etc1 += stats.etc1;
    total->etc1a4 += stats.etc1a4;
    total->keptLevels += stats.keptLevels;
    total->generatedLevels += stats.generatedLevels;
    total->upscaled += stats.upscaled;
    for (int format = 0; format < TexCache::PIXEL_COUNT; format++)
        total->sourceFormats[format] += stats.sourceFormats[format];
    total->payloadBytes += stats.payloadBytes;
    total->pixels += stats.pixels;
}

double MiB(uint64_t bytes)
{
    return bytes / 1048576.0;
}

void PrintSummary(const Summary &summary, const TexCache::ConvertStats &stats, FILE *log)
{
    fprintf(log, "%-28s %6s %8s %11s %11s %11s %8s\n", "section", "dicts", "textures", "unsupported", "source MiB",
            "cache MiB", "cpu s");
    for (const SectionSummary &section : summary.sections)
        fprintf(log, "%-28s %6u %8u %11u %11.2f %11.2f %8.1f\n", section.path.c_str(), section.dictionaries,
                section.textures, section.unsupported, MiB(section.sourceBytes), MiB(section.cacheBytes),
                section.cpuSeconds);
    fprintf(log, "dictionaries: %u (converted %u, reused %u, unsupported %u); textures: %u\n", summary.dictionaries,
            summary.converted, summary.reused, summary.unsupported, summary.textures);
    if (stats.textures) {
        fprintf(log, "converted textures: %u (ETC1 %u, ETC1A4 %u); levels kept %u, generated %u; upscaled %u\n",
                stats.textures, stats.etc1, stats.etc1a4, stats.keptLevels, stats.generatedLevels, stats.upscaled);
        fprintf(log, "source formats:");
        for (int format = 1; format < TexCache::PIXEL_COUNT; format++)
            if (stats.sourceFormats[format])
                fprintf(log, " %s %u", TexCache::PixelFormatName(format), stats.sourceFormats[format]);
        fprintf(log, "\n");
    }
    fprintf(log, "cache: %llu bytes (%.2f MiB); largest entry %s, %u sectors\n",
            (unsigned long long)summary.cacheBytes, MiB(summary.cacheBytes), summary.largestEntry.c_str(),
            summary.largestEntrySectors);
    fprintf(log, "wall time: %.2f s; threads: %u; encoder: %s%s\n", summary.seconds, summary.threads,
            TexCache::EncoderName(summary.encoder), summary.upToDate ? "; cache was up to date" : "");
}

std::string SafeName(const std::string &name)
{
    std::string safe;
    for (char c : name)
        safe += (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') ? c : '_';
    return safe;
}

bool FindChunk(const uint8_t *data, size_t end, size_t *offset, uint32_t type, uint32_t *length)
{
    while (*offset + 12 <= end) {
        uint32_t found = TexCache::Read32(data + *offset);
        uint32_t size = TexCache::Read32(data + *offset + 4);
        if (size > end - *offset - 12)
            return false;
        if (found == type) {
            *length = size;
            return true;
        }
        *offset += 12 + size;
    }
    return false;
}

// Visits each TEXTURENATIVE struct payload
template <typename Visit> bool ForEachTexture(const uint8_t *data, size_t bytes, Visit visit)
{
    size_t offset = 0;
    uint32_t length;
    if (!FindChunk(data, bytes, &offset, TexCache::RW_TEXDICTIONARY, &length))
        return false;
    size_t end = offset + 12 + length;
    offset += 12;
    while (FindChunk(data, end, &offset, TexCache::RW_TEXTURENATIVE, &length)) {
        size_t nativeEnd = offset + 12 + length;
        size_t inner = offset + 12;
        uint32_t structLength;
        if (FindChunk(data, nativeEnd, &inner, TexCache::RW_STRUCT, &structLength))
            visit(data + inner + 12, (size_t)structLength);
        offset = nativeEnd;
    }
    return true;
}

}  // namespace

bool WritePng(const std::string &path, const uint8_t *rgba, unsigned width, unsigned height)
{
    std::vector<uint8_t> raw;
    raw.reserve((size_t)(width * 4 + 1) * height);
    for (unsigned y = 0; y < height; y++) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + (size_t)y * width * 4, rgba + (size_t)(y + 1) * width * 4);
    }
    std::vector<uint8_t> zlib;
    zlib.push_back(0x78);
    zlib.push_back(0x01);
    uint32_t a = 1, b = 0;
    for (uint8_t value : raw) {
        a = (a + value) % 65521;
        b = (b + a) % 65521;
    }
    size_t offset = 0;
    do {
        size_t block = std::min<size_t>(65535, raw.size() - offset);
        bool final = offset + block == raw.size();
        zlib.push_back(final ? 1 : 0);
        zlib.push_back((uint8_t)block);
        zlib.push_back((uint8_t)(block >> 8));
        zlib.push_back((uint8_t)~block);
        zlib.push_back((uint8_t)(~block >> 8));
        zlib.insert(zlib.end(), raw.begin() + offset, raw.begin() + offset + block);
        offset += block;
    } while (offset < raw.size());
    uint32_t adler = (b << 16) | a;
    for (int shift = 24; shift >= 0; shift -= 8)
        zlib.push_back((uint8_t)(adler >> shift));

    FILE *file = fopen(path.c_str(), "wb");
    if (!file)
        return false;
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    bool ok = fwrite(signature, 1, 8, file) == 8;
    auto chunk = [&](const char *type, const std::vector<uint8_t> &data) {
        uint8_t length[4] = {(uint8_t)(data.size() >> 24), (uint8_t)(data.size() >> 16), (uint8_t)(data.size() >> 8),
                             (uint8_t)data.size()};
        uint32_t crc = TexCache::Crc32(0, type, 4);
        if (!data.empty())
            crc = TexCache::Crc32(crc, data.data(), data.size());
        uint8_t crcBytes[4] = {(uint8_t)(crc >> 24), (uint8_t)(crc >> 16), (uint8_t)(crc >> 8), (uint8_t)crc};
        ok = ok && fwrite(length, 1, 4, file) == 4 && fwrite(type, 1, 4, file) == 4 &&
             (data.empty() || fwrite(data.data(), 1, data.size(), file) == data.size()) &&
             fwrite(crcBytes, 1, 4, file) == 4;
    };
    std::vector<uint8_t> ihdr(13, 0);
    for (int i = 0; i < 4; i++) {
        ihdr[i] = (uint8_t)(width >> (24 - 8 * i));
        ihdr[4 + i] = (uint8_t)(height >> (24 - 8 * i));
    }
    ihdr[8] = 8;
    ihdr[9] = 6;
    chunk("IHDR", ihdr);
    chunk("IDAT", zlib);
    chunk("IEND", std::vector<uint8_t>());
    return fclose(file) == 0 && ok;
}

int Convert(const Options &options, Summary *summary)
{
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    FILE *log = options.log;
    *summary = Summary();

    std::string game = RealPath(options.gameDirectory);
    if (game.empty() || !IsDirectory(game)) {
        fprintf(log, "texcache: %s is not a directory\n", options.gameDirectory.c_str());
        return 1;
    }
    std::string output = ProspectivePath(options.outputDirectory);
    if (output.empty() || Inside(output, game)) {
        fprintf(log, "texcache: output %s must be outside the game directory %s\n", options.outputDirectory.c_str(),
                game.c_str());
        return 1;
    }
    if (!MakeDirectories(output) || Inside(RealPath(output), game)) {
        fprintf(log, "texcache: cannot use output directory %s\n", output.c_str());
        return 1;
    }
    output = RealPath(output);

    TexCache::Initialise();
    std::vector<std::unique_ptr<Source>> sources;
    std::vector<std::unique_ptr<Item>> items;
    for (const std::string &candidate : ImgCandidates(game))
        if (Selected(options, Normalize(candidate), log) && !AddImg(game, candidate, &sources, &items, log))
            return 1;
    std::string models = ResolveCase(game, "models");
    std::vector<std::string> loose;
    if (!models.empty())
        WalkTxd(game, models, &loose);
    std::sort(loose.begin(), loose.end(), [](const std::string &left, const std::string &right) {
        std::string a = Normalize(left), b = Normalize(right);
        return a != b ? a < b : left < right;
    });
    for (size_t i = 0; i < loose.size(); i++) {
        if (i && Normalize(loose[i]) == Normalize(loose[i - 1])) {
            fprintf(log, "texcache: %s skipped: duplicate of %s\n", loose[i].c_str(), loose[i - 1].c_str());
            continue;
        }
        if (Selected(options, Normalize(loose[i]), log) && !AddLoose(game, loose[i], &sources, &items, log))
            return 1;
    }
    for (const std::unique_ptr<Source> &source : sources)
        if (source->path.size() >= sizeof(((TexCache::PackSection *)0)->path)) {
            fprintf(log, "texcache: %s: path too long for the cache\n", source->path.c_str());
            return 1;
        }

    unsigned threads = options.jobs ? options.jobs : std::max(1u, std::thread::hardware_concurrency());
    summary->threads = threads;
    summary->encoder = options.encoder;
    std::string cachePath = Join(output, CACHE_FILE);
    OldPack old;
    if (!options.rebuild)
        LoadOldPack(cachePath, &old, log);

    // Pass 1: source identity and reuse
    RunParallel(items.size(), threads, [&](size_t index) {
        Item &item = *items[index];
        const Source &source = *sources[item.source];
        item.slot.sourceHash = item.inRange ? TexCache::Fnv1a64(TexCache::FNV_OFFSET, item.data, item.bytes) : 0;
        CheckReuse(old, source, &item, options.encoder);
    });
    for (const std::unique_ptr<Source> &source : sources)
        if (source->kind == TexCache::SECTION_LOOSE)
            source->directoryHash = items[source->firstItem]->slot.sourceHash;

    TexCache::PackHeader header;
    memset(&header, 0, sizeof(header));
    header.formatMajor = TexCache::FORMAT_MAJOR;
    header.formatMinor = TexCache::FORMAT_MINOR;
    header.formatPatch = TexCache::FORMAT_PATCH;
    header.conversionMajor = TexCache::CONVERSION_MAJOR;
    header.conversionMinor = TexCache::CONVERSION_MINOR;
    header.conversionPatch = TexCache::CONVERSION_PATCH;
    header.generator = TexCache::GENERATOR_HOST;
    header.flags = TexCache::HEADER_CANONICAL;
    // Reused entries share the setting
    header.encoders = 1u << options.encoder;
    header.sectionCount = (uint32_t)sources.size();
    header.sectionTableSector = 1;
    header.slotCount = (uint32_t)items.size();
    header.slotTableSector = header.sectionTableSector + Sectors((uint64_t)header.sectionCount * TexCache::SECTION_BYTES);
    header.dataSector = header.slotTableSector + Sectors((uint64_t)header.slotCount * TexCache::SLOT_BYTES);

    bool allReused = old.valid && (old.header.flags & TexCache::HEADER_CANONICAL);
    for (const std::unique_ptr<Item> &item : items)
        allReused = allReused && item->reuse;
    if (allReused) {
        uint32_t sector = header.dataSector;
        for (const std::unique_ptr<Item> &item : items) {
            if (item->slot.state == TexCache::SLOT_CONVERTED) {
                item->slot.nativeSector = sector;
                item->slot.nativeSectors = Sectors(item->slot.nativeBytes);
                sector += item->slot.nativeSectors;
            }
        }
        std::vector<uint8_t> tables;
        BuildTables(sources, items, header, &tables);
        uint64_t expected = (uint64_t)sector * TexCache::SECTOR_BYTES;
        summary->upToDate = old.file.size == expected && old.file.size >= tables.size() &&
                            memcmp(old.file.data, tables.data(), tables.size()) == 0;
    }

    // Pass 2: convert and write in canonical order
    std::mutex lock;
    std::condition_variable changed;
    size_t written = 0;
    std::string temporary = cachePath + ".tmp";
#ifdef _WIN32
    FILE *file = nullptr;
#else
    int file = -1;
#endif
    bool ok = true;
    if (!summary->upToDate) {
#ifdef _WIN32
        file = fopen(temporary.c_str(), "wb");
        if (!file) {
#else
        file = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (file < 0) {
#endif
            fprintf(log, "texcache: %s: %s\n", temporary.c_str(), strerror(errno));
            return 1;
        }
    }
    std::vector<std::thread> workers;
    size_t next = 0;
    if (!summary->upToDate) {
        for (unsigned t = 0; t < threads; t++) {
            workers.emplace_back([&]() {
                for (;;) {
                    size_t index;
                    {
                        std::unique_lock<std::mutex> guard(lock);
                        while (next < items.size() && items[next]->reuse) {
                            items[next]->done = true;
                            next++;
                        }
                        changed.notify_all();
                        if (next >= items.size())
                            return;
                        changed.wait(guard, [&]() { return next >= items.size() || next < written + WINDOW; });
                        if (next >= items.size())
                            return;
                        index = next++;
                    }
                    Item &item = *items[index];
                    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
                    memset(&item.stats, 0, sizeof(item.stats));
                    int status = TexCache::ERR_RANGE;
                    unsigned textures = 0;
                    if (item.inRange)
                        status = TexCache::ConvertDictionary(item.data, item.bytes, &item.native, &textures, &item.stats,
                                                             options.encoder);
                    if (status == TexCache::OK) {
                        item.slot.state = TexCache::SLOT_CONVERTED;
                        item.slot.status = (uint8_t)options.encoder;
                        item.slot.textureCount = (uint16_t)textures;
                    } else {
                        item.slot.state = TexCache::SLOT_UNSUPPORTED;
                        item.slot.status = (uint8_t)status;
                        item.native.Release();
                    }
                    item.seconds = Seconds(begin);
                    std::lock_guard<std::mutex> guard(lock);
                    item.done = true;
                    changed.notify_all();
                }
            });
        }
        std::vector<uint8_t> zeros((size_t)header.dataSector * TexCache::SECTOR_BYTES, 0);
        ok = WriteAll(file, zeros.data(), zeros.size());
    }

    TexCache::ConvertStats stats;
    memset(&stats, 0, sizeof(stats));
    uint32_t sector = header.dataSector;
    static const uint8_t padding[TexCache::SECTOR_BYTES] = {0};
    summary->sections.resize(sources.size());
    for (size_t i = 0; i < items.size(); i++) {
        Item &item = *items[i];
        if (!summary->upToDate) {
            std::unique_lock<std::mutex> guard(lock);
            changed.wait(guard, [&]() { return item.done; });
        }
        SectionSummary &section = summary->sections[item.source];
        if (item.slot.state == TexCache::SLOT_CONVERTED && !summary->upToDate) {
            const uint8_t *data = item.reuse ? item.reuseData : item.native.Data();
            size_t bytes = item.reuse ? item.slot.nativeBytes : item.native.Size();
            item.slot.nativeSector = sector;
            item.slot.nativeBytes = (uint32_t)bytes;
            item.slot.nativeSectors = Sectors(bytes);
            if (!item.reuse)
                item.slot.nativeCrc = TexCache::Crc32(0, data, bytes);
            size_t pad = (size_t)item.slot.nativeSectors * TexCache::SECTOR_BYTES - bytes;
            ok = ok && WriteAll(file, data, bytes) && WriteAll(file, padding, pad);
            sector += item.slot.nativeSectors;
            if ((uint64_t)sector >= MAX_SECTORS)
                ok = false;
        }
        if (item.slot.state == TexCache::SLOT_UNSUPPORTED) {
            const Source &source = *sources[item.source];
            fprintf(log, "texcache: unsupported %s:%.24s: %s\n", source.path.c_str(), item.slot.name,
                    TexCache::StatusText(item.slot.status));
            section.unsupported++;
            summary->unsupported++;
        } else {
            section.textures += item.slot.textureCount;
            section.cacheBytes += (uint64_t)item.slot.nativeSectors * TexCache::SECTOR_BYTES;
            summary->textures += item.slot.textureCount;
            if (item.slot.nativeSectors > summary->largestEntrySectors) {
                summary->largestEntrySectors = item.slot.nativeSectors;
                summary->largestEntry =
                    sources[item.source]->path + ":" + std::string(item.slot.name, strnlen(item.slot.name, 24));
            }
        }
        if (item.reuse)
            summary->reused++;
        else
            summary->converted++;
        section.dictionaries++;
        section.sourceBytes += item.bytes;
        section.cpuSeconds += item.seconds;
        AddStats(&stats, item.stats);
        item.native.Release();
        {
            std::lock_guard<std::mutex> guard(lock);
            written = i + 1;
            changed.notify_all();
        }
    }
    for (std::thread &worker : workers)
        worker.join();
    for (size_t i = 0; i < sources.size(); i++)
        summary->sections[i].path = sources[i]->path;
    summary->dictionaries = (uint32_t)items.size();

    if (!summary->upToDate) {
        std::vector<uint8_t> tables;
        BuildTables(sources, items, header, &tables);
#ifdef _WIN32
        ok = ok && WriteAllAt(file, tables.data(), tables.size(), 0) && fflush(file) == 0 &&
             _commit(_fileno(file)) == 0;
        if (fclose(file) != 0)
            ok = false;
        old.file.Close();
        if (!ok || !MoveFileExA(temporary.c_str(), cachePath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            std::string reason = !ok ? std::string(strerror(errno)) : WinError(GetLastError());
            fprintf(log, "texcache: writing %s failed: %s\n", cachePath.c_str(), reason.c_str());
            _unlink(temporary.c_str());
            return 1;
        }
#else
        ok = ok && WriteAllAt(file, tables.data(), tables.size(), 0) && fsync(file) == 0;
        if (close(file) != 0)
            ok = false;
        old.file.Close();
        if (!ok || rename(temporary.c_str(), cachePath.c_str()) != 0) {
            fprintf(log, "texcache: writing %s failed: %s\n", cachePath.c_str(), strerror(errno));
            unlink(temporary.c_str());
            return 1;
        }
        int directory = open(output.c_str(), O_RDONLY);
        if (directory >= 0) {
            fsync(directory);
            close(directory);
        }
#endif
    }
    summary->cacheBytes = (uint64_t)(summary->upToDate ? old.file.size : (uint64_t)sector * TexCache::SECTOR_BYTES);
    summary->seconds = Seconds(start);
    fprintf(log, "texcache: game %s\ntexcache: cache %s\n", game.c_str(), cachePath.c_str());
    PrintSummary(*summary, stats, log);
    return 0;
}

int Verify(const std::string &gameDirectory, const std::string &cacheFile, unsigned jobs, FILE *log)
{
    std::string game = RealPath(gameDirectory);
    MappedFile cache;
    std::string error;
    TexCache::PackHeader header;
    if (game.empty() || !cache.Open(cacheFile, &error) ||
        TexCache::ReadHeader(cache.data, cache.size, &header) != TexCache::OK ||
        (uint64_t)header.dataSector * TexCache::SECTOR_BYTES > cache.size) {
        fprintf(log, "texcache: %s: not a readable cache %s\n", cacheFile.c_str(), error.c_str());
        return 1;
    }
    TexCache::Initialise();
    struct Check {
        TexCache::PackSlot slot;
        bool valid = false;
        const uint8_t *source = nullptr;
        size_t sourceBytes = 0;
        int result = 0;
    };
    std::vector<std::unique_ptr<MappedFile>> files;
    std::vector<Check> checks(header.slotCount);
    const uint8_t *slots = cache.data + (size_t)header.slotTableSector * TexCache::SECTOR_BYTES;
    for (uint32_t i = 0; i < header.sectionCount; i++) {
        TexCache::PackSection section;
        if (TexCache::ReadSection(cache.data + (size_t)header.sectionTableSector * TexCache::SECTOR_BYTES +
                                      i * TexCache::SECTION_BYTES,
                                  &section) != TexCache::OK ||
            (uint64_t)section.firstSlot + section.slotCount > header.slotCount)
            continue;
        std::string relative = ResolveCase(game, section.path);
        std::unique_ptr<MappedFile> file(new MappedFile);
        if (relative.empty() || !file->Open(Join(game, relative), &error))
            continue;
        for (uint32_t s = section.firstSlot; s < section.firstSlot + section.slotCount; s++) {
            Check &check = checks[s];
            check.valid = TexCache::ReadSlot(slots + (size_t)s * TexCache::SLOT_BYTES, &check.slot) == TexCache::OK;
            uint64_t start = section.kind == TexCache::SECTION_IMG
                                 ? (uint64_t)check.slot.sourceSector * TexCache::SECTOR_BYTES
                                 : 0;
            uint64_t bytes = section.kind == TexCache::SECTION_IMG
                                 ? (uint64_t)check.slot.sourceSectors * TexCache::SECTOR_BYTES
                                 : file->size;
            if (start + bytes <= file->size) {
                check.source = file->data + start;
                check.sourceBytes = (size_t)bytes;
            }
        }
        files.push_back(std::move(file));
    }
    // 0 skipped, 1 same, 2 different
    RunParallel(checks.size(), jobs ? jobs : std::max(1u, std::thread::hardware_concurrency()), [&](size_t index) {
        Check &check = checks[index];
        if (!check.valid || check.slot.state == TexCache::SLOT_EMPTY || !check.source)
            return;
        TexCache::Buffer native;
        unsigned textures = 0;
        int encoder = check.slot.state == TexCache::SLOT_CONVERTED ? check.slot.status : TexCache::ENCODER_MEDIUM;
        bool same = TexCache::Fnv1a64(TexCache::FNV_OFFSET, check.source, check.sourceBytes) == check.slot.sourceHash;
        if (encoder >= TexCache::ENCODER_COUNT) {
            check.result = 2;
            return;
        }
        int status = TexCache::ConvertDictionary(check.source, check.sourceBytes, &native, &textures, nullptr, encoder);
        if (check.slot.state == TexCache::SLOT_UNSUPPORTED) {
            same = same && status == check.slot.status;
        } else {
            uint64_t start = (uint64_t)check.slot.nativeSector * TexCache::SECTOR_BYTES;
            same = same && status == TexCache::OK && start + check.slot.nativeBytes <= cache.size &&
                   native.Size() == check.slot.nativeBytes && textures == check.slot.textureCount &&
                   memcmp(native.Data(), cache.data + start, native.Size()) == 0 &&
                   TexCache::Crc32(0, native.Data(), native.Size()) == check.slot.nativeCrc;
        }
        check.result = same ? 1 : 2;
    });
    unsigned same = 0, different = 0, skipped = 0, settings[TexCache::ENCODER_COUNT] = {};
    // Same, by the setting each slot records
    for (const Check &check : checks) {
        if (check.result == 1) {
            same++;
            if (check.slot.state == TexCache::SLOT_CONVERTED && check.slot.status < TexCache::ENCODER_COUNT)
                settings[check.slot.status]++;
        } else if (check.result == 2) {
            different++;
            if (different <= 20)
                fprintf(log, "different: %.24s sector %u\n", check.slot.name, check.slot.sourceSector);
        } else {
            skipped++;
        }
    }
    std::string bySetting;
    for (int e = 0; e < TexCache::ENCODER_COUNT; e++)
        if (settings[e])
            bySetting += std::string(bySetting.empty() ? "" : ", ") + TexCache::EncoderName(e) + " " +
                         std::to_string(settings[e]);
    fprintf(log, "verify: %u entries identical to a fresh conversion (%s), %u different, %u not committed\n", same,
            bySetting.c_str(), different, skipped);
    return different ? 1 : 0;
}

int Plan(const std::string &gameDirectory, const std::string &cacheDirectory, FILE *log)
{
    TexCache::CacheGenerator generator(TexCache::ENCODER_MEDIUM, TexCache::GENERATOR_CONSOLE);
    std::string game = RealPath(gameDirectory);
    if (game.empty() || !generator.Plan(game.c_str())) {
        fprintf(log, "texcache: %s: sources unreadable\n", gameDirectory.c_str());
        return 1;
    }
    std::string cache = Join(cacheDirectory, CACHE_FILE);
    int status = generator.Open(cache.c_str(), (cache + ".tmp").c_str(), true);
    if (status != TexCache::OK) {
        fprintf(log, "texcache: %s: %s\n", cache.c_str(), TexCache::StatusText(status));
        return 1;
    }
    static const char *const targets[] = {"complete", "fill in place", "new file", "left as is"};
    unsigned copies = 0;
    for (uint32_t i = 0; i < generator.ItemCount(); i++)
        copies += generator.Item(i).action == TexCache::GENERATE_COPY;
    fprintf(log, "plan: %u sources, %u dictionaries; %s (%s); pending %u (%u copies), %llu source bytes to convert\n",
            (unsigned)generator.SourceCount(), (unsigned)generator.ItemCount(), targets[generator.Target()],
            generator.TargetReason(), (unsigned)generator.PendingCount(), copies,
            (unsigned long long)generator.PendingSourceBytes());
    // Left as is: nothing pending to list
    for (uint32_t i = 0, shown = 0; generator.PendingCount() && i < generator.ItemCount() && shown < 20; i++) {
        const TexCache::GenerateItem &item = generator.Item(i);
        if (item.action == TexCache::GENERATE_KEEP)
            continue;
        fprintf(log, "pending: %s:%.24s %s\n", generator.Source(item.source).path, item.slot.name,
                item.action == TexCache::GENERATE_COPY ? "copy" : "convert");
        shown++;
    }
    return 0;
}

int Dump(const std::string &gameDirectory, const std::string &cacheDirectory, const std::string &sectionPath,
         const std::string &entry, const std::string &pngDirectory)
{
    TexCache::Initialise();
    MappedFile pack;
    std::string error;
    if (!pack.Open(Join(cacheDirectory, CACHE_FILE), &error)) {
        fprintf(stderr, "texcache: %s\n", error.c_str());
        return 1;
    }
    TexCache::PackHeader header;
    int status = TexCache::ReadHeader(pack.data, pack.size, &header);
    if (status != TexCache::OK) {
        fprintf(stderr, "texcache: %s\n", TexCache::StatusText(status));
        return 1;
    }
    std::string wanted = Normalize(sectionPath);
    for (uint32_t i = 0; i < header.sectionCount; i++) {
        TexCache::PackSection section;
        size_t offset = (size_t)header.sectionTableSector * TexCache::SECTOR_BYTES + i * TexCache::SECTION_BYTES;
        if (offset + TexCache::SECTION_BYTES > pack.size ||
            TexCache::ReadSection(pack.data + offset, &section) != TexCache::OK || wanted != section.path)
            continue;
        for (uint32_t s = 0; s < section.slotCount; s++) {
            TexCache::PackSlot slot;
            size_t slotOffset = (size_t)header.slotTableSector * TexCache::SECTOR_BYTES +
                                (size_t)(section.firstSlot + s) * TexCache::SLOT_BYTES;
            if (slotOffset + TexCache::SLOT_BYTES > pack.size ||
                TexCache::ReadSlot(pack.data + slotOffset, &slot) != TexCache::OK ||
                CompareNoCaseN(slot.name, entry.c_str(), 24) != 0)
                continue;
            if (!TexCache::SlotUsable(slot) ||
                (uint64_t)slot.nativeSector * TexCache::SECTOR_BYTES + slot.nativeBytes > pack.size) {
                fprintf(stderr, "texcache: %s has no native data\n", entry.c_str());
                return 1;
            }
            MakeDirectories(pngDirectory);
            std::string stem = SafeName(entry.substr(0, entry.find('.')));
            int files = 0;
            ForEachTexture(pack.data + (size_t)slot.nativeSector * TexCache::SECTOR_BYTES, slot.nativeBytes,
                           [&](const uint8_t *data, size_t bytes) {
                               TexCache::NativeHeader native;
                               if (TexCache::ReadNativeHeader(data, bytes, &native) != TexCache::OK)
                                   return;
                               bool alpha = native.gpuFormat == TexCache::GPU_FORMAT_ETC1A4;
                               uint32_t level0 = TexCache::Level0Bytes(native.gpuFormat, native.width, native.height);
                               for (unsigned level = 0; level < native.levels; level++) {
                                   unsigned w = native.width >> level, h = native.height >> level;
                                   std::vector<uint8_t> rgba((size_t)w * h * 4);
                                   TexCache::DecodeEtc(data + TexCache::NATIVE_HEADER_BYTES +
                                                           TexCache::LevelOffset(level0, level),
                                                       w, h, alpha, rgba.data());
                                   TexCache::FlipRows(rgba.data(), w, h);
                                   std::string path = Join(pngDirectory, stem + "-" + SafeName(native.name) + "-native-L" +
                                                                             std::to_string(level) + ".png");
                                   if (WritePng(path, rgba.data(), w, h)) {
                                       printf("%s %ux%u %s\n", path.c_str(), w, h, alpha ? "ETC1A4" : "ETC1");
                                       files++;
                                   }
                               }
                           });

            MappedFile source;
            std::string relative = ResolveCase(RealPath(gameDirectory), section.path);
            if (!relative.empty() && source.Open(Join(RealPath(gameDirectory), relative), &error)) {
                const uint8_t *data = source.data;
                size_t bytes = source.size;
                if (section.kind == TexCache::SECTION_IMG) {
                    uint64_t end = ((uint64_t)slot.sourceSector + slot.sourceSectors) * TexCache::SECTOR_BYTES;
                    if (end > source.size)
                        bytes = 0;
                    else {
                        data += (size_t)slot.sourceSector * TexCache::SECTOR_BYTES;
                        bytes = (size_t)slot.sourceSectors * TexCache::SECTOR_BYTES;
                    }
                }
                ForEachTexture(data, bytes, [&](const uint8_t *textureData, size_t textureBytes) {
                    TexCache::SourceTexture texture;
                    if (TexCache::ParseTexture(textureData, textureBytes, &texture) != TexCache::OK)
                        return;
                    for (unsigned level = 0; level < texture.levels; level++) {
                        unsigned w = std::max(1u, texture.width >> level), h = std::max(1u, texture.height >> level);
                        std::vector<uint8_t> rgba((size_t)w * h * 4);
                        if (TexCache::DecodeLevel(texture, level, rgba.data()) != TexCache::OK)
                            break;
                        std::string path = Join(pngDirectory, stem + "-" + SafeName(texture.name) + "-source-L" +
                                                                  std::to_string(level) + ".png");
                        if (WritePng(path, rgba.data(), w, h)) {
                            printf("%s %ux%u %s\n", path.c_str(), w, h, TexCache::PixelFormatName(texture.pixelFormat));
                            files++;
                        }
                    }
                });
            }
            return files ? 0 : 1;
        }
    }
    fprintf(stderr, "texcache: %s:%s not found in the cache\n", sectionPath.c_str(), entry.c_str());
    return 1;
}

}  // namespace TexCacheHost
