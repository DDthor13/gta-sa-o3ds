#ifndef GTASA_3DS_FAR_RECORDS_H
#define GTASA_3DS_FAR_RECORDS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Fixed-capacity buffer storing aligned tagged plain-data records.
struct PortFarRecords {
    uint8_t *storage;
    size_t capacity;
    size_t used;
};

inline void PortFarRecordsReset(PortFarRecords &records)
{
    records.used = 0;
}

// Return pointer-aligned byte size for a record payload.
inline size_t PortFarRecordSize(uint32_t bytes)
{
    const size_t alignment = sizeof(void *);
    size_t size = 2 * sizeof(uint32_t) + bytes;
    return (size + alignment - 1) & ~(alignment - 1);
}

// Append a tagged record unless remaining capacity is insufficient.
inline bool PortFarRecordsAppend(PortFarRecords &records, uint32_t tag, const void *data, uint32_t bytes)
{
    if (!records.storage || records.used > records.capacity || bytes > records.capacity - records.used)
        return false;
    size_t size = PortFarRecordSize(bytes);
    if (size < bytes || size > records.capacity - records.used)
        return false;
    uint8_t *out = records.storage + records.used;
    memcpy(out, &tag, sizeof(tag));
    memcpy(out + sizeof(tag), &bytes, sizeof(bytes));
    if (bytes)
        memcpy(out + 2 * sizeof(uint32_t), data, bytes);
    if (size > 2 * sizeof(uint32_t) + bytes)
        memset(out + 2 * sizeof(uint32_t) + bytes, 0, size - 2 * sizeof(uint32_t) - bytes);
    records.used += size;
    return true;
}

// Read the next tagged record sequentially and advance cursor.
inline bool PortFarRecordsRead(const PortFarRecords &records, size_t *cursor, uint32_t *tag, const void **data,
                               uint32_t *bytes)
{
    if (!records.storage || *cursor == records.used)
        return false;
    if (*cursor > records.used || records.used - *cursor < 2 * sizeof(uint32_t))
        return false;
    const uint8_t *in = records.storage + *cursor;
    memcpy(tag, in, sizeof(*tag));
    memcpy(bytes, in + sizeof(*tag), sizeof(*bytes));
    size_t size = PortFarRecordSize(*bytes);
    if (size < *bytes || size > records.used - *cursor)
        return false;
    *data = in + 2 * sizeof(uint32_t);
    *cursor += size;
    return true;
}

// Far-pass command submission modes selectable at startup or via test scripts.
enum PortFarListMode {
    PORT_FAR_LIST_INLINE = 0,
    PORT_FAR_LIST_MAIN = 1,
    PORT_FAR_LIST_WORKER = 2,
};

// Inputs governing whether a far-pass frame may record an isolated command list.
struct PortFarBeginState {
    bool verifyEnabled;
    unsigned listMode;
    bool core2Available;
    bool stereoActive;
    bool directFrame;
    bool comparePending;
    bool farPassEnabled;
    bool defaultVertexPath;
    bool offscreenTarget;
    bool viewValid;
    int viewEyes;
    bool topBound;
    bool bottomPassActive;
    bool buffersReady;
    bool queueReady;
};

// Clamp any external mode value to a supported far-list mode.
inline unsigned PortFarSanitizeListMode(int mode)
{
    if (mode == PORT_FAR_LIST_MAIN || mode == PORT_FAR_LIST_WORKER)
        return (unsigned)mode;
    return PORT_FAR_LIST_INLINE;
}

// Select worker offload by default only on New 3DS when Core 2 is active.
inline unsigned PortFarDefaultListMode(bool new3ds, bool core0Only, bool skinInline)
{
    return (new3ds && !core0Only && !skinInline) ? (unsigned)PORT_FAR_LIST_WORKER : (unsigned)PORT_FAR_LIST_INLINE;
}

// Resolve effective list mode, disabling worker offload when Core 2 is unavailable.
inline unsigned PortFarEffectiveListMode(unsigned listMode, bool core2Available)
{
    unsigned clean = PortFarSanitizeListMode((int)listMode);
    if (clean == PORT_FAR_LIST_WORKER && !core2Available)
        return PORT_FAR_LIST_INLINE;
    return clean;
}

// Decide whether the current mono world pass may record isolated far-pass commands.
inline bool PortFarShouldRecord(const PortFarBeginState &state)
{
    if (state.stereoActive)
        return false;
    unsigned effectiveList = PortFarEffectiveListMode(state.listMode, state.core2Available);
    if (!state.verifyEnabled && effectiveList == PORT_FAR_LIST_INLINE)
        return false;
    if (!state.directFrame || state.comparePending || !state.farPassEnabled || !state.defaultVertexPath)
        return false;
    if (state.offscreenTarget || !state.viewValid || state.viewEyes != 1 || !state.topBound || state.bottomPassActive)
        return false;
    if (!state.buffersReady)
        return false;
    if (effectiveList != PORT_FAR_LIST_INLINE && !state.queueReady)
        return false;
    return true;
}

#endif
