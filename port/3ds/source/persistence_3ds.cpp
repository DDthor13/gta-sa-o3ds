#include "persistence_3ds.h"

#include "platform/platform.h"
#include "diagnostics_3ds.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <set>
#include <string>

namespace {

bool Exists(const char *path, bool *exists)
{
    struct stat info;
    if (stat(path, &info) == 0) {
        *exists = true;
        return true;
    }
    if (errno == ENOENT) {
        *exists = false;
        return true;
    }
    PortDiagFailure("persistence stat", path, errno);
    return false;
}

bool Remove(const char *path)
{
    if (unlink(path) == 0 || errno == ENOENT)
        return true;
    PortDiagFailure("persistence remove", path, errno);
    return false;
}

bool Flush(const char *path)
{
    int file = open(path, O_RDONLY);
    if (file < 0) {
        PortDiagFailure("persistence flush open", path, errno);
        return false;
    }

    bool ok = fsync(file) == 0;
    int error = errno;
    if (close(file) != 0 && ok) {
        ok = false;
        error = errno;
    }
    if (!ok)
        PortDiagFailure("persistence flush", path, error);
    return ok;
}

bool Recover(const char *target, const char *temporary, bool removeTemporary)
{
    std::string backup = std::string(target) + ".bak";
    bool targetExists, backupExists;
    if (!Exists(target, &targetExists) || !Exists(backup.c_str(), &backupExists))
        return false;

    if (backupExists) {
        if (targetExists) {
            if (!Remove(backup.c_str()))
                return false;
        } else {
            if (rename(backup.c_str(), target) != 0) {
                PortDiagFailure("persistence restore", target, errno);
                return false;
            }
            PortDiagEvent("save recovered", target);
        }
    }

    if (removeTemporary && temporary && !Remove(temporary))
        return false;
    return true;
}

// task-6.103: names compared as the card does
struct NameLess {
    bool operator()(const std::string &left, const std::string &right) const
    {
        return strcasecmp(left.c_str(), right.c_str()) < 0;
    }
};

typedef std::set<std::string, NameLess> FolderNames;

bool ListFolder(const std::string &folder, FolderNames *names)
{
    DIR *dir = opendir(folder.c_str());
    if (!dir)
        return false;
    while (struct dirent *entry = readdir(dir))
        names->insert(entry->d_name);
    closedir(dir);
    return true;
}

}  // namespace

bool PortPersistReplace(const char *temporary, const char *target, bool writeThrough)
{
    if (writeThrough && !Flush(temporary))
        return false;
    if (!Recover(target, temporary, false))
        return false;

    std::string backup = std::string(target) + ".bak";
    bool targetExists;
    if (!Exists(target, &targetExists))
        return false;

    if (targetExists && rename(target, backup.c_str()) != 0) {
        PortDiagFailure("persistence backup", target, errno);
        return false;
    }

    if (rename(temporary, target) != 0) {
        int error = errno;
        PortDiagFailure("persistence replace", target, error);
        if (targetExists && rename(backup.c_str(), target) != 0)
            PortDiagFailure("persistence rollback", target, errno);
        errno = error;
        return false;
    }

    if (targetExists)
        Remove(backup.c_str());
    return true;
}

bool PortPersistRecover(const char *target)
{
    std::string temporary = std::string(target) + ".tmp";
    return Recover(target, temporary.c_str(), true);
}

void PortPersistRecoverUserFiles()
{
    std::string folder = PortGameUserDirectory();
    // task-6.103: superseded, 30 card checks a start
    // PortPersistRecover((folder + "/gta_sa.set").c_str());
    // PortPersistRecover((folder + "/settings.ini").c_str());
    // for (int slot = 1; slot <= 8; slot++) {
    //     char name[32];
    //     snprintf(name, sizeof(name), "/GTASAsf%d.b", slot);
    //     PortPersistRecover((folder + name).c_str());
    // }
    // One listing; only a .bak or .tmp needs work
    // - unlisted folder: every file checked
    std::string files[10] = {"gta_sa.set", "settings.ini"};
    for (int slot = 1; slot <= 8; slot++) {
        char name[32];
        snprintf(name, sizeof(name), "GTASAsf%d.b", slot);
        files[slot + 1] = name;
    }
    FolderNames names;
    bool listed = ListFolder(folder, &names);
    for (int i = 0; i < 10; i++) {
        const std::string &base = files[i];
        if (listed && !names.count(base + ".bak") && !names.count(base + ".tmp"))
            continue;
        PortPersistRecover((folder + "/" + base).c_str());
    }
}
