#ifndef PORT_RW_RESOURCES_3DS_H
#define PORT_RW_RESOURCES_3DS_H
#include "rwplcore.h"
#ifdef __cplusplus
extern "C" {
#endif
RwResEntry *PortRwResourcesAllocatePinnedResEntry(void *owner, RwResEntry **ownerRef, RwInt32 size, RwResEntryDestroyNotify destroyNotify);
void PortRwResourcesGetStats(RwUInt32 *outCurrentBytes, RwUInt32 *outArenaSize, RwUInt32 *outEvictions, RwUInt32 *outPinnedBytes);
#ifdef __cplusplus
}
#endif
#endif
