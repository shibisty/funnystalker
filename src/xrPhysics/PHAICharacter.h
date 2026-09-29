#pragma once
#include "PHSimpleCharacter.h"
#include <memory>
struct SAIJoltMove; // net279
class CPHAICharacter : public CPHSimpleCharacter
{
    typedef CPHSimpleCharacter inherited;

    bool m_forced_physics_control;
    u32 m_try_substeps{0}; // net278: замер
    bool m_in_try{false}; // net287: идёт TryPosition
    bool TryPositionImpl(Fvector pos, bool exact_state);

    // net279 (P4.2, doc/physics_plan.md §2.7): НПС на Jolt CharacterVirtual (ph_npc_move) - как
    // актёр: TryPosition и шаги под физикой двигают капсулу Jolt, тело ODE идёт за ней
    std::unique_ptr<SAIJoltMove> m_jolt;
    bool JoltWanted();
    bool JoltEnsure();
    void JoltEnter();
    void JoltLeave();
    void JoltTune(float step);
    void JoltDataUpdate();
    bool JoltTryPosition(const Fvector& pos);

public:
    CPHAICharacter();
    virtual ~CPHAICharacter();
    virtual void PhDataUpdate(dReal step);
    virtual EEnvironment CheckInvironment();
    virtual void SetPosition(const Fvector& pos);
    virtual void SetVelocity(Fvector vel);
    virtual void ApplyImpulse(const Fvector& dir, const dReal P);
    virtual void ApplyForce(const Fvector& force) { ApplyForce(force.x, force.y, force.z); }
    virtual void ApplyForce(const Fvector& dir, float force) { ApplyForce(dir.x * force, dir.y * force, dir.z * force); }
    virtual void ApplyForce(float x, float y, float z);
    virtual void SetApplyGravity(BOOL flag);
    virtual void Destroy(void);
    virtual void OnJoltWorldDestroy();
    virtual CPHAICharacter* CastAICharacter() { return this; }
    // virtual		void		SetPosition							(const Fvector &pos);
    // virtual		void		SetDesiredPosition					(const Fvector& pos)
    // {m_vDesiredPosition.set(pos)
    // ;}
    // virtual		void		GetDesiredPosition					(Fvector& dpos)
    // {dpos.set(m_vDesiredPosition)
    // ;}
    virtual void ValidateWalkOn();
    //	virtual		void		BringToDesired						(float time,float velocity,float force=1.f)
    //;
    virtual bool TryPosition(Fvector pos, bool exact_state);
    virtual void PhTune(dReal step); // net278: замер шагов под физикой
    virtual void Jump(const Fvector& jump_velocity);
    virtual void SetMaximumVelocity(dReal vel) { m_max_velocity = vel; }
    virtual void InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2);
    virtual void SetForcedPhysicsControl(bool v) { m_forced_physics_control = v; }
    virtual bool ForcedPhysicsControl() { return m_forced_physics_control; }
    virtual void Create(dVector3 sizes);

private:
    virtual void UpdateStaticDamage(dContact* c, SGameMtl* tri_material, bool bo1) {}
// virtual		EEnvironment CheckInvironment					();
#ifdef DEBUG
    virtual void OnRender();
#endif
};
