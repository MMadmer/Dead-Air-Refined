////////////////////////////////////////////////////////////////////////////
//	Module 		: ef_primary.cpp
//	Created 	: 13.06.2003
//  Modified 	: 13.06.2003
//	Author		: Dmitriy Iassenev
//	Description : Primary evaluation function classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Weapon.h"
#include "entity_alive.h"
#include "InventoryOwner.h"
#include "alife_simulator.h"
#include "ef_storage.h"
#include "ai_space.h"
#include "xrAICore/Navigation/game_graph.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "ef_primary.h"
#include "alife_human_brain.h"

namespace
{
// Asks the object of the level, else the entity of the simulation. Nothing when neither is there.
template <typename Object, typename Entity, typename Question>
std::optional<u32> asked_of(Object* object, Entity* entity, Question question)
{
    if (object)
        return question(*object);
    if (entity)
        return question(*entity);
    return std::nullopt;
}
} // namespace

float CBaseFunction::unanswered() const
{
    Msg("! Evaluation function \"%s\" is asked without the object it is about", m_caName);
    return 0.f;
}

float CDistanceFunction::ffGetValue()
{
    auto& objects = ef_storage().non_alife();
    if (objects.member() && objects.enemy())
        return objects.member()->Position().distance_to(objects.enemy()->Position());

    auto& entities = ef_storage().alife();
    if (entities.member() && entities.enemy())
        return entities.member()->base()->Position().distance_to(entities.enemy()->base()->Position());

    return unanswered();
}

float CPersonalHealthFunction::ffGetValue()
{
    if (ef_storage().non_alife().member())
    {
        m_fMaxResultValue = ef_storage().non_alife().member()->GetMaxHealth();
        return (ef_storage().non_alife().member()->GetfHealth());
    }
    else
    {
        const CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract =
            smart_cast<const CSE_ALifeMonsterAbstract*>(ef_storage().alife().member());
        if (!l_tpALifeMonsterAbstract)
            return unanswered();
        m_fMaxResultValue = l_tpALifeMonsterAbstract->g_MaxHealth();
        return (l_tpALifeMonsterAbstract->get_health());
    }
}

float CPersonalMoraleFunction::ffGetValue()
{
    if (ef_storage().non_alife().member())
        return (ef_storage().non_alife().member()->m_fMorale);
    else
    {
        const CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract =
            smart_cast<const CSE_ALifeMonsterAbstract*>(ef_storage().alife().member());
        if (!l_tpALifeMonsterAbstract)
            return unanswered();
        return (l_tpALifeMonsterAbstract->m_fMorale);
    }
}

float CPersonalCreatureTypeFunction::ffGetValue()
{
    const auto result = asked_of(ef_storage().non_alife().member(), ef_storage().alife().member(),
        [](const auto& who) { return who.ef_creature_type(); });
    if (!result)
        return unanswered();

    VERIFY(float(*result) < m_fMaxResultValue + 1);
    return float(*result);
}

u32 CPersonalWeaponTypeFunction::dwfGetWeaponType()
{
    const auto result = asked_of(ef_storage().non_alife().member_item(), ef_storage().alife().member_item(),
        [](const auto& item) { return item.ef_weapon_type(); });
    return result ? *result : u32(unanswered());
}

float CPersonalWeaponTypeFunction::ffGetTheBestWeapon()
{
    u32 dwBestWeapon = 0;

    if (ef_storage().non_alife().member() && ef_storage().non_alife().member_item())
        return (float(dwfGetWeaponType()));

    if (ef_storage().non_alife().member())
    {
        const CInventoryOwner* tpInventoryOwner = smart_cast<const CInventoryOwner*>(ef_storage().non_alife().member());
        if (tpInventoryOwner)
        {
            u16 I = tpInventoryOwner->inventory().FirstSlot();
            u16 E = tpInventoryOwner->inventory().LastSlot();
            for (; I <= E; ++I)
            {
                PIItem iitem = tpInventoryOwner->inventory().ItemFromSlot(I);
                if (iitem)
                {
                    CWeapon* tpCustomWeapon = smart_cast<CWeapon*>(iitem);
                    if (tpCustomWeapon &&
                        (tpCustomWeapon->GetSuitableAmmoTotal(true) > tpCustomWeapon->GetAmmoMagSize() / 10))
                    {
                        ef_storage().non_alife().member_item() = tpCustomWeapon;
                        u32 dwCurrentBestWeapon = dwfGetWeaponType();
                        if (dwCurrentBestWeapon > dwBestWeapon)
                            dwBestWeapon = dwCurrentBestWeapon;
                        ef_storage().non_alife().member_item() = nullptr;
                    }
                }
            }
        }
    }
    return (float(dwBestWeapon));
}

float CPersonalWeaponTypeFunction::ffGetValue()
{
    float result;
    if (ef_storage().non_alife().member())
        if (ef_storage().non_alife().member()->natural_weapon())
            result = (float)ef_storage().non_alife().member()->ef_weapon_type();
        else
            result = ffGetTheBestWeapon();
    else
    {
        if (!ef_storage().alife().member())
            return unanswered();
        if (ef_storage().alife().member()->natural_weapon())
            result = (float)ef_storage().alife().member()->ef_weapon_type();
        else
            result = ffGetTheBestWeapon();
    }
    VERIFY(result < m_fMaxResultValue + 1.f);
    return (result);
}

float CPersonalAccuracyFunction::ffGetValue()
{
    if (ef_storage().non_alife().member())
        return (ef_storage().non_alife().member()->m_fAccuracy);
    else
    {
        const CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract =
            smart_cast<const CSE_ALifeMonsterAbstract*>(ef_storage().alife().member());
        if (!l_tpALifeMonsterAbstract)
            return unanswered();
        return (l_tpALifeMonsterAbstract->m_fAccuracy);
    }
}

float CPersonalIntelligenceFunction::ffGetValue()
{
    if (ef_storage().non_alife().member())
        return (ef_storage().non_alife().member()->m_fIntelligence);
    else
    {
        const CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract =
            smart_cast<const CSE_ALifeMonsterAbstract*>(ef_storage().alife().member());
        if (!l_tpALifeMonsterAbstract)
            return unanswered();
        return (l_tpALifeMonsterAbstract->m_fIntelligence);
    }
}

float CPersonalRelationFunction::ffGetValue()
{
#pragma todo("Dima to Dima : Implement relation function")
    return (0);
}

float CPersonalGreedFunction::ffGetValue()
{
#pragma todo("Dima to Dima : Implement greed function")
    return (0);
}

float CPersonalAggressivenessFunction::ffGetValue()
{
#pragma todo("Dima to Dima : Implement aggressiveness function")
    return (0);
}

float CEnemyEquipmentCostFunction::ffGetValue()
{
#pragma todo("Dima to Dima : Implement enemy equipment cost function")
    return (0);
}

float CEnemyRukzakWeightFunction::ffGetValue()
{
    float m_fLastValue;
    if (ef_storage().non_alife().member())
    {
        const CInventoryOwner* tpInventoryOwner = smart_cast<const CInventoryOwner*>(ef_storage().non_alife().member());
        if (tpInventoryOwner)
            m_fLastValue = tpInventoryOwner->inventory().TotalWeight();
        else
            m_fLastValue = 0;
    }
    else
    {
        m_fLastValue = 0;
    }
    return (m_fLastValue);
}

float CEnemyAnomalityFunction::ffGetValue()
{
#pragma todo("Dima to Dima : Implement enemy anomality function")
    return (0);
}

float CGraphPointType0::ffGetValue()
{
    const CSE_ALifeObject* object = ef_storage().alife().member_item();
    if (!object)
        return unanswered();
    return (ai().game_graph().vertex(object->m_tGraphID)->vertex_type()[0]);
}

float CPersonalEyeRange::ffGetValue()
{
    const CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract =
        smart_cast<const CSE_ALifeMonsterAbstract*>(ef_storage().alife().member());
    if (!l_tpALifeMonsterAbstract)
        return unanswered();
    return (l_tpALifeMonsterAbstract->m_fEyeRange);
}

float CPersonalMaxHealth::ffGetValue()
{
    CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract =
        smart_cast<CSE_ALifeMonsterAbstract*>(ef_storage().alife().member());
    if (!l_tpALifeMonsterAbstract)
        return unanswered();
    const CSE_ALifeGroupAbstract* l_tpALifeGroupAbstract =
        smart_cast<const CSE_ALifeGroupAbstract*>(ef_storage().alife().member());
    if (!l_tpALifeGroupAbstract)
        return (l_tpALifeMonsterAbstract->m_fMaxHealthValue);
    else
        return (l_tpALifeMonsterAbstract->m_fMaxHealthValue * l_tpALifeGroupAbstract->m_wCount);
}

u32 CPersonalMaxHealth::dwfGetDiscreteValue(u32 dwDiscretizationValue)
{
    float fTemp = ffGetValue();
    if (fTemp <= m_fMinResultValue)
        return (0);
    else if (fTemp >= m_fMaxResultValue)
        return (dwDiscretizationValue - 1);
    else
    {
        if (fTemp <= 30)
            return (iFloor(1 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 50)
            return (iFloor(2 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 80)
            return (iFloor(3 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 100)
            return (iFloor(4 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 150)
            return (iFloor(5 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 250)
            return (iFloor(6 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 500)
            return (iFloor(7 * float(dwDiscretizationValue) / 10 + .5f));
        if (fTemp <= 750)
            return (iFloor(8 * float(dwDiscretizationValue) / 10 + .5f));
        return (iFloor(9 * float(dwDiscretizationValue) / 10 + .5f));
    }
}

float CEquipmentType::ffGetValue()
{
    const auto result = asked_of(ef_storage().non_alife().member_item(), ef_storage().alife().member_item(),
        [](const auto& item) { return item.ef_equipment_type(); });
    if (!result)
        return unanswered();

    VERIFY(float(*result) < m_fMaxResultValue + 1.f);
    return float(*result);
}

float CItemDeterioration::ffGetValue()
{
    if (ef_storage().non_alife().member_item())
    {
        const CWeapon* weapon = smart_cast<const CWeapon*>(ef_storage().non_alife().member_item());
        if (weapon)
            return (1.f - weapon->GetCondition());

#pragma todo("Dima to Dima : Append ItemDeterioration with non-ALife non-weapon branch")
        return (0.f);
    }
    else
    {
        const CSE_ALifeInventoryItem* l_tpALifeInventoryItem =
            smart_cast<const CSE_ALifeInventoryItem*>(ef_storage().alife().member_item());
        if (!l_tpALifeInventoryItem)
            return unanswered();
        return (l_tpALifeInventoryItem->m_fDeteriorationValue);
    }
}

float CEquipmentPreference::ffGetValue()
{
    if (ef_storage().non_alife().member())
    {
#pragma todo("Dima to Dima : Append EquipmentPreference with non-ALife branch")
        return (0);
    }
    else
    {
        CSE_ALifeHumanAbstract* l_tpALifeHumanAbstract =
            smart_cast<CSE_ALifeHumanAbstract*>(ef_storage().alife().member());
        if (!l_tpALifeHumanAbstract)
            return unanswered();
        return (l_tpALifeHumanAbstract->brain()
                    .m_cpEquipmentPreferences[ef_storage().m_pfEquipmentType->dwfGetDiscreteValue()]);
    }
}

float CMainWeaponType::ffGetValue()
{
    const auto result = asked_of(ef_storage().non_alife().member_item(), ef_storage().alife().member_item(),
        [](const auto& item) { return item.ef_main_weapon_type(); });
    if (!result)
        return unanswered();

    VERIFY(float(*result) < m_fMaxResultValue + 1.f);
    return float(*result);
}

float CMainWeaponPreference::ffGetValue()
{
    if (ef_storage().non_alife().member())
    {
#pragma todo("Dima to Dima : Append MainWeaponPreference with non-ALife branch")
        return (0);
    }
    else
    {
        CSE_ALifeHumanAbstract* l_tpALifeHumanAbstract =
            smart_cast<CSE_ALifeHumanAbstract*>(ef_storage().alife().member());
        if (!l_tpALifeHumanAbstract)
            return unanswered();
        return (l_tpALifeHumanAbstract->brain()
                    .m_cpMainWeaponPreferences[ef_storage().m_pfMainWeaponType->dwfGetDiscreteValue(
                        iFloor(ef_storage().m_pfMainWeaponType->ffGetMaxResultValue() + .5f))]);
    }
}

float CItemValue::ffGetValue()
{
    if (ef_storage().non_alife().member())
    {
#pragma todo("Dima to Dima : Append ItemValue with non-ALife branch")
        return (0);
    }
    else
    {
        const CSE_ALifeInventoryItem* l_tpALifeInventoryItem =
            smart_cast<const CSE_ALifeInventoryItem*>(ef_storage().alife().member_item());
        if (!l_tpALifeInventoryItem)
            return unanswered();
        return (float(l_tpALifeInventoryItem->m_dwCost));
    }
}

float CWeaponAmmoCount::ffGetValue()
{
    // Neither side counts the ammunition: the simulation's people have none the game keeps track of.
    return (0);
}

u32 CWeaponAmmoCount::dwfGetDiscreteValue(u32 dwDiscretizationValue)
{
    float fTemp = ffGetValue();
    if (fTemp <= m_fMinResultValue)
        return (0);
    else if (fTemp >= m_fMaxResultValue)
        return (dwDiscretizationValue - 1);
    else
    {
        const CSE_ALifeItemWeapon* l_tpALifeItemWeapon =
            smart_cast<const CSE_ALifeItemWeapon*>(ef_storage().alife().member_item());
        if (l_tpALifeItemWeapon && l_tpALifeItemWeapon->m_caAmmoSections)
        {
            string32 S;
            _GetItem(l_tpALifeItemWeapon->m_caAmmoSections, 0, S);
            u32 l_dwBoxSize = def_of<AmmoDef>(S).box_size;
            if (fTemp <= 3 * l_dwBoxSize)
                return (iFloor(1 * float(dwDiscretizationValue) / 10 + .5f));
            return (iFloor(2 * float(dwDiscretizationValue) / 10 + .5f));
        }
        else
            return (dwDiscretizationValue - 1);
    }
}

float CEnemyAnomalyType::ffGetValue()
{
    const auto result = asked_of(ef_storage().non_alife().enemy(), ef_storage().alife().enemy(),
        [](const auto& who) { return who.ef_anomaly_type(); });
    if (!result)
        return unanswered();

    VERIFY(float(*result) < m_fMaxResultValue + 1.f);
    return float(*result);
}

float CDetectorType::ffGetValue()
{
    if (ef_storage().non_alife().member())
    {
        if (!ef_storage().non_alife().member_item())
            return (0);
    }
    else
    {
        if (!ef_storage().alife().member_item())
            return (0);
    }

    u32 result;
    if (ef_storage().non_alife().member())
        if (ef_storage().non_alife().member()->natural_detector())
            result = ef_storage().non_alife().member()->ef_detector_type();
        else
            result = ef_storage().non_alife().member_item()->ef_detector_type();
    else
    {
        if (!ef_storage().alife().member())
            return unanswered();
        if (ef_storage().alife().member()->natural_detector())
            result = ef_storage().alife().member()->ef_detector_type();
        else
            result = ef_storage().alife().member_item()->ef_detector_type();
    }
    VERIFY(float(result) < m_fMaxResultValue + 1.f);
    return (float(result));
}

float CEnemyDistanceToGraphPoint::ffGetValue()
{
    CSE_ALifeDynamicObject* l_tpALifeDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(ef_storage().alife().enemy());
    if (!l_tpALifeDynamicObject)
        return unanswered();
    if (l_tpALifeDynamicObject->m_fDistance < 5.f)
        return (0);
    if (l_tpALifeDynamicObject->m_fDistance < 10.f)
        return (1);
    if (l_tpALifeDynamicObject->m_fDistance < 15.f)
        return (2);
    if (l_tpALifeDynamicObject->m_fDistance < 20.f)
        return (3);
    return (4);
}
