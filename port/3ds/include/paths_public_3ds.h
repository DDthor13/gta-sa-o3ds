#ifndef GTASA_3DS_PATHS_PUBLIC_H
#define GTASA_3DS_PATHS_PUBLIC_H

struct stat;

// Stat resolved paths directly and manage atomic save persistence recovery helpers.
bool PortStatPath(const char *path, struct stat *info);
void PortPersistRemoveSidecars(const char *target);
void PortPersistRecoverUserFiles();

#endif
