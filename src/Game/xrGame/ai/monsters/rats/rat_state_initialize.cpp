#include "pch_script.h"
#include "ai/monsters/rats/ai_rat.h"
#include "ai/ai_monsters_misc.h"
#include "Game/xrAICore/Navigation/game_level_cross_table.h"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "ai/monsters/rats/ai_rat_space.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
#include "ai/movement/detail_path_manager.h"
#include "ai/memory/memory_manager.h"
#include "ai/memory/enemy_manager.h"
#include "ai/memory/item_manager.h"
#include "ai/memory/memory_space.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "ai/movement/movement_manager.h"
#include "ai/sound/sound_player.h"
#include "ai/monsters/rats/ai_rat_impl.h"
#include "ai/ai_space.h"

void CAI_Rat::init_state_under_fire()
{
    if (!switch_if_enemy() && get_if_dw_time() && m_tLastSound.dwTime >= m_dwLastUpdateTime)
    {
        Fvector tTemp;
        tTemp.setHP(-movement().m_body.current.yaw, -movement().m_body.current.pitch);
        tTemp.normalize_safe();
        tTemp.mul(m_fUnderFireDistance);
        m_tSpawnPosition.add(Position(), tTemp);
    }
    m_tGoalDir = m_tSpawnPosition;
}

void CAI_Rat::init_free_recoil()
{
    m_dwLostRecoilTime = Device.dwTimeGlobal;
    m_tRecoilPosition = m_tLastSound.tSavedPosition;
    if (!switch_if_enemy() && !switch_if_time())
    {
        Fvector tTemp;
        tTemp.setHP(-movement().m_body.current.yaw, -movement().m_body.current.pitch);
        tTemp.normalize_safe();
        tTemp.mul(m_fUnderFireDistance);
        m_tSpawnPosition.add(Position(), tTemp);
    }
}

void CAI_Rat::init_free_active()
{
    if (bfCheckIfGoalChanged())
    {
        if (Position().distance_to(m_home_position) > m_fMaxHomeRadius)
            m_fSpeed = m_fSafeSpeed = m_fMaxSpeed;
        vfChooseNewSpeed();
    }
}
