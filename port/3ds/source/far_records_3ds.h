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
    if (*cursor == records.used)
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

#endif
