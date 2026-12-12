#include "FileMgr.h"
#include <rwcore.h>
#include <direct.h>
#include <stdio.h>
#include <string.h>

// InitUserDirectories, the PC's own, which isn't on Android
#include "../win/osw.h"
#ifdef PLATFORM_3DS
#include "colcache_3ds.h"
// task-5.14: the port's failure report
void PortDiagFailure(const char *operation, const char *path, int error);
// task-6.91: large card reads for read-only files
#include "startup_3ds.h"
#endif

// The ports' handles (#4849): the FILE pointer shifted right a bit. The original's callers test a handle for failure
// with `<= 0` (LoadDecisionMaker, text.cpp, fxLoad, the bank loader...) or for success with `> 0`, which holds for any
// pointer below 2 GB, where PC's heap is. On 32-bit Linux a FILE can be above it (one from a thread's malloc arena),
// so the bare pointer is a negative s_native and a file that opened is taken as missing: every decision maker came
// out empty, so the player's group never answered the leader getting into a car. A FILE is at least 4-byte aligned,
// so the shift loses nothing, and any pointer becomes a positive number (NULL stays 0)
#define FILE_HANDLE(fp) ((s_native)((u_native)(fp) >> 1))
#define HANDLE_FILE(id) ((FILE *)((u_native)(id) << 1))

#ifdef PLATFORM_3DS
// task-5.14: use of a handle that did not open
// - the PC code reads some handles unchecked
// - reported with the last name that failed
static char gUnopenedName[96];

static bool PortUnopened(s_native id, const char *operation)
{
    if (id)
        return false;
    PortDiagFailure(operation, gUnopenedName[0] ? gUnopenedName : "unknown", 0);
    return true;
}
#endif

// Android defines ms_dualLayer and ms_layerStart after the two names: the .bss has them after the names, which with the
// precompiled header means defined ahead of them (b71b60, b71b64)
uint32 CFileMgr::ms_layerStart;
int32 CFileMgr::ms_dualLayer;
char CFileMgr::ms_rootDirName[FILEMGR_DIR_NAME_SIZE];
char CFileMgr::ms_dirName[FILEMGR_DIR_NAME_SIZE];

// (fix) PC built these folder names with strcpy and strcat, which ran past the buffers into the names after them when the
// user's folder, or the game's with a folder name appended, was longer (FILEMGR_DIR_NAME_SIZE). Here every copy is
// bounded: a name that doesn't fit is cut, and the chdir to it fails as a missing folder's does
static void AppendDirName(char *pDest, const char *pName)
{
    strncat(pDest, pName, FILEMGR_DIR_NAME_SIZE - strlen(pDest) - 1);
}

static void CopyDirName(char *pDest, const char *pName)
{
    strncpy(pDest, pName, FILEMGR_DIR_NAME_SIZE - 1);
    pDest[FILEMGR_DIR_NAME_SIZE - 1] = '\0';
}

void CFileMgr::Initialise()
{
    if (!getcwd(ms_rootDirName, FILEMGR_DIR_NAME_SIZE))
        ms_rootDirName[0] = '\0';
    AppendDirName(ms_rootDirName, "\\");
}

void CFileMgr::ChangeDir(const char *pDirName)
{
    if (*pDirName == '\\')
    {
        CopyDirName(ms_dirName, ms_rootDirName);
        pDirName++;
    }

    if (*pDirName != '\0')
    {
        AppendDirName(ms_dirName, pDirName);
        if (pDirName[strlen(pDirName) - 1] != '\\')
            AppendDirName(ms_dirName, "\\");
    }

    chdir(ms_dirName);
}

void CFileMgr::SetDir(const char *pDirName)
{
    CopyDirName(ms_dirName, ms_rootDirName);
    if (*pDirName != '\0')
    {
        AppendDirName(ms_dirName, pDirName);
        if (pDirName[strlen(pDirName) - 1] != '\\')
            AppendDirName(ms_dirName, "\\");
    }

    chdir(ms_dirName);
}

// (fix) PC didn't say whether the chdir worked. When the user's folder is missing and can't be made (a documents folder
// that isn't there or can't be written; on the ports a user folder whose parent isn't writable, or $GTASA_USER_DIR on
// a drive that isn't mounted), the current folder stayed the one before, the game's own (#4427, roA), and the files
// its callers write by their bare names went there: gta_sa.set, stats.html, replay.rep and the gallery's photos were
// written into the game's data folder, and a cancelled user-tracks scan deleted that folder's sa-ufiles.dat and
// sa-utrax.dat. A read-only data folder (a Linux package, Flatpak, AppImage, Program Files without virtualization)
// failed them all. The writers now check this and write nothing; the folder is still current when it's true
bool CFileMgr::SetDirMyDocuments()
{
    CopyDirName(ms_dirName, InitUserDirectories());
    return chdir(ms_dirName) == 0;
}

int32 CFileMgr::LoadFile(const char *pFilename, uint8 *pBuffer, int32 bufferSize, const char *pReadString)
{
    FILE *fp = fopen(pFilename, pReadString);
    if (fp == NULL)
        return -1;

    int32 total = 0;
    int32 numRead;
    do
    {
        numRead = (int32)fread(&pBuffer[total], 1, FILEMGR_READ_CHUNK_SIZE, fp);
        if (numRead < 0)
            return -1;
#ifdef PLATFORM_3DS
        // task-6.47: the collision cache's data hash
        PortColCacheHashRead(&pBuffer[total], numRead);
#endif
        total += numRead;
    } while (numRead == FILEMGR_READ_CHUNK_SIZE);

    pBuffer[total] = 0;
    fclose(fp);
    return total;
}

s_native CFileMgr::OpenFile(const char *pFilename, const char *pReadString)
{
#ifdef PLATFORM_3DS
    // task-5.14: keep a name that failed
    FILE *fp = fopen(pFilename, pReadString);
    if (!fp)
        snprintf(gUnopenedName, sizeof(gUnopenedName), "%s", pFilename ? pFilename : "");
    // task-6.91: binary reads in 32 KiB card reads
    // - lines and small records read 1 KiB a call
    if (fp && pReadString[0] == 'r' && strchr(pReadString, 'b') && !strchr(pReadString, '+'))
        PortReadBuffered(fp);
    return FILE_HANDLE(fp);
#else
    return FILE_HANDLE(fopen(pFilename, pReadString));
#endif
}

s_native CFileMgr::OpenFileForWriting(const char *pFilename)
{
    return OpenFile(pFilename, "wb");
}

s_native CFileMgr::OpenFileForAppending(const char *pFilename)
{
    return OpenFile(pFilename, "a");
}

int32 CFileMgr::Read(s_native id, char *pData, int32 size)
{
#ifdef PLATFORM_3DS
    // task-5.14
    if (PortUnopened(id, "file read without open"))
        return 0;
    // task-6.47: the collision cache's data hash
    int32 numRead = (int32)fread(pData, 1, size, HANDLE_FILE(id));
    if (numRead > 0)
        PortColCacheHashRead(pData, numRead);
    return numRead;
#else
    return (int32)fread(pData, 1, size, HANDLE_FILE(id));
#endif
}

int32 CFileMgr::Write(s_native id, char *pData, int32 size)
{
#ifdef PLATFORM_3DS
    // task-5.14
    if (PortUnopened(id, "file write without open"))
        return 0;
#endif
    return (int32)fwrite(pData, 1, size, HANDLE_FILE(id));
}

bool CFileMgr::Seek(s_native id, int32 offset, int32 origin)
{
#ifdef PLATFORM_3DS
    // task-5.14: true is failure, as fseek
    if (PortUnopened(id, "file seek without open"))
        return true;
    // task-6.91: relative seeks made absolute
    // - newlib's relative seek drops the read buffer
    // - gta_sa.set's controls skip 8 bytes per entry
    FILE *fp = HANDLE_FILE(id);
    if (origin == SEEK_CUR) {
        long position = ftell(fp);
        if (position >= 0)
            return fseek(fp, position + offset, SEEK_SET);
    }
    return fseek(fp, offset, origin);
#else
    return fseek(HANDLE_FILE(id), offset, origin);
#endif
}

bool CFileMgr::ReadLine(s_native id, char *pLine, int32 maxLen)
{
#ifdef PLATFORM_3DS
    // task-5.14
    if (PortUnopened(id, "file read without open"))
        return false;
    // task-6.47: the collision cache's data hash
    if (!fgets(pLine, maxLen, HANDLE_FILE(id)))
        return false;
    PortColCacheHashRead(pLine, strlen(pLine));
    return true;
#else
    return fgets(pLine, maxLen, HANDLE_FILE(id));
#endif
}

int32 CFileMgr::CloseFile(s_native id)
{
#ifdef PLATFORM_3DS
    // task-5.14: nothing to close
    if (!id)
        return EOF;
    // task-6.91: the buffer outlives the close
    int32 result = fclose(HANDLE_FILE(id));
    PortReadBufferedEnd(HANDLE_FILE(id));
    return result;
#else
    return fclose(HANDLE_FILE(id));
#endif
}

int32 CFileMgr::GetTotalSize(s_native id)
{
#ifdef PLATFORM_3DS
    // task-5.14
    if (PortUnopened(id, "file size without open"))
        return 0;
#endif
    int32 pos = RwOsGetFileInterface()->rwftell(HANDLE_FILE(id));
    RwOsGetFileInterface()->rwfseek(HANDLE_FILE(id), 0, SEEK_END);
    int32 size = RwOsGetFileInterface()->rwftell(HANDLE_FILE(id));
    RwOsGetFileInterface()->rwfseek(HANDLE_FILE(id), pos, SEEK_SET);
    return size;
}

int32 CFileMgr::Tell(s_native id)
{
#ifdef PLATFORM_3DS
    // task-5.14
    if (PortUnopened(id, "file tell without open"))
        return -1;
#endif
    return RwOsGetFileInterface()->rwftell(HANDLE_FILE(id));
}

void CFileMgr::InitCdSystem()
{
}

void CFileMgr::InitCd()
{
}

int CFileMgr::GetErrorReadWrite(s_native FileHandle)
{
#ifdef PLATFORM_3DS
    // task-5.14: an unopened handle is an error
    if (!FileHandle)
        return 1;
#endif
    return ferror(HANDLE_FILE(FileHandle));
}

int32 CFileMgr::GetCdError()
{
    return 0;
}

const char *CFileMgr::GetCdErrorString(int32 err)
{
    return NULL;
}

bool CFileMgr::GetCdFile(const char *pFilename, uint32 &posn, uint32 &size)
{
    return false;
}

int32 CFileMgr::ReadCd(uint32 sector, char *pData, uint32 size)
{
    return 0;
}

bool CFileMgr::SyncCd()
{
    return false;
}
