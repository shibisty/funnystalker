#pragma once
// net1189 (G3.1): оружие для механизмов - интерфейс, не класс.
//
// ИИ сталкера, обработчик предметов, инвентарь, эффекторы и баллистика смотрели на оружие через иерархию классов
// CWeapon → CWeaponMagazined → …WGrenade (64 шва «механизм → домен», game_layers.md). Здесь - ровно то, что они зовут
// (опись net1187): патроны, состояние, ремень, обвесы, зум, точка выстрела. CWeapon реализует IWeapon (методы с теми же
// именами и сигнатурами - переопределяют неявно), CWeaponMagazined - IWeaponMagazine, …WGrenade - IWeaponGrenadeLauncher.
// Общие части предмета (ID, имя, цена, состояние, инвентарь) и худа (GetState, IsPending) - через weapon_item()/
// weapon_hud(): интерфейс не наследует CGameObject. smart_cast<IWeapon*>(item) - вместо smart_cast<CWeapon*>.
// Это первая граница компонента «оружие» (game_plan.md G3): дальше за ней - WeaponState, Magazine, Addons как компоненты.
#include "items/hud/HudItem.h" // CHUDState::eLastBaseState

class CInventoryItem;
class CHudItem;
struct CameraRecoil;

struct IWeapon
{
    enum EWeaponStates
    {
        eFire = CHUDState::eLastBaseState + 1,
        eFire2,
        eReload,
        eMisfire,
        eMagEmpty,
        eSwitch,
    };
    enum EWeaponSubStates
    {
        eSubstateReloadBegin = 0,
        eSubstateReloadInProcess,
        eSubstateReloadEnd,
    };

    // общие части
    virtual CInventoryItem& weapon_item() = 0; // ID(), cName(), Cost(), GetCondition(), BaseSlot(), m_pInventory, object()
    virtual const CInventoryItem& weapon_item() const = 0;
    virtual CHudItem& weapon_hud() = 0; // GetState(), IsPending(), animation_slot()

    // патроны
    virtual int GetAmmoElapsed() const = 0;
    virtual int GetAmmoMagSize() const = 0;
    virtual int GetSuitableAmmoTotal(bool use_item_to_spawn = false) const = 0;
    virtual BOOL IsMisfire() const = 0;
    virtual EWeaponSubStates GetReloadState() const = 0;
    virtual const xr_vector<shared_str>& ammo_types() const = 0; // секции патронов (m_ammoTypes)

    // ремень
    virtual bool strapped_mode() const = 0;
    virtual void strapped_mode(bool value) = 0;
    virtual bool can_be_strapped() const = 0;
    virtual pcstr strap_bone0() const = 0;
    virtual pcstr strap_bone1() const = 0;

    // обвесы
    virtual bool IsGrenadeLauncherAttached() const = 0;
    virtual bool IsScopeAttached() const = 0;
    virtual bool IsSilencerAttached() const = 0;
    virtual bool GrenadeLauncherAttachable() = 0;
    virtual bool ScopeAttachable() = 0;
    virtual bool SilencerAttachable() = 0;
    virtual const shared_str& GetGrenadeLauncherName() const = 0;
    virtual const shared_str GetScopeName() const = 0;
    virtual const shared_str& GetSilencerName() const = 0;
    virtual void InitAddons() = 0;
    virtual void UpdateAddonsVisibility() = 0;

    // стрельба и зум
    virtual bool IsZoomEnabled() const = 0;
    virtual bool IsZoomed() const = 0;
    virtual int GetCurrentFireMode() = 0;
    virtual int ShotsFired() = 0;
    virtual const Fvector& get_LastFP() = 0;
    virtual const Fvector& get_LastFD() = 0;
    virtual u32 ef_weapon_type() const = 0;
    virtual bool can_kill() const = 0;
    virtual const float& hit_probability() const = 0;
    virtual const CameraRecoil& weapon_cam_recoil() const = 0; // cam_recoil - отдача для эффектора ИИ
    virtual const CameraRecoil& weapon_zoom_cam_recoil() const = 0; // net1209: отдача в прицеле (камера игрока)
    virtual float silencer_cam_dispersion() const = 0; // net1209: множители отдачи от глушителя (EffectorShot)
    virtual float silencer_cam_disper_inc() const = 0;
    virtual void SetActivationSpeedOverride(Fvector const& speed) = 0;

protected:
    ~IWeapon() = default;
};

struct IWeaponMagazine
{
    virtual void SetQueueSize(int size) = 0;
    virtual int GetQueueSize() const = 0;
    virtual void UnloadMagazine(bool spawn_ammo = true) = 0;
    virtual bool StopedAfterQueueFired() = 0;
    virtual void StopedAfterQueueFired(bool value) = 0;
    virtual bool Detach(const char* item_section_name, bool b_spawn_item) = 0;
    virtual bool CanDetach(const char* item_section_name) = 0;
    virtual bool is_shotgun() const = 0; // net1209: дробовик (death_anims: разлёт от выстрела в упор)

protected:
    ~IWeaponMagazine() = default;
};

struct IWeaponGrenadeLauncher
{
    virtual void PerformSwitchGL() = 0;

protected:
    ~IWeaponGrenadeLauncher() = default;
};

// Патроны как предмет (CWeaponAmmo): коробка и остаток - для бесконечных патронов ИИ и респавна
struct IWeaponAmmo
{
    virtual CInventoryItem& ammo_item() = 0;
    virtual u16 box_size() const = 0;
    virtual u16 box_curr() const = 0;
    virtual void set_box_curr(u16 value) = 0;

protected:
    ~IWeaponAmmo() = default;
};

// net1207 (G3.1c): метательное (CMissile: гранаты, болт) - для ИИ (object_handler) без класса предмета
struct IThrowable
{
    enum EMissileStates
    {
        eThrowStart = CHUDState::eLastBaseState + 1,
        eReady,
        eThrow,
        eThrowEnd,
    };
    virtual CInventoryItem& throwable_item() = 0; // ID(), m_pInventory, object()
    virtual CHudItem& throwable_hud() = 0; // GetState()
    virtual const Fvector& throwable_point_offset() const = 0; // net1209: точка вылета для третьего лица
    virtual bool throwable_is_grenade() const = 0; // net1209: граната (не болт) - типы гранат в инвентаре
    virtual bool throwable_is_bolt() const = 0; // net1210: болт (ИИ не подбирает, не считает предметом)
    virtual u32 throwable_destroy_time() const = 0; // net1210: время разрыва (реакция отряда на гранату)

protected:
    ~IThrowable() = default;
};

// net1222 (G3.1c-14): фонарь (CTorch) - для обработчика предметов НПС и скриптовых действий
struct ITorch
{
    virtual CInventoryItem& torch_item() = 0;
    virtual void torch_switch(bool light_on) = 0;

protected:
    ~ITorch() = default;
};

// net1209 (G3.1c): взрывчатка (CExplosive: гранаты, ракеты, бочки) - признак для death_anims без класса
class IDamageSource;
struct IExplosiveSource
{
    virtual IDamageSource* explosive_source() = 0;
    virtual u16 explosive_parent_id() const = 0; // net1210: кто бросил/владеет (0xffff - никто)

protected:
    ~IExplosiveSource() = default;
};
