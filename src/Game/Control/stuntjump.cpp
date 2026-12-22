#include <new>
#include "stuntjump.h"
#include "../Audio/AEPedSpeechAudioEntity.h"
#include "../Audio/PC/GameAudioEvents.h"
#include "../Audio/PC/GlobalSpeechContexts.h"
// ahead of Vehicle.h's handlingMgr.h: the original's file works out MIN_HORIZONTAL_ACCEL first (84b2b0)
#include "../Core/Camera.h"
#include "../Core/Stats.h"
#include "../Core/Timer.h"
#include "../Core/World.h"
#include "../Core/player.h"
#include "../Peds/PlayerPed.h"
#include "../Vehicles/Vehicle.h"
#include "replay.h"
#include "../Audio/AudioEngine.h"
#include "../FrontEnd/hud.h"
#include "../Text/messages.h"
#include "../Text/text.h"
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
// Test harness log of a stunt jump: 0 started, 1 in the air, 2 landed, 3 finished, 4 waiting in the start box.
void PortTestStuntJump(int stage, int jump, CVehicle *pVehicle, bool bHitReward);
#endif

int32 CStuntJumpManager::m_iNumCompleted;
int32 CStuntJumpManager::m_iNumJumps;
CStuntJumpManager::JumpState CStuntJumpManager::m_jumpState;
int32 CStuntJumpManager::m_iTimer;
bool CStuntJumpManager::m_bHitReward;
bool CStuntJumpManager::m_bActive;
CStuntJump *CStuntJumpManager::mp_Active;
CStuntJumpPool *CStuntJumpManager::mp_poolStuntJumps;

bool CBoundBox::IsPointWithin(const CVector &vecTest)
{
    if (vecTest.x >= m_vecMin.x && vecTest.y >= m_vecMin.y && vecTest.z >= m_vecMin.z && vecTest.x <= m_vecMax.x &&
        vecTest.y <= m_vecMax.y && vecTest.z <= m_vecMax.z)
    {
        return true;
    }

    return false;
}

// Equivalent: Only one encoding differs: the original stores new's result with mov [esp], eax (89 04 24), with no displacement, and this
// compiles to the four-byte 89 44 24 00. Android's form otherwise. CColStore::Initialise, CPools::Initialise and
// CQuadTreeNode::InitPool have the same store.
void CStuntJumpManager::Init()
{
    mp_poolStuntJumps = new CStuntJumpPool(NUM_STUNT_JUMPS, "Stunt Jumps");
    m_bActive = true;
}

void CStuntJumpManager::Shutdown()
{
    delete mp_poolStuntJumps;
    mp_poolStuntJumps = NULL;
}

void CStuntJumpManager::ShutdownForRestart()
{
    mp_poolStuntJumps->Empty();

    mp_Active = NULL;
    m_bHitReward = false;
    m_iTimer = 0;
    m_jumpState = JUMP_INACTIVE;
    m_iNumJumps = 0;
    m_iNumCompleted = 0;
}

void CStuntJumpManager::Update()
{
    if (mp_poolStuntJumps == NULL || CReplay::Mode == REPLAY_MODE_PLAYBACK)
        return;

    CPed *pPlayerPed = FindPlayerPed();
    CVehicle *pVehicle = pPlayerPed->m_pMyVehicle;
    CPlayerInfo *pPlayerInfo = &CWorld::Players[CWorld::PlayerInFocus];

    switch (m_jumpState)
    {
    case JUMP_INACTIVE:
    {
        if (!m_bActive)
            return;

        if (pPlayerInfo->PlayerState != CPlayerInfo::PLAYERSTATE_PLAYING)
            return;

        if (!pPlayerPed->m_nPedFlags.bInVehicle || pVehicle == NULL)
            return;

        if (pVehicle->GetVehicleAppearance() == APR_BOAT)
            return;

        if (pVehicle->pDriver != pPlayerPed)
            return;

        if (pVehicle->GetVehicleAppearance() == APR_PLANE || pVehicle->GetVehicleAppearance() == APR_HELI)
            return;

#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
        for (int32 i = 0; i < NUM_STUNT_JUMPS; i++)
        {
            if (!mp_poolStuntJumps->GetIsFree(i) &&
                mp_poolStuntJumps->GetSlot(i)->m_bbStart.IsPointWithin(pVehicle->GetPosition()))
                PortTestStuntJump(4, i, pVehicle, m_bHitReward);
        }
#endif
        if (pVehicle->m_nNoOfCollisionRecords != 0)
            return;

        float fCarSpeed = pVehicle->m_vecMoveSpeed.Magnitude() * TIMER_STEPS_PER_SECOND;

        if (fCarSpeed < STUNTJUMP_MIN_SPEED)
            return;

        for (int32 i = 0; i < NUM_STUNT_JUMPS; i++)
        {
            if (!mp_poolStuntJumps->GetIsFree(i))
            {
                CStuntJump *p_stuntJump = mp_poolStuntJumps->GetSlot(i);

                if (p_stuntJump->m_bbStart.IsPointWithin(pVehicle->GetPosition()))
                {
                    m_jumpState = JUMP_JUMPING;
                    mp_Active = p_stuntJump;
                    m_iTimer = 0;
                    m_bHitReward = false;

                    if (!p_stuntJump->m_bFound)
                    {
                        p_stuntJump->m_bFound = true;
                        CStats::IncrementStat(UNIQUE_JUMPS_FOUND, 1.0f);
                    }

                    CTimer::SetTimeScale(STUNTJUMP_TIME_SCALE);
                    TheCamera.SetCamPositionForFixedMode(mp_Active->m_vecCamera, CVector(0.0f, 0.0f, 0.0f));
                    TheCamera.TakeControl(pVehicle, CCam::MODE_FIXED, CCamera::TRANS_JUMP_CUT, 1);
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
                    PortTestStuntJump(0, i, pVehicle, m_bHitReward);
#endif
                }
            }
        }
        break;
    }
    case JUMP_JUMPING:
    {
        if (mp_Active == NULL)
        {
            m_jumpState = JUMP_INACTIVE;
            return;
        }

        bool bRestore = false;

        if (pVehicle->m_nNoOfCollisionRecords != 0 && m_iTimer >= STUNTJUMP_MIN_JUMP_TIME)
        {
            bRestore = true;
        }
        else
        {
            if (pPlayerInfo->PlayerState != CPlayerInfo::PLAYERSTATE_PLAYING)
                bRestore = true;

            if (!pPlayerPed->m_nPedFlags.bInVehicle)
                bRestore = true;

            if (pVehicle->GetStatus() == STATUS_WRECKED || pVehicle->m_nVehicleFlags.bIsDrowning ||
                pVehicle->m_nPhysicalFlags.bIsInWater)
                bRestore = true;

            if (mp_Active->m_bbEnd.IsPointWithin(pVehicle->GetPosition()))
                m_bHitReward = true;
        }

#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
        PortTestStuntJump(bRestore ? 2 : 1, mp_poolStuntJumps->GetJustIndex(mp_Active), pVehicle, m_bHitReward);
#endif
        if (bRestore)
        {
            m_jumpState = JUMP_LANDED;
            m_iTimer = 0;
        }

        Int32 OldTimer = m_iTimer;
        m_iTimer += CTimer::GetTimeElapsedInMilliseconds();

        if (m_iTimer > STUNTJUMP_PASSENGER_SPEECH_TIME && OldTimer <= STUNTJUMP_PASSENGER_SPEECH_TIME &&
            FindPlayerVehicle())
        {
            CPed *pPassenger = FindPlayerVehicle()->PickRandomPassenger();
            if (pPassenger)
                pPassenger->Say(CONTEXT_GLOBAL_CAR_JUMP, 0, 1.0f, false, false, false);
        }
        break;
    }
    case JUMP_LANDED:
    {
        m_iTimer += CTimer::GetTimeElapsedInMilliseconds();

        if (m_iTimer < STUNTJUMP_LANDED_TIME)
            return;

        CTimer::SetTimeScale(1.0f);
        TheCamera.RestoreWithJumpCut();
#if defined(PLATFORM_3DS) && defined(GTASA_3DS_TEST_HARNESS)
        PortTestStuntJump(3, mp_poolStuntJumps->GetJustIndex(mp_Active), pVehicle, m_bHitReward);
#endif

        if (m_bHitReward && !mp_Active->m_bPassed)
        {
            mp_Active->m_bPassed = true;
            m_iNumCompleted++;

            int32 iScore;
            CStats::IncrementStat(UNIQUE_JUMPS_DONE, 1.0f);

            if (m_iNumCompleted == m_iNumJumps)
                iScore = STUNTJUMP_ALL_DONE_REWARD;
            else
                iScore = mp_Active->m_iScore;

            pPlayerInfo->Score += iScore;

            AudioEngine.ReportFrontendAudioEvent(AUDIO_EVENT_FRONTEND_PART_MISSION_COMPLETE, 0.0f, 1.0f);

            char *pString;

            pString = TheText.Get("USJ");
            if (pString)
                CMessages::AddBigMessageQ(pString, STUNTJUMP_MESSAGE_TIME, BIG_MESSAGE_5);

            if (m_iNumCompleted == m_iNumJumps)
            {
                pString = TheText.Get("USJ_ALL");
                if (pString)
                    CHud::SetHelpMessage(pString, false, false, false);
            }

            pString = TheText.Get("REWARD");
            if (pString)
                CMessages::AddBigMessageWithNumber(pString, STUNTJUMP_REWARD_MESSAGE_TIME, BIG_MESSAGE_6, iScore, -1,
                                                   -1, -1, -1, -1);
        }

        m_jumpState = JUMP_INACTIVE;
        mp_Active = NULL;
        break;
    }
    }
}

void CStuntJumpManager::Render()
{
}

int32 CStuntJumpManager::AddOne(const CBoundBox &r_bbStart, const CBoundBox &r_bbEnd, const CVector &r_vecCamera,
                                int32 iScore)
{
    if (!mp_poolStuntJumps)
        return -1;

    CStuntJump *p_newStuntJump = mp_poolStuntJumps->New();

    if (!p_newStuntJump)
        return -1;

    p_newStuntJump->m_bbStart = r_bbStart;
    p_newStuntJump->m_bbEnd = r_bbEnd;
    p_newStuntJump->m_vecCamera = r_vecCamera;
    p_newStuntJump->m_iScore = iScore;
    p_newStuntJump->m_bPassed = false;
    p_newStuntJump->m_bFound = false;

    m_iNumJumps++;

    return mp_poolStuntJumps->GetJustIndex(p_newStuntJump);
}

void CStuntJumpManager::SetActive(bool bNewState)
{
    m_bActive = bNewState;
}
