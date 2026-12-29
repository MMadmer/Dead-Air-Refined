// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "xrInterface/Model/Wheel.h"

#include "base/inventory_space.h"
#include "item/Inventory.h"
#include "item/WeaponMagazined.h"
#include "item/inventory_item.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/frame_systems.h"
#include "player/Actor.h"
#include "player/da_pda3d.h"
#include "xrEngine/xr_level_controller.h"

namespace
{
struct SWheelThing
{
    ui::WheelSlot place;
    u16 slot;
    EGameActions action;
};
constexpr SWheelThing wheel_things[] = {
    {ui::WheelSlot::Main, INV_SLOT_3, kWPN_3},
    {ui::WheelSlot::Second, INV_SLOT_2, kWPN_2},
    {ui::WheelSlot::Sidearm, SIDEARM_SLOT, kWPN_5},
    {ui::WheelSlot::Grenade, GRENADE_SLOT, kWPN_4},
    {ui::WheelSlot::Bolt, BOLT_SLOT, kWPN_6},
    {ui::WheelSlot::Detector, DETECTOR_SLOT, kDETECTOR},
    {ui::WheelSlot::NightVision, NVD_SLOT, kNIGHT_VISION},
    {ui::WheelSlot::Torch, TORCH_SLOT, kTORCH},
    {ui::WheelSlot::Binocular, BINOCULAR_SLOT, kWPN_7},
    {ui::WheelSlot::Knife, KNIFE_SLOT, kWPN_1},
};
static_assert(std::size(wheel_things) == size_t(ui::WheelSlot::Count));

bool is_wheel_weapon(u16 slot) { return (slot >= KNIFE_SLOT && slot <= BOLT_SLOT) || slot == BINOCULAR_SLOT; }

CActor* wheel_user()
{
    CActor* const actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
    return actor && actor->g_Alive() && !actor->inventory_disabled() ? actor : nullptr;
}

// Which weapons were in the hands: what a tap returns.
class CWheelHands final : public pureFrame
{
public:
    u16 now{NO_ACTIVE_SLOT}, before{NO_ACTIVE_SLOT};

    void OnFrame() override
    {
        const CActor* const actor = wheel_user();
        if (!actor)
            return;
        const u16 slot = actor->inventory().GetActiveSlot();
        if (slot != now && is_wheel_weapon(slot))
            before = std::exchange(now, slot);
    }
};
CWheelHands s_wheel_hands;

// What the places were filled from the last time.
struct SWheelSeen
{
    u32 revision{};
    u16 active{NO_ACTIVE_SLOT};
    int rounds{-1};
    bool operator==(const SWheelSeen&) const = default;
} s_wheel_seen;

int rounds_of(const CInventoryItem* item)
{
    const auto* const weapon = smart_cast<const CWeaponMagazined*>(item);
    return weapon ? weapon->GetAmmoElapsed() : -1;
}

void fill_wheel()
{
    ui::Wheel& wheel = ui::wheel();
    const CActor* const actor = wheel_user();
    wheel.usable = bool(actor);
    if (!actor)
        return;

    const CInventory& inventory = actor->inventory();
    CInventoryItem* const active = inventory.ActiveItem();
    const SWheelSeen seen{inventory.Revision(), inventory.GetActiveSlot(), active ? rounds_of(active) : -1};
    if (s_wheel_seen == seen && !wheel.places.Empty())
        return;
    s_wheel_seen = seen;

    xr_vector<ui::WheelPlace> places;
    places.reserve(std::size(wheel_things));
    for (const SWheelThing& thing : wheel_things)
    {
        ui::WheelPlace& place = places.emplace_back();
        place.slot = thing.place;
        CInventoryItem* const item = inventory.ItemFromSlot(thing.slot);
        if (!item)
            continue;
        place.item = ui::items().of(item->object().ID());
        place.held = item == active;
        if (const auto* const weapon = smart_cast<const CWeaponMagazined*>(item))
        {
            place.magazine = weapon->GetAmmoMagSize();
            place.loaded = weapon->GetAmmoElapsed();
        }
        else if (thing.place == ui::WheelSlot::Grenade)
            place.left = int(inventory.dwfGetSameItemCount(item->object().cNameSect(), true));
    }
    wheel.places.Set(std::move(places));
}

pcstr take_from_wheel(ui::WheelSlot place)
{
    CActor* const actor = wheel_user();
    if (!actor || place >= ui::WheelSlot::Count)
        return nullptr;
    const SWheelThing& thing = wheel_things[size_t(place)];
    const CInventory& inventory = actor->inventory();
    if (!inventory.ItemFromSlot(thing.slot))
        return "st_wheel_empty";
    // Already in the hands: it stays there.
    if (is_wheel_weapon(thing.slot) && inventory.GetActiveSlot() == thing.slot && inventory.ActiveItem())
        return nullptr;
    ui::wheel().Expire();

    // By the key of the action, for the scripts that listen to keys: Dead Air's own lamps are switched by one.
    for (int i = 0; i < 3; ++i)
    {
        if (const int key = GetActionDik(thing.action, i))
        {
            Level().IR_OnKeyboardPress(key);
            Level().IR_OnKeyboardRelease(key);
            return nullptr;
        }
    }
    static_cast<IInputReceiver*>(actor)->IR_OnKeyboardPress(thing.action);
    return nullptr;
}

pcstr take_last_weapon()
{
    CActor* const actor = wheel_user();
    if (!actor)
        return nullptr;
    CInventory& inventory = actor->inventory();
    const auto there = [&inventory](u16 slot) { return slot != NO_ACTIVE_SLOT && inventory.ItemFromSlot(slot); };
    // What was put away, or is on its way there, comes back; from the hands it gives way to the one before it.
    u16 slot = s_wheel_hands.before;
    if (inventory.GetNextActiveSlot() == NO_ACTIVE_SLOT)
    {
        // A game just loaded remembers none of them.
        const u16 choice[] = {s_wheel_hands.now, s_wheel_hands.before, INV_SLOT_2, INV_SLOT_3};
        if (const auto first = std::ranges::find_if(choice, there); first != std::end(choice))
            slot = *first;
    }
    if (!there(slot))
        return nullptr;
    da_pda3d::hide_window();
    inventory.Activate(slot);
    ui::wheel().Expire();
    return nullptr;
}
} // namespace

void sources::attach_wheel()
{
    s_wheel_hands.now = s_wheel_hands.before = NO_ACTIVE_SLOT;
    s_wheel_seen = {};
    ui::Wheel& wheel = ui::wheel();
    wheel.places.Clear();
    wheel.SetSource(fill_wheel);
    wheel.take.Set(take_from_wheel);
    wheel.take_last.Set(take_last_weapon);
    GameFrame::windows.Add(&s_wheel_hands);
}

void sources::detach_wheel()
{
    GameFrame::windows.Remove(&s_wheel_hands);
    ui::Wheel& wheel = ui::wheel();
    wheel.SetSource({});
    wheel.take.Set({});
    wheel.take_last.Set({});
}
