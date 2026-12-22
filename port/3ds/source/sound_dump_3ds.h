#ifndef GTASA_3DS_SOUND_DUMP_H
#define GTASA_3DS_SOUND_DUMP_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "memory_3ds.h"

enum
{
    PORT_SOUND_DUMP_WAV_HEADER = 44,
    PORT_SOUND_DUMP_CHANNELS = 2,
    // Bytes of one stereo 16-bit sample frame.
    PORT_SOUND_DUMP_FRAME_BYTES = 4,
    // Queued mixer blocks, a power of two: one second at 32728 Hz.
    PORT_SOUND_DUMP_BLOCKS = 64,
};

// Fill the header of a 16-bit stereo PCM WAV file holding this many sample frames.
inline void PortSoundDumpWavHeader(unsigned char *out, uint32_t rate, uint32_t frames)
{
    const uint32_t data = frames * PORT_SOUND_DUMP_FRAME_BYTES;
    // Uncompressed PCM tag and channels, then block size and bits share a word each.
    const uint32_t fields[] = {
        PORT_SOUND_DUMP_WAV_HEADER - 8u + data, 0, 0, 16, 1u | (uint32_t)PORT_SOUND_DUMP_CHANNELS << 16, rate,
        rate * PORT_SOUND_DUMP_FRAME_BYTES, PORT_SOUND_DUMP_FRAME_BYTES | 16u << 16, 0, data,
    };
    for (int i = 0; i < 10; i++)
        for (int b = 0; b < 4; b++)
            out[4 + i * 4 + b] = (unsigned char)(fields[i] >> (8 * b));
    memcpy(out, "RIFF", 4);
    memcpy(out + 8, "WAVEfmt ", 8);
    memcpy(out + 36, "data", 4);
}

// Bounded queue of mixer blocks with one producer and one consumer:
// - neither side ever waits for the other
// - a block that finds the queue full is counted and left out
struct PortSoundDumpQueue
{
    short blocks[PORT_SOUND_DUMP_BLOCKS][GTASA_3DS_AUDIO_OUTPUT_FRAMES * PORT_SOUND_DUMP_CHANNELS];
    uint32_t pushed, popped, dropped;
};

inline void PortSoundDumpReset(PortSoundDumpQueue *queue)
{
    queue->pushed = queue->popped = queue->dropped = 0;
}

inline bool PortSoundDumpPush(PortSoundDumpQueue *queue, const short *block)
{
    uint32_t pushed = queue->pushed;
    if (pushed - __atomic_load_n(&queue->popped, __ATOMIC_ACQUIRE) >= PORT_SOUND_DUMP_BLOCKS) {
        queue->dropped++;
        return false;
    }
    memcpy(queue->blocks[pushed % PORT_SOUND_DUMP_BLOCKS], block, sizeof(queue->blocks[0]));
    __atomic_store_n(&queue->pushed, pushed + 1, __ATOMIC_RELEASE);
    return true;
}

// Write all queued blocks to the file and add their sample frames, false on a write error.
inline bool PortSoundDumpDrain(PortSoundDumpQueue *queue, FILE *file, uint32_t *frames)
{
    for (;;) {
        uint32_t popped = queue->popped;
        uint32_t count = __atomic_load_n(&queue->pushed, __ATOMIC_ACQUIRE) - popped;
        if (!count)
            return true;
        uint32_t first = popped % PORT_SOUND_DUMP_BLOCKS;
        if (count > PORT_SOUND_DUMP_BLOCKS - first)
            count = PORT_SOUND_DUMP_BLOCKS - first;
        if (fwrite(queue->blocks[first], sizeof(queue->blocks[0]), count, file) != count)
            return false;
        *frames += count * GTASA_3DS_AUDIO_OUTPUT_FRAMES;
        __atomic_store_n(&queue->popped, popped + count, __ATOMIC_RELEASE);
    }
}

// Write the header for this many sample frames at the start of the file.
inline bool PortSoundDumpWriteHeader(FILE *file, uint32_t rate, uint32_t frames)
{
    unsigned char header[PORT_SOUND_DUMP_WAV_HEADER];
    PortSoundDumpWavHeader(header, rate, frames);
    return fseek(file, 0, SEEK_SET) == 0 && fwrite(header, 1, sizeof(header), file) == sizeof(header);
}

struct PortSoundDumpResult
{
    // Sample frames in the file, and mixer blocks left out of it.
    uint32_t frames, dropped;
    // False when any write to the file failed.
    bool ok;
};

// Main thread: open the file and its writer, which can take several frames' time.
bool PortSoundDumpOpen(const char *path);
// Main thread: start copying the mixer's output into the open file.
void PortSoundDumpStart();
// Main thread: stop copying, write what is queued and complete the file.
bool PortSoundDumpStop(PortSoundDumpResult *result);
// Mixer thread: queue one finished output block, never waiting or allocating.
void PortSoundDumpBlock(const short *block);

#endif
