#ifndef _EFFECTOR_BOBBING_H
#define _EFFECTOR_BOBBING_H
#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "CameraEffector.h"
#include "Engine/xrEngine/CameraManager.h"

// net461: покачивание в ритм шагов (фаза - CStepManager::step_phase актёра, та же шкала, что звук шагов);
// последнее значение - для худа (player_hud::update): оружие качается в том же ритме
struct ActorStepBob
{
    float y{}, x{}, roll{}, kick{}; // м, м, рад, рад (уже с затуханием)
};
extern ActorStepBob g_actor_step_bob;
extern XRGAMEPLAY_DATA int g_cam_bob; // 1 - по шагам, 0 - прежнее по времени
extern XRGAMEPLAY_DATA float g_cam_bob_height, g_cam_bob_roll, g_cam_bob_kick, g_hud_bob, g_cam_bob_smooth;

class XRGAMEPLAY_API CEffectorBobbing : public CEffectorCam
{
    float fTime;
    float fYAmplitude;
    float fSpeed;

    u32 dwMState;
    float fReminderFactor;
    bool is_limping;
    bool m_bZoomMode;

    float m_fAmplitudeRun;
    float m_fAmplitudeWalk;
    float m_fAmplitudeLimp;

    float m_fSpeedRun;
    float m_fSpeedWalk;
    float m_fSpeedLimp;

public:
    CEffectorBobbing();
    virtual ~CEffectorBobbing();
    virtual bool ProcessCam(SCamEffectorInfo& info);
    void SetState(u32 st, bool limping, bool ZoomMode);
};

#endif //_EFFECTOR_BOBBING_H
