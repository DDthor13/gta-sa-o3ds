#ifndef GTASA_3DS_GPU_WRITER_H
#define GTASA_3DS_GPU_WRITER_H

#include <stdint.h>
#include <string.h>

// Destination of PICA200 command words
struct PortGpuWriter {
    uint32_t **buffer; // list start
    uint32_t *offset;  // next word
    uint32_t *size;    // capacity in words
    uint32_t reserve;  // words kept free
    // Cached write pointer, buffer limit, and open transaction state.
    uint32_t *next;
    uint32_t *limit;
    bool open;
};

inline uint32_t PortGpuCommandHeader(uint32_t incremental, uint32_t mask, uint32_t reg)
{
    return (incremental << 31) | ((mask & 0xF) << 16) | (reg & 0x3FF);
}

// Cache the current command-list cursor before emitting a batch.
inline void PortGpuOpen(PortGpuWriter &w)
{
    w.next = *w.buffer + *w.offset;
    w.limit = *w.buffer + *w.size - w.reserve;
    w.open = true;
}

// Commit the cached cursor back to the command-list offset.
inline void PortGpuCommit(PortGpuWriter &w)
{
    *w.offset = w.next - *w.buffer;
    w.open = false;
}

// Return total words written to the command list so far.
inline uint32_t PortGpuWords(const PortGpuWriter &w)
{
    return w.open ? w.next - *w.buffer : *w.offset;
}

inline bool PortGpuRoom(const PortGpuWriter &w, uint32_t words)
{
    return w.open && w.next + words <= w.limit;
}

inline void PortGpuEmit(PortGpuWriter &w, uint32_t reg, uint32_t mask, uint32_t value)
{
    uint32_t *out = w.next;
    out[0] = value;
    out[1] = PortGpuCommandHeader(0, mask, reg);
    w.next = out + 2;
}

inline void PortGpuEmitWrites(PortGpuWriter &w, uint32_t reg, bool incremental, const uint32_t *values,
                              uint32_t count)
{
    uint32_t *out = w.next;
    out[0] = values[0];
    out[1] = PortGpuCommandHeader(incremental ? 1 : 0, 0xF, reg) | ((count - 1) << 20);
    uint32_t used = count + 1;
    w.next = out + used + !(count & 1);
    memcpy(out + 2, values + 1, (count - 1) * sizeof(uint32_t));
    if (!(count & 1))
        out[used] = 0;
}

#endif
