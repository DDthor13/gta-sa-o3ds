// The settings osw.cpp keeps in the registry (platform.h), kept in sa.ini as the Windows exes keep them (#5664,
// src/Game/Core/UserSettings.cpp): the registry's names (osw_linux.cpp's ReadRegistryValue and WriteRegistryString,
// and the port's own values: Renderer, Display, VideoMode, RendererNote...) stand for sa.ini's keys.
//
// Before sa.ini, the port kept them in settings.ini in the user folder (paths.cpp): plain "name=value" lines under
// "[GTA:San Andreas]", osw.cpp's registry key. It's read once, for sa.ini's import at the first start with no sa.ini
// (LegacySettingsRead), and left as it is.
#include "platform.h"

#include "../../../src/Game/Core/UserSettings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

// the compat header's renames: this file works on real paths
#undef fopen

namespace {

std::string Trim(const std::string &text)
{
    size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return "";
    size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

}  // namespace

// settings.ini's [GTA:San Andreas] values, in the file's order
void LegacySettingsRead(std::vector<CLegacySetting> *settings)
{
    FILE *file = fopen((std::string(PortUserDirectory()) + "/settings.ini").c_str(), "r");
    if (!file)
        return;
    char line[1024];
    std::string section;
    while (fgets(line, sizeof(line), file)) {
        std::string text = Trim(line);
        if (text.empty() || text[0] == ';' || text[0] == '#')
            continue;
        if (text[0] == '[') {
            size_t end = text.find(']');
            section = Trim(text.substr(1, end == std::string::npos ? std::string::npos : end - 1));
            continue;
        }
        size_t equals = text.find('=');
        if (equals == std::string::npos || section != "GTA:San Andreas")
            continue;
        CLegacySetting setting;
        setting.name = Trim(text.substr(0, equals));
        setting.value = Trim(text.substr(equals + 1));
        // the last of a name given twice, as the old reader's map had it
        bool replaced = false;
        for (size_t i = 0; i < settings->size(); i++) {
            if ((*settings)[i].name == setting.name) {
                (*settings)[i].value = setting.value;
                replaced = true;
            }
        }
        if (!replaced)
            settings->push_back(setting);
    }
    fclose(file);
}

// The section is the registry key's ("GTA:San Andreas", the only one): the name alone says which of sa.ini's keys it is
bool PortSettingsGetString(const char *section, const char *name, char *value, unsigned size)
{
    (void)section;
    return UserSettingsGetNamed(name, value, size);
}

bool PortSettingsGetInt(const char *section, const char *name, int *value)
{
    char text[32];
    if (!PortSettingsGetString(section, name, text, sizeof(text)))
        return false;
    *value = (int)strtol(text, NULL, 0);
    return true;
}

void PortSettingsSetString(const char *section, const char *name, const char *value)
{
    (void)section;
    UserSettingsSetNamed(name, value);
}

void PortSettingsSetInt(const char *section, const char *name, int value)
{
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    PortSettingsSetString(section, name, text);
}
