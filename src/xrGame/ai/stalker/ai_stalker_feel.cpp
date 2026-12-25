////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_feel.cpp
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : Feelings for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "ai_stalker.h"
#include "inventory_item.h"
#include "memory_manager.h"
#include "visual_memory_manager.h"
#include "sight_manager.h"
#include "stalker_movement_manager_smart_cover.h"
#include "da_ai_knowledge.h"
#include "da_ai_senses.h"
#include "ai/perception/beliefs.h"
#include "ai/perception/eye.h"
#include "ai_monster_space.h"
#include "CustomMonster.h"
#include "entity_alive.h"
#include "GameObject.h"
#include "InventoryOwner.h"
#include "stalker_movement_manager_base.h"

#ifdef DEBUG
#include "ai_debug.h"
#include "stalker_animation_manager.h"
extern Flags32 psAI_Flags;
#endif // DEBUG

Perception::Notice CAI_Stalker::eye_notices(IGameObject& object)
{
    return object.cast_entity_alive() || object.cast_inventory_item() ? Perception::Notice::Look : Perception::Notice::Nothing;
}

// People trace like bullets, back faces too, and what hides a body in part slows the recognition down instead of stopping
// it.
Perception::Watcher::Rays CAI_Stalker::eye_rays()
{
    const Rays rays = inherited::eye_rays();
    return {DaAi::Sense::vision_threshold(*this, rays.threshold), DaAi::Sense::ray_flags(), rays.carrier};
}

const IGameObject* CAI_Stalker::eye_keeps_on() { return DaAi::Sense::retraced(*this); }

const Perception::Belief* CAI_Stalker::belief(u16 id) const { return DaAi::Know::belief(*this, id); }

void CAI_Stalker::learn(const CEntityAlive& creature, const Perception::Estimate& word)
{
    DaAi::Know::observe(*this, &creature, word);
}

void CAI_Stalker::renderable_Parts(SceneParts& parts)
{
    inherited::renderable_Parts(parts);
    CInventoryOwner::renderable_Parts(parts);
}

#ifdef DEBUG
void CAI_Stalker::renderable_Drawn()
{
    inherited::renderable_Drawn();
    if (g_Alive() && psAI_Flags.test(aiAnimationStats))
        animation().add_animation_stats();
}
#endif

void CAI_Stalker::Exec_Look(float dt) { sight().Exec_Look(dt); }
bool CAI_Stalker::bfCheckForNodeVisibility(u32 dwNodeID, bool bIfRayPick)
{
    return (memory().visual().visible(dwNodeID, movement().m_head.current.yaw, ffGetFov()));
}

bool CAI_Stalker::feel_touch_contact(IGameObject* O)
{
    if (!m_take_items_enabled && smart_cast<CInventoryItem*>(O))
        return (false);

    if (O == this)
        return (false);

    if (!inherited::feel_touch_contact(O))
        return (false);

    CGameObject* game_object = smart_cast<CGameObject*>(O);
    if (!game_object)
        return (false);

    return (game_object->feel_touch_on_contact(this));
}

bool CAI_Stalker::feel_touch_on_contact(IGameObject* O)
{
    VERIFY(O != this);

    if ((O->GetSpatialData().type | STYPE_VISIBLEFORAI) != O->GetSpatialData().type)
        return (false);

    return (inherited::feel_touch_on_contact(O));
}

void CAI_Stalker::feel_touch_delete(IGameObject* O)
{
    ignored_touched_objects_type::iterator i =
        std::find(m_ignored_touched_objects.begin(), m_ignored_touched_objects.end(), O);
    if (i == m_ignored_touched_objects.end())
        return;

    m_ignored_touched_objects.erase(i);
}
