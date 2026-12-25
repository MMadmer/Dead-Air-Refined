#include "StdAfx.h"
#include "base/alife_space.h"
#include "xrCore/xr_token.h"

namespace ALife
{
const xr_token hit_types_token[] =
{
    {"burn", eHitTypeBurn},
    {"shock", eHitTypeShock},
    {"strike", eHitTypeStrike},
    {"wound", eHitTypeWound},
    {"radiation", eHitTypeRadiation},
    {"telepatic", eHitTypeTelepatic},
    {"fire_wound", eHitTypeFireWound},
    {"chemical_burn", eHitTypeChemicalBurn},
    {"explosion", eHitTypeExplosion},
    {"wound_2", eHitTypeWound_2},
    {"physic_strike", eHitTypePhysicStrike},
    {"light_burn", eHitTypeLightBurn},
    {nullptr, 0}
};

EHitType g_tfString2HitType(LPCSTR caHitType)
{
    for (const xr_token* type = hit_types_token; type->name; ++type)
        if (!xr_stricmp(caHitType, type->name))
            return EHitType(type->id);

    FATAL_F("Unsupported hit type [%s]!", caHitType);
    return eHitTypeMax;
}

pcstr g_cafHitType2String(EHitType tHitType)
{
    return get_token_name(hit_types_token, tHitType);
}

} // namespace ALife
