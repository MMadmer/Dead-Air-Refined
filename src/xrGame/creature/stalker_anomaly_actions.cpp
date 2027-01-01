////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_anomaly_actions.cpp
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker anomaly action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/stalker_anomaly_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "object/GameObject.h"
#include "base/stalker_decision_space.h"
#include "object/space_restrictor.h"
#include "item/Inventory.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/sight_manager.h"
#include "level/restricted_object.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sound_player.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_object_registry.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "creature/action_base.h"
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "alife/alife_simulator_base.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrEngine/Feel_Touch.h"
#include "base/inventory_space.h"
#include "base/restriction_space.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrCore/Tuning.h"

using namespace StalkerSpace;
using namespace StalkerDecisionSpace;

namespace
{
// configs\engine\stalker_danger.ltx
struct AnomalyData
{
    Ivector2 looks_for; // ms
    float throws_ahead;

    void Read(const Tuning::Section& in)
    {
        in(looks_for, "looks_for", 0, type_max<s32>);
        in(throws_ahead, "throws_ahead");
    }
};
const Tuning::Table<AnomalyData> g_anomaly{"engine_stalker_anomaly"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CStalkerActionGetOutOfAnomaly
//////////////////////////////////////////////////////////////////////////

CStalkerActionGetOutOfAnomaly::CStalkerActionGetOutOfAnomaly(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionGetOutOfAnomaly::initialize()
{
    inherited::initialize();

    object().sound().remove_active_sounds(u32(eStalkerSoundMaskNoHumming));

    object().movement().set_desired_direction(nullptr);
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_mental_state(eMentalStateDanger);
    object().sight().setup(SightManager::eSightTypeCurrentDirection);
    if (object().memory().enemy().selected() && object().inventory().ActiveItem() && object().best_weapon() &&
        (object().inventory().ActiveItem()->object().ID() == object().best_weapon()->object().ID()))
        object().CObjectHandler::set_goal(eObjectActionIdle, object().best_weapon());
    else
        object().CObjectHandler::set_goal(eObjectActionIdle);
    set_property(eWorldPropertyAnomaly, true);
}

void CStalkerActionGetOutOfAnomaly::finalize()
{
    inherited::finalize();

    if (!object().g_Alive())
        return;

    object().sound().set_sound_mask(0);
}

void CStalkerActionGetOutOfAnomaly::execute()
{
    inherited::execute();
    //
    object().movement().set_path_type(MovementManager::ePathTypeLevelPath);
    object().movement().set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    object().movement().set_body_state(eBodyStateStand);
    object().movement().set_movement_type(eMovementTypeWalk);
    object().movement().set_mental_state(eMentalStateDanger);
    //

    m_temp0.clear();
    m_temp1.clear();

    CSE_ALifeDynamicObject const* const base_alife_object = ai().alife().objects().object(object().ID(), true);
    if (!base_alife_object)
        return;

    CSE_ALifeHumanAbstract const* const alife_object = smart_cast<CSE_ALifeHumanAbstract const*>(base_alife_object);
    if (!alife_object)
        return;

    using ids_type = xr_vector<ALife::_OBJECT_ID>;
    ids_type const& restrictions = alife_object->m_dynamic_in_restrictions;

    xr_vector<IGameObject*>::const_iterator I = object().feel_touch.begin();
    xr_vector<IGameObject*>::const_iterator E = object().feel_touch.end();
    for (; I != E; ++I)
    {
        const CSpaceRestrictor* const zone = anomaly_of(*I);
        if (zone && (zone->restrictor_type() != RestrictionSpace::eRestrictorTypeNone))
        {
            if (!zone->HarmsCreatures())
                continue;

            if (std::find(restrictions.begin(), restrictions.end(), zone->ID()) != restrictions.end())
                continue;

            m_temp0.push_back(zone->ID());
        }
    }

    object().movement().restrictions().add_restrictions(m_temp1, m_temp0);
    object().movement().set_nearest_accessible_position();
}

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDetectAnomaly
//////////////////////////////////////////////////////////////////////////

CStalkerActionDetectAnomaly::CStalkerActionDetectAnomaly(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void CStalkerActionDetectAnomaly::initialize()
{
    inherited::initialize();
    object().sound().remove_active_sounds(u32(eStalkerSoundMaskNoHumming));
    m_inertia_time = Random.randI(g_anomaly->looks_for.x, g_anomaly->looks_for.y);

    Fvector result;
    object().eye_matrix.transform_tiny(result, Fvector().set(0.f, 0.f, g_anomaly->throws_ahead));
    object().throw_target(result, nullptr);
}

void CStalkerActionDetectAnomaly::finalize()
{
    inherited::finalize();

    if (!object().g_Alive())
        return;

    object().CObjectHandler::set_goal(eObjectActionIdle);
    object().sound().set_sound_mask(0);
}

void CStalkerActionDetectAnomaly::execute()
{
    inherited::execute();

    if (completed() || object().memory().enemy().selected())
    {
        set_property(eWorldPropertyAnomaly, false);
        return;
    }

    object().CObjectHandler::set_goal(eObjectActionFire1, object().inventory().ItemFromSlot(BOLT_SLOT));
}
