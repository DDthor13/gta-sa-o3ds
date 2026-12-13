#ifndef GTASA_3DS_TEXCACHE_GENERATE_3DS_H
#define GTASA_3DS_TEXCACHE_GENERATE_3DS_H

// task-6.12: the cache file the game uses
// - user/textures.cache under the texcache-test switch
const char *PortTexCachePath();

// task-56: two-phase cache planning and post-RW generation
enum PortTexCachePlanResult {
    PORT_TEXCACHE_DONE = 0,
    PORT_TEXCACHE_NEEDS_UI = 1,
};

// Fast read-only plan/open before RW init
PortTexCachePlanResult PortTexCachePlan();

// Runs conversion or modal notice after rsCAMERASIZE
// - false: exit requested meanwhile, the game must end
bool PortTexCacheRun();

// task-56: superseded single-phase entry
// bool PortTexCacheGenerate();

#endif
