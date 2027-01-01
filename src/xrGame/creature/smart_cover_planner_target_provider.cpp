////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_planner_target_provider.cpp
//	Created 	: 18.09.2007
//	Author		: Alexander Dudin
//	Description : Target provider for target selector
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_planner_target_provider.h"
#include "creature/smart_cover_animation_planner.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/agent_manager.h"
#include "creature/agent_enemy_manager.h"
#include "item/Weapon.h"
#include "creature/action_planner_script.h"
#include "base/property_storage.h"
#include "xrEngine/ObjectRef.h"
#include "creature/smart_cover_data.h"

namespace smart_cover
{
target_provider::target_provider(animation_planner* object, LPCSTR name,
    StalkerDecisionSpace::EWorldProperties const& world_property, u32 const& loophole_value)
    : inherited(object, name), m_world_property(world_property), m_loophole_value(loophole_value)
{
}

void target_provider::setup(animation_planner* object, CPropertyStorage* storage) { inherited::setup(object, storage); }
void target_provider::initialize()
{
    inherited::initialize();
    m_object->target(m_world_property);
    m_storage->set_property(m_world_property, true);
    m_object->decrease_loophole_value(m_loophole_value);
}

void target_provider::finalize() { inherited::finalize(); }
////////////////////////////////////////////////////////////////////////////
//	class target_idle
////////////////////////////////////////////////////////////////////////////

target_idle::target_idle(animation_planner* object, LPCSTR name,
    StalkerDecisionSpace::EWorldProperties const& world_property, u32 const& loophole_value)
    : inherited(object, name, world_property, loophole_value)
{
}

void target_idle::execute()
{
    inherited::execute();

    if (!completed())
        return;

    m_storage->set_property(StalkerDecisionSpace::eWorldPropertyLoopholeTooMuchTimeFiring, false);
}

////////////////////////////////////////////////////////////////////////////
//	class target_fire
////////////////////////////////////////////////////////////////////////////

target_fire::target_fire(animation_planner* object, LPCSTR name,
    StalkerDecisionSpace::EWorldProperties const& world_property, u32 const& loophole_value)
    : inherited(object, name, world_property, loophole_value)
{
}

void target_fire::initialize()
{
    if (this->m_object->m_object->agent_manager().enemy().several_enemies())
        set_inertia_time(::Random.randI(g_smart_cover->fires_for.x, g_smart_cover->fires_for.y));
    else
        set_inertia_time(0);

    inherited::initialize();
}

void target_fire::execute()
{
    inherited::execute();

    if (!m_inertia_time)
        return;

    if (!completed())
        return;

    if (this->m_object->m_object->ready_to_kill())
    {
        CWeapon* weapon = smart_cast<CWeapon*>(this->m_object->m_object->m_best_item_to_kill.get());
        if (weapon)
        {
            if (weapon->GetAmmoElapsed() <= weapon->GetAmmoMagSize() / g_smart_cover->rounds_left)
                return;
        }
    }

    m_storage->set_property(StalkerDecisionSpace::eWorldPropertyLoopholeTooMuchTimeFiring, true);
}

////////////////////////////////////////////////////////////////////////////
//	class target_fire_no_lookout
////////////////////////////////////////////////////////////////////////////

target_fire_no_lookout::target_fire_no_lookout(animation_planner* object, LPCSTR name,
    StalkerDecisionSpace::EWorldProperties const& world_property, u32 const& loophole_value)
    : inherited(object, name, world_property, loophole_value)
{
}

void target_fire_no_lookout::initialize()
{
    m_storage->set_property(StalkerDecisionSpace::eWorldPropertyLookedOut, false);
    inherited::initialize();
}
} // namespace smart_cover
