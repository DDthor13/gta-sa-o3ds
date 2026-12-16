// Partial: declarations are added as decompiled units need them.
#pragma once

#include <rwcore.h>

#include "../Core/dma.h"
#include "../Templates/Pool.h"

// 0xc bytes here (CPlayerSkin::GetSkinTexture): Android's has its database name and keepCPU after these
typedef struct
{
    RwTexDictionary *pTxd;
    int16 refCount;
    int16 parentId;
    uint32 m_hashKey;
} TxdDef;

// the texture dictionary slots (RESOURCE_ID_COL - RESOURCE_ID_TXD); Android's name, which its text marks as its own
// and not confirmed
#define TXDSTORE_SIZE 5000
// the "*" slots Initialise adds for GetSpecialTxdSlot. Real name unknown: Android has the literal
#define NUM_TXD_SPECIAL_SLOTS 4  // real name unknown

class CTxdStore
{
private:
    static CPool<TxdDef, TxdDef> *ms_pTxdPool;
public:
    static RwTexDictionary *ms_pStoredTxd;
private:
    static int32 ms_lastSlotFound;

public:
    static void Initialise();
    static void Shutdown();
    static void GameShutdown();
    static bool PluginAttach();
    static int32 AddTxdSlot(const char *pName);
    static void RemoveTxdSlot(int32 index);
    static bool IsValidSlot(int32 index) { return ms_pTxdPool->GetSlot(index) != NULL; }
    static RwTexDictionary *GetTxd(int32 index) { return ms_pTxdPool->GetSlot(index)->pTxd; }
    static void SetParentTxdSlot(int32 index, int32 parent) { ms_pTxdPool->GetSlot(index)->parentId = parent; }
    static int32 GetParentTxdSlot(int32 index) { return ms_pTxdPool->GetSlot(index)->parentId; }
#ifdef PLATFORM_3DS
    static uint32 GetTxdHashKey(int32 index) { return ms_pTxdPool->GetSlot(index)->m_hashKey; }
#endif
    static int32 FindTxdSlot(const char *pName);
    static int32 FindTxdSlotFromHashKey(const int32 hashKey);
    static void Create(int32 index);
    static bool LoadTxd(int32 index, const char *pFilename);
    static bool LoadTxd(int32 index, RwStream *pStream);
    static bool StartLoadTxd(int32 index, RwStream *pStream);
    static bool FinishLoadTxd(int32 index, RwStream *pStream);
#ifdef PLATFORM_3DS
    // Load dictionary across frames; ContinueLoadTxdParts returns 1 done, 0 pending, -1 failed.
    static bool StartLoadTxdParts(int32 index, RwStream *pStream);
    static int32 ContinueLoadTxdParts(int32 index, RwStream *pStream, uint32 deadlineUs);
#endif
    static void RemoveTxd(int32 index);
    static void SetCurrentTxd(int32 index);
    static void PushCurrentTxd();
    static void PopCurrentTxd();
    static void AddRef(int32 index);
    static void RemoveRef(int32 index);
    static void RemoveRefWithoutDelete(int32 index);
    static int32 GetNumRefs(int32 index);
    static int32 GetSpecialTxdSlot(int32 index);
    static RwTexture *TxdStoreFindCB(const char *pTexname);
    // ours (#5711, #5712): a given-up TXD's stand-in (MissingAssets.h)
    static void CreateStandIn(int32 index);

private:
    static void SetTxdParent(RwTexDictionary *pTxd, RwTexDictionary *pParent);
    static RwTexDictionary *GetTxdParent(RwTexDictionary *pTxd);
    static void SetupTxdParent(int32 index);
};
