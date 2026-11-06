#pragma once
#include "inventory/inventory_item_object.h"
#include "inventory/weapon_api.h" // net1190

#include "items/weapons/Cartridge.h" // net1222: SCartridgeParam, CCartridge

class CWeaponAmmo : public CInventoryItemObject, public IWeaponAmmo // net1190
{
protected:
    using inherited = CInventoryItemObject;

public:
    CInventoryItem& ammo_item() override { return *this; }
    u16 box_size() const override { return m_boxSize; }
    u16 box_curr() const override { return m_boxCurr; }
    void set_box_curr(u16 value) override { m_boxCurr = value; }

protected:

public:
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override;
    void net_Import(NET_Packet& P) override;
    void OnH_B_Chield() override;
    void OnH_B_Independent(bool just_before_destroy) override;
    void UpdateCL() override;

    void renderable_Render(u32 context_id, IRenderable* root) override;

    CWeaponAmmo* cast_weapon_ammo() override { return this; }

    [[nodiscard]] bool  Useful() const override;
    [[nodiscard]] float Weight() const override;
    [[nodiscard]] u32   Cost()   const override;

    bool Get(CCartridge& cartridge);

    SCartridgeParam cartridge_param;

    bool m_tracer;
    bool m_4to1_tracer{};
    u16 m_boxSize;
    u16 m_boxCurr;

public:
    CInventoryItem* can_make_killing(const CInventory* inventory) const override;
};
