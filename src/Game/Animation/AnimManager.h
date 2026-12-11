// Partial: declarations are added as decompiled units need them.
#pragma once

#include <rwcore.h>
#include <rpworld.h>
#include "AnimBlendAssocGroup.h"
#include "AnimBlendHierarchy.h"
#include "AnimManagerData.h"
#include "../Core/dma.h"
#include "../Maths/Quaternion.h"
#include "../Maths/Vector.h"
#include "../Templates/LinkList.h"
#include <string.h>

class CAnimBlendAssociation;
class CAnimBlendHierarchy;
class CAnimBlendStaticAssociation;
struct RpClump;

// CAnimManager's tables. Real names unknown: Android has the literals
#define NUM_ANIMATIONS 2500  // real name unknown: ms_aAnimations, every loaded animation hierarchy
#define NUM_ANIM_BLOCKS 180  // real name unknown: ms_aAnimBlocks, one per animation file (ped.ifp and the .ifp blocks)
#define NUM_ANIM_ASSOC_DEFINITIONS 145  // real name unknown: ms_aAnimAssocDefinitions, animgrp.dat's groups
#define ANIM_NAME_LENGTH 24  // real name unknown: an .ifp file's block, animation and node names
#define ANIM_BLOCK_NAME_LENGTH 16  // real name unknown: CAnimBlock::m_name and a definition's block name
#define ANIM_GROUP_NAME_LENGTH 16  // real name unknown: a definition's group name
#define ANIM_UNCOMPRESSED_NAME_LENGTH 32  // real name unknown: LoadAnimFile's list of animations not to compress
#define ANIM_BLEND_OUT_MIN_DELTA 0.05f  // real name unknown: BlendAnimation's slowest fade-out of the other animations

// 0x20 bytes, the stride of CAnimManager::ms_aAnimBlocks
class CAnimBlock
{
public:
    char m_name[ANIM_BLOCK_NAME_LENGTH];
    bool m_loaded;
    int16 m_numRefs;
    int32 m_animIndex;
    int32 m_numAnims;
    AssocGroupId m_firstAssocGroup;
    // inline (AnimManager.h:40): the static initialiser of CAnimManager::ms_aAnimBlocks clears these two
    CAnimBlock()
    {
        m_name[0] = '\0';
        m_numRefs = 0;
    }
    // inline (AnimManager.h:54), from its inlined copies (CAnimManager::RegisterAnimBlock)
    void SetName(const char *pName) { strncpy(m_name, pName, ANIM_BLOCK_NAME_LENGTH); }
};

class CAnimManager
{
public:
    typedef struct
    {
        char NodeName[ANIM_NAME_LENGTH];
        int32 AnimFlags;
        int32 NFrames;
        int32 LoopStart;
        int32 LoopEnd;
        int32 BoneTag;
    } CIFFAnimData;
    typedef struct
    {
        QuaternionData quatRotation;
        float time;
    } CIFFRKey;
    typedef struct
    {
        QuaternionData quatRotation;
        CVector vecTranslation;
        float time;
    } CIFFRTKey;
    typedef struct
    {
        QuaternionData quatRotation;
        CVector vecTranslation;
        CVector vecScale;
        float time;
    } CIFFRTSKey;
    typedef struct
    {
        AnimationId id;
        uint32 defaultFlags;
    } AnimDescriptor;
    typedef struct
    {
        char pName[ANIM_GROUP_NAME_LENGTH];
        char pBlockName[ANIM_BLOCK_NAME_LENGTH];
        int32 associatedClumpId;
        int32 numReqAnims;
        const char **aReqAnims;
        CAnimManager::AnimDescriptor *aAnimDesc;
    } AnimAssocDefinition;
    static void Initialise();
    static void Shutdown();
    static void LoadAnimFiles();
    static int32 RegisterAnimBlock(const char *pName);
    static void LoadAnimFile(const char *pShortName);
    static void LoadAnimFile(RwStream *pStream, bool bLoadCompressed,
                             const char (*pLoadUncompressed)[ANIM_UNCOMPRESSED_NAME_LENGTH]);
    static void RemoveLastAnimFile();
    static void RemoveAnimBlock(int32 index);
    static CAnimManager::AnimAssocDefinition *AddAnimAssocDefinition(const char *pName, const char *pFile,
                                                                     uint32 modelId, uint32 numAnims,
                                                                     CAnimManager::AnimDescriptor *pAnimDescs);
    static void AddAnimToAssocDefinition(CAnimManager::AnimAssocDefinition *pDef, const char *pName);
    static void ReadAnimAssociationDefinitions();
    static int32 GetNumAnimAssocDefinitions() { return ms_numAnimAssocDefinitions; }
    static void CreateAnimAssocGroups();
    static CAnimBlendAssociation *CreateAnimAssociation(AssocGroupId groupId, AnimationId animId);
    static CAnimBlendStaticAssociation *GetAnimAssociation(AssocGroupId groupId, AnimationId animId);
    static CAnimBlendStaticAssociation *GetAnimAssociation(AssocGroupId groupId, const char *pName);
    static CAnimBlendAssociation *AddAnimation(RpClump *pClump, AssocGroupId groupId, AnimationId animId);
    static CAnimBlendAssociation *AddAnimation(RpClump *pClump, CAnimBlendHierarchy *pHier, int32 flags);
    static CAnimBlendAssociation *BlendAnimation(RpClump *pClump, AssocGroupId groupId, AnimationId animId,
                                                 float delta);
    static CAnimBlendAssociation *BlendAnimation(RpClump *pClump, CAnimBlendHierarchy *pHier, int32 flags, float delta);
    static const char *GetAnimGroupName(AssocGroupId groupId);
    static const char *GetAnimBlockName(AssocGroupId groupId);
    // task-8.66: resolve an association's animation name
    static const char *GetAnimName(AssocGroupId groupId, AnimationId animId)
    {
        if (groupId < 0 || groupId >= ANIM_NUM_ASSOCGROUPS || animId < 0)
            return NULL;
        const AnimAssocDefinition &definition = ms_aAnimAssocDefinitions[groupId];
        for (int32 i = 0; i < definition.numReqAnims; i++)
            if (definition.aAnimDesc[i].id == animId)
                return definition.aReqAnims[i];
        return NULL;
    }
    static CAnimBlendAssocGroup *GetAnimBlendAssoc(AssocGroupId groupId) { return &ms_aAnimAssocGroups[groupId]; }
    static void UncompressAnimation(CAnimBlendHierarchy *pAnim);
    static void RemoveFromUncompressedCache(CAnimBlendHierarchy *pAnim);
    static CAnimBlendHierarchy *GetAnimation(int32 iAnimationNum) { return &ms_aAnimations[iAnimationNum]; }
    static CAnimBlock *GetAnimationBlock(int32 index) { return &ms_aAnimBlocks[index]; }
    static CAnimBlock *GetAnimationBlock(const char *pName);
    static int32 GetAnimationBlockIndex(const char *pName);
    static AssocGroupId GetFirstAssocGroup(const char *pName);
    static CAnimBlendHierarchy *GetAnimation(const char *pName, const CAnimBlock *pAnimBlock);
    static CAnimBlendHierarchy *GetAnimation(uint32 hashKey, const CAnimBlock *pAnimBlock);
    static void AddAnimBlockRef(int32 index);
    static void RemoveAnimBlockRef(int32 index);
    static void RemoveAnimBlockRefWithoutDelete(int32 index);
    static int32 GetNumRefsToAnimBlock(int32 index);
    static CAnimBlock ms_aAnimBlocks[NUM_ANIM_BLOCKS];
protected:
    static CAnimManager::AnimAssocDefinition ms_aAnimAssocDefinitions[NUM_ANIM_ASSOC_DEFINITIONS];
public:
    static CAnimBlendHierarchy ms_aAnimations[NUM_ANIMATIONS];
protected:
    static CAnimBlendAssociation *AddAnimationAndSync(RpClump *pClump, CAnimBlendAssociation *pSyncAnim,
                                                      AssocGroupId groupId, AnimationId animId);
    static int32 ms_numAnimations;
    static int32 ms_numAnimBlocks;
    static CAnimBlendAssocGroup *ms_aAnimAssocGroups;
    static int32 ms_numAnimAssocDefinitions;
    static CLinkList<CAnimBlendHierarchy *> ms_animCache;
};

// AnimManagerData.cpp's table of the standard animations
extern CAnimManager::AnimDescriptor aStdAnimDescs[ANIM_STD_NUM];
