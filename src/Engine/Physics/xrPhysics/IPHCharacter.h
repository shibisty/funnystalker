#pragma once
// net240 (P1.6, doc/physics_plan.md §2.5): персонаж физики для игры - без типов ODE.
// Это то, что зовёт CPHMovementControl, лестница и монстры; реализация ODE -
// CPHCharacter (PHCharacter.h, внутри xrPhysics), для Jolt будет CharacterVirtual.
// Список методов - ровно те, что игра зовёт (замер 26.09), с прежними сигнатурами;
// dReal заменён на float (ODE собран с dSINGLE - тот же тип), размеры - Fvector.
#include "Engine/Physics/xrPhysics/PhysicsCommon.h" // ERestrictionType, ObjectContactCallbackFun, ContactCallbackFun
#include "Core/xrCore/_vector3d.h"

class IPhysicsShellHolder;
class IPhysicsElement;
class IClimableObject;
class ICollisionDamageInfo;
class CElevatorState;
class CPHActorCharacter;
class CPHAICharacter;
namespace ALife
{
enum EHitType : u32;
}
enum EEnvironment
{
    peOnGround,
    peAtWall,
    peInAir
};

class XR_NOVTABLE IPHCharacter
{
public:
    bool b_exist{}; // создан (Create) и не разрушен (Destroy)

    virtual CPHActorCharacter* CastActorCharacter() = 0;
    virtual CPHAICharacter* CastAICharacter() = 0;
    virtual const IPhysicsElement* physics_element() const = 0; // тело персонажа как элемент физики

    // ограничители (restrictors) и радиус
    virtual void SetRestrictionType(ERestrictionType rt) = 0;
    virtual void SetObjectRadius(float R) = 0;
    virtual bool UpdateRestrictionType(IPHCharacter* ach) = 0;
    virtual void ChooseRestrictionType(ERestrictionType my_type, float my_depth, IPHCharacter* ch) = 0;
    virtual void SetRestrictorRadius(ERestrictionType rtype, float r) = 0;
    virtual bool ActorMovable() = 0;
    virtual void SetActorMovable(bool v) = 0;

    // жизнь тела
    virtual void Create(const Fvector& sizes) = 0; // было dVector3
    virtual void Destroy() = 0;
    virtual void SetBox(const Fvector& sizes) = 0; // было const dVector3&
    virtual void Reinit() = 0;
    virtual void Disable() = 0;
    virtual void Enable() = 0;
    virtual bool IsEnabled() = 0;
    virtual void Freeze() = 0;
    virtual void UnFreeze() = 0;
    virtual void step(float dt) = 0;
    virtual void collision_disable() = 0;
    virtual void collision_enable() = 0;
    virtual void fix_body_rotation() = 0;
    virtual void RegisterToPlayersGroup() = 0;
    virtual void NetRelcase(IPhysicsShellHolder* O) = 0;
    // CPHMovementControl::VirtualMoveTo: пробный ход без гравитации и начальных контактов,
    // затем - прежнее состояние тела и колбэк (было прямо в игре, на SPHNetState и CPHObject)
    virtual void BeginVirtualMove() = 0;
    virtual void EndVirtualMove() = 0;
    // net303 (P4.2): смена размера (присел - встал) на Jolt: 1 - капсула нового размера помещается
    // (статика, тела и персонажи Jolt) и уже стоит, 0 - упирается, прежняя осталась; -1 - персонаж
    // не на Jolt (проверка - ODE, ActivateBoxDynamic)
    // net375: keep_top - в воздухе (прыжок с приседом, как в CS2): верх капсулы на месте, ноги
    // сдвигаются на разницу высот (присел - вверх, встал - вниз); камера догоняет плавно
    virtual int TryBoxJolt(const Fvector& sizes, bool keep_top = false) { return -1; }
    // net657: на сколько капсула ниже обычной из-за касания головой (проём, люк под перекрытием) - камеру опустить
    // на столько же, иначе глаз выше капсулы - в перемычке (чёрный кадр)
    virtual float HeadCut() const { return 0.f; }
    // net676: замер камеры - сдвиг сглаживания ступеньки и приседа в воздухе (уже в IPosition), м
    virtual float CamSmooth() const { return 0.f; }

    // материал и урон
    virtual void SetPLastMaterialIDX(u16* p) = 0;
    virtual const u16& LastMaterialIDX() const = 0;
    virtual u16 InjuriousMaterialIDX() const = 0;
    virtual void update_last_material() = 0;
    virtual void SetMaterial(u16 material) = 0;
    virtual void SetHitType(ALife::EHitType type) = 0;
    virtual const ICollisionDamageInfo* CollisionDamageInfo() const = 0;
    virtual ICollisionDamageInfo* CollisionDamageInfo() = 0;
    virtual void SetCollisionDamageFactor(float f) = 0;
    virtual void SetElevator(IClimableObject* climable) = 0;
    virtual CElevatorState* ElevatorState() = 0;

    // движение
    virtual void SetMaximumVelocity(float vel) = 0;
    virtual float GetMaximumVelocity() = 0;
    virtual void SetJupmUpVelocity(float velocity) = 0;
    virtual void SetAirControlFactor(float factor) = 0;
    virtual void SetAcceleration(Fvector accel) = 0;
    virtual Fvector GetAcceleration() = 0;
    virtual const Fvector& ControlAccel() const = 0;
    virtual float& FrictionFactor() = 0;
    virtual void SetForcedPhysicsControl(bool v) = 0;
    virtual bool ForcedPhysicsControl() = 0;
    virtual void SetCamDir(const Fvector& cam_dir) = 0;
    virtual void SetApplyGravity(BOOL flag) = 0;
    virtual void ApplyImpulse(const Fvector& dir, const float P) = 0;
    virtual void ApplyForce(const Fvector& force) = 0;
    virtual void ApplyForce(const Fvector& dir, float force) = 0;
    virtual void ApplyForce(float x, float y, float z) = 0;
    virtual void setForce(const Fvector& force) = 0;
    virtual void Jump(const Fvector& jump_velocity) = 0;
    virtual bool JumpState() = 0;
    virtual EEnvironment CheckInvironment() = 0;
    virtual bool ContactWas() = 0;
    virtual void GroundNormal(Fvector& norm) = 0;
    virtual u16 ContactBone() = 0;

    // положение и скорость
    virtual void SetPosition(const Fvector& pos) = 0;
    virtual void GetPosition(Fvector& vpos) = 0;
    virtual void IPosition(Fvector& pos) = 0;
    virtual void GetBodyPosition(Fvector& vpos) = 0;
    virtual const Fvector& BodyPosition() const = 0;
    virtual void get_body_position(Fvector& p) = 0;
    virtual void GetFootCenter(Fvector& vpos) = 0;
    virtual void DeathPosition(Fvector& deathPos) = 0;
    virtual void GetDesiredPosition(Fvector& dpos) = 0;
    virtual bool TryPosition(Fvector pos, bool) = 0;
    virtual void GetVelocity(Fvector& vvel) const = 0;
    virtual void GetSavedVelocity(Fvector& vvel) = 0;
    virtual void GetSmothedVelocity(Fvector& vvel) = 0;
    virtual void SetVelocity(Fvector vel) = 0;
    virtual float FootRadius() = 0;

    // масса, объект, колбэки контактов
    virtual void SetMas(float mass) = 0;
    virtual float Mass() = 0;
    virtual void SetPhysicsRefObject(IPhysicsShellHolder* ref_object) = 0;
    virtual IPhysicsShellHolder* PhysicsRefObject() = 0;
    virtual void SetNonInteractive(bool v) = 0;
    virtual void SetObjectContactCallback(ObjectContactCallbackFun* callback) = 0;
    virtual void SetWheelContactCallback(ObjectContactCallbackFun* callback) = 0;
    virtual ObjectContactCallbackFun* ObjectContactCallBack() = 0;

    // net248: персонаж движется капсулой Jolt CharacterVirtual по правилам Source (актёр,
    // ph_actor_move 1) - игра снимает свои ограничения прыжка (банни-хоп во всех режимах)
    virtual bool JoltMove() { return false; }

    virtual ~IPHCharacter() = default; // игра удаляет персонажа через интерфейс (xr_delete)
};

XRPHYSICS_API IPHCharacter* create_ai_character();
XRPHYSICS_API IPHCharacter* create_actor_character(bool single_game);
