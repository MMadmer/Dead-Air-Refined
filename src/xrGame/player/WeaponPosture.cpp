// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "player/WeaponPosture.h"

#include "base/actor_defs.h"
#include "base/inventory_space.h"
#include "item/Grenade.h"
#include "item/HudItem.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/Weapon.h"
#include "item/WeaponBinoculars.h"
#include "item/WeaponKnife.h"
#include "level/da_ai.h"
#include "object/entity_alive.h"
#include "object/seats/SeatOccupant.h"
#include "player/Actor.h"
#include "player/InteractionFocus.h"

namespace posture
{
namespace
{
constexpr u16 nobody = u16(-1);

// The value without anybody under the weapon.
Kind idle(const Sample& sample)
{
    switch (sample.tool)
    {
    case Tool::glass: return sample.aimed ? Kind::glass : Kind::away;
    case Tool::grenade: return Kind::sights;
    default: return Kind::drawn;
    }
}

// How the item lies on the person under the crosshair; drawn: it does not.
Kind pointed(const Sample& sample, const Limits& limits)
{
    if (sample.target == nobody)
        return Kind::drawn;
    switch (sample.tool)
    {
    case Tool::firearm:
        if (sample.sprint)
            return Kind::drawn;
        if (sample.aimed)
            return Kind::sights;
        return sample.range <= limits.muzzle_m ? Kind::muzzle : Kind::drawn;
    case Tool::blade: return sample.range <= limits.blade_m ? Kind::sights : Kind::drawn;
    default: return idle(sample);
    }
}
} // namespace

void Track::Rest()
{
    m_pointing = {};
    m_rest = 0;
    m_off = 0;
}

bool Track::Update(const Sample& sample, const Limits& limits, u32 now)
{
    const Value before = m_now;
    m_now = Judge(sample, limits, now - m_time);
    m_time = now;
    return !m_now.Same(before);
}

Value Track::Judge(const Sample& sample, const Limits& limits, u32 ms)
{
    if (sample.absent)
    {
        Rest();
        m_hold = 0;
        return {};
    }
    // A window that puts the weapon away is no sign of peace, and its return no new threat.
    if (sample.shut && m_now.kind != Kind::away && m_now.kind != Kind::glass)
    {
        Rest();
        m_hold = limits.hold_ms;
        return {Kind::drawn, m_now.tool};
    }
    if (sample.shut || sample.tool == Tool::none || !sample.ready)
    {
        Rest();
        m_hold = m_hold > ms ? m_hold - ms : 0;
        return m_hold ? Value{Kind::drawn, m_now.tool} : Value{};
    }
    m_hold = 0;
    if (idle(sample) == Kind::away)
    {
        Rest();
        return {};
    }
    return Point(sample, limits, ms);
}

Value Track::Point(const Sample& sample, const Limits& limits, u32 ms)
{
    const Value plain{idle(sample), sample.tool};
    const Kind kind = pointed(sample, limits);
    const Value pointing = kind == Kind::drawn ? plain : Value{kind, sample.tool, sample.target, sample.range};
    m_rest = pointing.Same(m_pointing) ? m_rest + ms : 0;
    m_pointing = pointing;

    const bool aside = pointing.target == nobody;
    if (!aside && m_rest >= (kind == Kind::muzzle ? limits.muzzle_ms : limits.sights_ms))
    {
        m_off = 0;
        return pointing;
    }
    // A new item, a run or nobody to let go.
    if (m_now.target == nobody || m_now.tool != sample.tool || (sample.sprint && sample.tool == Tool::firearm))
    {
        m_off = 0;
        return plain;
    }
    m_off = pointing.Same(m_now) ? 0 : m_off + ms;
    if (m_off < limits.off_ms)
        return m_now;
    m_off = 0;
    return pointing.target == m_now.target ? pointing : plain;
}
} // namespace posture

namespace
{
posture::Tool tool_of(const CInventoryItem* item)
{
    using posture::Tool;
    if (!item)
        return Tool::none;
    // Binoculars and the knife are weapons too.
    if (smart_cast<const CWeaponBinoculars*>(item))
        return Tool::glass;
    if (smart_cast<const CWeaponKnife*>(item))
        return Tool::blade;
    if (smart_cast<const CGrenade*>(item))
        return Tool::grenade;
    return smart_cast<const CWeapon*>(item) ? Tool::firearm : Tool::none;
}

bool is_shut(const CInventory& inventory)
{
    const u16 before = inventory.GetPrevActiveSlot();
    PIItem item = inventory.ActiveItem();
    if (!item && before != NO_ACTIVE_SLOT)
        item = inventory.ItemFromSlot(before);
    return item && inventory.IsSlotBlocked(item);
}

posture::Sample sample_of(CActor& actor)
{
    posture::Sample sample;
    sample.absent = !actor.g_Alive() || actor.sitting() || Device.dwPrecacheFrame;
    if (sample.absent)
        return sample;

    const CInventory& inventory = actor.inventory();
    PIItem item = inventory.ActiveItem();
    sample.shut = is_shut(inventory);
    sample.tool = tool_of(item);
    if (sample.tool == posture::Tool::none)
        return sample;

    const CHudItem* hud = item->cast_hud_item();
    sample.ready = hud && !hud->IsHidden() && !hud->IsHiding() && !hud->IsShowing();
    const auto* weapon = smart_cast<const CWeapon*>(item);
    sample.aimed = weapon && weapon->IsZoomed();
    sample.sprint = (actor.MovingState() & mcSprint) != 0;

    const collide::rq_result ray = actor.focus().Ray();
    CEntityAlive* who = ray.O ? ray.O->cast_entity_alive() : nullptr;
    if (who && who->g_Alive() && ray.O->cast_inventory_owner())
    {
        sample.target = who->ID();
        sample.range = ray.range;
    }
    return sample;
}
} // namespace

void WeaponPosture::Load()
{
    constexpr pcstr section = "ai_social";
    if (!pSettings->section_exist(section))
        return;
    m_limits = posture::Limits{pSettings->r_float(section, "muzzle_m"), pSettings->r_float(section, "blade_m"),
        pSettings->r_u32(section, "muzzle_ms"), pSettings->r_u32(section, "sights_ms"),
        pSettings->r_u32(section, "off_ms"), pSettings->r_u32(section, "hold_ms")};
}

void WeaponPosture::Update(CActor& actor)
{
    if (!m_limits)
        return;
    const posture::Value before = m_track.Now();
    if (m_track.Update(sample_of(actor), *m_limits, Device.dwTimeGlobal))
        da_ai_on_posture(m_track.Now(), before);
}
