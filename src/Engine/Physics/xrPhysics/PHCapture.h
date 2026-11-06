#pragma once

#include "PHUpdateObject.h"
// net742: было через PHIsland.h (ODE) - dReal, ph::Contact, CBoneInstance
#include "PHOdeTypes.h" // net743: было ODE
#include "PhysicsCommon.h"
#include "PhysicsContact.h"
#include "Core/xrCore/Animation/Bone.hpp"

#include "IPHCapture.h"
#include "jolt/JoltWorld.h" // net282
class IPhysicsShellHolder;
class CPHCharacter;
class CPhysicsElement;
struct NearestToPointCallback;
class CPHCapture : public CPHUpdateObject, public IPHCapture
{
public:
    CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, NearestToPointCallback* cb /*=0*/);
    CPHCapture(CPHCharacter* a_character, IPhysicsShellHolder* a_taget_object, u16 a_taget_elemrnt);
    virtual ~CPHCapture();

    bool Failed() { return e_state == cstFree; }
    void Release();
    void RemoveConnection(IPhysicsShellHolder* O);
    IPhysicsShellHolder* CapturedObject() override // net282
    {
        return e_state == cstPulling || e_state == cstCaptured ? m_taget_object : nullptr;
    }

protected:
    CPHCharacter* m_character;
    CPhysicsElement* m_taget_element;
    IPhysicsShellHolder* m_taget_object;
    Fvector m_capture_pos;
    float m_back_force;
    float m_pull_force;
    float m_capture_force;
    float m_capture_distance;
    float m_pull_distance;
    u32 m_capture_time;
    u32 m_time_start;
    CBoneInstance* m_capture_bone;
    // bool				b_failed;
    bool b_collide;
    bool b_disabled;
    bool b_character_feedback;
    // net282 (P5): захват тела Jolt - кинематический шар у кости захвата и сустав ball к телу
    // цели (у ODE - тело и ball + AMotor в своём острове)
    bool m_jolt{false};
    ph::BodyId m_jolt_anchor;
    ph::JointId m_jolt_joint;
    void JoltCapture(const Fvector& capture_bone_position);
    void JoltCapturedUpdate();
    void JoltRelease();

private:
    enum
    {
        cstPulling,
        cstCaptured,
        cstReleased,
        cstFree,
        cstFailed
    } e_state;

    void PullingUpdate();
    void CapturedUpdate();
    void ReleasedUpdate();
    void ReleaseInCallBack();
    void Init();

    void Deactivate();
    bool Invalid();
    static void object_contactCallbackFun(
        bool& do_colide, bool bo1, ph::Contact& c, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/);

    ///////////CPHObject/////////////////////////////
    virtual void PhDataUpdate(dReal step);
    virtual void PhTune(dReal step);
    virtual void NetRelcase(CPhysicsShell* s);
};
