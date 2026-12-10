#include "Directory.h"
#include "FileMgr.h"
#include "KeyGen.h"
#include <stdio.h>
#include <string.h>
#ifdef PLATFORM_3DS
// task-8.60: the port's failure report
void PortDiagFailure(const char *operation, const char *path, int error);
#endif

CDirectory::CDirectory()
{
    m_number = 0;
    m_size = 0;
    m_pDirInfo = NULL;
}

CDirectory::CDirectory(int32 size)
{
    m_size = size;
    m_number = 0;
    m_pDirInfo = new DirectoryInfo[size];
    m_bOwnBuffer = true;
}

CDirectory::~CDirectory()
{
    if (m_pDirInfo && m_bOwnBuffer)
        delete[] m_pDirInfo;
}

void CDirectory::Init(int32 size, void *pBuffer)
{
    m_number = 0;
    m_size = size;
    m_pDirInfo = (DirectoryInfo *)pBuffer;
    m_bOwnBuffer = false;
}

void CDirectory::AddItem(const CDirectory::DirectoryInfo &dirInfo)
{
    if (m_number < m_size)
        m_pDirInfo[m_number++] = dirInfo;
    else
        printf("Too many objects without modelinfo structures\n");
}

// A .dir/.img directory: a 4-byte tag, the entry count, then the entries
void CDirectory::ReadDirFile(const char *pFilename)
{
    s_native fid;
    DirectoryInfo info;

    fid = CFileMgr::OpenFile(pFilename, "rb");
    // task-8.60: no entries from an unopened file
    // - the count was read from nothing, then looped
    if (fid <= 0)
    {
#ifdef PLATFORM_3DS
        PortDiagFailure("directory read without open", pFilename, 0);
#endif
        return;
    }

    char tag[5] = "";  // #4452: the 4-byte tag and a terminator
    int32 numEntries;
    CFileMgr::Read(fid, tag, 4);
    CFileMgr::Read(fid, (char *)&numEntries, sizeof(numEntries));
    while (numEntries--)
    {
        CFileMgr::Read(fid, (char *)&info, sizeof(info));
        AddItem(info);
    }
    CFileMgr::CloseFile(fid);
}

bool CDirectory::WriteDirFile(const char *pFilename)
{
    s_native fid;
    int32 size;

    fid = CFileMgr::OpenFileForWriting(pFilename);
    size = CFileMgr::Write(fid, (char *)m_pDirInfo, sizeof(DirectoryInfo) * m_number);
    CFileMgr::CloseFile(fid);
    if (size == sizeof(DirectoryInfo) * m_number)
        return true;
    return false;
}

CDirectory::DirectoryInfo *CDirectory::FindItem(const char *pFilename)
{
    int32 i;
    for (i = 0; i < m_number; i++)
    {
        if (!_stricmp(m_pDirInfo[i].name, pFilename))
            return &m_pDirInfo[i];
    }
    return NULL;
}

bool CDirectory::FindItem(const char *pFilename, uint32 &posn, uint32 &size)
{
    DirectoryInfo *pDirInfo = FindItem(pFilename);
    if (pDirInfo)
    {
        size = pDirInfo->size;
        posn = pDirInfo->posn;
        return true;
    }
    return false;
}

bool CDirectory::FindItem(uint32 key, uint32 &posn, uint32 &size)
{
    int32 i;
    for (i = 0; i < m_number; i++)
    {
        uint32 key2 = CKeyGen::GetUppercaseKey(m_pDirInfo[i].name);
        if (key == key2)
        {
            size = m_pDirInfo[i].size;
            posn = m_pDirInfo[i].posn;
            return true;
        }
    }
    return false;
}
