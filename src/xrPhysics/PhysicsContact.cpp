#include "StdAfx.h"
// net237 (P1.1): ph::Contact над dContact (ODE). См. PhysicsContact.h.

#include "PhysicsContact.h"
#include "ExtendedGeom.h"
#include "CalculateTriangle.h"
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
namespace
{
dContact& ode(const Contact& c) { return *static_cast<dContact*>(c.native()); }
} // namespace

dxGeomUserData* Contact::data1() const
{
    return m_jolt ? jolt()->data1 : PHRetrieveGeomUserData(ode(*this).geom.g1);
}
dxGeomUserData* Contact::data2() const
{
    return m_jolt ? jolt()->data2 : PHRetrieveGeomUserData(ode(*this).geom.g2);
}
bool Contact::neg_triangle(bool first, const Fvector* static_verts, Fvector& norm, float& dist) const
{
    if (m_jolt)
        return false; // у Jolt нет «продавливания» треугольника (pushing_neg)
    // net238: было в CCustomRocket::ObjectContactCallback - CalculateTriangle(ud->neg_tri, g, ...)
    const dContact& c = ode(*this);
    dxGeom* g = first ? c.geom.g1 : c.geom.g2;
    const dxGeomUserData* ud = first ? data1() : data2();
    if (!ud || !ud->pushing_neg)
        return false;
    Triangle tri;
    CalculateTriangle(ud->neg_tri, g, tri, static_verts);
    norm = cast_fv(tri.norm);
    dist = tri.dist;
    return true;
}

Fvector Contact::position() const { return m_jolt ? jolt()->position : cast_fv(ode(*this).geom.pos); }
Fvector Contact::normal() const { return m_jolt ? jolt()->normal : cast_fv(ode(*this).geom.normal); }
float Contact::depth() const { return m_jolt ? jolt()->depth : ode(*this).geom.depth; }

float Contact::friction() const { return m_jolt ? jolt()->friction : ode(*this).surface.mu; }
void Contact::set_friction(float mu)
{
    if (m_jolt)
        jolt()->friction = mu;
    else
        ode(*this).surface.mu = mu;
}
// мягкость контакта - только у ODE (у Jolt жёсткие контакты)
float Contact::softness_cfm() const { return m_jolt ? 0.f : ode(*this).surface.soft_cfm; }
void Contact::set_softness_cfm(float cfm)
{
    if (!m_jolt)
        ode(*this).surface.soft_cfm = cfm;
}
float Contact::softness_erp() const { return m_jolt ? 1.f : ode(*this).surface.soft_erp; }
void Contact::set_softness_erp(float erp)
{
    if (!m_jolt)
        ode(*this).surface.soft_erp = erp;
}

namespace
{
const dContactGeom& ode(const ContactGeom& c) { return *static_cast<const dContactGeom*>(c.native()); }
} // namespace

Fvector ContactGeom::position() const { return m_jolt ? jolt()->position : cast_fv(ode(*this).pos); }
Fvector ContactGeom::normal() const { return m_jolt ? jolt()->normal : cast_fv(ode(*this).normal); }
float ContactGeom::depth() const { return m_jolt ? jolt()->depth : ode(*this).depth; }
} // namespace ph
