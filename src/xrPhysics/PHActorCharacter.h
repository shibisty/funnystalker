#pragma once
#include "PHSimpleCharacter.h"
#include "PHActorCharacterInline.h"
#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)

#include <memory> // net248

class CPhysicShellHolder;
// net742 (P9.4c): рестрикторы актёра (цилиндры ODE вокруг тела - кто кого толкает, малый/большой сталкер,
// монстр) удалены: персонажи на Jolt толкают друг друга прокси Jolt (net308)

struct SActorJoltMove; // net248: PHActorCharacter.cpp

class CPHActorCharacter : public CPHSimpleCharacter
{
    typedef CPHSimpleCharacter inherited;

    float m_speed_goal;
    bool b_single_game;
    // net248 (P4.1): движение на Jolt CharacterVirtual с правилами Source (ph_actor_move).
    // Тело ODE остаётся (предметы, НПС, лестницы, колбэки), но ведёт его капсула Jolt:
    // контакты ODE со статикой уровня - без отклика, толчки ODE (ящик, машина) -
    // поправкой положения. У лестницы, в зоне без гравитации - прежний персонаж ODE.
    std::unique_ptr<SActorJoltMove> m_jolt;
    bool m_apply_gravity{true};

public:
    virtual CPHActorCharacter* CastActorCharacter() { return this; }
    virtual void SetObjectContactCallback(ObjectContactCallbackFun* callback);
    virtual void SetMaterial(u16 material);
    virtual void Create(dVector3 sizes);
    virtual void Destroy(void);
    virtual void SetPhysicsRefObject(IPhysicsShellHolder* ref_object);
    virtual void SetAcceleration(Fvector accel);
    virtual void Disable();
    virtual void Jump(const Fvector& jump_velocity);
    virtual void SetRestrictorRadius(ERestrictionType /*rtype*/, float /*r*/) {} // net742: рестрикторов нет
    virtual void ChooseRestrictionType(ERestrictionType /*my_type*/, float /*my_depth*/, CPHCharacter* /*ch*/) {}
    CPHActorCharacter(bool single_game);
    virtual ~CPHActorCharacter(void);

    // net248: движение на Jolt
    virtual void PhDataUpdate(dReal step);
    virtual EEnvironment CheckInvironment();
    virtual void SetVelocity(Fvector vel);
    virtual void SetPosition(const Fvector& pos);
    virtual void IPosition(Fvector& pos);
    virtual void ApplyImpulse(const Fvector& dir, const dReal P);
    using inherited::ApplyForce;
    virtual void ApplyForce(float x, float y, float z);
    using inherited::SetBox;
    virtual void SetBox(const dVector3& sizes);
    virtual void SetApplyGravity(BOOL flag);
    virtual void OnJoltWorldDestroy();
    virtual bool JoltMove();
    int TryBoxJolt(const Fvector& sizes, bool keep_top = false) override; // net303, net375
    float HeadCut() const override; // net657
    float CamSmooth() const override; // net676

private:
    virtual void ValidateWalkOn();
    bool CanJump();
    virtual void update_last_material();
    virtual void PhTune(dReal step);

private:
    // net248
    bool JoltWanted();
    bool JoltEnsure();
    void JoltEnter();
    void JoltLeave();
    void JoltTune(float step);
    void JoltDataUpdate();
    void JoltDiag(float step_ns);
};
