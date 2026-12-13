#ifndef GTASA_3DS_TEXCACHE_GENERATE_3DS_H
#define GTASA_3DS_TEXCACHE_GENERATE_3DS_H

// Return the active texture cache file path on SD:
// - user/textures.cache under the texcache-test switch
const char *PortTexCachePath();

// Two-phase cache planning before and after RenderWare initialization.
enum PortTexCachePlanResult {
    PORT_TEXCACHE_DONE = 0,
    PORT_TEXCACHE_NEEDS_UI = 1,
};

// Fast read-only plan/open before RW init
PortTexCachePlanResult PortTexCachePlan();

// Runs conversion or modal notice after rsCAMERASIZE
// - false: exit requested meanwhile, the game must end
bool PortTexCacheRun();

#endif
