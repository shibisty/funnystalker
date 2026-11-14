#pragma once

#include "WeaponCustomPistol.h"

class CWeaponShotgun : public CWeaponCustomPistol
{
    typedef CWeaponCustomPistol inherited;

public:
    bool is_shotgun() const override { return true; } // net1209
    CWeaponShotgun();
    virtual ~CWeaponShotgun();

    virtual void Load(LPCSTR section);
    // net383: трубка/патронник, не рожок - недострелянные патроны при перезарядке остаются
    bool DiscardMagOnReloadDefault() const override { return false; }

    virtual void net_Destroy();
    virtual void net_Export(NET_Packet& P);
    virtual void net_Import(NET_Packet& P);

    virtual void Reload();
    virtual void switch2_Fire();
    void switch2_StartReload();
    void switch2_AddCartgidge();
    void switch2_EndReload();

    virtual void PlayAnimOpenWeapon();
    virtual void PlayAnimAddOneCartridgeWeapon();
    void PlayAnimCloseWeapon();

    virtual bool Action(u16 cmd, u32 flags);

    // net1312 (G4.29): двустволка (была CWeaponBM16) - анимации и звук перезарядки по числу патронов в стволах
    // (`anm_*_0/1/2`). `anim_by_rounds` секции/`weapon.anim_by_rounds` блюпринта, по умолчанию - класс W_BM16/WP_BM16
    bool m_anim_by_rounds{};
    void PlayAnimShoot() override;
    void PlayAnimReload() override;
    void PlayReloadSound() override;
    void PlayAnimIdle() override;
    void PlayAnimIdleMoving() override;
    void PlayAnimIdleSprint() override;
    void PlayAnimShow() override;
    void PlayAnimHide() override;
    void PlayAnimBore() override;

protected:
    virtual void OnAnimationEnd(u32 state);
    void TriStateReload();
    virtual void OnStateSwitch(u32 S, u32 oldState);

    bool HaveCartridgeInInventory(u8 cnt);
    virtual u8 AddCartridge(u8 cnt);
    u8 add_cartridge_base(u8 cnt);
    // net1341 (G4.43): барабанный гранатомёт (rocket_mode drum) - бывший CWeaponRG6
    bool net_Spawn(CSE_Abstract* DC) override;
    void FireStart() override;

    ESoundTypes m_eSoundOpen;
    ESoundTypes m_eSoundAddCartridge;
    ESoundTypes m_eSoundClose;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CWeaponMagazined); // net1257: узел - в .cpp с script_register (домен)
};
