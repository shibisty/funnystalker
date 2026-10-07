#pragma once
#include "PHSimpleCharacter.h"
#include "PHActorCharacterInline.h"
#include "ExtendedGeom.h"

#include <memory> // net248

class CPhysicShellHolder;
struct SPHCharacterRestrictor
{
    SPHCharacterRestrictor(ERestrictionType Ttype)
    {
        m_type = Ttype;
        m_character = NULL;
        m_restrictor = NULL;
        m_restrictor_transform = NULL;
        m_restrictor_radius = 0.1f;
    }
    ~SPHCharacterRestrictor() { Destroy(); };
    CPHCharacter* m_character;
    ERestrictionType m_type;

    dGeomID m_restrictor;
    dGeomID m_restrictor_transform;
    float m_restrictor_radius;
    void SetObjectContactCallback(ObjectContactCallbackFun* callback);
    void SetMaterial(u16 material);
    void Create(CPHCharacter* ch, dVector3 sizes);
    void Destroy(void);
    void SetPhysicsRefObject(IPhysicsShellHolder* ref_object);
    void SetRadius(float r);
};

template <ERestrictionType Ttype>
struct TPHCharacterRestrictor : public SPHCharacterRestrictor
{
    TPHCharacterRestrictor() : SPHCharacterRestrictor(Ttype) {}
    void Create(CPHCharacter* ch, dVector3 sizes)
    {
        dGeomUserDataSetObjectContactCallback(m_restrictor, RestrictorCallBack);
    }
    static void RestrictorCallBack(bool& do_colide, bool bo1, ph::Contact& contact, SGameMtl* material_1, SGameMtl* material_2)
    {
        dContact& c = ode_contact(contact); // net237: колбэк внутри xrPhysics - контакт ODE
        do_colide = false;
        dBodyID b1 = dGeomGetBody(c.geom.g1);
        dBodyID b2 = dGeomGetBody(c.geom.g2);
        if (!(b1 && b2))
            return;
        dxGeomUserData* ud1 = retrieveGeomUserData(c.geom.g1);
        dxGeomUserData* ud2 = retrieveGeomUserData(c.geom.g2);
        if (!(ud1 && ud2))
            return;

        CPHObject* o1 = NULL;
        if (ud1)
            o1 = ud1->ph_object;
        CPHObject* o2 = NULL;
        if (ud2)
            o2 = ud2->ph_object;
        if (!(o1 && o2))
            return;
        if (o1->CastType() != CPHObject::tpCharacter || o2->CastType() != CPHObject::tpCharacter)
            return;

        CPHCharacter* ch1 = static_cast<CPHCharacter*>(o1);
        CPHCharacter* ch2 = static_cast<CPHCharacter*>(o2);

        if (bo1)
        {
            ch1->ChooseRestrictionType(Ttype, c.geom.depth, ch2);
            do_colide = ch2->TouchRestrictor(Ttype);
        }
        else
        {
            ch2->ChooseRestrictionType(Ttype, c.geom.depth, ch1);
            do_colide = ch1->TouchRestrictor(Ttype);
        }
    }
};
using RESRICTORS_V = xr_vector<SPHCharacterRestrictor*>;
using RESTRICTOR_I = RESRICTORS_V::iterator;

// typedef SPHCharacterRestrictor*		RESRICTORS_V[2];
// typedef SPHCharacterRestrictor**	RESTRICTOR_I;
IC RESTRICTOR_I begin(RESRICTORS_V& v)
{
    // return v;
    return v.begin();
}

IC RESTRICTOR_I end(RESRICTORS_V& v)
{
    // return v+sizeof(RESRICTORS_V)/sizeof(SPHCharacterRestrictor*);
    return v.end();
}

struct SActorJoltMove; // net248: PHActorCharacter.cpp

class CPHActorCharacter : public CPHSimpleCharacter
{
    typedef CPHSimpleCharacter inherited;

    RESRICTORS_V m_restrictors;
    float m_speed_goal;
    bool b_single_game;
    // net248 (P4.1): движение на Jolt CharacterVirtual с правилами Source (ph_actor_move).
    // Тело ODE остаётся (предметы, НПС, лестницы, колбэки), но ведёт его капсула Jolt:
    // контакты ODE со статикой уровня - без отклика, толчки ODE (ящик, машина) -
    // поправкой положения. У лестницы, в зоне без гравитации - прежний персонаж ODE.
    std::unique_ptr<SActorJoltMove> m_jolt;
    bool m_apply_gravity{true};

public:
    typedef TPHCharacterRestrictor<rtStalker> stalker_restrictor;
    typedef TPHCharacterRestrictor<rtStalkerSmall> stalker_small_restrictor;
    typedef TPHCharacterRestrictor<rtMonsterMedium> medium_monster_restrictor;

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
    virtual void InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2);
    virtual void SetRestrictorRadius(ERestrictionType rtype, float r);
    virtual void ChooseRestrictionType(ERestrictionType my_type, float my_depth, CPHCharacter* ch);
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
    void ClearRestrictors();
    RESTRICTOR_I Restrictor(ERestrictionType rtype);

    // net248
    bool JoltWanted();
    bool JoltEnsure();
    void JoltEnter();
    void JoltLeave();
    void JoltTune(float step);
    void JoltDataUpdate();
    void JoltDiag(float step_ns);
};
