#include "StdAfx.h"
#include "ActorHelmet.h"
#include "helmet_component.h" // net1270
#include "actor/Actor.h"
#include "inventory/Inventory.h"
#include "items/devices/Torch.h"
#include "BoneProtections.h"
#include "Engine/xrEngine/api/render/Kinematics.h"

CHelmet::CHelmet()
{
    m_flags.set(FUsingCondition, TRUE);
    m_HitTypeProtection.resize(ALife::eHitTypeMax);
    for (u32 i = 0; i < ALife::eHitTypeMax; i++)
        m_HitTypeProtection[i] = 1.0f;

    m_boneProtection = xr_new<SBoneProtections>();
}

CHelmet::~CHelmet() { xr_delete(m_boneProtection); }
void CHelmet::Load(LPCSTR section)
{
    inherited::Load(section);

    m_HitTypeProtection[ALife::eHitTypeBurn] = pSettings->r_float(section, "burn_protection");
    m_HitTypeProtection[ALife::eHitTypeStrike] = pSettings->r_float(section, "strike_protection");
    m_HitTypeProtection[ALife::eHitTypeShock] = pSettings->r_float(section, "shock_protection");
    m_HitTypeProtection[ALife::eHitTypeWound] = pSettings->r_float(section, "wound_protection");
    m_HitTypeProtection[ALife::eHitTypeRadiation] = pSettings->r_float(section, "radiation_protection");
    m_HitTypeProtection[ALife::eHitTypeTelepatic] = pSettings->r_float(section, "telepatic_protection");
    m_HitTypeProtection[ALife::eHitTypeChemicalBurn] = pSettings->r_float(section, "chemical_burn_protection");
    m_HitTypeProtection[ALife::eHitTypeExplosion] = pSettings->r_float(section, "explosion_protection");
    m_HitTypeProtection[ALife::eHitTypeFireWound] = pSettings->read_if_exists<float>(section, "fire_wound_protection", 0.0f);
    m_HitTypeProtection[ALife::eHitTypePhysicStrike] = pSettings->read_if_exists<float>(
        section, "physic_strike_protection", m_HitTypeProtection[ALife::eHitTypeStrike]);
    m_HitTypeProtection[ALife::eHitTypeLightBurn] = m_HitTypeProtection[ALife::eHitTypeBurn];

    if (pSettings->line_exist(section, "hit_fraction_actor"))
    {
        m_boneProtection->m_fHitFrac = pSettings->r_float(section, "hit_fraction_actor");

        // Since hit_fraction_actor exists both in CS and COP, but fire_wound_protection was removed in COP,
        // We can use this hacky solution to determine which damage formula to use.
        // It not robust for mods, because they can have fire_wound_protection in configs, despite that
        // original COP engine doesn't read it.
        if (pSettings->line_exist(section, "fire_wound_protection"))
            m_boneProtection->m_hitFracType = SBoneProtections::HitFractionActorCS;
        else
            m_boneProtection->m_hitFracType = SBoneProtections::HitFractionActorCOP;
    }

    if (pSettings->line_exist(section, "nightvision_sect"))
        m_NightVisionSect = pSettings->r_string(section, "nightvision_sect");
    else
        m_NightVisionSect = "";

    m_hlm->restore.health = READ_IF_EXISTS(pSettings, r_float, section, "health_restore_speed", 0.0f);
    m_hlm->restore.radiation = READ_IF_EXISTS(pSettings, r_float, section, "radiation_restore_speed", 0.0f);
    m_hlm->restore.satiety = READ_IF_EXISTS(pSettings, r_float, section, "satiety_restore_speed", 0.0f);
    m_hlm->restore.power = READ_IF_EXISTS(pSettings, r_float, section, "power_restore_speed", 0.0f);
    m_hlm->restore.bleeding = READ_IF_EXISTS(pSettings, r_float, section, "bleeding_restore_speed", 0.0f);
    m_hlm->power_loss = READ_IF_EXISTS(pSettings, r_float, section, "power_loss", 1.0f);
    clamp(m_hlm->power_loss, 0.0f, 1.0f);

    m_BonesProtectionSect = READ_IF_EXISTS(pSettings, r_string, section, "bones_koeff_protection", "");
    m_hlm->nearest_enemies_dist = READ_IF_EXISTS(pSettings, r_float, section, "nearest_enemies_show_dist", 0.0f);
    // net221 (S6): защита слуха от оглушения (0..1, нет строки - 0).
    m_hlm->hearing_protection = READ_IF_EXISTS(pSettings, r_float, section, "hearing_protection", 0.0f);

    // Added by Axel, to enable optional condition use on any item
    m_flags.set(FUsingCondition, READ_IF_EXISTS(pSettings, r_bool, section, "use_condition", true));
    apply_helmet_blueprint(); // net1270 (G4.5)
}

void CHelmet::ReloadBonesProtection()
{
    IGameObject* parent = H_Parent();
    if (IsGameTypeSingle())
        parent = smart_cast<IGameObject*>(Level().CurrentViewEntity());

    if (parent && parent->Visual() && m_BonesProtectionSect.size())
        m_boneProtection->reload(m_BonesProtectionSect, smart_cast<IKinematics*>(parent->Visual()));
}

bool CHelmet::net_Spawn(CSE_Abstract* DC)
{
    if (IsGameTypeSingle())
        ReloadBonesProtection();

    BOOL res = inherited::net_Spawn(DC);
    return (res);
}

void CHelmet::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);
    P.w_float_q8(GetCondition(), 0.0f, 1.0f);
}

void CHelmet::net_Import(NET_Packet& P)
{
    inherited::net_Import(P);
    float _cond;
    P.r_float_q8(_cond, 0.0f, 1.0f);
    SetCondition(_cond);
}

void CHelmet::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
    //	ReloadBonesProtection();
}

void CHelmet::OnMoveToSlot(const SInvItemPlace& previous_place)
{
    inherited::OnMoveToSlot(previous_place);
    if (m_pInventory && (previous_place.type == eItemPlaceSlot))
    {
        CActor* pActor = smart_cast<CActor*>(H_Parent());
        if (pActor)
        {
            CTorch* pTorch = smart_cast<CTorch*>(pActor->inventory().ItemFromSlot(TORCH_SLOT));
            if (pTorch && pTorch->GetNightVisionStatus())
                pTorch->SwitchNightVision(true, false);
        }
    }
}

void CHelmet::OnMoveToRuck(const SInvItemPlace& previous_place)
{
    inherited::OnMoveToRuck(previous_place);
    if (m_pInventory && (previous_place.type == eItemPlaceSlot))
    {
        CActor* pActor = smart_cast<CActor*>(H_Parent());
        if (pActor)
        {
            CTorch* pTorch = smart_cast<CTorch*>(pActor->inventory().ItemFromSlot(TORCH_SLOT));
            if (pTorch)
                pTorch->SwitchNightVision(false);
        }
    }
}

void CHelmet::Hit(float hit_power, ALife::EHitType hit_type)
{
    hit_power *= GetHitImmunity(hit_type);
    ChangeCondition(-hit_power);
}

float CHelmet::GetDefHitTypeProtection(ALife::EHitType hit_type) const
{
    const float base = m_HitTypeProtection[hit_type] * GetCondition();

    if (m_boneProtection->m_hitFracType == SBoneProtections::HitFraction)
        return 1.0f - base; // SOC

    return base; // CS/COP
}

float CHelmet::GetHitTypeProtection(ALife::EHitType hit_type, s16 element) const
{
    const float base = m_HitTypeProtection[hit_type] * GetCondition();
    const float bone = m_boneProtection->getBoneProtection(element);

    if (m_boneProtection->m_hitFracType == SBoneProtections::HitFraction)
        return 1.0f - base * bone; // SOC

    return base * bone; // CS/COP
}

float CHelmet::GetBoneArmor(s16 element) const
{
    return m_boneProtection->getBoneArmor(element);
}

bool CHelmet::install_upgrade_impl(LPCSTR section, bool test)
{
    bool result = inherited::install_upgrade_impl(section, test);

    result |= process_if_exists(
        section, "burn_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeBurn], test);
    result |= process_if_exists(
        section, "shock_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeShock], test);
    result |= process_if_exists(
        section, "strike_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeStrike], test);
    result |= process_if_exists(
        section, "wound_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeWound], test);
    result |= process_if_exists(
        section, "radiation_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeRadiation], test);
    result |= process_if_exists(
        section, "telepatic_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeTelepatic], test);
    result |= process_if_exists(section, "chemical_burn_protection", &CInifile::r_float,
                                m_HitTypeProtection[ALife::eHitTypeChemicalBurn], test);
    result |= process_if_exists(
        section, "explosion_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeExplosion], test);
    result |= process_if_exists(
        section, "fire_wound_protection", &CInifile::r_float, m_HitTypeProtection[ALife::eHitTypeFireWound], test);

    LPCSTR str{};
    bool result2 = process_if_exists_set(section, "nightvision_sect", &CInifile::r_string, str, test);
    if (result2 && !test)
    {
        m_NightVisionSect._set(str);
    }
    result |= result2;

    result |= process_if_exists(section, "health_restore_speed", &CInifile::r_float, m_hlm->restore.health, test);
    result |= process_if_exists(section, "radiation_restore_speed", &CInifile::r_float, m_hlm->restore.radiation, test);
    result |= process_if_exists(section, "satiety_restore_speed", &CInifile::r_float, m_hlm->restore.satiety, test);
    result |= process_if_exists(section, "power_restore_speed", &CInifile::r_float, m_hlm->restore.power, test);
    result |= process_if_exists(section, "bleeding_restore_speed", &CInifile::r_float, m_hlm->restore.bleeding, test);

    result |= process_if_exists(section, "power_loss", &CInifile::r_float, m_hlm->power_loss, test);
    clamp(m_hlm->power_loss, 0.0f, 1.0f);

    result |= process_if_exists(
        section, "nearest_enemies_show_dist", &CInifile::r_float, m_hlm->nearest_enemies_dist, test);

    result2 = process_if_exists_set(section, "bones_koeff_protection", &CInifile::r_string, str, test);
    if (result2 && !test)
    {
        m_BonesProtectionSect = str;
        ReloadBonesProtection();
    }
    result2 = process_if_exists_set(section, "bones_koeff_protection_add", &CInifile::r_string, str, test);
    if (result2 && !test)
        AddBonesProtection(str);

    if (m_boneProtection->m_hitFracType == SBoneProtections::HitFractionActorCS ||
        m_boneProtection->m_hitFracType == SBoneProtections::HitFractionActorCOP)
    {
        result |= process_if_exists(section, "hit_fraction_actor", &CInifile::r_float, m_boneProtection->m_fHitFrac, test);
    }

    return result;
}

void CHelmet::AddBonesProtection(LPCSTR bones_section)
{
    IGameObject* parent = H_Parent();
    if (IsGameTypeSingle())
        parent = smart_cast<IGameObject*>(Level().CurrentViewEntity());

    if (parent && parent->Visual() && m_BonesProtectionSect.size())
        m_boneProtection->add(bones_section, smart_cast<IKinematics*>(parent->Visual()));
}

float CHelmet::HitThroughArmor(float hit_power, s16 element, float ap, bool& add_wound, ALife::EHitType hit_type)
{
    float NewHitPower = hit_power;

    switch (m_boneProtection->m_hitFracType)
    {
    default:
    case SBoneProtections::HitFractionActorCOP:
    {
        if (hit_type == ALife::eHitTypeFireWound)
        {
            const float ba = GetBoneArmor(element);
            if (ba < 0.0f)
                return NewHitPower;

            float BoneArmor = ba * GetCondition();
            if (/*!fis_zero(ba, EPS) && */ ap > BoneArmor)
            {
                //пуля пробила бронь
                if (!IsGameTypeSingle())
                {
                    float hit_fraction = (ap - BoneArmor) / ap;
                    if (hit_fraction < m_boneProtection->m_fHitFrac)
                        hit_fraction = m_boneProtection->m_fHitFrac;

                    NewHitPower *= hit_fraction;
                    NewHitPower *= m_boneProtection->getBoneProtection(element);
                }

                VERIFY(NewHitPower >= 0.0f);
            }
            else
            {
                //пуля НЕ пробила бронь
                NewHitPower *= m_boneProtection->m_fHitFrac;
                add_wound = false; //раны нет
            }
        }
        else
        {
            float one = 0.1f;
            if (hit_type == ALife::eHitTypeStrike ||
                hit_type == ALife::eHitTypeWound ||
                hit_type == ALife::eHitTypeWound_2 ||
                hit_type == ALife::eHitTypeExplosion)
            {
                one = 1.0f;
            }
            const float protect = GetDefHitTypeProtection(hit_type);
            NewHitPower -= protect * one;

            if (NewHitPower < 0.f)
                NewHitPower = 0.f;
        }

        //увеличить изношенность шлема
        Hit(hit_power, hit_type);
        break;
    }
    case SBoneProtections::HitFractionActorCS:
    {
        if (hit_type == ALife::eHitTypeFireWound)
        {
            const float BoneArmor = m_boneProtection->getBoneArmor(element) * GetCondition();

            if (ap > EPS && ap > BoneArmor)
            {
                //пуля пробила бронь
                const float d_ap = ap - BoneArmor;
                NewHitPower *= (d_ap / ap);

                if (NewHitPower < m_boneProtection->m_fHitFrac)
                    NewHitPower = m_boneProtection->m_fHitFrac;

                if (!IsGameTypeSingle())
                {
                    NewHitPower *= m_boneProtection->getBoneProtection(element);
                }

                if (NewHitPower < 0.0f)
                    NewHitPower = 0.0f;
            }
            else
            {
                //пуля НЕ пробила бронь
                NewHitPower *= m_boneProtection->m_fHitFrac;
                add_wound = false; //раны нет
            }
        }
        else
        {
            float one = 0.1f;
            if (hit_type == ALife::eHitTypeWound ||
                hit_type == ALife::eHitTypeWound_2 ||
                hit_type == ALife::eHitTypeExplosion)
            {
                one = 1.0f;
            }

            const float protect = GetHitTypeProtection(hit_type, element);
            NewHitPower -= protect * one;
            if (NewHitPower < 0.0f)
                NewHitPower = 0.0f;
        }

        //увеличить изношенность шлема
        Hit(NewHitPower, hit_type);
        break;
    }
    case SBoneProtections::HitFraction:
    {
        if (hit_type == ALife::eHitTypeFireWound)
        {
            const float BoneArmor = m_boneProtection->getBoneArmor(element) * GetCondition() * (1 - ap);
            NewHitPower -= BoneArmor;
            if (NewHitPower < hit_power * m_boneProtection->m_fHitFrac)
                NewHitPower = hit_power * m_boneProtection->m_fHitFrac;
        }
        else
        {
            NewHitPower -= GetHitTypeProtection(hit_type, element);
        }

        //увеличить изношенность шлема
        Hit(hit_power, hit_type);
        break;
    }
    } // switch (m_boneProtection->m_hitFracType)

    return NewHitPower;
}

// net1270 (G4.5): компонент `helmet` - фасад (данные в классе), блюпринт `helmet.*`
void CHelmet::add_own_components(gameplay::component_list& list)
{
    inherited::add_own_components(list);
    auto* c = xr_new<gameplay::helmet_component>(*this);
    c->data() = *m_hlm; // net1283 (G4.13): данные - в компоненте
    m_hlm = &c->data();
    list.add(c);
}

void CHelmet::apply_helmet_blueprint()
{
    const gameplay::component_list* list = components();
    if (!list || !list->blueprint().size())
        return;
    const shared_str& bp = list->blueprint();
    for (pcstr key : {"burn_protection", "strike_protection", "shock_protection", "wound_protection",
             "radiation_protection", "telepatic_protection", "chemical_burn_protection", "explosion_protection",
             "fire_wound_protection", "power_loss", "health_restore_speed", "radiation_restore_speed",
             "satiety_restore_speed", "power_restore_speed", "bleeding_restore_speed"})
    {
        string64 line;
        xr_sprintf(line, "helmet.%s", key);
        if (pSettings->line_exist(bp, line))
            *gameplay::helmet_float(*this, key) = pSettings->r_float(bp, line);
    }
    m_HitTypeProtection[ALife::eHitTypeLightBurn] = m_HitTypeProtection[ALife::eHitTypeBurn];
    Msg("net1270 helmet [%s] blueprint [%s]: fire_wound %.3f telepatic %.3f", cNameSect().c_str(), bp.c_str(),
        m_HitTypeProtection[ALife::eHitTypeFireWound], m_HitTypeProtection[ALife::eHitTypeTelepatic]);
}
