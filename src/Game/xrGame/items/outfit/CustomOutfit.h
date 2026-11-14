#pragma once

#include "inventory/inventory_item_object.h"

#include "BoneProtections.h"
#include "Game/xrGame/items/outfit/outfit_data.h" // net1275

class CCustomOutfit;
namespace gameplay { class outfit_component; float* outfit_float(CCustomOutfit&, pcstr); } // net1269

class CCustomOutfit : public CInventoryItemObject
{
    using inherited = CInventoryItemObject;

public:
    CCustomOutfit();

    virtual void Load(LPCSTR section);

    //уменьшенная версия хита, для вызова, когда костюм надет на персонажа
    virtual void Hit(float P, ALife::EHitType hit_type);

    //коэффициенты на которые домножается хит
    //при соответствующем типе воздействия
    //если на персонаже надет костюм
    [[nodiscard]] float GetHitTypeProtection(ALife::EHitType hit_type, s16 element) const;
    [[nodiscard]] float GetDefHitTypeProtection(ALife::EHitType hit_type) const;
    [[nodiscard]] float GetBoneArmor(s16 element) const;

    [[nodiscard]] auto  GetHitFracType() const { return m_boneProtection.m_hitFracType; }

    //коэффициент на который домножается потеря силы
    //если на персонаже надет костюм
    [[nodiscard]] float GetPowerLoss() const;

    float HitThroughArmor(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type);

    virtual void OnMoveToSlot(const SInvItemPlace& prev);
    virtual void OnMoveToRuck(const SInvItemPlace& previous_place);
    virtual void OnH_A_Chield();

protected:
    mutable HitImmunity::HitTypeSVec m_HitTypeProtection;

    shared_str m_ActorVisual;
    shared_str m_full_icon_name;
    SBoneProtections m_boneProtection;

protected:
    u32 m_ef_equipment_type;
    u32 m_artefact_count{};

public:
    // net1275 (G4.12): потеря выносливости, защита слуха, добавки веса, восстановления - gameplay::outfit_data
    // (m_out->...): своя копия или данные компонента `outfit` после CCustomOutfit::add_own_components
    gameplay::outfit_data m_out_unbound;
    gameplay::outfit_data* m_out{&m_out_unbound};

    shared_str m_BonesProtectionSect;
    shared_str m_NightVisionSect;

    bool bIsHelmetAvaliable;

    virtual u32 ef_equipment_type() const;
    virtual bool BonePassBullet(int boneID);
    const shared_str& GetFullIconName() const { return m_full_icon_name; }
    u32 get_artefact_count() const { return m_artefact_count; }
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Export(NET_Packet& P);
    virtual void net_Import(NET_Packet& P);
    void ApplySkinModel(CActor* pActor, bool bDress, bool bHUDOnly);
    void ReloadBonesProtection();
    void AddBonesProtection(LPCSTR bones_section);

protected:
    virtual bool install_upgrade_impl(LPCSTR section, bool test);

public:
    // net1269 (G4.4): компонент `outfit` (outfit_component.h) - фасад; поля outfit.* блюпринта поверх секции
    void add_own_components(gameplay::component_list& list) override;
    friend class gameplay::outfit_component;
    friend float* gameplay::outfit_float(CCustomOutfit&, pcstr);

protected:
    void apply_outfit_blueprint();

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CGameObject); // net1257: узел - в .cpp с script_register (домен)
};
