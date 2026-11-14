#include "pch_script.h"

#include "CustomOutfit.h"
#include "ActorHelmet.h"

IMPLEMENT_SCRIPT_REGISTER_NODE(CCustomOutfit, CGameObject) // net1257
void CCustomOutfit::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CCustomOutfit, CGameObject>("CCustomOutfit")
            .def(constructor<>())
            .property("m_fPowerLoss", +[](const CCustomOutfit& o) { return o.m_out->power_loss; }, +[](CCustomOutfit& o, float v) { o.m_out->power_loss = v; }) // net1275
            .property("m_additional_weight", +[](const CCustomOutfit& o) { return o.m_out->additional_weight; }, +[](CCustomOutfit& o, float v) { o.m_out->additional_weight = v; }) // net1275
            .property("m_additional_weight2", +[](const CCustomOutfit& o) { return o.m_out->additional_weight2; }, +[](CCustomOutfit& o, float v) { o.m_out->additional_weight2 = v; }) // net1275
            .property("m_fHealthRestoreSpeed", +[](const CCustomOutfit& o) { return o.m_out->restore.health; }, +[](CCustomOutfit& o, float v) { o.m_out->restore.health = v; }) // net1275
            .property("m_fRadiationRestoreSpeed", +[](const CCustomOutfit& o) { return o.m_out->restore.radiation; }, +[](CCustomOutfit& o, float v) { o.m_out->restore.radiation = v; }) // net1275
            .property("m_fSatietyRestoreSpeed", +[](const CCustomOutfit& o) { return o.m_out->restore.satiety; }, +[](CCustomOutfit& o, float v) { o.m_out->restore.satiety = v; }) // net1275
            .property("m_fPowerRestoreSpeed", +[](const CCustomOutfit& o) { return o.m_out->restore.power; }, +[](CCustomOutfit& o, float v) { o.m_out->restore.power = v; }) // net1275
            .property("m_fBleedingRestoreSpeed", +[](const CCustomOutfit& o) { return o.m_out->restore.bleeding; }, +[](CCustomOutfit& o, float v) { o.m_out->restore.bleeding = v; }) // net1275
            .def_readonly("bIsHelmetAvaliable", &CCustomOutfit::bIsHelmetAvaliable)
            .def("BonePassBullet", &CCustomOutfit::BonePassBullet)
            .def("get_artefact_count", &CCustomOutfit::get_artefact_count)
            .def("GetDefHitTypeProtection", +[](CCustomOutfit* self, int hit_type)
            {
                return self->GetDefHitTypeProtection(ALife::EHitType(hit_type));
            })
            .def("GetHitTypeProtection", +[](CCustomOutfit* self, int hit_type, pcstr element)
            {
                const u16 elem = u16(size_t(element));
                return self->GetHitTypeProtection(ALife::EHitType(hit_type), elem);
            })
            .def("GetBoneArmor", &CCustomOutfit::GetBoneArmor)
    ];
}

IMPLEMENT_SCRIPT_REGISTER_NODE(CHelmet, CGameObject) // net1257
void CHelmet::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CHelmet, CGameObject>("CHelmet")
            .def(constructor<>())
            .property("m_fPowerLoss", +[](const CHelmet& o) { return o.m_hlm->power_loss; }, +[](CHelmet& o, float v) { o.m_hlm->power_loss = v; }) // net1283
            .property("m_fHealthRestoreSpeed", +[](const CHelmet& o) { return o.m_hlm->restore.health; }, +[](CHelmet& o, float v) { o.m_hlm->restore.health = v; }) // net1283
            .property("m_fRadiationRestoreSpeed", +[](const CHelmet& o) { return o.m_hlm->restore.radiation; }, +[](CHelmet& o, float v) { o.m_hlm->restore.radiation = v; }) // net1283
            .property("m_fSatietyRestoreSpeed", +[](const CHelmet& o) { return o.m_hlm->restore.satiety; }, +[](CHelmet& o, float v) { o.m_hlm->restore.satiety = v; }) // net1283
            .property("m_fPowerRestoreSpeed", +[](const CHelmet& o) { return o.m_hlm->restore.power; }, +[](CHelmet& o, float v) { o.m_hlm->restore.power = v; }) // net1283
            .property("m_fBleedingRestoreSpeed", +[](const CHelmet& o) { return o.m_hlm->restore.bleeding; }, +[](CHelmet& o, float v) { o.m_hlm->restore.bleeding = v; }) // net1283
            .def("GetDefHitTypeProtection", +[](CHelmet* self, int hit_type)
            {
                return self->GetDefHitTypeProtection(ALife::EHitType(hit_type));
            })
            .def("GetHitTypeProtection", +[](CHelmet* self, int hit_type, pcstr element)
            {
                const u16 elem = u16(size_t(element));
                return self->GetHitTypeProtection(ALife::EHitType(hit_type), elem);
            })
            .def("GetBoneArmor", &CHelmet::GetBoneArmor)
    ];
}
