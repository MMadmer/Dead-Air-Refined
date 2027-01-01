// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/ContainerSource.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/Sources.h"

#include "alife/alife_registry_wrapper.h"
#include "alife/alife_registry_wrappers.h"
#include "base/actor_defs.h"
#include "base/game_event.h"
#include "base/inventory_space.h"
#include "base/known_infos.h"
#include "base/xrMessages.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/trade_session.h"
#include "interface/GameUI.h"
#include "interface/mod_item_menu.h"
#include "interface/sources/InventoryToolsSource.h"
#include "interface/sources/SourceData.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "interface/window_events.h"
#include "item/ActorBackpack.h"
#include "item/ActorHelmet.h"
#include "item/CustomDetector.h"
#include "item/CustomOutfit.h"
#include "item/Grenade.h"
#include "item/Inventory.h"
#include "item/InventoryBox.h"
#include "item/InventoryOwner.h"
#include "item/PDA.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponMagazined.h"
#include "item/WeaponMagazinedWGrenade.h"
#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/inventory_item_object.h"
#include "item/item_container.h"
#include "item/item_kinds.h"
#include "item/player_hud.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "player/Actor.h"
#include "player/QuickSlots.h"
#include "xrCore/Tuning.h"
#include "xrEngine/ObjectRef.h"
#include "xrLocalization/StringTable.h"
#include "xrEngine/xr_object_list.h"
#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/InventoryTools.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/UIMessages.h"
#include "xrXms/xms_interface.h"

#include <ranges>

// The session of the window of things: whose things are looked at, the tables of a trade, what may lie where. What the
// player asks is done here by the rules of the game; the window shows the lists of ui::Inventory.
namespace inventory_session
{
static_assert(ui::places::Own == NO_ACTIVE_SLOT && ui::places::Knife == KNIFE_SLOT && ui::places::First == INV_SLOT_2 &&
    ui::places::Second == INV_SLOT_3 && ui::places::Grenade == GRENADE_SLOT && ui::places::Sidearm == SIDEARM_SLOT &&
    ui::places::Outfit == OUTFIT_SLOT && ui::places::Detector == DETECTOR_SLOT && ui::places::Helmet == HELMET_SLOT &&
    ui::places::Binocular == BINOCULAR_SLOT && ui::places::Backpack == BACKPACK_SLOT);

constexpr pcstr refused = ""; // there is nothing to say about it

struct Lying
{
    EDDListType list{iInvalid};
    u16 slot{NO_ACTIVE_SLOT};

    bool operator==(const Lying&) const = default;
};

// A thing that changes hands is with its new owner some frames later: until then it is shown where it goes.
struct Moving
{
    u16 id{};
    Lying to;
    u32 since{}; // Device.dwTimeContinual
};

struct Session
{
    ObjectRef<CInventoryOwner> actor;
    CInventoryOwner* partner{};
    CInventoryBox* box{};
    ObjectWatch partner_watch, box_watch;

    EMenuMode mode{mmUndefined};
    bool anywhere{};
    bool lost{}; // who it was open with went away

    // A script of a deal may close the window: who calls scripts holds the session.
    std::shared_ptr<TradeSession> trade;
    xr_vector<u16> sells, buys;
    xr_vector<Moving> moving;
    // What the scripts of the trader said of the player's things, as long as nothing changes.
    xr_flat_hash_map<u16, bool> takes;
    // What the other side shows, by the revision of its inventory.
    xr_vector<u16> offers;
    u32 offers_of{};

    bool stale{true}; // the lists are written anew in any case
    u32 written{};    // Device.dwTimeContinual
    u32 own_revision{}, their_revision{};
    ALife::_TIME_ID minute{};
    xr_vector<ui::DoneView> deeds;
    u32 deed{};

    void PartnerGone(IGameObject*);
    void BoxGone(IGameObject*);
};
static Session s;

namespace
{
struct InventoryWindow
{
    u32 deeds_kept, written_every;
    float weight_parts, reach;
    xr_vector<shared_str> drunk, eaten;
    void Read(const Tuning::Section& in)
    {
        in(deeds_kept, "deeds_kept", 1);
        in(written_every, "written_every");
        in(weight_parts, "weight_parts", 1.f);
        in(reach, "reach");
        in(drunk, "drunk");
        in(eaten, "eaten");
    }
};
const Tuning::Table<InventoryWindow> g_window{"engine_inventory_window"};

struct AddonMounts
{
    float worst_condition;
    Fvector2 breaks_over;
    void Read(const Tuning::Section& in)
    {
        in(worst_condition, "worst_condition");
        in(breaks_over, "breaks_over");
    }
};
const Tuning::Table<AddonMounts> g_mounts{"engine_addon_mounts"};
} // namespace

// As the windows show it.
static float rounded_weight(const float weight)
{
    const float parts = g_window->weight_parts;
    return std::round(weight * parts) / parts;
}

static void expire()
{
    s.stale = true;
    s.takes.clear();
    ui::inventory().Expire();
}

static void done(const ui::Deed deed)
{
    if (s.deeds.size() >= g_window->deeds_kept)
        s.deeds.erase(s.deeds.begin());
    s.deeds.push_back({++s.deed, deed});
    xr_vector<ui::DoneView> last = s.deeds;
    ui::inventory().deeds.Set(std::move(last));
}

// Taken away by a repack or a cut: it is in the game for a few frames yet.
static bool is_leaving(const u16 id) { return std::ranges::contains(ui::inventory_tools().leaving.Get(), id); }
static CInventoryItem* item_of(const u16 id) { return smart_cast<CInventoryItem*>(Level().Objects.net_Find(id)); }
static CInventory& own() { return s.actor->inventory(); }
static u16 actor_id() { return s.actor->object_id(); }
static bool is_mine(const CInventoryItem& item) { return item.parent_id() == actor_id(); }
static u16 other_id()
{
    return s.partner ? s.partner->object_id() : s.box ? s.box->ID() : ui::PersonView::Nobody;
}

static Lying lies_in(const CInventoryItem& item)
{
    const u16 parent = item.parent_id();
    if (parent == actor_id())
    {
        switch (item.CurrPlace())
        {
        case eItemPlaceSlot: return {iActorSlot, item.CurrSlot()};
        case eItemPlaceBelt: return {iActorBelt};
        default: return {iActorBag};
        }
    }
    if (parent != other_id() || parent == ui::PersonView::Nobody)
        return {};
    return {s.mode == mmTrade ? iPartnerTradeBag : iDeadBodyBag};
}

static Lying shown_in(const CInventoryItem& item)
{
    const u16 id = item.object_id();
    if (const auto it = std::ranges::find(s.moving, id, &Moving::id); it != s.moving.end())
        return it->to;
    if (std::ranges::contains(s.sells, id))
        return {iActorTrade};
    if (std::ranges::contains(s.buys, id))
        return {iPartnerTrade};
    return lies_in(item);
}

static void await(const u16 id, const Lying to)
{
    std::erase_if(s.moving, [id](const Moving& moving) { return moving.id == id; });
    s.moving.push_back({id, to, Device.dwTimeContinual});
}

static void hand_over(const CInventoryItem& item, const u16 receiver, const Lying to)
{
    const u16 id = item.object_id();
    Level().Post({GE_TRADE_SELL, item.parent_id(), GameEvent::Release{id}});
    Level().Post({GE_TRADE_BUY, receiver, GameEvent::Object{id}});
    await(id, to);
}

static void leave_tables(const u16 id)
{
    std::erase(s.sells, id);
    std::erase(s.buys, id);
}

static float weight_of(const xr_vector<u16>& ids)
{
    float sum = 0.f;
    for (const u16 id : ids)
        if (const CInventoryItem* item = item_of(id))
            sum += item->Weight();
    return sum;
}

static u32 price_of(TradeSession& trade, const xr_vector<u16>& ids, const bool buying)
{
    u32 sum = 0;
    for (const u16 id : ids)
        if (CInventoryItem* item = item_of(id))
            sum += trade.price(*item, buying);
    return sum;
}

static bool partner_agrees(CInventoryItem& item, const float own_table, const float their_table)
{
    luabind::functor<bool> can_move;
    if (!GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_CanMoveToPartner", can_move))
        return true;
    return can_move(s.partner->cast_game_object()->lua_game_object(), item.object().lua_game_object(), own_table,
        their_table, item.Weight(), s.partner->inventory().TotalWeight(), s.partner->MaxCarryWeight());
}

static bool ask_trader(CInventoryItem& item)
{
    if (!s.trade || s.trade->refusal(item))
        return false;

    const float own_table = weight_of(s.sells), their_table = weight_of(s.buys);
    if (s.partner->inventory().TotalWeight() - their_table + own_table + item.Weight() > s.partner->MaxCarryWeight())
        return false;
    return partner_agrees(item, own_table, their_table);
}

static bool trader_takes(CInventoryItem& item)
{
    if (s.mode != mmTrade || !s.partner)
        return false;
    const u16 id = item.object_id();
    if (const auto it = s.takes.find(id); it != s.takes.end())
        return it->second;
    const bool takes = ask_trader(item);
    s.takes[id] = takes;
    return takes;
}

static bool may_store()
{
    if (s.mode != mmDeadBodySearch)
        return false;
    return s.partner ? s.partner->deadbody_can_take_status() : s.box && s.box->can_take();
}

// A container is kept with what lies in it.
static bool is_for_quest(const CInventoryItem& item)
{
    return item.IsQuestItem() ||
        item_container::for_each_inside(item, [](const CInventoryItem& inside) { return inside.IsQuestItem(); });
}

static bool body_takes(CInventoryItem& item)
{
    if (!may_store() || is_for_quest(item))
        return false;
    if (s.partner)
        return !s.partner->is_alive() || partner_agrees(item, 0.f, 0.f);

    luabind::functor<bool> can_take;
    return !GEnv.ScriptEngine->functor("_G.CInventoryBox_CanTake", can_take) ||
        can_take(s.box->lua_game_object(), item.object().lua_game_object());
}

static bool trader_gives(const CInventoryItem& item)
{
    SInvItemPlace place;
    place.type = eItemPlaceRuck;
    return s.partner && item.parent_id() == s.partner->object_id() && s.partner->AllowItemToTrade(&item, place);
}

// The grenade that hangs in the slot for the ones of its kind in the rucksack, which are shown in its cell.
static CInventoryItem* hangs_for(const CInventoryItem& item)
{
    if (s.mode != mmInventory || !smart_cast<const CGrenade*>(&item))
        return nullptr;
    CInventoryItem* const there = own().ItemFromSlot(item.BaseSlot());
    return there && there->object().cNameSect() == item.object().cNameSect() ? there : nullptr;
}

static bool to_bag(CInventoryItem& item)
{
    const u16 id = item.object_id();
    if (is_mine(item))
    {
        leave_tables(id);
        if (own().InRuck(&item))
        {
            CInventoryItem* const there = hangs_for(item);
            return !there || to_bag(*there);
        }
        if (!own().Ruck(&item))
            return false;
    }
    else
        hand_over(item, actor_id(), {iActorBag});
    Level().Post({GEG_PLAYER_ITEM2RUCK, actor_id(), GameEvent::Object{id}});
    done(ui::Deed::ToBag);
    return true;
}

static void clear_belt()
{
    const TIItemContainer hanging = own().m_belt.items();
    for (CInventoryItem* item : hanging)
        to_bag(*item);
}

// As the filters of the modules name it.
static pcstr kind_of(CInventoryItem& item)
{
    static_assert(XMS::ThingKinds.size() == size_t(EItemCategory::Count) - 1);
    const size_t kind = size_t(inventory_tools::classify(item));
    return kind > 0 && kind <= XMS::ThingKinds.size() ? XMS::ThingKinds[kind - 1] : "";
}

// The place a module shows the slot at.
static const XMS::PlaceRow* place_at(const u16 slot)
{
    const auto& places = XMS::Interface().places;
    const auto place = std::ranges::find(places, slot, &XMS::PlaceRow::slot);
    return place == places.end() ? nullptr : &*place;
}

static bool place_takes(const XMS::PlaceRow& place, CInventoryItem& item)
{
    return XMS::PlaceRow::Free(place.slot) && !place.what.empty() &&
        place.what.Takes(item.object().cNameSect().c_str(), kind_of(item));
}

// Where a thing is put when nothing else is said: a thing made for no slot may have a place of a module.
static u16 slot_of(CInventoryItem& item)
{
    const u16 base = item.BaseSlot();
    if (base != NO_ACTIVE_SLOT)
        return base;
    const auto& places = XMS::Interface().places;
    const auto place = std::ranges::find_if(places, [&](const XMS::PlaceRow& it) { return place_takes(it, item); });
    return place == places.end() ? base : place->slot;
}

static bool may_wear(const u16 slot)
{
    const CCustomOutfit* outfit = s.actor->GetOutfit();
    if (!outfit)
        return true;
    return slot == HELMET_SLOT ? outfit->bIsHelmetAvaliable : slot != BACKPACK_SLOT || outfit->bIsBackpackAvaliable;
}

static bool to_slot(CInventoryItem& item, const u16 slot, const bool instead)
{
    const u16 id = item.object_id();
    // Here and not in CInventory::Slot, which also runs on a load and on a spawn: a scene there would leave the player
    // without his armour after every load. A false answer keeps the thing out: the script finishes the wear by itself.
    const bool dressed = slot == OUTFIT_SLOT || slot == HELMET_SLOT || slot == BACKPACK_SLOT;
    const auto here = [&] { return item_of(id) == &item && s.actor; };
    if ((dressed || place_at(slot)) && (!window_events::may_wear(item.object(), slot) || !here()))
        return false;
    if (dressed)
    {
        luabind::functor<bool> before;
        if (GEnv.ScriptEngine->functor("_G.da_before_wear", before) && !before(item.object().lua_game_object(), slot))
            return false;
        if (!here())
            return false;
    }
    if (!may_wear(slot))
        return false;

    CInventory& inventory = own();
    const bool mine = is_mine(item);
    if (inventory.CanPutInSlot(&item, slot))
    {
        if (const auto* suit = slot == OUTFIT_SLOT ? smart_cast<const CCustomOutfit*>(&item) : nullptr)
        {
            for (const u16 covered : {HELMET_SLOT, BACKPACK_SLOT})
            {
                const bool worn_with = covered == HELMET_SLOT ? suit->bIsHelmetAvaliable : suit->bIsBackpackAvaliable;
                if (CInventoryItem* under = worn_with ? nullptr : inventory.ItemFromSlot(covered))
                    to_bag(*under);
            }
        }

        leave_tables(id);
        if (mine)
            inventory.Slot(slot, &item);
        else
            hand_over(item, actor_id(), {iActorSlot, slot});
        Level().Post({GEG_PLAYER_ITEM2SLOT, actor_id(), GameEvent::ItemToSlot{id, slot}});
        done(ui::Deed::ToSlot);
        Level().Post({GEG_PLAYER_ACTIVATE_SLOT, actor_id(), GameEvent::Slot{slot}});
        if (slot == OUTFIT_SLOT)
            clear_belt();
        return true;
    }

    // The place is taken.
    if (!instead || slot == NO_ACTIVE_SLOT ||
        (inventory.SlotIsPersistent(slot) && slot != DETECTOR_SLOT && slot != GRENADE_SLOT))
        return false;
    if (slot == INV_SLOT_2 && inventory.CanPutInSlot(&item, INV_SLOT_3))
        return to_slot(item, INV_SLOT_3, instead);
    if (slot == INV_SLOT_3 && inventory.CanPutInSlot(&item, INV_SLOT_2))
        return to_slot(item, INV_SLOT_2, instead);

    CInventoryItem* there = inventory.ItemFromSlot(slot);
    if (!there || there == &item || !to_bag(*there) || !to_slot(item, slot, false))
        return false;
    if (CCustomDetector* detector = mine && slot == DETECTOR_SLOT ? smart_cast<CCustomDetector*>(&item) : nullptr)
        detector->ToggleDetector(g_player_hud->attached_item(0) != nullptr);
    return true;
}

static bool to_belt(CInventoryItem& item)
{
    if (!own().CanPutInBelt(&item))
        return false;
    const u16 id = item.object_id();
    leave_tables(id);
    if (is_mine(item))
    {
        if (!own().Belt(&item))
            return false;
    }
    else
    {
        hand_over(item, actor_id(), {iActorBelt});
        Level().Post({GEG_PLAYER_ITEM2BELT, actor_id(), GameEvent::Object{id}});
    }
    done(ui::Deed::ToBelt);
    return true;
}

static bool to_table(CInventoryItem& item)
{
    const u16 id = item.object_id();
    if (std::ranges::contains(s.sells, id))
        return true;
    if (!is_mine(item) || !trader_takes(item) || (!own().InRuck(&item) && !to_bag(item)))
        return false;
    s.sells.push_back(id);
    s.takes.clear();
    return true;
}

static bool to_their_table(const CInventoryItem& item)
{
    const u16 id = item.object_id();
    if (std::ranges::contains(s.buys, id))
        return true;
    if (s.mode != mmTrade || !trader_gives(item))
        return false;
    s.buys.push_back(id);
    s.takes.clear();
    return true;
}

static bool to_body(CInventoryItem& item)
{
    if (lies_in(item).list == iDeadBodyBag)
        return true;
    if (!is_mine(item) || !body_takes(item))
        return false;
    hand_over(item, other_id(), {iDeadBodyBag});
    return true;
}

static bool can_use(const CInventoryItem& item)
{
    return smart_cast<const CEatableItem*>(&item) && item.Useful();
}

static bool use_up(const CInventoryItem& item)
{
    if (!can_use(item))
        return false;
    if (!is_mine(item))
        hand_over(item, actor_id(), {iActorBag});
    Level().Post({GEG_PLAYER_ITEM_EAT, actor_id(), GameEvent::Object{item.object_id()}});
    done(ui::Deed::Used);
    return true;
}

static bool drop_one(const CInventoryItem& item)
{
    if (is_for_quest(item) || !is_mine(item))
        return false;
    const u16 id = item.object_id();
    leave_tables(id);
    Level().Post({GE_OWNERSHIP_REJECT, actor_id(), GameEvent::Release{id}});
    await(id, {});
    return true;
}

static bool attach(CInventoryItem& addon, CInventoryItem& onto)
{
    if (!onto.CanAttach(&addon))
        return false;
    done(ui::Deed::Attached);
    onto.Attach(&addon, true);
    await(addon.object_id(), {});
    return true;
}

static bool slot_fits(CInventoryItem& item, const u16 slot)
{
    const u16 base = item.BaseSlot();
    const bool long_one = base == INV_SLOT_2 || base == INV_SLOT_3;
    if (base != NO_ACTIVE_SLOT && (slot == base || (long_one && (slot == INV_SLOT_2 || slot == INV_SLOT_3))))
        return true;
    const XMS::PlaceRow* const place = place_at(slot);
    return place && place_takes(*place, item);
}

// The commands: each answers with nothing when it is done.
static pcstr answer(const bool is_done)
{
    expire();
    return is_done ? nullptr : refused;
}

static pcstr wear(const u16 id, const u16 slot, const bool instead)
{
    CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    if (!item || (slot != NO_ACTIVE_SLOT && !slot_fits(*item, slot)))
        return refused;
    return answer(to_slot(*item, slot == NO_ACTIVE_SLOT ? slot_of(*item) : slot, instead));
}

static pcstr move(const u16 id, const EDDListType to, const u16 slot)
{
    CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    if (!item)
        return refused;
    switch (to)
    {
    case iActorSlot: return wear(id, slot, true);
    case iActorBag: return answer(to_bag(*item));
    case iActorBelt: return answer(to_belt(*item));
    case iActorTrade: return answer(to_table(*item));
    case iPartnerTrade: return answer(to_their_table(*item));
    case iPartnerTradeBag:
        std::erase(s.buys, id);
        s.takes.clear();
        return answer(true);
    case iDeadBodyBag: return answer(to_body(*item));
    case iTrashSlot:
        if (!drop_one(*item))
            return refused;
        done(ui::Deed::Dropped);
        return answer(true);
    default: return refused;
    }
}

static EDDListType way(const u16 id, const EDDListType from)
{
    CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    if (!item)
        return iInvalid;
    switch (from)
    {
    case iActorSlot:
        if (s.mode != mmDeadBodySearch)
            return iActorBag;
        return body_takes(*item) ? iDeadBodyBag : iActorBag;
    case iActorBag:
        if (s.mode == mmTrade)
            return trader_takes(*item) ? iActorTrade : iInvalid;
        if (s.mode == mmDeadBodySearch)
            return body_takes(*item) ? iDeadBodyBag : iInvalid;
        if (s.mode != mmUpgrade && can_use(*item))
            return iInvalid;
        if (own().InSlot(item))
            return own().SlotIsPersistent(item->BaseSlot()) ? iInvalid : iActorBag;
        if (own().CanPutInSlot(item, slot_of(*item)))
            return iActorSlot;
        if (own().CanPutInBelt(item))
            return iActorBelt;
        return own().ItemFromSlot(slot_of(*item)) ? iActorSlot : iInvalid;
    case iActorBelt:
    case iActorTrade:
    case iDeadBodyBag: return iActorBag;
    case iPartnerTradeBag: return iPartnerTrade;
    case iPartnerTrade: return iPartnerTradeBag;
    default: return iInvalid;
    }
}

static pcstr send(const u16 id, const EDDListType from)
{
    CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    if (!item)
        return refused;
    if (from != iActorBag || s.mode == mmTrade || s.mode == mmDeadBodySearch)
    {
        const EDDListType to = way(id, from);
        return to == iInvalid ? refused : move(id, to, NO_ACTIVE_SLOT);
    }

    if (s.mode != mmUpgrade && use_up(*item))
        return answer(true);
    const u16 slot = slot_of(*item);
    if (own().InSlot(item) && !own().SlotIsPersistent(slot))
        return answer(to_bag(*item));
    return answer(to_slot(*item, slot, false) || to_belt(*item) || to_slot(*item, slot, true));
}

static pcstr put_onto(const u16 id, const u16 onto)
{
    CInventoryItem* addon = s.actor ? item_of(id) : nullptr;
    CInventoryItem* target = item_of(onto);
    return addon && target ? answer(attach(*addon, *target)) : refused;
}

// Only what the player has, in a window where he handles his own things.
static bool put_into(const u16 id, const u16 onto)
{
    if (!s.actor || (s.mode != mmInventory && s.mode != mmDeadBodySearch))
        return false;
    CInventoryItem* const item = item_of(id);
    CInventoryItem* const container = item_of(onto);
    if (!item || !container || !is_mine(*item) || !is_mine(*container) || !containers::put(*container, *item))
        return false;
    await(id, {});
    done(ui::Deed::ToBag);
    containers::show_filled(*container);
    expire();
    return true;
}

// The containers of the player the thing goes into now, one of those that look alike.
static xr_vector<CInventoryItem*> containers_for(const CInventoryItem& item)
{
    xr_vector<CInventoryItem*> found;
    xr_vector<shared_str> names;
    for (CInventoryItem* const container : own().m_all)
    {
        if (!item_container::rules(container->m_section_id) || !item_container::can_hold(*container, item))
            continue;
        const shared_str name = item_view(*container).name;
        if (std::ranges::contains(names, name))
            continue;
        names.push_back(name);
        found.push_back(container);
    }
    return found;
}

static pcstr use(const u16 id)
{
    const CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    return item ? answer(use_up(*item)) : refused;
}

static pcstr drop(const xr_vector<u16>& ids)
{
    bool any = false;
    for (const u16 id : ids)
        if (const CInventoryItem* item = s.actor ? item_of(id) : nullptr)
            any |= drop_one(*item);
    if (any)
        done(ui::Deed::Dropped);
    return answer(any);
}

static pcstr donate(const xr_vector<u16>& ids)
{
    const std::shared_ptr<TradeSession> trade = s.trade;
    bool any = false;
    for (const u16 id : ids)
    {
        CInventoryItem* item = trade && trade == s.trade ? item_of(id) : nullptr;
        if (!item || is_for_quest(*item) || !is_mine(*item) || shown_in(*item).list != iActorBag)
            continue;
        trade->transfer(*item, true, true);
        await(id, {iPartnerTradeBag});
        any = true;
    }
    return answer(any);
}

static CInventoryItem* weapon_in(const u16 slot) { return own().ItemFromSlot(slot); }

static xr_vector<ui::ItemAct> acts(const xr_vector<u16>& stack)
{
    xr_vector<ui::ItemAct> rows;
    CInventoryItem* item = s.actor && !stack.empty() ? item_of(stack.front()) : nullptr;
    if (!item)
        return rows;
    const auto add = [&rows](const int act, pcstr words, const int with = 0, const bool all = false) {
        rows.push_back({act, StringTable().translate(words), with, all});
    };

    if (s.mode == mmUpgrade)
    {
        const bool worn_out = item->GetCondition() < sources::g_item_windows->as_new;
        if (worn_out && (smart_cast<CCustomOutfit*>(item) || smart_cast<CWeapon*>(item) || smart_cast<CHelmet*>(item)))
            add(INVENTORY_REPAIR, "ui_inv_repair");
        return rows;
    }
    if (s.mode == mmTrade)
    {
        if (shown_in(*item).list == iActorBag && !is_for_quest(*item))
            add(INVENTORY_DONATE_ACTION, "st_donate");
        return rows;
    }

    // CanDetach has the whole rule: the addon is there and what holds it is not broken.
    if (CWeapon* weapon = smart_cast<CWeapon*>(item))
    {
        if (weapon->GrenadeLauncherAttachable() && weapon->IsGrenadeLauncherAttached() &&
            weapon->CanDetach(weapon->GetGrenadeLauncherName().c_str()))
            add(INVENTORY_DETACH_GRENADE_LAUNCHER_ADDON, "st_detach_gl");
        if (weapon->ScopeAttachable() && weapon->IsScopeAttached() && weapon->CanDetach(weapon->GetScopeName().c_str()))
            add(INVENTORY_DETACH_SCOPE_ADDON, "st_detach_scope");
        if (weapon->SilencerAttachable() && weapon->IsSilencerAttached() &&
            weapon->CanDetach(weapon->GetSilencerName().c_str()))
            add(INVENTORY_DETACH_SILENCER_ADDON, "st_detach_silencer");

        const bool loaded = std::ranges::any_of(stack, [](const u16 id) {
            const auto* magazined = smart_cast<const CWeaponMagazined*>(item_of(id));
            return magazined && magazined->HaveAmmoInMagazine();
        });
        if (loaded)
            add(INVENTORY_UNLOAD_MAGAZINE, "st_unload_magazine");
    }

    const bool scope = smart_cast<CScope*>(item), silencer = smart_cast<CSilencer*>(item);
    if (scope || silencer || smart_cast<CGrenadeLauncher*>(item))
    {
        pcstr words = scope ? "st_attach_scope_to_pistol" :
            silencer        ? "st_attach_silencer_to_pistol" :
                              "st_attach_gl_to_rifle";
        for (const u16 slot : {INV_SLOT_2, INV_SLOT_3, SIDEARM_SLOT})
        {
            CInventoryItem* onto = weapon_in(slot);
            if (!onto || !onto->CanAttach(item))
                continue;
            shared_str text;
            xr_sprintf(text, "%s %s", StringTable().translate(words).c_str(), onto->NameItem());
            rows.push_back({INVENTORY_ATTACH_ADDON, text, slot});
        }
    }

    const shared_str& section = item->object().cNameSect();
    if (is_mine(*item) && item_container::rules(section))
        add(INVENTORY_OPEN_ACTION, "st_da_container_open");

    pcstr use_words = pSettings->read_if_exists<pcstr>(section, "default_use_text", nullptr);
    if (!use_words)
    {
        if (smart_cast<CMedkit*>(item) || smart_cast<CAntirad*>(item))
            use_words = "st_use";
        else if (smart_cast<CBottleItem*>(item))
            use_words = "st_drink";
        else if (smart_cast<CEatableItem*>(item))
            use_words = std::ranges::contains(g_window->drunk, section) ? "st_drink" :
                std::ranges::contains(g_window->eaten, section)        ? "st_eat" :
                                                                         "st_use";
    }
    if (use_words)
        add(INVENTORY_EAT_ACTION, use_words);

    for (int row = 0; row < 4; ++row)
    {
        string32 key;
        xr_sprintf(key, "use%d_functor", row + 1);
        pcstr name = pSettings->read_if_exists<pcstr>(section, key, nullptr);
        luabind::functor<pcstr> caption;
        if (!name || !GEnv.ScriptEngine->functor(name, caption))
            continue;
        if (pcstr words = caption(item->object().lua_game_object()))
            add(INVENTORY_EAT2_ACTION + row, words, row);
    }

    for (const auto& [id, caption] : mod_item_menu::rows(section.c_str(), kind_of(*item), item->object().lua_game_object()))
    {
        xr_string words;
        if (!StringTable().TranslateIfId(caption, words))
            words = Utf8ToPage(caption);
        rows.push_back({INVENTORY_MODULE_ACTION, words.c_str(), id});
    }

    if (CPda* pda = smart_cast<CPda*>(item); pda && pda->CanPlayScriptFunction())
        add(INVENTORY_PLAY_ACTION, "st_play");

    if (is_mine(*item))
    {
        const xr_vector<CInventoryItem*> fitting = containers_for(*item);
        for (CInventoryItem* const container : fitting)
        {
            shared_str text = StringTable().translate("st_da_container_put");
            if (fitting.size() > 1)
                xr_sprintf(text, "%s %s", StringTable().translate("st_da_container_put_into").c_str(),
                    item_view(*container).name.c_str());
            rows.push_back({INVENTORY_PUT_ACTION, text, container->object_id()});
        }
    }

    if (s.mode == mmInventory && !is_for_quest(*item))
    {
        add(INVENTORY_DROP_ACTION, "st_drop");
        if (stack.size() > 1)
            add(INVENTORY_DROP_ACTION, "st_drop_all", 0, true);
    }
    return rows;
}

static bool detach(CWeapon& weapon, const int act)
{
    const shared_str name = act == INVENTORY_DETACH_SCOPE_ADDON ? weapon.GetScopeName() :
        act == INVENTORY_DETACH_SILENCER_ADDON                  ? weapon.GetSilencerName() :
                                                                  weapon.GetGrenadeLauncherName();
    const auto mount = act == INVENTORY_DETACH_SCOPE_ADDON ? eWeaponConditionScopeMount :
        act == INVENTORY_DETACH_SILENCER_ADDON             ? eWeaponConditionSilencerMount :
                                                             eWeaponConditionGrenadeLauncherMount;
    if (!weapon.Detach(name.c_str(), true))
        return false;
    // What holds the addon of a worn weapon may break as it comes off.
    const float condition = std::max(weapon.GetCondition(), g_mounts->worst_condition);
    if (::Random.randF(g_mounts->breaks_over.x, g_mounts->breaks_over.y) > condition)
        weapon.SetConditionType(weapon.GetConditionType() | u32(mount));
    return true;
}

static pcstr act(const xr_vector<u16>& stack, const ui::ItemAct& row)
{
    CInventoryItem* item = s.actor && !stack.empty() ? item_of(stack.front()) : nullptr;
    if (!item)
        return refused;
    switch (row.act)
    {
    case INVENTORY_DONATE_ACTION: return donate({stack.front()});
    case INVENTORY_EAT_ACTION: return use(stack.front());
    case INVENTORY_EAT2_ACTION:
    case INVENTORY_EAT3_ACTION:
    case INVENTORY_EAT4_ACTION:
    case INVENTORY_EAT5_ACTION:
    {
        string32 key;
        xr_sprintf(key, "use%d_action_functor", row.act - INVENTORY_EAT2_ACTION + 1);
        pcstr name = pSettings->read_if_exists<pcstr>(item->object().cNameSect(), key, nullptr);
        luabind::functor<bool> action;
        const bool goes_on =
            name && GEnv.ScriptEngine->functor(name, action) && action(item->object().lua_game_object());
        return goes_on ? use(stack.front()) : answer(true);
    }
    case INVENTORY_MODULE_ACTION:
        mod_item_menu::choose(row.with, item->object().lua_game_object(), u32(stack.size()));
        return answer(true);
    case INVENTORY_DROP_ACTION: return row.all ? drop(stack) : drop({stack.front()});
    case INVENTORY_ATTACH_ADDON:
    {
        CInventoryItem* onto = weapon_in(u16(row.with));
        return onto ? answer(attach(*item, *onto)) : refused;
    }
    case INVENTORY_DETACH_SCOPE_ADDON:
    case INVENTORY_DETACH_SILENCER_ADDON:
    case INVENTORY_DETACH_GRENADE_LAUNCHER_ADDON:
    {
        bool any = false;
        for (const u16 id : stack)
            if (CWeapon* weapon = smart_cast<CWeapon*>(item_of(id)))
                any |= detach(*weapon, row.act);
        if (any)
            done(ui::Deed::Detached);
        return answer(any);
    }
    case INVENTORY_UNLOAD_MAGAZINE:
        for (const u16 id : stack)
            if (CWeaponMagazined* weapon = smart_cast<CWeaponMagazined*>(item_of(id)))
                weapon->UnloadMagazine();
        // One sound for the whole stack.
        if (CWeaponMagazined* weapon = smart_cast<CWeaponMagazined*>(item))
            weapon->PlayUnloadSound();
        return answer(true);
    case INVENTORY_PUT_ACTION: return put_into(stack.front(), u16(row.with)) ? nullptr : refused;
    case INVENTORY_PLAY_ACTION:
        if (CPda* pda = smart_cast<CPda*>(item))
            pda->PlayScriptFunction();
        return answer(true);
    default: return refused;
    }
}

static pcstr set_quick(const u8 index, const shared_str& section)
{
    if (index >= QuickSlots::Count())
        return refused;
    if (section.size())
    {
        const std::optional<ui::ItemView> item = ui::items().of_section(section);
        if (!item || item->size.x > 1 || item->size.y > 1)
            return refused;
    }
    xr_strcpy(ACTOR_DEFS::g_quick_use_slots[index], section.size() ? section.c_str() : "");
    return answer(true);
}

static xr_vector<u16> or_all(const xr_vector<u16>& ids, const ui::List<ui::ItemView>& list)
{
    if (!ids.empty())
        return ids;
    xr_vector<u16> all;
    for (const auto& row : list.Rows())
        all.push_back(row.value.id);
    return all;
}

static pcstr take_all(const xr_vector<u16>& ids)
{
    bool any = false;
    if (s.actor && s.mode == mmDeadBodySearch)
    {
        for (const u16 id : or_all(ids, ui::inventory().theirs))
        {
            CInventoryItem* item = item_of(id);
            if (!item || shown_in(*item).list != iDeadBodyBag)
                continue;
            hand_over(*item, actor_id(), {iActorBag});
            any = true;
        }
    }
    if (any)
        done(ui::Deed::ToBag);
    return answer(any);
}

static pcstr store_all(const xr_vector<u16>& ids)
{
    bool any = false;
    if (s.actor && may_store())
    {
        for (const u16 id : or_all(ids, ui::inventory().bag))
        {
            CInventoryItem* item = item_of(id);
            if (item && shown_in(*item).list == iActorBag)
                any |= to_body(*item);
        }
    }
    return answer(any);
}

// The things of a table go over; whatever a script does meanwhile, the session is held by the caller.
static void transfer(TradeSession& trade, xr_vector<u16>& table, const bool buying, const bool free)
{
    const xr_vector<u16> things = std::exchange(table, {});
    for (const u16 id : things)
    {
        CInventoryItem* item = s.trade.get() == &trade ? item_of(id) : nullptr;
        if (!item)
            continue;
        trade.transfer(*item, buying, free);
        SInvItemPlace place;
        place.type = eItemPlaceRuck;
        const bool stays = !buying || trade.trader().CInventoryOwner::AllowItemToTrade(item, place);
        await(id, {buying ? (stays ? iPartnerTradeBag : iInvalid) : iActorBag});
    }
}

static pcstr make_deal(const int which)
{
    const std::shared_ptr<TradeSession> trade = s.trade;
    if (!trade || !s.actor || !s.partner)
        return refused;

    const u32 got = price_of(*trade, s.sells, true), given = price_of(*trade, s.buys, false);
    if (!which)
    {
        if (s.buys.empty())
            return refused;
        if (got < given)
            return "trade_dont_make";
        transfer(*trade, s.sells, true, true);
        transfer(*trade, s.buys, false, true);
        return answer(true);
    }

    const bool buys = which > 0;
    if ((buys ? s.buys : s.sells).empty())
        return refused;
    if (buys && s.actor->get_money() < given)
        return "not_enough_money_actor";
    if (!buys && s.partner->get_money() < got && !s.partner->Character().endless_money)
        return "not_enough_money_partner";
    trade->announce(buys ? given : 0, buys ? 0 : got);
    transfer(*trade, buys ? s.buys : s.sells, !buys, false);
    trade->close_deal();
    return answer(true);
}

static bool may(const u16 id, const EDDListType to, const u16 asked)
{
    CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    if (!item)
        return false;
    switch (to)
    {
    case iActorSlot:
    {
        const u16 slot = asked == NO_ACTIVE_SLOT ? slot_of(*item) : asked;
        if (!slot_fits(*item, slot) || !may_wear(slot) || (s.mode == mmTrade && !is_mine(*item)))
            return false;
        const CInventoryItem* there = own().ItemFromSlot(slot);
        return !there || there == item || !own().SlotIsPersistent(slot) || slot == DETECTOR_SLOT ||
            slot == GRENADE_SLOT;
    }
    case iActorBag: return is_mine(*item) || s.mode == mmDeadBodySearch;
    case iActorBelt: return own().InBelt(item) || (own().CanPutInBelt(item) && (s.mode != mmTrade || is_mine(*item)));
    case iActorTrade: return is_mine(*item) && (std::ranges::contains(s.sells, id) || trader_takes(*item));
    case iPartnerTrade: return s.mode == mmTrade && trader_gives(*item);
    case iPartnerTradeBag: return s.mode == mmTrade && !is_mine(*item);
    case iDeadBodyBag: return is_mine(*item) ? body_takes(*item) : s.mode == mmDeadBodySearch;
    case iQuickSlot:
        return is_mine(*item) && smart_cast<CEatableItemObject*>(item) && item->GetInvGridRect().rb.x <= 1 &&
            item->GetInvGridRect().rb.y <= 1;
    case iTrashSlot: return is_mine(*item) && !is_for_quest(*item);
    default: return false;
    }
}

static bool feeds(const CWeapon& weapon, const shared_str& rounds)
{
    if (std::ranges::contains(weapon.m_ammoTypes, rounds))
        return true;
    const auto* launcher = smart_cast<const CWeaponMagazinedWGrenade*>(&weapon);
    return launcher && launcher->IsGrenadeLauncherAttached() && std::ranges::contains(launcher->m_ammoTypes2, rounds);
}

static bool goes_with(CInventoryItem& one, CInventoryItem& other)
{
    if (CWeapon* weapon = smart_cast<CWeapon*>(&one))
    {
        const bool rounds = smart_cast<CWeaponAmmo*>(&other);
        return rounds ? feeds(*weapon, other.object().cNameSect()) : weapon->AddonFits(&other);
    }
    CWeapon* weapon = smart_cast<CWeapon*>(&other);
    if (!weapon)
        return false;
    if (smart_cast<CWeaponAmmo*>(&one))
        return feeds(*weapon, one.object().cNameSect());
    return (smart_cast<CScope*>(&one) || smart_cast<CSilencer*>(&one) || smart_cast<CGrenadeLauncher*>(&one)) &&
        weapon->AddonFits(&one);
}

static ui::RelatedView related(const u16 id)
{
    ui::RelatedView view;
    CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    if (!item)
        return view;

    const ui::Inventory& model = ui::inventory();
    const auto look = [&](const u16 other) {
        CInventoryItem* with = other != id ? item_of(other) : nullptr;
        if (with && goes_with(*item, *with))
            view.items.push_back(other);
    };
    for (const auto* list : {&model.bag, &model.belt, &model.theirs, &model.sells, &model.buys})
        for (const auto& row : list->Rows())
            look(row.value.id);
    for (const auto& row : model.slots.Rows())
    {
        look(row.value.item.id);
        if (slot_fits(*item, row.value.slot))
            view.slots.push_back(row.value.slot);
    }
    view.belt = item->Belt();
    view.quick = smart_cast<CEatableItem*>(item);
    return view;
}

static std::optional<u32> price(const u16 id)
{
    const std::shared_ptr<TradeSession> trade = s.trade;
    CInventoryItem* item = trade && s.actor ? item_of(id) : nullptr;
    if (!item || trade->refusal(*item))
        return {};
    return trade->price(*item, is_mine(*item));
}

static std::optional<u32> stack_price(const xr_vector<u16>& stack)
{
    if (stack.empty())
        return {};
    std::optional<u32> sum = price(stack.front());
    if (sum && smart_cast<CWeaponAmmo*>(item_of(stack.front())))
        for (const u16 id : stack | std::views::drop(1))
            *sum += price(id).value_or(0);
    return sum;
}

static std::optional<u16> worn_like(const u16 id)
{
    const CInventoryItem* item = s.actor ? item_of(id) : nullptr;
    const CInventoryItem* worn = item ? own().ItemFromSlot(item->BaseSlot()) : nullptr;
    if (!worn || worn == item)
        return {};
    return worn->object_id();
}

static bool taken_over(const u16 id, const u16 onto, const EDDListType from, const EDDListType to)
{
    luabind::functor<bool> dropped;
    if (!GEnv.ScriptEngine->functor("actor_menu_inventory.CUIActorMenu_OnItemDropped", dropped))
        return false;
    CInventoryItem* target = item_of(onto);
    if (!target)
        return false;
    CInventoryItem* item = item_of(id);
    const bool goes_on =
        dropped(item ? item->object().lua_game_object() : nullptr, target->object().lua_game_object(), from, to);
    expire();
    return !goes_on;
}

static pcstr tell_of(pcstr function, const u16 id)
{
    CInventoryItem* item = item_of(id);
    luabind::functor<bool> look;
    if (item && GEnv.ScriptEngine->functor(function, look))
        look(item->object().lua_game_object());
    return nullptr;
}

// What the window is opened with.
static void end_with_other()
{
    if (s.partner && s.trade)
    {
        s.trade.reset();
        s.partner->StopTrading();
    }
    if (s.box)
        s.box->set_in_use(false);
    s.sells.clear();
    s.buys.clear();
    s.moving.clear();
    s.takes.clear();
    s.offers.clear();
    s.offers_of = 0;
}

void Session::PartnerGone(IGameObject*)
{
    end_with_other();
    partner = nullptr;
    lost = true;
    expire();
}

void Session::BoxGone(IGameObject*)
{
    end_with_other();
    box = nullptr;
    lost = true;
    expire();
}

static pcstr with_actor(const u16 id)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(id));
    s.actor = {owner, owner ? owner->cast_game_object() : nullptr};
    expire();
    return nullptr;
}

static pcstr with_partner(const u16 id)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(id));
    if (owner != s.partner)
        end_with_other();
    s.partner = owner;
    s.lost = false;
    if (owner)
    {
        // The box of the search before.
        if (s.box)
            s.box->set_in_use(false);
        s.box = nullptr;
        s.box_watch.clear();
        s.partner_watch.set(owner->cast_game_object(), MakeDelegate<&Session::PartnerGone>(&s));
    }
    else
        s.partner_watch.clear();
    expire();
    return nullptr;
}

static pcstr with_box(const u16 id)
{
    CInventoryBox* box = smart_cast<CInventoryBox*>(Level().Objects.net_Find(id));
    if (box != s.box)
        end_with_other();
    s.box = box;
    s.lost = false;
    if (box)
    {
        s.box_watch.set(box, MakeDelegate<&Session::BoxGone>(&s));
        box->set_in_use(true);
        with_partner(ui::PersonView::Nobody);
    }
    else
        s.box_watch.clear();
    expire();
    return nullptr;
}

// What the dead one knew the player learns.
static void learn_from(CInventoryOwner& body)
{
    CInfoPortionWrapper registry;
    registry.registry().init(body.object_id());
    KnownInfos& known = registry.registry().objects();
    for (const shared_str& info : known)
        Level().Post({GE_INFO_TRANSFER, actor_id(), GameEvent::Info{info, true}});
    known.Clear();
}

static pcstr opened(const EMenuMode mode)
{
    if (!s.actor)
        return refused;
    s.mode = mode;
    expire();
    own().RepackBelt();

    if (mode == mmTrade && s.partner)
    {
        // The backpack comes out, but the window does not wait for the scene as it does for the key of the inventory:
        // the partner stands in the middle of a talk. The script only begins the scene, it opens no window.
        luabind::functor<bool> before;
        if (GEnv.ScriptEngine->functor("_G.da_before_trade", before))
            before();
        if (s.mode != mmTrade || !s.partner)
            return refused;
        s.partner->StartTrading();
        s.trade = std::make_shared<TradeSession>(*s.partner, *s.actor);
    }
    else if (mode == mmDeadBodySearch)
    {
        if (s.box)
            s.box->set_in_use(true);
        if (s.partner && !smart_cast<CBaseMonster*>(s.partner) && !s.partner->is_alive())
            learn_from(*s.partner);
    }

    ui::Inventory& model = ui::inventory();
    model.session.Set(model.session + 1);
    return nullptr;
}

static pcstr told(const EMenuMode mode)
{
    luabind::functor<void> changed;
    if (GEnv.ScriptEngine->functor("actor_menu.actor_menu_mode", changed))
        changed(int(mode));
    return nullptr;
}

static pcstr closed(const EMenuMode mode)
{
    end_with_other();
    s.mode = mmUndefined;
    s.lost = false;
    expire();

    CGameUI* game = mode == mmTrade ? CurrentGameUI() : nullptr;
    if (game)
    {
        game->RemoveCustomStatic("not_enough_money_mine");
        game->RemoveCustomStatic("not_enough_money_other");
        if (game->TalkMenu->IsShown())
            game->TalkMenu->NeedUpdateQuestions();
    }
    return nullptr;
}

// The source: what is true now.
static bool too_far()
{
    if (s.mode == mmDeadBodySearch)
        return !s.partner && !s.box;
    if (s.mode != mmTrade && s.mode != mmUpgrade)
        return false;
    const CGameObject* player = s.actor->cast_game_object();
    const CGameObject* other = s.partner ? s.partner->cast_game_object() : s.box;
    if (!player || !other)
        return true;
    if (s.anywhere || (s.partner && s.partner->NeedOsoznanieMode()))
        return false;
    return player->Position().distance_to(other->Position()) > g_window->reach;
}

static bool arrived(const Moving& moving)
{
    const CInventoryItem* item = item_of(moving.id);
    return !item || lies_in(*item) == moving.to || Device.dwTimeContinual - moving.since > sources::g_item_windows->hand_patience;
}

static ui::ItemView view_of(CInventoryItem& item)
{
    ui::ItemView view = ui::items().of(item.object_id()).value_or(ui::ItemView{});
    view.id = item.object_id();
    view.equipped = item.Def().highlight_equipped && item.m_pInventory && is_mine(item) &&
        item.m_pInventory->ItemFromSlot(item.BaseSlot()) == &item;
    return view;
}

static ui::ItemView own_view(CInventoryItem& item)
{
    ui::ItemView view = view_of(item);
    if (s.mode == mmTrade && s.trade && shown_in(item).list != iActorTrade)
    {
        view.refused = !trader_takes(item);
        view.refusal = view.refused ? s.trade->refusal(item) : nullptr;
    }
    return view;
}

static bool is_slot_shown(const u16 slot)
{
    if (place_at(slot))
        return true;
    switch (slot)
    {
    case INV_SLOT_2:
    case INV_SLOT_3:
    case OUTFIT_SLOT:
    case DETECTOR_SLOT:
    case GRENADE_SLOT:
    case HELMET_SLOT:
    case BACKPACK_SLOT: return true;
    case KNIFE_SLOT:
    case SIDEARM_SLOT:
    case BINOCULAR_SLOT:
    case ARTEFACT_SLOT:
    case PDA_SLOT: return !own().SlotIsPersistent(slot);
    default: return slot >= SLOTS_COUNT && !own().SlotIsPersistent(slot);
    }
}

// Grenades are thrown one after another: those of the kind that hangs in a slot lie there in number, though all of them but
// one are things of the rucksack.
static void fill_grenades(ui::SlotView& slot, xr_vector<ui::ItemView>& bag)
{
    const auto rest = std::ranges::stable_partition(
        bag, [&slot](const ui::ItemView& item) { return !item.stack || item.section != slot.item.section; });
    if (rest.empty())
        return;
    slot.with.assign(rest.begin(), rest.end());
    bag.erase(rest.begin(), rest.end());
    slot.item.stack = slot.with.front().stack;
    for (ui::ItemView& item : slot.with)
        item.stack = slot.item.stack;
}

static void write_own(ui::Inventory& model)
{
    CInventory& inventory = own();
    xr_vector<ui::ItemView> bag, belt;
    xr_vector<ui::SlotView> slots;
    for (u16 slot = inventory.FirstSlot(); slot <= inventory.LastSlot(); ++slot)
    {
        if (!is_slot_shown(slot))
            continue;
        ui::SlotView& view = slots.emplace_back();
        view.slot = slot;
        view.blocked = !may_wear(slot);
        view.active = inventory.GetActiveSlot() == slot;
    }

    const auto lay = [&](CInventoryItem& item) {
        if (!item.CanShow() || is_leaving(item.object_id()))
            return;
        const Lying where = shown_in(item);
        if (where.list == iActorBag)
            bag.push_back(own_view(item));
        else if (where.list == iActorBelt)
            belt.push_back(own_view(item));
        else if (where.list == iActorSlot)
        {
            if (const auto it = std::ranges::find(slots, where.slot, &ui::SlotView::slot); it != slots.end())
                it->item = own_view(item);
        }
    };
    // The scripts are asked about each: the lists of the inventory are not walked meanwhile.
    TIItemContainer things = inventory.m_ruck.items();
    things.insert(things.end(), inventory.m_belt.begin(), inventory.m_belt.end());
    for (u16 slot = inventory.FirstSlot(); slot <= inventory.LastSlot(); ++slot)
        if (CInventoryItem* item = inventory.ItemFromSlot(slot))
            things.push_back(item);
    for (CInventoryItem* item : things)
        lay(*item);
    for (const Moving& moving : s.moving)
        if (CInventoryItem* item = item_of(moving.id); item && !is_mine(*item))
            lay(*item);

    // Only the window of his own things shows the slots beside the rucksack.
    if (s.mode == mmInventory)
        for (ui::SlotView& slot : slots)
            if (smart_cast<const CGrenade*>(item_of(slot.item.id)))
                fill_grenades(slot, bag);
    sources::limit_stacks(bag);
    inventory_tools::sort_items(bag);
    model.bag.Set(std::move(bag));
    model.belt.Set(std::move(belt));
    model.slots.Set(std::move(slots));
    model.belt_size.Set(inventory.BeltWidth());
    model.belt_most.Set(inventory.BeltMaxWidth());
}

static void write_quick(ui::Inventory& model)
{
    xr_vector<ui::QuickSlotView> quick;
    for (u8 i = 0; i < QuickSlots::Count(); ++i)
    {
        ui::QuickSlotView view;
        view.index = i;
        pcstr section = ACTOR_DEFS::g_quick_use_slots[i];
        if (section[0] && pSettings->section_exist(section))
        {
            view.section = section;
            view.item = ui::items().of_section(view.section).value_or(ui::ItemView{});
            view.count = own().QuickCount(view.section);
        }
        quick.push_back(std::move(view));
    }
    model.quick.Set(std::move(quick));
}

static const xr_vector<u16>& offers()
{
    const u32 revision = s.partner ? s.partner->inventory().Revision() : 0;
    if (s.partner && s.offers_of == revision)
        return s.offers;
    TIItemContainer items;
    if (s.partner)
    {
        const bool companion = s.mode == mmDeadBodySearch && s.partner->is_alive();
        s.partner->inventory().AddAvailableItems(items, s.mode == mmTrade, companion);
    }
    else if (s.box)
        s.box->AddAvailableItems(items);
    s.offers.clear();
    for (const CInventoryItem* item : items)
        s.offers.push_back(item->object_id());
    s.offers_of = revision;
    return s.offers;
}

static void write_theirs(ui::Inventory& model)
{
    xr_vector<ui::ItemView> theirs;
    const bool shown = s.mode == mmTrade || s.mode == mmDeadBodySearch;
    const EDDListType list = s.mode == mmTrade ? iPartnerTradeBag : iDeadBodyBag;
    float weight = 0.f;
    if (shown)
    {
        for (const u16 id : offers())
        {
            CInventoryItem* item = item_of(id);
            if (item && !is_leaving(id) && shown_in(*item).list == list)
                theirs.push_back(view_of(*item));
        }
        for (const Moving& moving : s.moving)
        {
            CInventoryItem* item = moving.to.list == list ? item_of(moving.id) : nullptr;
            if (item && !std::ranges::contains(theirs, moving.id, &ui::ItemView::id))
                theirs.push_back(view_of(*item));
        }
        for (const ui::ItemView& item : theirs)
            weight += item.weight;
        sources::limit_stacks(theirs);
        inventory_tools::sort_items(theirs);
    }
    model.theirs.Set(std::move(theirs));

    ui::LoadView load;
    if (s.partner && s.mode == mmTrade)
    {
        load.weight = s.partner->inventory().TotalWeight();
        load.most = load.walk = load.over = s.partner->MaxCarryWeight();
    }
    else
        load.weight = weight;
    load.weight = rounded_weight(load.weight);
    model.their_load.Set(load);
}

static void write_tables(ui::Inventory& model)
{
    std::erase_if(s.sells, [](const u16 id) {
        const CInventoryItem* item = item_of(id);
        return !item || !is_mine(*item) || !own().InRuck(item);
    });
    std::erase_if(s.buys, [](const u16 id) {
        const CInventoryItem* item = item_of(id);
        return !item || !s.partner || item->parent_id() != s.partner->object_id();
    });

    const auto table = [](const xr_vector<u16>& ids) {
        xr_vector<ui::ItemView> views;
        for (const u16 id : ids)
            views.push_back(view_of(*item_of(id)));
        sources::limit_stacks(views);
        return views;
    };
    model.sells.Set(table(s.sells));
    model.buys.Set(table(s.buys));

    ui::DealView sell, buy;
    if (const std::shared_ptr<TradeSession> trade = s.trade)
    {
        trade->ask_again();
        sell = {price_of(*trade, s.sells, true), weight_of(s.sells)};
        buy = {price_of(*trade, s.buys, false), weight_of(s.buys)};
        if (s.partner && s.partner->Character().barter)
            buy.affordable = sell.sum >= buy.sum;
        else if (s.partner)
        {
            sell.affordable = s.partner->Character().endless_money || s.partner->get_money() >= sell.sum;
            buy.affordable = s.actor->get_money() >= buy.sum;
        }
        for (ui::DealView* deal : {&sell, &buy})
            deal->weight = rounded_weight(deal->weight);
    }
    model.sell.Set(sell);
    model.buy.Set(buy);
}

static void write_load(ui::Inventory& model)
{
    ui::LoadView load;
    load.weight = rounded_weight(own().TotalWeight());
    load.most = load.walk = load.over = s.actor->MaxCarryWeight();
    if (const CActor* actor = smart_cast<CActor*>(s.actor.get()))
        load.over = actor->MaxWalkWeight();
    const ui::LoadView& was = model.load.Get();
    load.hint = was.hint;
    static u32 spoken = 0;
    if (std::exchange(spoken, CStringTable::Revision()) == spoken && load == was)
        return;
    load.hint = StringTable().Format("st_da_weight_hint", load.weight, load.walk, load.over).c_str();
    model.load.Set(load);
}

static void write_people(ui::Inventory& model)
{
    model.actor.Set(ui::person()(actor_id()).value_or(ui::PersonView{}));
    const u16 partner = s.partner ? s.partner->object_id() : ui::PersonView::Nobody;
    model.partner.Set(ui::person()(partner).value_or(ui::PersonView{}));
    model.box_id.Set(s.box ? s.box->ID() : ui::PersonView::Nobody);
    shared_str name;
    ui::ItemView look;
    if (s.box)
    {
        name = StringTable().translate(pSettings->read_if_exists<pcstr>(s.box->cNameSect(), "inv_name", "ui_st_box"));
        look.model = UIModelPicture{.visual = s.box->cNameVisual()};
    }
    model.box.Set(name);
    model.box_look.Set(look);
}

static void write_each_frame(ui::Inventory& model)
{
    model.mode.Set(s.mode);
    model.over.Set(s.mode != mmInventory && (s.lost || too_far()));
    model.money.Set(s.actor->get_money());
    const bool trades = s.mode == mmTrade && s.partner;
    const bool barter = trades && s.partner->Character().barter;
    model.barter.Set(barter);
    model.partner_money.Set(trades && !barter && !s.partner->Character().endless_money ?
            std::optional<u32>(s.partner->get_money()) : std::nullopt);
    model.storing.Set(may_store());

    constexpr ALife::_TIME_ID minute = 60 * 1000;
    if (const ALife::_TIME_ID now = Level().GetGameTime() / minute; now != s.minute || !model.clock->size())
    {
        s.minute = now;
        model.clock.Set(InventoryUtilities::GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes));
    }
}

static void write()
{
    if (!g_pGameLevel || !s.actor || s.mode == mmUndefined)
        return;
    ui::Inventory& model = ui::inventory();
    write_each_frame(model);
    containers::settle();

    if (std::erase_if(s.moving, arrived))
        s.stale = true;
    const auto revision = [] {
        return s.partner ? s.partner->inventory().Revision() : s.box ? u32(s.box->Items().size()) : 0u;
    };
    if (own().Revision() != s.own_revision || revision() != s.their_revision)
        s.stale = true;
    // What does not raise a revision: the wear, the addons, the prices.
    if (!s.stale && Device.dwTimeContinual - s.written < g_window->written_every)
        return;

    if (s.stale)
        s.takes.clear();
    s.stale = false;
    s.written = Device.dwTimeContinual;
    if (!s.actor->GetOutfit() && own().m_belt.size())
        clear_belt();
    s.own_revision = own().Revision();
    s.their_revision = revision();

    write_people(model);
    write_tables(model);
    write_own(model);
    write_quick(model);
    write_theirs(model);
    write_load(model);
}
} // namespace inventory_session

void sources::tell_deed(const ui::Deed deed) { inventory_session::done(deed); }

void sources::attach_inventory()
{
    namespace session = inventory_session;
    ui::Inventory& model = ui::inventory();
    model.SetSource(session::write);

    model.extra_places.clear();
    for (const XMS::PlaceRow& place : XMS::Interface().places)
        model.extra_places.push_back({place.slot, place.name.c_str()});

    model.with_actor.Set(session::with_actor);
    model.with_partner.Set(session::with_partner);
    model.with_box.Set(session::with_box);
    model.anywhere.Set([](const bool exempt) -> pcstr {
        session::s.anywhere = exempt;
        return nullptr;
    });
    model.opened.Set(session::opened);
    model.told.Set(session::told);
    model.closed.Set(session::closed);

    model.move.Set(session::move);
    model.wear.Set(session::wear);
    model.send.Set(session::send);
    model.put_onto.Set(session::put_onto);
    model.put_into.Set(session::put_into);
    model.use.Set(session::use);
    model.drop.Set(session::drop);
    model.donate.Set(session::donate);
    model.act.Set(session::act);
    model.set_quick.Set(session::set_quick);
    model.take_all.Set(session::take_all);
    model.store_all.Set(session::store_all);
    model.trade.Set(session::make_deal);
    model.looked_at.Set([](const u16 id) {
        return session::tell_of("actor_menu_inventory.CUIActorMenu_OnItemFocusReceive", id);
    });
    model.looked_away.Set([](const u16 id) {
        return session::tell_of("actor_menu_inventory.CUIActorMenu_OnItemFocusLost", id);
    });

    model.may.Set(session::may);
    model.way.Set(session::way);
    model.acts.Set(session::acts);
    model.related.Set(session::related);
    model.price.Set(session::price);
    model.stack_price.Set(session::stack_price);
    model.worn_like.Set(session::worn_like);
    model.taken_over.Set(session::taken_over);
}

void sources::detach_inventory()
{
    ui::Inventory& model = ui::inventory();
    model.SetSource({});
    const auto forget = [](auto&... parts) { (parts.Set({}), ...); };
    forget(model.with_actor, model.with_partner, model.with_box, model.anywhere);
    forget(model.opened, model.told, model.closed, model.move, model.wear, model.send, model.put_onto, model.use);
    forget(model.drop, model.donate, model.act, model.set_quick, model.take_all, model.store_all, model.trade);
    forget(model.looked_at, model.looked_away);
    forget(model.may, model.way, model.acts, model.related, model.price, model.stack_price, model.worn_like);
    model.taken_over.Set({});
    model.put_into.Set({});
    model.mode.Set(mmUndefined);
    for (auto* list : {&model.bag, &model.belt, &model.theirs, &model.sells, &model.buys})
        list->Clear();
    model.slots.Clear();
    model.quick.Clear();
    inventory_session::s = {};
}
