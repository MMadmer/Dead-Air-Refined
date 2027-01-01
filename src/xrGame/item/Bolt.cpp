#include "StdAfx.h"
#include "xrCommon/xr_hash_map.h"
#include "item/Bolt.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrEngine/xr_level_controller.h"
#include "level/Actor_Flags.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/item_events.h"
#include "item/InventoryOwner.h"
#include "object/IPlayer.h"
#include "object/item_brief.h"
#include "object/PhysicsShellHolder.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrEngine/ObjectRef.h"
#include "base/xrMessages.h"
#include "object/entity_alive.h"
#include "item/carried_data.h"
#include "item/thrown_data.h"

namespace
{
xr_flat_hash_map<shared_str, bool> infiniteBoltSections;
shared_str lastConsumedBoltSection;
bool infiniteBoltRestockRequested = false;
u32 infiniteBoltRestockRequestFrame = 0;

bool is_infinite_bolt(const shared_str& section)
{
    if (!psActorFlags.test(AF_FINITE_BOLTS))
        return true;

    return infiniteBoltSections.try_emplace(
        section, pSettings->read_if_exists<bool>(section, "infinite", false)).first->second;
}
}

void RequestInfiniteBoltRestock()
{
    infiniteBoltRestockRequested = true;
    infiniteBoltRestockRequestFrame = Device.dwFrame;
}

void EnsureInfiniteBoltRestock(IPlayer& player)
{
    const CEntityAlive& actor = player.body();
    if (!infiniteBoltRestockRequested || psActorFlags.test(AF_FINITE_BOLTS) || !actor.g_Alive() ||
        !player.carrier().use_bolts() ||
        Device.dwFrame - infiniteBoltRestockRequestFrame < 2)
    {
        return;
    }

    for (CInventoryItem* item : player.carrier().inventory().m_all)
    {
        CBolt* bolt = smart_cast<CBolt*>(item);
        if (bolt && !bolt->getDestroy())
        {
            infiniteBoltRestockRequested = false;
            return;
        }
    }

    const shared_str& section = lastConsumedBoltSection.size() ? lastConsumedBoltSection : g_carried_items->bolt;
    Level().spawn_item(section.c_str(), actor.Position(),
        actor.ai_location().level_vertex_id(), actor.ID());
    infiniteBoltRestockRequested = false;
}

CBolt::CBolt() { m_thrower_id = u16(-1); }
CBolt::~CBolt() {}
void CBolt::Load(LPCSTR section)
{
    inherited::Load(section);
    infiniteBoltSections[m_section_id] = pSettings->read_if_exists<bool>(section, "infinite", false);

    if (pSettings->line_exist(section, "snd_draw"))
        m_sounds.LoadSound(section, "snd_draw", "sndShow", true, HudSoundUse(SOUND_TYPE_WEAPON_RECHARGING, "draw"));
    if (pSettings->line_exist(section, "snd_holster"))
        m_sounds.LoadSound(section, "snd_holster", "sndHide", true, HudSoundUse(SOUND_TYPE_WEAPON_RECHARGING, "holster"));
}

void CBolt::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
    IGameObject* o = H_Parent()->H_Parent();
    if (o)
        SetInitiator(o->ID());
}

void CBolt::OnStateSwitch(u32 state, u32 old_state)
{
    inherited::OnStateSwitch(state, old_state);

    if (state != eShowing && state != eHiding)
        return;
    Fvector center;
    Center(center);
    PlaySound(state == eShowing ? "sndShow" : "sndHide", center);
}

void CBolt::Throw()
{
    CMissile* l_pBolt = m_fake_missile;
    if (!l_pBolt)
        return;
    l_pBolt->set_destroy_time(u32(m_dwDestroyTimeMax / phTimefactor));
    inherited::Throw();
    item_events::bolt_thrown(l_pBolt, H_Parent());

    if (is_infinite_bolt(m_section_id))
    {
        spawn_fake_missile();
        return;
    }

    lastConsumedBoltSection = m_section_id;

    CInventory* inventory = m_pInventory;
    IGameObject* owner = H_Parent();
    if (inventory && owner)
    {
        CBolt* next = smart_cast<CBolt*>(inventory->SameSlot(BaseSlot(), this, true));
        R_ASSERT2(inventory->Ruck(this), make_string("Cannot consume finite bolt '%s'", cNameSect().c_str()));

        Level().Post({ GEG_PLAYER_ITEM2RUCK, owner->ID(), GameEvent::Object{ ID() } });

        if (next)
        {
            R_ASSERT2(inventory->Slot(next->BaseSlot(), next),
                make_string("Cannot activate next finite bolt '%s'", next->cNameSect().c_str()));
            Level().Post({ GEG_PLAYER_ITEM2SLOT, owner->ID(), GameEvent::ItemToSlot{ next->ID(), next->BaseSlot() } });
            inventory->SetActiveSlot(next->BaseSlot());
        }
        else if (IPlayer* const player = inventory->OwnerActor())
        {
            player->OnPrevWeaponSlot();
        }
    }

    DestroyObject();
}

bool CBolt::Useful() const { return !is_infinite_bolt(m_section_id); }

ItemBrief CBolt::Brief() const
{
    ItemBrief brief;
    brief.icon = cNameSect();
    brief.rounds = m_pInventory ? int(m_pInventory->dwfGetSameItemCount(cNameSect(), true)) : 1;
    return brief;
}

bool CBolt::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;
    return false;
}

void CBolt::activate_physic_shell()
{
    inherited::activate_physic_shell();
    m_pPhysicsShell->SetAirResistance(g_thrown_things->bolt_air_resistance);
}

void CBolt::SetInitiator(u16 id) { m_thrower_id = id; }
u16 CBolt::Initiator() { return m_thrower_id; }
