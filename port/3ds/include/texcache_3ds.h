#ifndef GTASA_3DS_TEXCACHE_H
#define GTASA_3DS_TEXCACHE_H

struct RwStream;

// Stream converted native ETC1 textures from the texture cache:
// - open registers the cache as a streaming image
// - remap points an IMG dictionary at the cache
// - loose dictionaries open through the cache
void PortTexCacheOpen();
bool PortTexCacheRemap(const char *imagePath, const char *stem, unsigned int posn, unsigned int size, int *image,
                       unsigned int *nativePosn, unsigned int *nativeSize);
void PortTexCacheDirectoriesLoaded();
RwStream *PortTexCacheOpenTxd(const char *path);
// Suspend cache opens while conversion runs after RenderWare initialization.
void PortTexCacheSetSuspended(bool suspended);

#endif
