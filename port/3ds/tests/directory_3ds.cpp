#include "Core/Directory.h"
#include "Core/FileMgr.h"
#include "Core/KeyGen.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

// Verify image directory loading fails cleanly when file never opens
namespace {

int failures;
// The file's bytes; opens fail when refused
std::vector<char> contents;
size_t position;
bool refuse;
int reads;
int closes;
std::string failure;

#define CHECK(condition) do { if (!(condition)) { printf("FAIL line %d: %s\n", __LINE__, #condition); failures++; } } while (0)

const s_native FILE_ID = 0x1234;

void Image(int entries)
{
    contents.assign(8 + entries * sizeof(CDirectory::DirectoryInfo), 0);
    memcpy(&contents[0], "VER2", 4);
    memcpy(&contents[4], &entries, 4);
    for (int i = 0; i < entries; i++) {
        CDirectory::DirectoryInfo info;
        memset(&info, 0, sizeof(info));
        info.posn = (uint32)(i * 10);
        info.size = (uint16)(i + 1);
        snprintf(info.name, sizeof(info.name), "entry%d.dff", i);
        memcpy(&contents[8 + i * sizeof(info)], &info, sizeof(info));
    }
    position = 0;
}

}  // namespace

void PortDiagFailure(const char *operation, const char *path, int)
{
    failure = std::string(operation) + " " + path;
}

s_native CFileMgr::OpenFile(const char *, const char *)
{
    position = 0;
    return refuse ? 0 : FILE_ID;
}

// As the port's: nothing from a null handle
int32 CFileMgr::Read(s_native id, char *pData, int32 size)
{
    reads++;
    if (id != FILE_ID)
        return 0;
    size_t count = contents.size() - position < (size_t)size ? contents.size() - position : (size_t)size;
    memcpy(pData, &contents[0] + position, count);
    position += count;
    return (int32)count;
}

// WriteDirFile's; not called here
s_native CFileMgr::OpenFileForWriting(const char *)
{
    return 0;
}

int32 CFileMgr::Write(s_native, char *, int32)
{
    return 0;
}

int32 CFileMgr::CloseFile(s_native)
{
    closes++;
    return 0;
}

uint32 CKeyGen::GetUppercaseKey(const char *)
{
    return 0;
}

int main()
{
    char buffer[8 * sizeof(CDirectory::DirectoryInfo)];
    CDirectory directory;
    uint32 posn = 0, size = 0;

    // Opened: every entry read, then closed
    Image(3);
    directory.Init(8, buffer);
    directory.ReadDirFile("MODELS\\PLAYER.IMG");
    CHECK(directory.FindItem("entry2.dff", posn, size) && posn == 20 && size == 3);
    CHECK(closes == 1 && failure.empty());

    // Refused: reported, nothing read, no entries
    refuse = true;
    reads = closes = 0;
    directory.Init(8, buffer);
    directory.ReadDirFile("MODELS\\PLAYER.IMG");
    CHECK(reads == 0 && closes == 0);
    CHECK(directory.IsEmpty());
    CHECK(failure == "directory read without open MODELS\\PLAYER.IMG");

    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
