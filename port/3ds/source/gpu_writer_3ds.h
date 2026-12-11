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
};

inline uint32_t PortGpuCommandHeader(uint32_t incremental, uint32_t mask, uint32_t reg)
{
    return (incremental << 31) | ((mask & 0xF) << 16) | (reg & 0x3FF);
}

inline bool PortGpuRoom(const PortGpuWriter &w, uint32_t words)
{
    return *w.offset + words + w.reserve <= *w.size;
}

inline void PortGpuEmit(const PortGpuWriter &w, uint32_t reg, uint32_t mask, uint32_t value)
{
    uint32_t *out = *w.buffer + *w.offset;
    out[0] = value;
    out[1] = PortGpuCommandHeader(0, mask, reg);
    *w.offset += 2;
}

inline void PortGpuEmitWrites(const PortGpuWriter &w, uint32_t reg, bool incremental, const uint32_t *values,
                              uint32_t count)
{
    uint32_t *out = *w.buffer + *w.offset;
    out[0] = values[0];
    out[1] = PortGpuCommandHeader(incremental ? 1 : 0, 0xF, reg) | ((count - 1) << 20);
    memcpy(out + 2, values + 1, (count - 1) * sizeof(uint32_t));
    uint32_t used = count + 1;
    if (!(count & 1))
        out[used++] = 0;
    *w.offset += used;
}

#endif
