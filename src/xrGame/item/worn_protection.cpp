// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the worn things take off a blow and off the strength.
#include "StdAfx.h"

#include "item/ActorBackpack.h"
#include "item/ActorHelmet.h"
#include "item/CustomOutfit.h"
#include "object/EntityCondition.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "object/entity_alive.h"
#include "base/combat/Damage.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"
#include "item/carried_data.h"

void CEntityCondition::HitOutfitEffect(combat::Load& load, bool wears)
{
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(m_object);
    if (!pInvOwner)
        return;

    const auto meet = [&](auto* worn)
    {
        if (!worn)
            return;
        const float power = load.power;
        if (combat::through_worn(load, worn->ArmourAgainst(load.type, load.bone)) && wears)
            worn->Hit(power, load.type);
    };
    meet(pInvOwner->GetOutfit());
    meet(smart_cast<CHelmet*>(pInvOwner->inventory().ItemFromSlot(HELMET_SLOT)));

    if (bDebug)
    {
        Msg("new_hit_power = %.3f  hit_type = %s  ap = %.3f", load.power, ALife::g_cafHitType2String(load.type),
            load.piercing);
    }
}

float CEntityCondition::HitPowerEffect(float power_loss)
{
    CInventoryOwner* pInvOwner = smart_cast<CInventoryOwner*>(m_object);
    if (!pInvOwner)
        return power_loss;

    const CCustomOutfit* outfit = pInvOwner->GetOutfit();
    const CHelmet* helmet = smart_cast<CHelmet*>(pInvOwner->inventory().ItemFromSlot(HELMET_SLOT));
    const CBackpack* backpack = pInvOwner->GetBackpack();

    float equipmentFactor = outfit ? outfit->GetPowerLoss() : g_carried_items->bare_power_loss;
    if (helmet)
        equipmentFactor *= helmet->m_fPowerLoss;
    if (backpack)
        equipmentFactor *= backpack->m_fPowerLoss;

    return power_loss * equipmentFactor;
}
