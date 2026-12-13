#ifndef GTASA_3DS_TEXCACHE_H
#define GTASA_3DS_TEXCACHE_H

struct RwStream;

// task-6.8: converted textures from the native cache
// - open registers the cache as a streaming image
// - remap points an IMG dictionary at the cache
// - loose dictionaries open through the cache
void PortTexCacheOpen();
bool PortTexCacheRemap(const char *imagePath, const char *stem, unsigned int posn, unsigned int size, int *image,
                       unsigned int *nativePosn, unsigned int *nativeSize);
void PortTexCacheDirectoriesLoaded();
RwStream *PortTexCacheOpenTxd(const char *path);
// task-56: suspend cache opens while conversion runs after RW init
void PortTexCacheSetSuspended(bool suspended);

#endif
