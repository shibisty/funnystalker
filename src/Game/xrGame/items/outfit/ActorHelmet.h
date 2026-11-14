#pragma once

#include "inventory/inventory_item_object.h"
#include "Game/xrGame/items/outfit/outfit_data.h" // net1283

struct SBoneProtections;
class CHelmet;
namespace gameplay { class helmet_component; float* helmet_float(CHelmet&, pcstr); } // net1270

class CHelmet : public CInventoryItemObject
{
    using inherited = CInventoryItemObject;

public:
    CHelmet();
    virtual ~CHelmet();

    virtual void Load(LPCSTR section);

    virtual void Hit(float P, ALife::EHitType hit_type);

    shared_str m_BonesProtectionSect;
    shared_str m_NightVisionSect;

    virtual void OnMoveToSlot(const SInvItemPlace& previous_place);
    virtual void OnMoveToRuck(const SInvItemPlace& previous_place);
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Export(NET_Packet& P);
    virtual void net_Import(NET_Packet& P);
    virtual void OnH_A_Chield();

    [[nodiscard]] float GetDefHitTypeProtection(ALife::EHitType hit_type) const;
    [[nodiscard]] float GetHitTypeProtection(ALife::EHitType hit_type, s16 element) const;
    [[nodiscard]] float GetBoneArmor(s16 element) const;

    float HitThroughArmor(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type);

    // net1283 (G4.13): потеря выносливости, защита слуха, восстановления, дальность показа врагов - gameplay::helmet_data
    // (m_hlm->...): своя копия или данные компонента `helmet` после CHelmet::add_own_components
    gameplay::helmet_data m_hlm_unbound;
    gameplay::helmet_data* m_hlm{&m_hlm_unbound};


    void ReloadBonesProtection();
    void AddBonesProtection(LPCSTR bones_section);

protected:
    mutable HitImmunity::HitTypeSVec m_HitTypeProtection;
    SBoneProtections* m_boneProtection;

protected:
    virtual bool install_upgrade_impl(LPCSTR section, bool test);

public:
    // net1270 (G4.5): компонент `helmet` (helmet_component.h) - фасад; поля helmet.* блюпринта поверх секции
    void add_own_components(gameplay::component_list& list) override;
    friend class gameplay::helmet_component;
    friend float* gameplay::helmet_float(CHelmet&, pcstr);

protected:
    void apply_helmet_blueprint();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CGameObject); // net1257: узел - в .cpp с script_register (домен)
};
