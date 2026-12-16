#ifndef GTASA_3DS_PERSISTENCE_H
#define GTASA_3DS_PERSISTENCE_H

bool PortPersistReplace(const char *temporary, const char *target, bool writeThrough);
bool PortPersistRecover(const char *target);
void PortPersistRemoveSidecars(const char *target);
void PortPersistRecoverUserFiles();

#endif
