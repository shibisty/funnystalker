#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "objects/physics/PhysicsShellHolder.h"
#include "ai/components/damage_manager.h"
#include "EntityCondition.h"
// refs
class ENGINE_API CCameraBase;
class ENGINE_API C3DSound;
class ENGINE_API CMotionDef;
class ENGINE_API IKinematics;
class ENGINE_API CBoneInstance;
class CWeaponList;
class CPHMovementControl;
class CHudItem;

class XRGAMEPLAY_API CEntity : public CPhysicsShellHolder, public CDamageManager
{
    friend class CEntityCondition;

private:
    typedef CPhysicsShellHolder inherited;
    CEntityConditionSimple* m_entity_condition;

protected:
    //время через которое мертвое тело убирется с уровня
    ALife::_TIME_ID m_dwBodyRemoveTime;

protected:
    virtual CEntityConditionSimple* create_entity_condition(CEntityConditionSimple* ec);

public:
    IC float GetfHealth() const { return m_entity_condition->GetHealth(); }
    IC float SetfHealth(float value)
    {
        m_entity_condition->SetHealth(value);
        return value;
    }
    float m_fMorale;
    // Team params
    int id_Team;
    int id_Squad;
    int id_Group;

    virtual void ChangeTeam(int team, int squad, int group);

    struct SEntityState
    {
        u32 bJump : 1;
        u32 bCrouch : 1;
        u32 bFall : 1;
        u32 bSprint : 1;
        float fVelocity;
        float fAVelocity;
    };

    float m_fFood;

    // General
    CEntity();
    virtual ~CEntity();
    virtual IFactoryObject* _construct();
    virtual CEntity* cast_entity() { return this; }
public:
    // Core events
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();

    virtual void shedule_Update(u32 dt);

    bool IsFocused() const;
    bool IsMyCamera() const;

    //	virtual float			g_Health			()const	{ return GetfHealth();}
    /*	virtual*/ IC float GetMaxHealth() const { return m_entity_condition->max_health(); }
    /*	virtual*/ IC void SetMaxHealth(float v) { m_entity_condition->max_health() = v; }
    /*virtual*/ IC BOOL g_Alive() const { return GetfHealth() > 0; }
    virtual BOOL g_State(SEntityState&) const { return FALSE; }
    bool AlreadyDie() { return 0 != GetLevelDeathTime() ? true : false; }
    ALife::_TIME_ID GetGameDeathTime() const { return m_game_death_time; }
    u32 GetLevelDeathTime() const { return m_level_death_time; }
    virtual float CalcCondition(float hit);

    // if false - hits go through and dont hit
    virtual bool in_solid_state() { return true; }
    int g_Team() const { return id_Team; }
    int g_Squad() const { return id_Squad; }
    int g_Group() const { return id_Group; }
    // Health calculations
    virtual void Hit(SHit* pHDS);
    virtual void HitSignal(float P, Fvector& local_dir, IGameObject* who, s16 element) = 0;
    virtual void HitImpulse(float P, Fvector& vWorldDir, Fvector& vLocalDir) = 0;

    virtual void Die(IGameObject* who);
    //void KillEntity (IGameObject* who);
    void KillEntity(u16 whoID, bool bypass_actor_check = false);
    // net1182: сущность может отменить смерть (игрок в кооперативе встаёт на точке старта) - без класса актёра в
    // воронке смерти KillEntity
    virtual bool try_coop_respawn() { return false; }

    // Events
    virtual void OnEvent(NET_Packet& P, u16 type);

    virtual bool IsVisibleForHUD() { return !!g_Alive(); }
    virtual void g_fireParams(const CHudItem*, Fvector&, Fvector&){};
    virtual bool g_stateFire() { return true; }
    // time of entity death
    u32 m_level_death_time;
    ALife::_TIME_ID m_game_death_time;
    // net1238: событие death компонентам уже отдано. Не по AlreadyDie: KillEntity ставит время смерти до GE_DIE,
    // и к CEntity::Die оно уже есть - net1237 из-за этого не слал death ни разу
    bool m_death_dispatched{};

    void set_death_time();
    virtual void set_ready_to_save();

private:
    ALife::_OBJECT_ID m_killer_id;

public:
    IC u16 killer_id() const { return m_killer_id; };

public:
    virtual void on_before_change_team();
    virtual void on_after_change_team();

private:
    bool m_registered_member;
    // net118: КУДА объект был записан. Снимать его надо оттуда же, а не из
    // холдера по текущим team/squad/group: на клиенте эта тройка приезжает с
    // хоста и меняется напрямую, мимо ChangeTeam, - и снятие уходило в чужой
    // список, где объекта нет.
    int m_registered_team;
    int m_registered_squad;
    int m_registered_group;

private:
    void register_in_hierarchy();
    void unregister_from_hierarchy();
};
