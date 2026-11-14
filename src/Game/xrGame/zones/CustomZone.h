#pragma once
#include "objects/base/zone_api.h" // net1217
#include "zone_component.h" // net1239: gameplay::zone_data

#include "space_restrictor.h"
#include "Engine/xrEngine/Feel_Touch.h"
#include "objects/physics/PHDestroyable.h" // net1335: CPHDestroyableNotificator (gravi - разрыв тел)

class CActor;
class CLAItem;
class CArtefact;
class CParticlesObject;
class CZoneEffector;

#define SMALL_OBJECT_RADIUS 0.6f

//информация о объекте, находящемся в зоне
struct SZoneObjectInfo
{
    SZoneObjectInfo() : f_time_affected(Device.fTimeGlobal)
    {
    }
    CGameObject* object{};
    bool small_object{};
    bool nonalive_object{};
    //игнорирование объекта в зоне
    bool zone_ignore{};
    //присоединенные партиклы
    xr_vector<CParticlesObject*> particles_vector;
    //время прибывания в зоне
    u32 dw_time_in_zone{};
    float f_time_affected;
    bool got_hit{}; // net1302 (bp_expect): зона ударила этот объект
    bool expect_reported{}; // net1302: «без удара» уже записано
    bool saw_blowout{}; // net1303: объект был в зоне во время выброса
    bool affected{}; // net1305: удар зоны (AffectObjects) прошёл при объекте

    bool operator==(const CGameObject* O) const { return object == O; }
};

class CObjectAnimator; // net1316
class ameba_physics; // net1317
struct gravi_state; // net1335
struct zone_visual_anims; // net1336

class CCustomZone : public CSpaceRestrictor, public Feel::Touch, public IZone, public ICampfire, // net1217; net1327: ICampfire
    public CPHDestroyableNotificator // net1335: вихрь gravi сообщает о разорванном теле
{
    typedef CSpaceRestrictor inherited;

public:
    CSpaceRestrictor& zone_restrictor() override { return *this; } // net1217
    // net1296 (G4.22): поведение зоны - данные, а не класс. mosquito - бывший CMosquitoBald (жарка, кислота, «мёртвая»,
    // костёр), radioactive - бывший CRadioactiveZone; plain - базовое (и все зоны со своим классом). Ключ `zone_kind`
    // секции / `zone.kind` блюпринта, по умолчанию - класс конфига (zone_kinds.cpp)
    enum class zone_kind : u8
    {
        plain,
        mosquito,
        radioactive,
        hairs, // net1306: бывший CHairsZone (жгучий пух, ржавые волосы) - просыпается от скорости, бьёт по горизонтали
        ameba, // net1317: бывший CAmebaZone - в выбросе тормозит живых (max_velocity_in_zone), бьёт всех внутри
        gravi, // net1335: бывший CMincer («трамплин», «воронка», «мясорубка») - тянет к центру, вихрь рвёт неживое
    };
    float m_min_speed_to_react{}; // net1306 (hairs): min_speed_to_react

    // net1327 (G4.36): костёр - бывший CZoneCampfire: включается/гасится скриптом (bind_campfire) с разгоранием
    // за 3 с, огонь - GPU-частицы DG, погас в дождь - пар. Ключ `campfire` секции, по умолчанию - класс Z_CAMPF
    bool m_campfire{};
    CParticlesObject* m_pEnablingParticles{};
    CParticlesObject* m_pDisabledParticles{};
    ref_sound m_disabled_sound;
    bool m_turned_on{true};
    u32 m_turn_time{};
    u32 m_steam_until{};
    ICampfire* cast_campfire() override { return m_campfire ? this : nullptr; }
    CGameObject& campfire_object() override { return *this; }
    bool campfire_on() override { return is_on(); }
    void campfire_turn_on() override { turn_on_script(); }
    void campfire_turn_off() override { turn_off_script(); }
    void campfire_gpu_emit() override { gpu_emit(); }
    void turn_on_script();
    void turn_off_script();
    bool is_on() { return m_turned_on; }
    void gpu_emit();
    void campfire_load();
    void campfire_destroy();
    void campfire_shedule(u32 dt);
    void campfire_workload();
    void campfire_go_enabled();
    void campfire_go_disabled();
    void campfire_after_play_idle();
    zone_kind m_kind{zone_kind::plain};
    bool zone_is_radioactive() const override { return m_kind == zone_kind::radioactive; }
    CZoneEffector* m_actor_effector;

    CCustomZone();
    virtual ~CCustomZone();

    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Import(NET_Packet& P);
    virtual void net_Export(NET_Packet& P);
    virtual void Load(LPCSTR section);
    virtual void net_Destroy();

    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);

    virtual void UpdateCL();
    virtual void UpdateWorkload(u32 dt);
    virtual void shedule_Update(u32 dt);
    virtual void enter_Zone(SZoneObjectInfo& io);
    virtual void exit_Zone(SZoneObjectInfo& io);
    // net1295 (G4.21): невесомость (было CNoGravityZone) - `no_gravity` секции/`zone.no_gravity` блюпринта, по умолчанию -
    // класс конфига Z_NOGRAV/ZS_NGRAV; такая зона не ведёт цикл состояний, только снимает гравитацию (NoGravityZone.cpp)
    bool m_no_gravity{};
    void switch_gravity(SZoneObjectInfo& io, bool val);
    void check_expectations(); // net1302 (bp_expect): живой объект в активной зоне без удара
    virtual void feel_touch_new(IGameObject* O);
    virtual void feel_touch_delete(IGameObject* O);
    virtual bool feel_touch_contact(IGameObject* O);
    virtual bool feel_touch_on_contact(IGameObject* O);

    float effective_radius(float nearest_shape_radius);
    virtual void net_Relcase(IGameObject* O);
    virtual void OnEvent(NET_Packet& P, u16 type);

    float GetMaxPower() { return m_zone_data->max_power; }
    void SetMaxPower(float p) { m_zone_data->max_power = p; }
    // net1239 (G2.17): компонент zone - данные зоны в нём; состояние для bp_info/Lua
    u32 zone_state_id() const { return u32(m_eZoneState); }
    void add_own_components(gameplay::component_list& list) override;
    //вычисление силы хита в зависимости от расстояния до центра зоны
    //относительный размер силы (от 0 до 1)
    float RelativePower(float dist, float nearest_shape_radius);
    //абсолютный размер
    float Power(float dist, float nearest_shape_radius);

    virtual CCustomZone* cast_custom_zone() { return this; }
    void Center(Fvector& C) const override; // net1335: у gravi центр - позиция объекта (было CMincer::Center)
    void NotificateDestroy(CPHDestroyableNotificate* dn) override; // net1335
    //различные состояния в которых может находиться зона
    typedef enum
    {
        eZoneStateIdle = 0, //состояние зоны, когда внутри нее нет активных объектов
        eZoneStateAwaking, //пробуждение зоны (объект попал в зону)
        eZoneStateBlowout, //выброс
        eZoneStateAccumulate, //накапливание энергии, после выброса
        eZoneStateDisabled,
        eZoneStateMax
    } EZoneState;

    IC ALife::EHitType GetHitType() { return m_zone_data->hit_type; }
protected:
    enum EZoneFlags
    {
        eIgnoreNonAlive = (1 << 0),
        eIgnoreSmall = (1 << 1),
        eIgnoreArtefact = (1 << 2),
        eZoneIsActive = (1 << 3),
        eBlowoutWind = (1 << 4),
        eBlowoutLight = (1 << 5),
        eIdleLight = (1 << 6),
        eBlowoutWindActive = (1 << 7),
        eUseOnOffTime = (1 << 8),
        eIdleLightVolumetric = (1 << 9),
        eIdleLightShadow = (1 << 10),
        eAlwaysFastmode = (1 << 11),
        eFastMode = (1 << 12),
        eIdleObjectParticlesDontStop = (1 << 13),
        eAffectPickDOF = (1 << 14),
        eIdleLightR1 = (1 << 15),
        eBoltEntranceParticles = (1 << 16),
        eUseSecondaryHit = (1 << 17),
        eVisibleByDetector = (1 << 18),
        eSpawnBlowoutArtefacts = (1 << 19),
    };

    u32 m_owner_id;
    u32 m_ttl;
    Flags32 m_zone_flags;

    // net1239 (G2.17): max_power, attenuation, effective_radius, hit_type - данные компонента zone
    gameplay::zone_data m_zone_unbound;
    gameplay::zone_data* m_zone_data{&m_zone_unbound};
    void apply_zone_blueprint(); // поля zone.* блюпринта поверх секции
    friend class gameplay::zone_component; // net1272 (G4.9): поля ритма и отдачи - в компоненте
    //сила постоянного небольшого демеджа (для огненных и ядовитых мин)
    float m_fSecondaryHitPower;

    //процент удара зоны, который пойдет на физический импульс
    float m_fHitImpulseScale;


    EZoneState m_eZoneState;

    //текущее время пребывания зоны в определенном состоянии
    int m_iStateTime;
    int m_iPreviousStateTime;

    u32 m_TimeToDisable;
    u32 m_TimeToEnable;
    u32 m_TimeShift;
    u32 m_StartTime;

    //массив с временами, сколько каждое состояние должно
    //длиться (если 0, то мгновенно -1 - бесконечность,
    //-2 - вообще не должно вызываться)
    typedef svector<int, eZoneStateMax> StateTimeSVec;
    StateTimeSVec m_StateTime;

    virtual void SwitchZoneState(EZoneState new_state);
    virtual void OnStateSwitch(EZoneState new_state);
    virtual void CheckForAwaking();
    //обработка зоны в различных состояниях
    virtual bool IdleState();
    virtual bool AwakingState();
    virtual bool BlowoutState();
    virtual bool AccumulateState();

    virtual void UpdateSecondaryHit(); // net1296: mosquito - вторичный удар
    bool m_bLastBlowoutUpdate{}; // net1296 (mosquito)

    virtual bool Enable();
    virtual bool Disable();
    void UpdateOnOffState();
    virtual void GoEnabledState();
    virtual void GoDisabledState();

public:
    bool IsEnabled() { return m_eZoneState != eZoneStateDisabled; };
    void ZoneEnable();
    void ZoneDisable();
    EZoneState ZoneState() { return m_eZoneState; }

protected:
    //воздействие зоной на объект
    virtual void Affect(SZoneObjectInfo* O); // net1296: по m_kind
    // net1296: тела поведений (zone_kinds.cpp)
    void load_zone_kind(LPCSTR section);
    void mosquito_affect(SZoneObjectInfo* O);
    void radioactive_affect(SZoneObjectInfo* O);
    bool radioactive_feel_touch_contact(IGameObject* O);
    void radioactive_update_mp(u32 dt);
    void hairs_affect(SZoneObjectInfo* O); // net1306
    // net1317 (G4.31): ameba - бывший CAmebaZone; ограничение скорости - в шаге физики (объект-помощник, zone_kinds.cpp)
    ameba_physics* m_ameba_ph{};
    float m_ameba_velocity_limit{1.f};
    void ameba_affect(SZoneObjectInfo* O);
    void ameba_switch_state(EZoneState new_state);
    float ameba_distance_to_center(CGameObject* O);
    void destroy_zone_kind();
    // net1336 (G4.40): зона с моделью - бывший CVisualZone (пух, волосы, амёба): если серверный объект -
    // CSE_ALifeZoneVisual, модель видна и играет анимацию покоя, в выбросе - анимацию атаки (attack_animation_start/
    // _end секции). Тела - zone_kinds.cpp
    zone_visual_anims* m_visual_anims{};
    void visual_spawn(CSE_Abstract* e);
    void visual_destroy();
    void visual_switch_state(EZoneState new_state);
    void visual_update_blowout();
    // net1335 (G4.39): gravi - бывший CMincer (zone_gravi.cpp); состояние (вихрь, параметры) - gravi_state
    gravi_state* m_gravi{};
    void gravi_load(LPCSTR section);
    void gravi_destroy();
    void gravi_spawn();
    void gravi_net_destroy(bool before);
    void gravi_relcase(IGameObject* O);
    void gravi_shedule();
    void gravi_update_cl();
    void gravi_state_switch(EZoneState new_state);
    void gravi_touch_new(IGameObject* O);
    void gravi_blowout();
    void gravi_idle();
    void gravi_affect(SZoneObjectInfo* O);
    void gravi_pull(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist);
    void gravi_throw(CPhysicsShellHolder* GO, const Fvector& throw_in_dir, float dist);
    float gravi_blowout_radius(CPhysicsShellHolder* GO);
    void gravi_tele_particles(CGameObject* pObject, bool play);
    void gravi_fields(xr_vector<gameplay::component_field>& out) const; // net1338: поля компонента zone
public:
    void ameba_ph_tune(); // из шага физики
protected:
    float nearest_shape_radius(SZoneObjectInfo* O);
    //воздействовать на все объекты в зоне
    void AffectObjects();

    u32 m_dwAffectFrameNum;

    //параметры для выброса, с какой задержкой
    //включать эффекты и логику
    u32 m_dwBlowoutParticlesTime;
    u32 m_dwBlowoutLightTime;
    u32 m_dwBlowoutSoundTime;
    u32 m_dwBlowoutExplosionTime;
    void UpdateBlowout();

    //ветер
    u32 m_dwBlowoutWindTimeStart;
    u32 m_dwBlowoutWindTimePeak;
    u32 m_dwBlowoutWindTimeEnd;
    //сила ветра (увеличение текущего) (0,1) когда в аномалию попадает актер
    float m_fBlowoutWindPowerMax;
    float m_fStoreWindPower;

    void StartWind();
    void StopWind();
    void UpdateWind();

    //время, через которое, зона перестает реагировать
    //на объект мертвый объект (-1 если не указано)
    int m_iDisableHitTime;
    //тоже самое но для маленьких объектов
    int m_iDisableHitTimeSmall;
    int m_iDisableIdleTime;

    ////////////////////////////////
    // имена партиклов зоны
    //обычное состояние зоны
    shared_str m_sIdleParticles;
    //выброс зоны
    shared_str m_sBlowoutParticles;
    BOOL m_bBlowoutOnce;
    shared_str m_sAccumParticles;
    shared_str m_sAwakingParticles;

    //появление большого и мальнекого объекта в зоне
    shared_str m_sEntranceParticlesSmall;
    shared_str m_sEntranceParticlesBig;
    //поражение большого и мальнекого объекта в зоне
    shared_str m_sHitParticlesSmall;
    shared_str m_sHitParticlesBig;
    //нахождение большого и мальнекого объекта в зоне
    shared_str m_sIdleObjectParticlesSmall;
    shared_str m_sIdleObjectParticlesBig;
    shared_str m_sBoltEntranceParticles;

    ref_sound m_idle_sound;
    ref_sound m_awaking_sound;
    ref_sound m_accum_sound;
    ref_sound m_blowout_sound;
    ref_sound m_hit_sound;
    ref_sound m_entrance_sound;

    //объект партиклов обычного состояния зоны
    CParticlesObject* m_pIdleParticles;

    //////////////////////////////
    //подсветка аномалии

    //подсветка idle состояния
    ref_light m_pIdleLight;
    Fcolor m_IdleLightColor;
    float m_fIdleLightRange;
    float m_fIdleLightRangeDelta;
    float m_fIdleLightHeight;
    CLAItem* m_pIdleLAnim;

    void StartIdleLight();
    void StopIdleLight();
    void UpdateIdleLight();

    //подсветка выброса
    ref_light m_pLight;
    float m_fLightRange;
    Fcolor m_LightColor;
    float m_fLightTime;
    float m_fLightTimeLeft;
    float m_fLightHeight;

    void StartBlowoutLight();
    void StopBlowoutLight();
    void UpdateBlowoutLight();

    //список партиклов для объетов внутри зоны
    using OBJECT_INFO_VEC = xr_vector<SZoneObjectInfo>;
    OBJECT_INFO_VEC m_ObjectInfoMap;

    void CreateHit(u16 id_to, u16 id_from, const Fvector& hit_dir, float hit_power, s16 bone_id,
        const Fvector& pos_in_bone, float hit_impulse, ALife::EHitType hit_type);

    virtual void Hit(SHit* pHDS);

    //для визуализации зоны
    virtual void PlayIdleParticles(bool bIdleLight = true);
    virtual void StopIdleParticles(bool bIdleLight = true);
    void PlayAccumParticles();
    void PlayAwakingParticles();
    void PlayBlowoutParticles();
    void PlayEntranceParticles(CGameObject* pObject);
    void PlayBulletParticles(Fvector& pos);
    void PlayBoltEntranceParticles();

    void PlayHitParticles(CGameObject* pObject);

    void PlayObjectIdleParticles(CGameObject* pObject);
    void StopObjectIdleParticles(CGameObject* pObject);

    virtual bool IsVisibleForZones() { return m_motion != nullptr; } // net1316: движущаяся зона видна другим зонам
    // net1316 (G4.30): движение по пути - бывший CTorridZone. Есть, если серверный объект - CSE_ALifeTorridZone (путь
    // `motion` спавна); зона летит по анимации, звуки следуют за ней
    CObjectAnimator* m_motion{};
    void update_workload_states(u32 dt);

    //обновление, если зона передвигается
    virtual void OnMove();
    Fvector m_vPrevPos;
    u32 m_dwLastTimeMoved;

    //////////////////////////////////////////////////////////////////////////
    // список артефактов
protected:
    //рождение артефакта в зоне, во время ее срабатывания
    //и присоединение его к зоне
    void BornArtefact();
    //выброс артефактов из зоны
    void ThrowOutArtefact(CArtefact* pArtefact);

    void PrefetchArtefacts() const;
    void SpawnArtefact() const;

protected:
    xr_vector<CArtefact*> m_SpawnedArtefacts;

    //вероятность того, что артефакт засповниться при единичном
    //срабатывании аномалии
    float m_fArtefactSpawnProbability;
    //величина импульса выкидывания артефакта из зоны
    float m_fThrowOutPower;
    //высота над центром зоны, где будет появляться артефакт
    float m_fArtefactSpawnHeight;

    //имя партиклов, которые проигрываются во время и на месте рождения артефакта
    shared_str m_sArtefactSpawnParticles;
    //звук рождения артефакта
    ref_sound m_ArtefactBornSound;

    struct ARTEFACT_SPAWN
    {
        shared_str section;
        float      probability;
    };

    xr_vector<ARTEFACT_SPAWN> m_ArtefactSpawn;

    //расстояние от зоны до текущего актера
    float m_fDistanceToCurEntity;

protected:
    u32 m_ef_anomaly_type;
    u32 m_ef_weapon_type;

public:
    void CalcDistanceTo(const Fvector& P, float& dist, float& radius);
    virtual u32 ef_anomaly_type() const;
    // net1327: узел Lua-экспорта зон (было у CZoneCampfire)
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CGameObject);
    virtual u32 ef_weapon_type() const;
    virtual bool register_schedule() const { return true; }
    // optimization FAST/SLOW mode
public:
    virtual bool AlwaysTheCrow();
    void o_switch_2_fast();
    void o_switch_2_slow();

    // Lain: added
private:
    virtual bool light_in_slow_mode() { return m_motion == nullptr; } // net1316: у движущейся - нет
};
