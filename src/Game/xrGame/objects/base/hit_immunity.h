// hit_immunity.h: класс для тех объектов, которые поддерживают
//				   коэффициенты иммунитета для разных типов хитов
//////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "alife_space.h"
#include "hit_immunity_space.h"

class CInifile;

class XRGAMEPLAY_API CHitImmunity
{
    //коэффициенты на которые домножается хит
    //при соответствующем типе воздействия
    //(для защитных костюмов и специфичных животных)
private:
    HitImmunity::HitTypeSVec m_HitImmunityKoefs;

public:
    CHitImmunity();
    virtual ~CHitImmunity() = default;

    void LoadImmunities(const char* section, const CInifile* ini, bool invert = false);
    void AddImmunities(const char* section, const CInifile* ini, bool invert = false);
    float GetHitImmunity(ALife::EHitType hit_type) const { return m_HitImmunityKoefs[hit_type]; }
    // net1269 (G4.3): блюпринт поверх секции - ключи `<prefix><тип>_immunity` (artefact.burn_immunity, ...), что есть
    void OverrideImmunities(const char* section, const char* prefix, const CInifile* ini);
    float AffectHit(float power, ALife::EHitType hit_type) const { return power * GetHitImmunity(hit_type); }
};
