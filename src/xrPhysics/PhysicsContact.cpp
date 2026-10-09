#include "StdAfx.h"
// net237 (P1.1): ph::Contact. См. PhysicsContact.h. net743: только контакт Jolt

#include "PhysicsContact.h"
#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)
#include "PHCharacter.h"

bool dxGeomUserData::is_character() const
{
    return ph_object && ph_object->CastType() == CPHObject::tpCharacter;
}

IPHCharacter* dxGeomUserData::character() const
{
    return is_character() ? static_cast<CPHCharacter*>(ph_object) : nullptr;
}

namespace ph
{
// net743 (P9.4d): контакт - только Jolt (контакт ODE удалён); без контакта Jolt - пустые значения
dxGeomUserData* Contact::data1() const { return m_jolt ? jolt()->data1 : nullptr; }
dxGeomUserData* Contact::data2() const { return m_jolt ? jolt()->data2 : nullptr; }
bool Contact::neg_triangle(bool /*first*/, const Fvector* /*static_verts*/, Fvector& /*norm*/, float& /*dist*/) const
{
    return false; // у Jolt нет «продавливания» треугольника (pushing_neg)
}

Fvector Contact::position() const { return m_jolt ? jolt()->position : Fvector().set(0.f, 0.f, 0.f); }
Fvector Contact::normal() const { return m_jolt ? jolt()->normal : Fvector().set(0.f, 1.f, 0.f); }
float Contact::depth() const { return m_jolt ? jolt()->depth : 0.f; }

float Contact::friction() const { return m_jolt ? jolt()->friction : 0.f; }
void Contact::set_friction(float mu)
{
    if (m_jolt)
        jolt()->friction = mu;
}
// мягкость контакта - только у ODE (у Jolt жёсткие контакты)
float Contact::softness_cfm() const { return 0.f; }
void Contact::set_softness_cfm(float /*cfm*/) {}
float Contact::softness_erp() const { return 1.f; }
void Contact::set_softness_erp(float /*erp*/) {}

Fvector ContactGeom::position() const { return m_jolt ? jolt()->position : Fvector().set(0.f, 0.f, 0.f); }
Fvector ContactGeom::normal() const { return m_jolt ? jolt()->normal : Fvector().set(0.f, 1.f, 0.f); }
float ContactGeom::depth() const { return m_jolt ? jolt()->depth : 0.f; }
} // namespace ph
