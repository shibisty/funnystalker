#pragma once

#include "PHBaseBodyEffector.h"
#include <ode/contact.h>

struct SGameMtl;
class CPHContactBodyEffector : public CPHBaseBodyEffector
{
    dContact m_contact;
    float m_recip_flotation;
    SGameMtl* m_material;

public:
    void Init(dBodyID body, const dContact& contact, SGameMtl* material);
    void Merge(const dContact& contact, SGameMtl* material);
    void Apply();
    // net249: актёр на Jolt читает замедление сам (без силы на тело ODE)
    float RecipFlotation() const { return m_recip_flotation; }
    const dContact& Contact() const { return m_contact; }
    const SGameMtl* Material() const { return m_material; }
};
