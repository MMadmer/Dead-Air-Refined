////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_death_actions.cpp
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker death action classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_death_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/stalker_decision_space.h"
#include "object/GameObject.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "xrEngine/xr_level_controller.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/action_base.h"
#include "object/Entity.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/inventory_space.h"
#include "xrCore/Tuning.h"

using namespace StalkerDecisionSpace;

namespace
{
// configs\engine\stalker.ltx
struct DeathData
{
    u32 fires_for; // ms

    void Read(const Tuning::Section& in) { in(fires_for, "fires_for"); }
};
const Tuning::Table<DeathData> g_death{"engine_stalker_death"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDead
//////////////////////////////////////////////////////////////////////////

CStalkerActionDead::CStalkerActionDead(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
bool CStalkerActionDead::fire() const
{
    if (object().inventory().TotalWeight() <= 0)
        return (false);

    CWeapon* weapon = smart_cast<CWeapon*>(object().inventory().ActiveItem());
    if (!weapon)
        return (false);

    if (!weapon->GetAmmoElapsed())
        return (false);

    if (!object().hammer_is_clutched())
        return (false);

    if (!object().character_physics_support()->can_drop_active_weapon())
        return (true);

    if (Device.dwTimeGlobal - object().GetLevelDeathTime() > g_death->fires_for)
        return (false);

    return (true);
}

void CStalkerActionDead::initialize()
{
    inherited::initialize();

    if (object().getDestroy())
        return;

    if (!fire())
        return;

    object().inventory().Action(kWPN_FIRE, CMD_START);

    u16 I = object().inventory().FirstSlot();
    u16 E = object().inventory().LastSlot();
    for (; I <= E; ++I)
    {
        if (I == object().inventory().GetActiveSlot())
            continue;

        PIItem item = object().inventory().ItemFromSlot(I);
        if (item)
            object().inventory().Ruck(item);
    }
}

void CStalkerActionDead::execute()
{
    inherited::execute();

    if (object().getDestroy())
        return;

    object().movement().enable_movement(false);

    if (fire())
        return;

    if (!object().character_physics_support()->can_drop_active_weapon())
        return;

    u16 I = object().inventory().FirstSlot();
    u16 E = object().inventory().LastSlot();
    for (; I <= E; ++I)
    {
        PIItem item = object().inventory().ItemFromSlot(I);
        if (!item)
            continue;

        if (I == object().inventory().GetActiveSlot())
        {
            item->SetDropManual(TRUE);
            continue;
        }
        object().inventory().Ruck(item);
    }

    set_property(eWorldPropertyDead, true);
}
