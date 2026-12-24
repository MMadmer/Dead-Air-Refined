// hit_immunity.h: класс для тех объектов, которые поддерживают
//				   коэффициенты иммунитета для разных типов хитов
//////////////////////////////////////////////////////////////////////

#pragma once

#include "xrServerEntities/alife_space.h"
#include "hit_immunity_space.h"

class CInifile;

class CHitImmunity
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
    // A hit of no type does no harm.
    float GetHitImmunity(ALife::EHitType hit_type) const
    {
        return hit_type < ALife::eHitTypeMax ? m_HitImmunityKoefs[hit_type] : 0.f;
    }
    void SetHitImmunity(ALife::EHitType hit_type, float value) { m_HitImmunityKoefs[hit_type] = value; }
    float AffectHit(float power, ALife::EHitType hit_type) const { return power * GetHitImmunity(hit_type); }
};
