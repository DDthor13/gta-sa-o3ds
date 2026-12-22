#include <stdio.h>
#include <string.h>

#include "sound_dump_3ds.h"

namespace {

int failures;

void Check(bool ok, const char *what, int line)
{
    if (!ok) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

const unsigned SAMPLES = GTASA_3DS_AUDIO_OUTPUT_FRAMES * PORT_SOUND_DUMP_CHANNELS;

PortSoundDumpQueue queue;
short block[SAMPLES];

uint32_t Word(const unsigned char *bytes)
{
    return bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

bool Push(int value)
{
    for (unsigned i = 0; i < SAMPLES; i++)
        block[i] = (short)(value * 7 + (int)i);
    return PortSoundDumpPush(&queue, block);
}

// Compare the next block of the file with the one Push made from value.
bool NextBlockIs(FILE *file, int value)
{
    short read[SAMPLES];
    if (fread(read, sizeof(short), SAMPLES, file) != SAMPLES)
        return false;
    for (unsigned i = 0; i < SAMPLES; i++)
        if (read[i] != (short)(value * 7 + (int)i))
            return false;
    return true;
}

void CheckHeader()
{
    unsigned char header[PORT_SOUND_DUMP_WAV_HEADER];
    PortSoundDumpWavHeader(header, 32728, 1000);
    CHECK(memcmp(header, "RIFF", 4) == 0 && Word(header + 4) == 4036);
    CHECK(memcmp(header + 8, "WAVEfmt ", 8) == 0 && Word(header + 16) == 16);
    // PCM, two channels
    CHECK(header[20] == 1 && header[21] == 0 && header[22] == 2 && header[23] == 0);
    CHECK(Word(header + 24) == 32728 && Word(header + 28) == 130912);
    // Four bytes a sample frame, 16 bits a sample
    CHECK(header[32] == 4 && header[33] == 0 && header[34] == 16 && header[35] == 0);
    CHECK(memcmp(header + 36, "data", 4) == 0 && Word(header + 40) == 4000);
}

void CheckQueueFull()
{
    PortSoundDumpReset(&queue);
    for (int i = 0; i < PORT_SOUND_DUMP_BLOCKS; i++)
        CHECK(Push(i));
    CHECK(queue.dropped == 0);
    CHECK(!Push(1000) && !Push(1001) && !Push(1002));
    CHECK(queue.dropped == 3);
    FILE *file = tmpfile();
    CHECK(file != NULL);
    if (!file)
        return;
    uint32_t frames = 0;
    CHECK(PortSoundDumpDrain(&queue, file, &frames));
    CHECK(frames == (uint32_t)PORT_SOUND_DUMP_BLOCKS * GTASA_3DS_AUDIO_OUTPUT_FRAMES);
    // A drained queue takes blocks again, and the count of lost ones stays
    CHECK(Push(PORT_SOUND_DUMP_BLOCKS) && queue.dropped == 3);
    CHECK(PortSoundDumpDrain(&queue, file, &frames));
    CHECK(frames == (uint32_t)(PORT_SOUND_DUMP_BLOCKS + 1) * GTASA_3DS_AUDIO_OUTPUT_FRAMES);
    rewind(file);
    for (int i = 0; i <= PORT_SOUND_DUMP_BLOCKS; i++)
        CHECK(NextBlockIs(file, i));
    fclose(file);
    PortSoundDumpReset(&queue);
    CHECK(queue.pushed == 0 && queue.popped == 0 && queue.dropped == 0);
}

// Drain at uneven intervals so that runs of blocks cross the queue's end.
void CheckFile()
{
    const int blocks = PORT_SOUND_DUMP_BLOCKS * 3 + 5;
    PortSoundDumpReset(&queue);
    // Counters that wrap around must not lose or repeat a block
    queue.pushed = queue.popped = 0xffffffc0u;
    FILE *file = tmpfile();
    CHECK(file != NULL);
    if (!file)
        return;
    uint32_t frames = 0;
    CHECK(PortSoundDumpWriteHeader(file, 32728, 0));
    for (int i = 0; i < blocks; i++) {
        CHECK(Push(i));
        if (i % 37 == 36)
            CHECK(PortSoundDumpDrain(&queue, file, &frames));
    }
    CHECK(PortSoundDumpDrain(&queue, file, &frames));
    CHECK(PortSoundDumpDrain(&queue, file, &frames));
    CHECK(queue.dropped == 0 && frames == (uint32_t)blocks * GTASA_3DS_AUDIO_OUTPUT_FRAMES);
    CHECK(PortSoundDumpWriteHeader(file, 32728, frames));
    CHECK(fseek(file, 0, SEEK_END) == 0 &&
          ftell(file) == (long)(PORT_SOUND_DUMP_WAV_HEADER + frames * PORT_SOUND_DUMP_FRAME_BYTES));
    rewind(file);
    unsigned char header[PORT_SOUND_DUMP_WAV_HEADER];
    CHECK(fread(header, 1, sizeof(header), file) == sizeof(header));
    CHECK(Word(header + 40) == frames * PORT_SOUND_DUMP_FRAME_BYTES);
    for (int i = 0; i < blocks; i++)
        CHECK(NextBlockIs(file, i));
    fclose(file);
}

}  // namespace

int main()
{
    CheckHeader();
    CheckQueueFull();
    CheckFile();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    printf("sound dump: ok\n");
    return 0;
}
