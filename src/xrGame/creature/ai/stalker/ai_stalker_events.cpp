////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_events.cpp
//	Created 	: 26.02.2003
//  Modified 	: 26.02.2003
//	Author		: Dmitriy Iassenev
//	Description : Events handling for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "item/Inventory.h"
#include "base/xrMessages.h"
#include "object/ShootingObject.h"
#include "object/Level.h"
#include "base/ai_monster_space.h"
#include "object/CharacterPhysicsSupport.h"
#include "creature/AI_PhraseDialogManager.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/object_handler.h"
#include "player/PhraseDialogManager.h"
#include "object/script_entity.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

using namespace StalkerSpace;
using namespace MonsterSpace;

#define SILENCE

namespace
{
// configs\engine\stalker.ltx
struct TouchData
{
    u32 rest_dropped; // ms

    void Read(const Tuning::Section& in) { in(rest_dropped, "rest_dropped"); }
};
const Tuning::Table<TouchData> g_touch{"engine_stalker_touch"};
} // namespace

void CAI_Stalker::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CInventoryOwner::OnEvent(event);

    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        IGameObject* O = Level().Objects.net_Find(event.as<GameEvent::Object>().id);

        R_ASSERT(O);

#ifndef SILENCE
        Msg("Trying to take - %s (%d)", *O->cName(), O->ID());
#endif
        CGameObject* _O = smart_cast<CGameObject*>(O);
        if (inventory().CanTakeItem(smart_cast<CInventoryItem*>(_O)))
        {
            O->H_SetParent(this);
            inventory().Take(_O, true, false);
            if (!inventory().ActiveItem() && GetScriptControl() && smart_cast<CShootingObject*>(O))
                CObjectHandler::set_goal(eObjectActionIdle, _O);

            on_after_take(_O);
#ifndef SILENCE
            Msg("TAKE - %s (%d)", *O->cName(), O->ID());
#endif
        }
        else
        {
            Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ O->ID() } });

#ifndef SILENCE
            Msg("TAKE - can't take! - Dropping for valid server information %s (%d)", *O->cName(), O->ID());
#endif
        }
        break;
    }
    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        IGameObject* O = Level().Objects.net_Find(id);
        if (!O)
            break;

        bool dont_create_shell = (event.type == GE_TRADE_SELL) || just_before_destroy;

        O->SetTmpPreDestroy(just_before_destroy);
        on_ownership_reject(O, dont_create_shell);

        break;
    }
    }
}

void CAI_Stalker::on_ownership_reject(IGameObject* O, bool just_before_destroy)
{
    m_pPhysics_support->in_UpdateCL();
    IKinematics* const kinematics = smart_cast<IKinematics*>(Visual());
    kinematics->CalculateBones_Invalidate();
    kinematics->CalculateBones(true);

    CGameObject* const game_object = smart_cast<CGameObject*>(O);
    VERIFY(game_object);

    if (!inventory().DropItem(game_object, just_before_destroy, just_before_destroy))
        return;

    if (O->getDestroy())
        return;

    feel_touch_deny(O, g_touch->rest_dropped);
}

void CAI_Stalker::generate_take_event(IGameObject const* const object) const
{
    Level().Post({ GE_OWNERSHIP_TAKE, ID(), GameEvent::Object{ object->ID() } });
}

void CAI_Stalker::DropItemSendMessage(IGameObject* O)
{
    if (!O || !O->H_Parent() || (this != O->H_Parent()))
        return;

#ifndef SILENCE
    Msg("Dropping item!");
#endif
    // We doesn't have similar weapon - pick up it
    Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ O->ID() } });
}

void CAI_Stalker::UpdateAvailableDialogs(CPhraseDialogManager* partner)
{
    CAI_PhraseDialogManager::UpdateAvailableDialogs(partner);
}

void CAI_Stalker::feel_touch_new(IGameObject* O)
{
    if (!g_Alive())
        return;
    if ((O->GetSpatialData().type | STYPE_VISIBLEFORAI) != O->GetSpatialData().type)
        return;

    // Now, test for game specific logical objects to minimize traffic
    CInventoryItem* I = smart_cast<CInventoryItem*>(O);

    if (!wounded() && !critically_wounded() && I && I->useful_for_NPC() && can_take(I))
    {
#ifndef SILENCE
        Msg("Taking item %s (%d)!", I->object().cName().c_str(), I->object().ID());
#endif
        generate_take_event(O);
        return;
    }

    VERIFY2(std::find(m_ignored_touched_objects.begin(), m_ignored_touched_objects.end(), O) ==
            m_ignored_touched_objects.end(),
        make_string("object %s is already in ignroed touched objects list", O->cName().c_str()));
    erase_lost(m_ignored_touched_objects, std::identity{});
    m_ignored_touched_objects.emplace_back(O);
}
