#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#ifndef CHARACTER_PHYSICS_SUPPORT
#define CHARACTER_PHYSICS_SUPPORT

#include "alife_space.h"
#include "objects/physics/PHSkeleton.h"
#include "objects/base/entity_alive.h"
#include "physics/PHSoundPlayer.h"
#include "objects/physics/PHDestroyable.h"
#include "character_hit_animations.h"
#include "death_anims.h"
#include "character_shell_control.h"
#include "animation_utils.h"
class CPhysicsShell;
class CPHMovementControl;
class CIKLimbsController;
class interactive_motion;
class interactive_animation;
class physics_shell_animated;
class CODEGeom;
class CPhysicsElement;
class activating_character_delay;

class XRGAMEPLAY_API CCharacterPhysicsSupport : public CPHSkeleton, public CPHDestroyable
{
public:
    enum EType
    {
        etActor,
        etStalker,
        etBitting
    };

    enum EState
    {
        esDead,
        esAlive,
        esRemoved
    };

private:
    EType m_eType;
    EState m_eState{ esAlive };
    Flags8 m_flags;
    enum Fags
    {
        fl_death_anim_on = 1 << 0,
        fl_skeleton_in_shell = 1 << 1,
        fl_specific_bonce_demager = 1 << 2,
        fl_block_hit = 1 << 3,
        fl_use_hit_anims = 1 << 4
    };

    struct animation_movement_state
    {
        bool active;
        bool character_exist;
        void init()
        {
            active = false;
            character_exist = false;
        }
        animation_movement_state() { init(); }
    } anim_mov_state;

    CEntityAlive& m_EntityAlife;
    Fmatrix& mXFORM;
    CPhysicsShell*& m_pPhysicsShell;
    CPhysicsShell* m_physics_skeleton{};
    CPHMovementControl* m_PhysicMovementControl;
    CPHSoundPlayer m_ph_sound_player;
    CIKLimbsController* m_ik_controller{};
    ICollisionHitCallback* m_collision_hit_callback{};
    character_hit_animation_controller m_hit_animations;
    death_anims m_death_anims;
    float m_BonceDamageFactor{1.0f};
    interactive_motion* m_interactive_motion{};
    character_shell_control m_character_shell_control;
    interactive_animation* m_interactive_animation{};
    physics_shell_animated* m_physics_shell_animated{};
    activating_character_delay* m_collision_activating_delay{};
    xr_vector<CODEGeom*> m_weapon_geoms;
    xr_vector<anim_bone_fix*> m_weapon_bone_fixes;
    CPhysicsElement* m_weapon_attach_bone{};
    CPhysicsShellHolder* m_active_item_obj{};
    SHit m_sv_hit;
    u32 m_hit_valide_time{ u32(-1) };
    // net287: смертельный хит - когда (Device.dwTimeGlobal). Хиты того же выстрела (дробь)
    // после него не проходят (fl_block_hit), следующие - проходят сразу, без 2 с блокировки
    u32 m_kill_time{ u32(-1) };
    // net287: замер отклика рэгдолла на удар (одинаково для ODE и Jolt): скорость центра масс
    // и самой быстрой кости через 0.1-2 с, смещение и подъём - [ph] ragdoll response
    struct ragdoll_probe
    {
        bool on{ false };
        u32 start{ 0 };
        u32 hits{ 0 };
        float impulse{ 0.f };
        float mass{ 0.f };
        Fvector com0{};
        float y_max{ 0.f };
        u8 next{ 0 };
        string32 kind{};
        float v_com[5]{};
        float v_max[5]{};
        float dy[5]{}; // net288: высота центра масс от начала
    } m_probe;
    // net291: сбит с ног
    struct knock_state
    {
        bool active{ false };
        bool starting{ false }; // идёт CreateShell для падения (без оружия в кисти)
        bool remote_flag{ false }; // марионетка: хост держит сталкера в рэгдолле
        bool had_ik{ false };
        bool dropped{ false }; // net295: оружие уже выбито
        u16 anim_root{ 0 };
        u32 start{ 0 };
        u32 calm_since{ 0 };
        u32 processing0{ 1 }; // net292: счётчик обработки объекта до падения
        u32 window_start{ 0 };
        float window_dv{ 0.f };
        u32 hits{ 0 };
        SHit hit[8];
        Fmatrix xform0{};
        // net298: колбэки костей до падения (позвоночник сталкера, голова кабана и кровососа,
        // контролёр) - CreateShell их снимает, после подъёма - обратно как были
        struct saved_callback
        {
            BoneCallback cb{};
            void* param{};
            BOOL overwrite{};
            u32 type{};
        };
        xr_vector<saved_callback> callbacks;
    } m_knock;
    struct offmesh_state // net314
    {
        bool active{ false };
        u32 start{ 0 };
        float dy0{ 0.f }; // высота над плоскостью сетки при подъёме
        Fvector pos0{};
    } m_offmesh;
    // высота над плоскостью вершины сетки ИИ под pos (вершина - от нынешней объекта); false - нет сетки
    bool ai_mesh_offset(const Fvector& pos, float& dy, bool& inside) const;
    struct getup_bone
    {
        CCharacterPhysicsSupport* owner{};
        u16 id{};
    };
    struct getup_blend
    {
        bool active{ false };
        u32 start{ 0 };
        xr_vector<Fmatrix> pose; // поза рэгдолла в пространстве модели после подъёма
        xr_vector<Fmatrix> pure; // чистая анимация кости в этом кадре
        xr_vector<getup_bone> params;
    } m_getup;
    bool knock_accumulate(const SHit& H);
    bool knock_allowed(bool from_remote);
    void knock_start(bool from_remote);
    void knock_after_hit(const SHit& H); // net296
    void knock_try_drop(); // net295
    void knock_update();
    void knock_getup();
    void knock_to_dead();
    void getup_update();
    void getup_bone_blend(CBoneInstance& B, u16 id);
    static void GetupBoneCallback(CBoneInstance* B);
    void probe_hit(pcstr kind, float impulse);
    void probe_update();
    void probe_report();
    u32 m_physics_shell_animated_time_destroy{ u32(-1) };

public:
    EType Type() { return m_eType; }
private:
    EState STate() { return m_eState; }
    void SetState(EState astate) { m_eState = astate; }
    IC bool isDead() { return m_eState == esDead; }
    IC bool isAlive() { return !m_pPhysicsShell; }
protected:
    virtual void SpawnInitPhysics(CSE_Abstract* D);
    virtual CPhysicsShellHolder* PPhysicsShellHolder() { return m_EntityAlife.PhysicsShellHolder(); }
    virtual bool CanRemoveObject();

public:
    IC CPHMovementControl* movement() { return m_PhysicMovementControl; }
    IC const CPHMovementControl* movement() const { return m_PhysicMovementControl; }
    IC CPHSoundPlayer* ph_sound_player() { return &m_ph_sound_player; }
    IC CIKLimbsController* ik_controller() { return m_ik_controller; }
    bool is_interactive_motion();
    bool can_drop_active_weapon();
    void SetRemoved();
    bool IsRemoved() { return m_eState == esRemoved; }
    bool IsSpecificDamager() { return !!m_flags.test(fl_specific_bonce_demager); }
    float BonceDamageFactor() { return m_BonceDamageFactor; }
    void set_movement_position(const Fvector& pos);
    void ForceTransform(const Fmatrix& m);
    void set_use_hit_anims(bool v) { m_flags.set(fl_use_hit_anims, (BOOL)v); }
    // net290 (P3.6, сбит с ног - замер): удар по живому - импульс, скорость на массу персонажа,
    // вид удара и источник; сводка раз в 30 с - [ph] knock
    void knock_measure(pcstr source, ALife::EHitType type, float impulse, const IGameObject* who);
    // net291 (P3.6 «сбит с ног»): живой сталкер в рэгдолле - ИИ стоит, поза - физика; встаёт,
    // когда тело успокоилось. Решает хост; марионетка идёт за флагом из обновления сталкера
    bool knocked() const { return m_knock.active; }
    // net314: встал вне сетки ИИ (уступ, крыша, ящик) - путь ИИ ставит позицию на сетку, это был
    // телепорт вниз. Пока не дошёл до сетки (или 6 с) - шаги физики к пути: сходит с уступа и падает.
    // knock_off_mesh_update - из move_along_path: true - ещё вне сетки
    bool knock_off_mesh() const { return m_offmesh.active; }
    bool knock_off_mesh_update();
    void knock_remote(bool knocked); // флаг хоста у марионетки (net_Import)
    //////////////////base hierarchi methods///////////////////////////////////////////////////
    void CreateCharacterSafe();
    void CreateCharacter();
    bool CollisionCorrectObjPos();

    void in_UpdateCL();
    void in_shedule_Update(u32 DT);
    void in_NetSpawn(CSE_Abstract* e);
    void in_NetDestroy();
    void destroy_imotion();
    void in_NetRelcase(IGameObject* O);
    void in_Init();
    void in_Load(LPCSTR section);
    void in_Hit(SHit& H, bool is_killing = false);
    void in_NetSave(NET_Packet& P);
    void in_ChangeVisual();
    void in_Die();
    void on_create_anim_mov_ctrl();
    void on_destroy_anim_mov_ctrl();
    void PHGetLinearVell(Fvector& velocity);
    ICollisionHitCallback* get_collision_hit_callback();
    void set_collision_hit_callback(ICollisionHitCallback* cc);
    void run_interactive(CBlend* B);
    void update_interactive_anims();
    IC physics_shell_animated* animation_collision() { return m_physics_shell_animated; }
    IC const physics_shell_animated* animation_collision() const { return m_physics_shell_animated; }
    void create_animation_collision();
    void destroy_animation_collision();
    u16 PHGetSyncItemsNumber();
    CPHSynchronize* PHGetSyncItem(u16 item);

private:
    void update_animation_collision();

public:
    //		void							on_active_weapon_shell_activate();
    bool has_shell_collision_place(const CPhysicsShellHolder* obj) const;
    virtual void on_child_shell_activate(CPhysicsShellHolder* obj);
    /////////////////////////////////////////////////////////////////
    CCharacterPhysicsSupport& operator=(CCharacterPhysicsSupport& /**asup**/)
        = delete;
    CCharacterPhysicsSupport(EType atype, CEntityAlive* aentity);
    virtual ~CCharacterPhysicsSupport();

private:
    void CreateSkeleton(CPhysicsShell*& pShell);

    void ActivateShell(IGameObject* who);
    void CreateShell(IGameObject* who, Fvector& dp, Fvector& velocity);
    void AddActiveWeaponCollision();
    void RemoveActiveWeaponCollision();
    void bone_chain_disable(u16 bone, u16 r_bone, IKinematics& K);
    void bone_fix_clear();
    void EndActivateFreeShell(
        IGameObject* who, const Fvector& inital_entity_position, const Fvector& dp, const Fvector& velocity);
    void KillHit(SHit& H);
    static void DeathAnimCallback(CBlend* B);
    void CreateIKController();
    void DestroyIKController();
    bool CollisionCorrectObjPos(const Fvector& start_from, bool character_create = false);

    void FlyTo(const Fvector& disp);
    IC void UpdateDeathAnims();
    IC bool DoCharacterShellCollide();
    void UpdateCollisionActivatingDellay();
    void SpawnCharacterCreate();
};
#endif // CHARACTER_PHYSICS_SUPPORT
