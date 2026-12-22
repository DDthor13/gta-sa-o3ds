#ifndef GTASA_3DS_PATHS_PUBLIC_H
#define GTASA_3DS_PATHS_PUBLIC_H

struct stat;

// Stat resolved paths directly and manage atomic save persistence recovery helpers.
bool PortStatPath(const char *path, struct stat *info);
void PortPersistRemoveSidecars(const char *target);
void PortPersistRecoverUserFiles();

#ifdef GTASA_3DS_TEST_HARNESS
// Return true, and log the attempt, in a scripted run that keeps saved games as they are.
// - action names the attempt in the log, and slot is a slot index or -1 for none
bool PortTestSaveRefused(const char *action, int slot);
// True while a test script holds this key code for the mission scripts.
bool PortTestMissionKeyDown(int key);
#endif

#endif
