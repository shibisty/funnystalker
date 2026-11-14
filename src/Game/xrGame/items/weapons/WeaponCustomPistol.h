#pragma once
#include "WeaponMagazined.h"
#include "RocketLauncher.h" // net1341

class CWeaponCustomPistol : public CWeaponMagazined, public CRocketLauncher // net1341: ракеты - данные
{
    using inherited = CWeaponMagazined;

public:
    CWeaponCustomPistol();
    virtual ~CWeaponCustomPistol();
    int GetCurrentFireMode() override { return 1; }

    void Load(LPCSTR section) override;

    // net1341 (G4.43): гранатомёты - данные, а не классы. single - бывший CWeaponRPG7 (одна ракета `rocket_class`,
    // кость «grenade» видна, пока заряжен); drum - бывший CWeaponRG6 (у дробовика: ракета на каждый патрон, секция -
    // `fake_grenade_name` патрона). Ключ `rocket_mode` секции / `weapon.rocket_mode` блюпринта (none/single/drum), по
    // умолчанию - класс конфига
    enum class rocket_mode : u8
    {
        none,
        single,
        drum,
    };
    rocket_mode m_rocket{rocket_mode::none};
    bool is_rocket_single() const { return m_rocket == rocket_mode::single; }
    bool net_Spawn(CSE_Abstract* DC) override;
    void OnStateSwitch(u32 S, u32 oldState) override;
    void OnEvent(NET_Packet& P, u16 type) override;
    void ReloadMagazine() override;
    bool DiscardMagOnReloadDefault() const override
    {
        return m_rocket == rocket_mode::single ? false : inherited::DiscardMagOnReloadDefault(); // net383: не рожок
    }
    void FireTrace(const Fvector& P, const Fvector& D) override;
    void on_a_hud_attach() override;
    void UnloadMagazine(bool spawn_ammo = true) override;
    void net_Import(NET_Packet& P) override;
    void UpdateMissileVisibility();

protected:
    bool AllowBore() override;
    void PlayAnimReload() override;
    void rocket_fire_single();
    shared_str m_sRocketSection;

public:

protected:
    void FireEnd() override;
    void switch2_Fire() override;
    void OnAnimationEnd(u32 state) override;
    // net1310 (G4.28): затвор (было CWeaponSVD) - после выстрела оружие занято до конца анимации выстрела.
    // `fire_anim_lock` секции/`weapon.fire_anim_lock` блюпринта, по умолчанию - класс конфига W_SVD/WP_SVD
    bool m_fire_anim_lock{};

    // net1320 (G4.33): пистолетные анимации (было CWeaponPistol) - «пустые» варианты при пустом магазине
    // (anm_*_empty), выстрел anm_shots / последний anm_shot_l, звук закрытия затвора snd_close, стрельба во время
    // работы. `pistol_anims` секции / `weapon.pistol_anims` блюпринта, по умолчанию - класс конфига пистолета
    bool m_pistol_anims{};
    bool AllowFireWhileWorking() override { return m_pistol_anims || inherited::AllowFireWhileWorking(); }

public:
    void PlayAnimShow() override;
    void PlayAnimIdle() override;
    void PlayAnimIdleMoving() override;
    void PlayAnimIdleSprint() override;
    void PlayAnimHide() override;
    void PlayAnimShoot() override;
    void PlayAnimBore() override;
    void PlayAnimAim() override;
    void UpdateSounds() override;
protected:

    // net1288 (G4.17): узел Lua-экспорта CWeaponCustomPistol/CWeaponPistol - вместо CWeaponPM, CWeaponSVU …
private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CWeaponMagazined);
};
