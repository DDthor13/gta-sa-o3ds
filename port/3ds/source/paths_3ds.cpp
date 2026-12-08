#include "platform/platform.h"
#include "diagnostics_3ds.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

#undef fopen
#undef chdir
#undef mkdir
#undef getcwd

namespace {

const char DATA_DIRECTORY[] = "sdmc:/3ds/gtasa";
const char USER_DIRECTORY[] = "sdmc:/3ds/gtasa/user";

std::string JoinPath(const std::string &folder, const std::string &name)
{
    if (folder.empty())
        return name;
    return folder[folder.size() - 1] == '/' ? folder + name : folder + "/" + name;
}

std::string NormalizePath(const char *path)
{
    std::string text(path ? path : "");
    for (size_t i = 0; i < text.size(); i++)
        if (text[i] == '\\')
            text[i] = '/';

    std::string result;
    size_t start = 0;
    if (!text.empty() && text[0] == '/') {
        result = "/";
        start = 1;
    } else {
        size_t colon = text.find(':');
        if (colon != std::string::npos) {
            result = text.substr(0, colon + 1);
            start = colon + 1;
            if (start < text.size() && text[start] == '/')
                start++;
            result += '/';
        }
    }

    while (start <= text.size()) {
        size_t end = text.find('/', start);
        if (end == std::string::npos)
            end = text.size();
        std::string part = text.substr(start, end - start);
        if (part != "." && part != "..")
            while (!part.empty() && (part[part.size() - 1] == ' ' || part[part.size() - 1] == '.'))
                part.erase(part.size() - 1);
        if (!part.empty() && part != ".")
            result = JoinPath(result, part);
        start = end + 1;
    }
    return result;
}

std::string MatchComponent(const std::string &folder, const std::string &name)
{
    std::string direct = JoinPath(folder, name);
    if (access(direct.c_str(), F_OK) == 0 || name == "..")
        return name;

    const char *nativeFolder = folder.empty() ? "." : folder.c_str();
    DIR *dir = opendir(nativeFolder);
    if (!dir)
        return name;
    std::string found = name;
    while (struct dirent *entry = readdir(dir)) {
        if (strcasecmp(entry->d_name, name.c_str()) == 0) {
            found = entry->d_name;
            break;
        }
    }
    closedir(dir);
    return found;
}

void MakeDirectory(const char *path)
{
    std::string native = NormalizePath(path);
    mkdir(native.c_str(), 0755);
}

}  // namespace

std::string ResolvePath(const char *path)
{
    std::string text = NormalizePath(path);
    if (text.empty() || access(text.c_str(), F_OK) == 0)
        return text;

    std::string resolved;
    size_t start = 0;
    if (text[0] == '/') {
        resolved = "/";
        start = 1;
    } else {
        size_t colon = text.find(':');
        if (colon != std::string::npos) {
            resolved = text.substr(0, colon + 2);
            start = colon + 2;
        }
    }
    while (start <= text.size()) {
        size_t end = text.find('/', start);
        if (end == std::string::npos)
            end = text.size();
        std::string part = text.substr(start, end - start);
        if (!part.empty())
            resolved = JoinPath(resolved, MatchComponent(resolved, part));
        start = end + 1;
    }
    return resolved;
}

const char *PortGameUserDirectory()
{
    return USER_DIRECTORY;
}

const char *PortUserDirectory()
{
    return USER_DIRECTORY;
}

bool PortSelectDataDirectory(int *, char **)
{
    if (chdir(DATA_DIRECTORY) != 0) {
        PortDiagFailure("data chdir", DATA_DIRECTORY, errno);
        return false;
    }
    bool imageReady = access(ResolvePath("models\\gta3.img").c_str(), R_OK) == 0;
    if (!imageReady)
        PortDiagFailure("data access", "models\\gta3.img", errno);
    bool dataReady = access(ResolvePath("data\\gta.dat").c_str(), R_OK) == 0;
    if (!dataReady)
        PortDiagFailure("data access", "data\\gta.dat", errno);
    return imageReady && dataReady;
}

extern "C" int gtasa_chdir(const char *path)
{
    return chdir(ResolvePath(path).c_str());
}

extern "C" int gtasa_mkdir(const char *path, mode_t mode)
{
    return mkdir(ResolvePath(path).c_str(), mode);
}

extern "C" char *gtasa_getcwd(char *buffer, size_t size)
{
    return getcwd(buffer, size);
}

void PortMakeUserDirectories()
{
    MakeDirectory(USER_DIRECTORY);
    MakeDirectory("sdmc:/3ds/gtasa/user/Gallery");
    MakeDirectory("sdmc:/3ds/gtasa/user/User Tracks");
}
