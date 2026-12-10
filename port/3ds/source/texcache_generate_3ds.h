#ifndef GTASA_3DS_TEXCACHE_GENERATE_3DS_H
#define GTASA_3DS_TEXCACHE_GENERATE_3DS_H

// task-6.12: the cache file the game uses
// - user/textures.cache under the texcache-test switch
const char *PortTexCachePath();

// task-6.12: fills missing cache entries before the game
// - runs before the game's pools are allocated
// - progress on both screens until every entry is done
// - false: exit requested meanwhile, the game must end
bool PortTexCacheGenerate();

#endif
