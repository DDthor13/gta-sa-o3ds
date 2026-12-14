#ifndef GTASA_3DS_STREAM_PURGE_H
#define GTASA_3DS_STREAM_PURGE_H

#include <string.h>

#define PORT_STREAM_PURGE_MAX_MODELS 32768

// Bitset tracking models kept on the request list while dependencies actively load.
struct PortStreamPurgeState {
    unsigned char bits[PORT_STREAM_PURGE_MAX_MODELS / 8];
    unsigned int deferredCount;
};

// Clear all deferred purge flags and reset the active deferred count.
inline void PortStreamPurgeReset(PortStreamPurgeState *state)
{
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
}

// Keep an un-flagged request queued only when a dependency is actively loading.
inline bool PortStreamPurgeShouldDefer(bool hasLoadingDependency)
{
    return hasLoadingDependency;
}

// Return true when index is currently retained solely by a deferred purge.
inline bool PortStreamPurgeIsDeferred(const PortStreamPurgeState *state, int index)
{
    if (!state || index < 0 || index >= PORT_STREAM_PURGE_MAX_MODELS)
        return false;
    unsigned int byteIdx = (unsigned int)index >> 3;
    unsigned char mask = (unsigned char)(1u << ((unsigned int)index & 7u));
    return (state->bits[byteIdx] & mask) != 0;
}

// Mark index as deferred by purge so dependency checks keep it queued.
inline void PortStreamPurgeMarkDeferred(PortStreamPurgeState *state, int index)
{
    if (!state || index < 0 || index >= PORT_STREAM_PURGE_MAX_MODELS)
        return;
    unsigned int byteIdx = (unsigned int)index >> 3;
    unsigned char mask = (unsigned char)(1u << ((unsigned int)index & 7u));
    if ((state->bits[byteIdx] & mask) == 0) {
        state->bits[byteIdx] |= mask;
        state->deferredCount++;
    }
}

// Clear any deferred purge flag when re-requested, removed, or reset.
inline void PortStreamPurgeClear(PortStreamPurgeState *state, int index)
{
    if (!state || index < 0 || index >= PORT_STREAM_PURGE_MAX_MODELS)
        return;
    unsigned int byteIdx = (unsigned int)index >> 3;
    unsigned char mask = (unsigned char)(1u << ((unsigned int)index & 7u));
    if ((state->bits[byteIdx] & mask) != 0) {
        state->bits[byteIdx] &= (unsigned char)~mask;
        if (state->deferredCount > 0)
            state->deferredCount--;
    }
}

// Return the number of entries currently marked as deferred by purge.
inline unsigned int PortStreamPurgeDeferredCount(const PortStreamPurgeState *state)
{
    return state ? state->deferredCount : 0u;
}

// Prevent deferred entries from launching speculative reads before an explicit re-request arrives.
inline bool PortStreamPurgeShouldSkipRead(const PortStreamPurgeState *state, int index, bool hasLoadingDependency)
{
    (void)hasLoadingDependency;
    return PortStreamPurgeIsDeferred(state, index);
}

// Prune a deferred entry once its loading dependencies have finished or cleared.
inline bool PortStreamPurgeShouldPrune(const PortStreamPurgeState *state, int index, bool hasLoadingDependency)
{
    return PortStreamPurgeIsDeferred(state, index) && !hasLoadingDependency;
}

#endif
