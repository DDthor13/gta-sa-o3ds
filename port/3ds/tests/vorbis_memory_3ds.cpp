#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <string>
#include <vector>

#include <3ds.h>
#include <malloc.h>

#include "Audio/AEDataStream.h"
#include "Audio/AEVorbisDecoder.h"
#include "gpu_release_3ds.h"
#include "memory_3ds.h"
#include "vorbis_tone_3ds.h"

struct _reent;

extern "C" {
void *__wrap_malloc(size_t size);
void __wrap_free(void *memory);
char __start__[1];
char __end__[1];
const size_t __tdata_align = 8;
unsigned char *portMainStackBottom;
unsigned char *portMainStackTop;
}

// Mach-O targets prefix C linkage symbols with a leading underscore
#ifdef __APPLE__
asm(".globl ___tls_start\n"
    ".globl ___tls_end\n"
    "___tls_start:\n"
    ".space 64\n"
    "___tls_end:\n");
#else
asm(".section .bss\n"
    ".globl __tls_start\n"
    ".globl __tls_end\n"
    "__tls_start:\n"
    ".space 64\n"
    "__tls_end:\n"
    ".previous\n");
#endif

namespace {

typedef std::vector<unsigned char> Bytes;

const int DECODERS = 4;
const int BLOCK_SAMPLES = 1024;
// Long enough for the shortest user track
const int TONE_REPEATS = 40;
const size_t PAGE_BYTES = 255 * 255;
const size_t READ_BYTES = 32 * 1024;

int failures;
long liveAllocations;
// Allocations left before the host allocator refuses one, or -1 to refuse none
long allocationsLeft = -1;
bool refuseAllAfter;
int refusals;
char decoderEvent[512];

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #condition);                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

bool RefuseAllocation()
{
    if (allocationsLeft < 0)
        return false;
    if (allocationsLeft > 0) {
        allocationsLeft--;
        return false;
    }
    refusals++;
    if (!refuseAllAfter)
        allocationsLeft = -1;
    return true;
}

}  // namespace

extern "C" void *hostMalloc(size_t size)
{
    void *memory = RefuseAllocation() ? NULL : malloc(size);
    if (memory)
        liveAllocations++;
    return memory;
}

extern "C" void *hostRealloc(void *memory, size_t size) { return RefuseAllocation() ? NULL : realloc(memory, size); }

extern "C" void hostFree(void *memory)
{
    if (memory)
        liveAllocations--;
    free(memory);
}

extern "C" void hostFreeR(struct _reent *, void *memory) { hostFree(memory); }
extern "C" void *hostMemalign(size_t, size_t) { return NULL; }

extern "C" struct mallinfo mallinfo()
{
    struct mallinfo info = {};
    return info;
}

extern "C" u32 osGetMemRegionFree(MemRegion) { return 96 * 1024 * 1024; }
extern "C" u32 envGetHeapSize() { return 56 * 1024 * 1024; }
extern "C" u32 envGetLinearHeapSize() { return 60 * 1024 * 1024; }
extern "C" u32 linearSpaceFree() { return 60 * 1024 * 1024; }
extern "C" u32 vramSpaceFree() { return 4 * 1024 * 1024; }

void PortDiagEvent(const char *event, const char *detail)
{
    if (strcmp(event, "memory decoder") == 0)
        snprintf(decoderEvent, sizeof(decoderEvent), "%s", detail);
}

// A decoder that is refused memory gives up its track, which must not end the game.
void *PortHeapShort(size_t, uint32_t)
{
    printf("FAIL: a decoder asked for the out of memory message\n");
    failures++;
    return NULL;
}

void PortDiagFailure(const char *, const char *, int) {}
void PortDiagReport(const char *event, const char *detail) { PortDiagEvent(event, detail); }

// C++ allocations of the decoder count against its budget on the console too
#if __cplusplus < 201103L
void *operator new(size_t size) throw(std::bad_alloc)
#else
void *operator new(size_t size)
#endif
{
    void *memory = __wrap_malloc(size);
    if (!memory)
        abort();
    return memory;
}
void *operator new(size_t size, const std::nothrow_t &) throw() { return __wrap_malloc(size); }
void operator delete(void *memory) throw() { __wrap_free(memory); }

namespace {

class MemoryDataStream : public CAEDataStream
{
public:
    explicit MemoryDataStream(const Bytes &data) : CAEDataStream(0, NULL, 0, 0, false), data_(data), pos_(0) {}

    size_t FillBuffer(void *dest, size_t destSize)
    {
        size_t left = data_.size() - pos_;
        size_t bytes = destSize < left ? destSize : left;
        memcpy(dest, &data_[0] + pos_, bytes);
        pos_ += bytes;
        return bytes;
    }

    long GetCurrentPosition() { return (long)pos_; }

    int Seek(long pos, int whence)
    {
        long size = (long)data_.size();
        long target = whence == FILE_BEGIN ? pos : whence == FILE_CURRENT ? (long)pos_ + pos : size - pos;
        pos_ = (size_t)(target < 0 ? 0 : target > size ? size : target);
        return (int)pos_;
    }

private:
    const Bytes &data_;
    size_t pos_;
};

}  // namespace

CAEDataStream::CAEDataStream(int ID, char *file, int start, int size, bool encrypted)
    : m_bInitialised(false), m_pFileName(file), m_ID(ID), m_start(start), m_size(size), m_cur(0), m_cRefs(1),
      m_bEncrypted(encrypted)
{
}
CAEDataStream::~CAEDataStream() {}
size_t CAEDataStream::FillBuffer(void *dest, size_t destSize)
{
    return static_cast<MemoryDataStream *>(this)->FillBuffer(dest, destSize);
}
long CAEDataStream::GetCurrentPosition() { return static_cast<MemoryDataStream *>(this)->GetCurrentPosition(); }
int CAEDataStream::Seek(long pos, int whence) { return static_cast<MemoryDataStream *>(this)->Seek(pos, whence); }
void CAEDataStream::Close() {}
bool CAEDataStream::Initialise() { return true; }
HRESULT CAEDataStream::Read(void *, ULONG, ULONG *) { return E_NOTIMPL; }
HRESULT CAEDataStream::Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) { return E_NOTIMPL; }
HRESULT CAEDataStream::Stat(STATSTG *, DWORD) { return E_NOTIMPL; }
HRESULT CAEDataStream::QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
ULONG CAEDataStream::AddRef() { return ++m_cRefs; }
ULONG CAEDataStream::Release() { return --m_cRefs; }

namespace {

void AppendLe32(Bytes &out, size_t value)
{
    for (int i = 0; i < 4; i++)
        out.push_back((unsigned char)(value >> (i * 8)));
}

void AppendText(Bytes &out, const std::string &text)
{
    AppendLe32(out, text.size());
    out.insert(out.end(), text.begin(), text.end());
}

// Split the embedded file into its packets
std::vector<Bytes> TonePackets()
{
    std::vector<Bytes> packets(1);
    for (size_t page = 0; page < sizeof(VORBIS_TONE);) {
        const unsigned char *header = VORBIS_TONE + page;
        const unsigned char *body = header + 27 + header[26];
        for (int i = 0; i < header[26]; i++) {
            packets.back().insert(packets.back().end(), body, body + header[27 + i]);
            body += header[27 + i];
            if (header[27 + i] < 255)
                packets.push_back(Bytes());
        }
        page = body - VORBIS_TONE;
    }
    packets.pop_back();
    return packets;
}

// Comment header holding a text of the given length, as taggers write a cover in base64
Bytes CommentPacket(size_t textBytes)
{
    Bytes packet;
    packet.push_back(3);
    const char *magic = "vorbis";
    packet.insert(packet.end(), magic, magic + 6);
    AppendText(packet, "tone");
    AppendLe32(packet, textBytes ? 3 : 2);
    AppendText(packet, "ARTIST=Nobody");
    if (textBytes) {
        std::string picture = "METADATA_BLOCK_PICTURE=";
        for (size_t i = 0; i < textBytes; i++)
            picture += (char)('A' + (i * 7 + i / 251) % 26);
        AppendText(packet, picture);
    }
    AppendText(packet, "TITLE=Tone");
    packet.push_back(1);
    return packet;
}

Bytes CoverPacket(size_t coverBytes) { return CommentPacket((coverBytes + 2) / 3 * 4); }

void AppendPages(Bytes &file, ogg_stream_state *stream)
{
    ogg_page page;
    while (ogg_stream_flush(stream, &page)) {
        file.insert(file.end(), page.header, page.header + page.header_len);
        file.insert(file.end(), page.body, page.body + page.body_len);
    }
}

void SubmitPacket(ogg_stream_state *stream, Bytes &data, int number, ogg_int64_t position, bool last)
{
    ogg_packet packet;
    memset(&packet, 0, sizeof(packet));
    packet.packet = &data[0];
    packet.bytes = (long)data.size();
    packet.b_o_s = number == 0;
    packet.e_o_s = last;
    packet.granulepos = position;
    packet.packetno = number;
    CHECK(ogg_stream_packetin(stream, &packet) == 0);
}

// Write the tone as a file with the given comment header; libogg lays out the pages
Bytes BuildOgg(const Bytes &comments, int serial, int repeats)
{
    std::vector<Bytes> packets = TonePackets();
    Bytes file;
    ogg_stream_state stream;
    CHECK(ogg_stream_init(&stream, serial) == 0);
    packets[1] = comments;

    int number = 0;
    SubmitPacket(&stream, packets[0], number++, 0, false);
    AppendPages(file, &stream);
    SubmitPacket(&stream, packets[1], number++, 0, false);
    SubmitPacket(&stream, packets[2], number++, 0, false);
    AppendPages(file, &stream);

    ogg_int64_t position = 0;
    for (int repeat = 0; repeat < repeats; repeat++) {
        for (size_t i = 3; i < packets.size(); i++) {
            SubmitPacket(&stream, packets[i], number++, position, repeat == repeats - 1 && i == packets.size() - 1);
            position += BLOCK_SAMPLES;
        }
        AppendPages(file, &stream);
    }
    ogg_stream_clear(&stream);
    return file;
}

size_t DecoderBytes()
{
    PortMemorySnapshot("test");
    const char *value = strstr(decoderEvent, "decoder=");
    return value ? strtoul(value + 8, NULL, 10) : 0;
}

CAEVorbisDecoder *NewDecoder(const Bytes &file) { return new CAEVorbisDecoder(new MemoryDataStream(file), true); }

Bytes ReadSamples(CAEVorbisDecoder *decoder, size_t bytes)
{
    Bytes samples(bytes);
    long read = decoder->FillBuffer(&samples[0], (unsigned long)bytes);
    samples.resize(read > 0 ? read : 0);
    return samples;
}

// Open as many decoders as a skip keeps alive, with every one of them decoding
void TestCover(const Bytes &expected, size_t coverKb, size_t plainBytes)
{
    Bytes file = BuildOgg(CoverPacket(coverKb * 1024), 1, TONE_REPEATS);
    CAEVorbisDecoder *decoders[DECODERS];
    size_t oneDecoder = 0;
    int opened = 0;

    for (int i = 0; i < DECODERS; i++) {
        decoders[i] = NewDecoder(file);
        if (decoders[i]->Initialise() && ReadSamples(decoders[i], READ_BYTES) == expected)
            opened++;
        if (i == 0) {
            oneDecoder = DecoderBytes();
            printf("cover %4lu KB: %lu KB for one decoder\n", (unsigned long)coverKb,
                   (unsigned long)(oneDecoder / 1024));
        }
    }
    printf("cover %4lu KB: %d of %d decoders play\n", (unsigned long)coverKb, opened, DECODERS);
    CHECK(opened == DECODERS);
    // libogg keeps room for one page in each of its two buffers
    CHECK(oneDecoder <= plainBytes + 2 * PAGE_BYTES);

    // Going back to the start reads the headers again
    decoders[0]->SetCursor(1);
    CHECK(ReadSamples(decoders[0], READ_BYTES) == expected);
    CHECK(DecoderBytes() <= DECODERS * (plainBytes + 2 * PAGE_BYTES));
    decoders[1]->SetCursor(3000);
    CHECK(ReadSamples(decoders[1], READ_BYTES).size() == READ_BYTES);

    for (int i = 0; i < DECODERS; i++)
        delete decoders[i];
    CHECK(DecoderBytes() == 0);
}

// Comment headers that end before, at, and after the end of their first page
void TestPageEnd(const Bytes &expected)
{
    size_t other = CommentPacket(1).size() - 1;
    for (size_t length = PAGE_BYTES - 8; length <= PAGE_BYTES + 8; length++) {
        Bytes comments = CommentPacket(length - other);
        CHECK(comments.size() == length);
        Bytes file = BuildOgg(comments, 1, TONE_REPEATS);
        CAEVorbisDecoder *decoder = NewDecoder(file);
        CHECK(decoder->Initialise());
        CHECK(ReadSamples(decoder, READ_BYTES) == expected);
        delete decoder;
    }
}

// Open, play, and seek while the host allocator refuses one allocation, or all from that one on
void TestRefusals(const Bytes &file, bool all)
{
    int openRefusals = 0;
    int number = 0;
    int reached = 0;
    do {
        long live = liveAllocations;
        MemoryDataStream *stream = new MemoryDataStream(file);
        CAEVorbisDecoder *decoder = new CAEVorbisDecoder(stream, true);
        std::vector<char> samples(READ_BYTES);

        refusals = 0;
        refuseAllAfter = all;
        allocationsLeft = number;
        bool opened = decoder->Initialise();
        if (refusals) {
            openRefusals++;
            if (opened)
                printf("allocation %d was refused and the track opened\n", number);
            CHECK(!opened);
        }
        if (opened) {
            decoder->FillBuffer(&samples[0], READ_BYTES);
            decoder->SetCursor(3000);
            decoder->FillBuffer(&samples[0], READ_BYTES);
            decoder->SetCursor(1);
            decoder->FillBuffer(&samples[0], READ_BYTES);
        }
        reached = refusals;
        allocationsLeft = -1;
        delete decoder;
        samples = std::vector<char>();
        if (liveAllocations != live)
            printf("allocation %d was refused and %ld blocks leaked\n", number, liveAllocations - live);
        CHECK(liveAllocations == live);
        CHECK(DecoderBytes() == 0);
        number++;
    } while (reached);
    printf("%d allocations refused one by one (%s), %d of them while opening\n", number - 1,
           all ? "and all later ones" : "alone", openRefusals);
    CHECK(openRefusals > 10 && number - 1 > openRefusals);
}

// Open and play with every amount of the budget left for one more track
void TestBudgetLeft(const Bytes &file, const Bytes &expected, size_t plainBytes)
{
    size_t firstPlaying = 0;
    for (size_t left = 0; left <= plainBytes * 2; left += 2048) {
        PortMemoryDecoderEnter();
        void *taken = __wrap_malloc(GTASA_3DS_DECODER_BUDGET - 1024 - left);
        PortMemoryDecoderLeave();
        CHECK(taken != NULL);

        CAEVorbisDecoder *decoder = NewDecoder(file);
        bool plays = decoder->Initialise() && ReadSamples(decoder, READ_BYTES) == expected;
        if (plays && !firstPlaying)
            firstPlaying = left;
        delete decoder;
        __wrap_free(taken);
        CHECK(DecoderBytes() == 0);
    }
    printf("a track plays from %lu KB of budget left\n", (unsigned long)(firstPlaying / 1024));
    CHECK(firstPlaying > 0);
}

// Comment headers with a wrong length or no end bit are refused, whatever is kept of them
void TestDamagedComments()
{
    // The high bytes of the vendor length, the count, and the first comment's length, then the end bit
    const size_t offsets[] = {10, 18, 22, CommentPacket(0).size() - 1};
    for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); i++) {
        Bytes comments = CommentPacket(0);
        comments[offsets[i]] = i == 3 ? 0 : 0x7f;
        Bytes file = BuildOgg(comments, 1, TONE_REPEATS);
        CAEVorbisDecoder *decoder = NewDecoder(file);
        CHECK(!decoder->Initialise());
        delete decoder;
        CHECK(DecoderBytes() == 0);
    }
}

}  // namespace

int main()
{
    setvbuf(stdout, NULL, _IONBF, 0);

    Bytes plain = BuildOgg(CommentPacket(0), 1, TONE_REPEATS);
    CAEVorbisDecoder *decoder = NewDecoder(plain);
    CHECK(decoder->Initialise());
    Bytes expected = ReadSamples(decoder, READ_BYTES);
    CHECK(expected.size() == READ_BYTES);
    size_t plainBytes = DecoderBytes();
    printf("no cover: %lu KB for one decoder\n", (unsigned long)(plainBytes / 1024));
    delete decoder;

    const size_t covers[] = {30, 100, 300, 700, 1000, 1500};
    for (size_t i = 0; i < sizeof(covers) / sizeof(covers[0]); i++)
        TestCover(expected, covers[i], plainBytes);

    TestPageEnd(expected);
    TestDamagedComments();

    // Two streams in a row, each with a cover that outgrows its page
    Bytes chained = BuildOgg(CoverPacket(100 * 1024), 1, TONE_REPEATS);
    Bytes second = BuildOgg(CoverPacket(100 * 1024), 2, TONE_REPEATS);
    chained.insert(chained.end(), second.begin(), second.end());
    for (int all = 0; all < 2; all++) {
        TestRefusals(plain, all != 0);
        TestRefusals(chained, all != 0);
    }
    TestBudgetLeft(plain, expected, plainBytes);

    if (failures)
        printf("%d checks failed\n", failures);
    else
        printf("ok\n");
    return failures != 0;
}
