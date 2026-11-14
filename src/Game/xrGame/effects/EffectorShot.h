// EffectorShot.h: interface for the CCameraShotEffector class.
//
//////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "CameraEffector.h"
#include "Engine/xrEngine/CameraManager.h"
class CEntityAlive; // net1211: без Actor.h
#include "items/weapons/CameraRecoil.h"

struct IWeapon; // net1209

class XRGAMEPLAY_API CWeaponShotEffector
{
protected:
    CameraRecoil m_cam_recoil;

    float m_angle_vert;
    float m_angle_horz;

    float m_prev_angle_vert;
    float m_prev_angle_horz;

    float m_delta_vert;
    float m_delta_horz;

    int m_shot_numer;
    bool m_shot_end;
    bool m_first_shot;
    //	float			m_first_shot_pos;

    bool m_actived;
    bool m_single_shot;

private:
    CRandom m_Random;
    s32 m_LastSeed;

public:
    CWeaponShotEffector();
    virtual ~CWeaponShotEffector(){};

    void Initialize(const CameraRecoil& cam_recoil);
    void Reset();

    IC bool IsActive() { return m_actived; }
    //		void	SetActive			(bool Active)		{			m_actived = Active;		}
    IC void StopShoting() { m_shot_end = true; }
    void Update();

    void SetRndSeed(s32 Seed);

    void Shot(IWeapon* weapon);
    void Shot2(float angle);

    void GetDeltaAngle(Fvector& angle);
    void GetLastDelta(Fvector& delta_angle);
    void ChangeHP(float* pitch, float* yaw);

protected:
    void Relax();
};

class XRGAMEPLAY_API CCameraShotEffector : public CWeaponShotEffector, public CEffectorCam
{
protected:
    CEntityAlive* m_pActor;

public:
    //-					CCameraShotEffector	(float max_angle, float relax_speed, float max_angle_horz, float
    //step_angle_horz,
    // float angle_frac);
    CCameraShotEffector(const CameraRecoil& cam_recoil);
    virtual ~CCameraShotEffector();

    virtual bool ProcessCam(SCamEffectorInfo& info);
    virtual void SetActor(CEntityAlive* pActor) { m_pActor = pActor; };
    virtual CCameraShotEffector* cast_effector_shot() { return this; }
    u16 m_WeaponID;
};
