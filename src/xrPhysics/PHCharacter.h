#pragma once

#include "PHObject.h"
#include "PHInterpolation.h"
#include "PHSynchronize.h"
#include "Include/xrEngine/alife_space.h"
#include "PHDisabling.h"

#include "Include/xrEngine/IPhysicsShell.h"
#include "IPHCharacter.h" // net240: то, что видит игра

class IPhysicsShellHolder;
class IClimableObject;
class CGameObject;
class ICollisionDamageInfo;
class CElevatorState;
class CPHActorCharacter;
class CPHAICharacter;
namespace ALife
{
enum EHitType : u32;
}
// net240: EEnvironment - в IPHCharacter.h

class CPHCharacter :
    public CPHObject,
    public CPHSynchronize,
    public CPHDisablingTranslational,
    public IPhysicsElement,
    public IPHCharacter // net240: последней базой - CPHObject по-прежнему в начале объекта
#if 0//def DEBUG
    ,public pureRender
#endif
{
public:
    u64 m_creation_step;
    // net240: b_exist - в IPHCharacter

protected:
    ////////////////////////// dynamic

    CPHInterpolation m_body_interpolation;
    dBodyID m_body;
    IPhysicsShellHolder* m_phys_ref_object;

    // net324 (P8, §2.12 п. 5): персонаж без тела ODE. При мире Jolt (кроме ключа -ph_char_ode)
    // тела, геометрий и пространства ODE у персонажа нет: движение - CharacterVirtual, положение,
    // скорость, сила, «включён» - поля m_jbody, данные геометрии для прокси Jolt и колбэков -
    // отдельная m_jdata. Всё тело читается и пишется только через Body*() ниже
    bool m_no_ode{false};
    struct SJoltBody
    {
        Fvector pos{0.f, 0.f, 0.f};
        Fvector vel{0.f, 0.f, 0.f};
        Fvector force{0.f, 0.f, 0.f};
        bool enabled{false};
        bool gravity{true};
    } m_jbody;

public:
    bool NoOde() const { return m_no_ode; }
    const Fvector& BodyPos() const
    {
        return m_no_ode ? m_jbody.pos : *reinterpret_cast<const Fvector*>(dBodyGetPosition(m_body));
    }
    void SetBodyPos(const Fvector& p)
    {
        if (m_no_ode)
            m_jbody.pos = p;
        else
            dBodySetPosition(m_body, p.x, p.y, p.z);
    }
    const Fvector& BodyVel() const
    {
        return m_no_ode ? m_jbody.vel : *reinterpret_cast<const Fvector*>(dBodyGetLinearVel(m_body));
    }
    void SetBodyVel(const Fvector& v)
    {
        if (m_no_ode)
            m_jbody.vel = v;
        else
            dBodySetLinearVel(m_body, v.x, v.y, v.z);
    }
    const Fvector& BodyForce() const
    {
        return m_no_ode ? m_jbody.force : *reinterpret_cast<const Fvector*>(dBodyGetForce(m_body));
    }
    void SetBodyForce(const Fvector& f)
    {
        if (m_no_ode)
            m_jbody.force = f;
        else
            dBodySetForce(m_body, f.x, f.y, f.z);
    }
    bool BodyEnabled() const { return m_no_ode ? m_jbody.enabled : !!dBodyIsEnabled(m_body); }
    void BodyEnable(bool on)
    {
        if (m_no_ode)
            m_jbody.enabled = on;
        else if (on)
            dBodyEnable(m_body);
        else
            dBodyDisable(m_body);
    }
    bool BodyGravity() const { return m_no_ode ? m_jbody.gravity : !!dBodyGetGravityMode(m_body); }
    void SetBodyGravity(bool on)
    {
        if (m_no_ode)
            m_jbody.gravity = on;
        else
            dBodySetGravityMode(m_body, on);
    }
    // тело ODE стоит прямо, без вращения и момента (у тела Jolt-персонажа вращения нет)
    void BodyResetRotation();

protected:

    dReal m_mass;
    bool was_enabled_before_freeze;

    /////////////////////////////////////////////////////////////////////////////
    /////////////////////////////////////////////////////////////////////////////
    ///////////////////////////////////////////////////////////////////
    u16* p_lastMaterialIDX;
    u16 lastMaterialIDX;
    u16 injuriousMaterialIDX;
    ///////////////////////////////////////////////////////////////////////////
    dVector3 m_safe_velocity;
    dVector3 m_safe_position;
    dReal m_mean_y;

public:
private:
#ifdef DEBUG
    virtual IPhysicsShellHolder* ref_object() { return PhysicsRefObject(); }
#endif

protected:
    ERestrictionType m_new_restriction_type;
    ERestrictionType m_restriction_type;
    bool b_actor_movable;

    bool b_in_touch_resrtrictor;
    float m_current_object_radius;

public:
    virtual ECastType CastType() { return CPHObject::tpCharacter; }
    virtual CPHActorCharacter* CastActorCharacter() { return NULL; }
    virtual CPHAICharacter* CastAICharacter() { return NULL; }
    ERestrictionType RestrictionType() { return m_restriction_type; }
    void SetNewRestrictionType(ERestrictionType rt) { m_new_restriction_type = rt; }
    void SetRestrictionType(ERestrictionType rt) { m_new_restriction_type = m_restriction_type = rt; }
    void SetObjectRadius(float R) { m_current_object_radius = R; }
    float ObjectRadius() { return m_current_object_radius; }
    virtual void ChooseRestrictionType(ERestrictionType my_type, float my_depth, CPHCharacter* ch) {}
    void ChooseRestrictionType(ERestrictionType my_type, float my_depth, IPHCharacter* ch) final
    {
        ChooseRestrictionType(my_type, my_depth, static_cast<CPHCharacter*>(ch));
    }
    const IPhysicsElement* physics_element() const final { return this; }
    void BeginVirtualMove() final; // net240
    void EndVirtualMove() final;

private:
    SPHNetState m_virtual_move_state; // net240: состояние до VirtualMoveTo
    ObjectContactCallbackFun* m_virtual_move_saved_callback{};

public:
    virtual bool UpdateRestrictionType(CPHCharacter* ach) = 0;
    bool UpdateRestrictionType(IPHCharacter* ach) final { return UpdateRestrictionType(static_cast<CPHCharacter*>(ach)); }
    virtual void FreezeContent();
    virtual void UnFreezeContent();
    virtual dBodyID get_body() { return m_body; }
    virtual void fix_body_rotation();
    virtual dSpaceID dSpace() = 0;
    virtual void get_body_position(Fvector& p);
    virtual void Disable();
    virtual void ReEnable() { ; }
    virtual void Enable(); //!!
    virtual void SwitchOFFInitContact() = 0;
    virtual void SwitchInInitContact() = 0;
    virtual bool IsEnabled() = 0;
    bool ActorMovable() { return b_actor_movable; }
    void SetActorMovable(bool v) { b_actor_movable = v; }
    virtual const ICollisionDamageInfo* CollisionDamageInfo() const = 0;
    virtual ICollisionDamageInfo* CollisionDamageInfo() = 0;
    virtual void Reinit() = 0;
    void SetPLastMaterialIDX(u16* p) { p_lastMaterialIDX = p; }
    const u16& LastMaterialIDX() const { return *p_lastMaterialIDX; }
    u16 InjuriousMaterialIDX() const { return injuriousMaterialIDX; }
    virtual void SetHitType(ALife::EHitType type) = 0;
    virtual bool TouchRestrictor(ERestrictionType rttype) = 0;
    virtual void SetElevator(IClimableObject* climable){};
    virtual void SetMaterial(u16 material) = 0;
    virtual void SetMaximumVelocity(dReal /**vel**/) {} //!!
    virtual dReal GetMaximumVelocity() { return 0; }
    virtual void SetJupmUpVelocity(dReal /**velocity**/) {} //!!
    virtual void IPosition(Fvector& /**pos**/) {}
    virtual u16 ContactBone() { return 0; }
    virtual void DeathPosition(Fvector& /**deathPos**/) {}
    virtual void ApplyImpulse(const Fvector& /**dir**/, const dReal /**P**/) {}
    virtual void ApplyForce(const Fvector& force) = 0;
    virtual void ApplyForce(const Fvector& dir, float force) = 0;
    virtual void ApplyForce(float x, float y, float z) = 0;
    virtual void AddControlVel(const Fvector& vel) = 0;
    virtual void Jump(const Fvector& jump_velocity) = 0;
    virtual bool JumpState() = 0;
    virtual EEnvironment CheckInvironment() = 0;
    virtual bool ContactWas() = 0;
    virtual void GroundNormal(Fvector& norm) = 0;
    virtual void Create(dVector3 /**sizes**/) = 0;
    virtual void Destroy(void) = 0;
    virtual void SetBox(const dVector3& sizes) = 0;
    // net240: для игры - Fvector (IPHCharacter); внутри - прежние dVector3
    void Create(const Fvector& sizes) final
    {
        dVector3 v = {sizes.x, sizes.y, sizes.z, 0.f};
        Create(v);
    }
    void SetBox(const Fvector& sizes) final
    {
        const dVector3 v = {sizes.x, sizes.y, sizes.z, 0.f};
        SetBox(v);
    }
    virtual void SetAcceleration(Fvector accel) = 0;
    virtual void SetForcedPhysicsControl(bool v) {}
    virtual bool ForcedPhysicsControl() { return false; }
    virtual void SetCamDir(const Fvector& cam_dir) = 0;
    virtual const Fvector& CamDir() const = 0;
    virtual Fvector GetAcceleration() = 0;
    virtual void SetPosition(const Fvector& pos) = 0;
    virtual void SetApplyGravity(BOOL flag) { SetBodyGravity(!!flag); }
    virtual void SetObjectContactCallbackData(void* callback) = 0;
    virtual void SetObjectContactCallback(ObjectContactCallbackFun* callback) = 0;
    virtual void SetWheelContactCallback(ObjectContactCallbackFun* callback) = 0;
    virtual void SetStaticContactCallBack(ContactCallbackFun* calback) = 0;
    virtual ObjectContactCallbackFun* ObjectContactCallBack() { return NULL; }
    virtual void GetVelocity(Fvector& vvel) const = 0;
    virtual void GetSavedVelocity(Fvector& vvel);
    virtual void GetSmothedVelocity(Fvector& vvel) = 0;
    virtual void SetVelocity(Fvector vel) = 0;
    virtual void SetAirControlFactor(float factor) = 0;
    virtual void GetPosition(Fvector& vpos) = 0;
    virtual void GetBodyPosition(Fvector& vpos) = 0;
    virtual const Fvector& BodyPosition() const = 0;
    virtual void GetFootCenter(Fvector& vpos) { vpos.set(BodyPos()); }
    virtual void SetMas(dReal mass) = 0;
    virtual void SetCollisionDamageFactor(float f) = 0;
    virtual float Mass() = 0;
    virtual void SetPhysicsRefObject(IPhysicsShellHolder* ref_object) = 0;
    virtual void SetNonInteractive(bool v) = 0;
    virtual void SetRestrictorRadius(ERestrictionType rtype, float r){};
    virtual IPhysicsShellHolder* PhysicsRefObject() { return m_phys_ref_object; }
    // AICharacter
    virtual void GetDesiredPosition(Fvector& /**dpos**/) {}
    virtual void SetDesiredPosition(const Fvector& /**pos**/) {}
    virtual void BringToDesired(float /**time**/, float /**velocity**/, float force = 1.f) {}
    virtual bool TryPosition(Fvector /**pos**/, bool) { return false; }
    virtual bool TouchBorder() { return false; }
    virtual void getForce(Fvector& force);
    virtual void setForce(const Fvector& force);
    virtual float FootRadius() = 0;
    virtual void get_State(SPHNetState& state);
    virtual void set_State(const SPHNetState& state);
    virtual void cv2obj_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) { ; }
    virtual void cv2bone_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) { ; }
    virtual const Fvector& ControlAccel() const = 0;
    virtual float& FrictionFactor() = 0;
    virtual void CutVelocity(float l_limit, float a_limit);
    virtual u16 get_elements_number() { return 1; };
    virtual CPHSynchronize* get_element_sync(u16 element)
    {
        VERIFY(element == 0);
        return static_cast<CPHSynchronize*>(this);
    };
    virtual CElevatorState* ElevatorState() = 0;

public:
    virtual void Freeze() = 0; //{ Freeze();		}
    virtual void UnFreeze() = 0; //{ UnFreeze();	}
    virtual void step(float dt) = 0; //{ step( dt ); }
    virtual void collision_disable() = 0; //{ collision_disable(); }
    virtual void collision_enable() = 0; //{ collision_enable(); }
protected:
    virtual const Fmatrix& XFORM() const;
    virtual void get_LinearVel(Fvector& velocity) const;
    virtual void get_AngularVel(Fvector& velocity) const;
    virtual u16 numberOfGeoms() const { return 0; }
    virtual const IPhysicsGeometry* geometry(u16 i) const { return 0; }
    virtual const Fvector& mass_Center() const;

    virtual void get_xform(Fmatrix& form) const { form.set(XFORM()); }
    virtual bool collide_fluids() const { return true; }
public:
    virtual void update_last_material() = 0;
    virtual void NetRelcase(IPhysicsShellHolder* O){};

public:
    CPHCharacter(void);
    virtual ~CPHCharacter(void);

public:
    // Капсула игрока - в общую группу игроков (см. CPHCollideValidator):
    // игроки проходят друг сквозь друга, всё остальное сталкивается как прежде.
    virtual void RegisterToPlayersGroup() = 0;
};

XRPHYSICS_API void virtual_move_collide_callback(
    bool& do_collide, bool bo1, ph::Contact& c, SGameMtl* material_1, SGameMtl* material_2);
// net240: create_ai_character / create_actor_character - в IPHCharacter.h (IPHCharacter*)
