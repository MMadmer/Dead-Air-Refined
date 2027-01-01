// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/InventoryToolsSource.h"
#include "interface/sources/Sources.h"
#include "interface/sources/Words.h"

#include "Include/xrRender/Kinematics.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_simulator_base.h"
#include "alife/map_location.h"
#include "alife/xrServer.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/factions.h"
#include "base/item_def.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "item/CustomOutfit.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponBinoculars.h"
#include "item/WeaponKnife.h"
#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/item_container.h"
#include "level/map_manager.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/character_info.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_object.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrUICore/XML/UITextureMaster.h"

namespace
{
struct ThingInside
{
    float share;
    void Read(const Tuning::Section& in) { in(share, "share", 0.01f); }
};
const Tuning::Table<ThingInside> g_inside{"engine_thing_inside"};

struct Trades
{
    xr_vector<shared_str> marks;
    void Read(const Tuning::Section& in) { in(marks, "marks"); }
};
const Tuning::Table<Trades> g_trades{"engine_trades"};
} // namespace

namespace items_source
{
// What the configs say of how things of one section look.
struct SectionLook
{
    xr_vector<ui::ItemView::Layer> layers;
    u8 select_mode{};
    std::optional<u8> category; // once one of them was seen
};

const CInifile* g_ini{}; // the configs everything below was read from
xr_unordered_map<shared_str, SectionLook> g_looks;
xr_unordered_map<u64, u32> g_stacks; // the numbers of the kinds of things that lie in one cell
xr_unordered_map<shared_str, bool> g_textures; // whether there is one of the name

ui::ItemIcon to_view(const ::ItemIcon& icon)
{
    return {icon.texture, {iFloor(icon.x), iFloor(icon.y)}, {iFloor(icon.width), iFloor(icon.height)}};
}

// The layers are counted from zero or from one.
void read_layers(const CInifile& ini, const shared_str& section, xr_vector<ui::ItemView::Layer>& layers)
{
    const auto key = [](string32& name, u32 layer, pcstr suffix) -> pcstr
    {
        xr_sprintf(name, "%uicon_layer%s", layer, suffix);
        return name;
    };
    string32 name;
    const u32 first = ini.line_exist(section, key(name, 0, "")) ? 0 : 1;
    for (u32 i = first; i < 255 && ini.line_exist(section, key(name, i, "")); ++i)
    {
        const shared_str of = ini.r_string(section, name);
        if (!of.size())
            continue;
        ui::ItemView::Layer& layer = layers.emplace_back();
        layer.icon = to_view(item_icon(of));
        layer.offset = {ini.r_float(section, key(name, i, "_x")), ini.r_float(section, key(name, i, "_y"))};
        layer.scale = ini.read_if_exists<float>(section, key(name, i, "_scale"), 1.f);
    }
}

SectionLook read_look(const shared_str& section)
{
    const CInifile& ini = *pSettings;
    SectionLook look;
    look.select_mode = u8(std::min<u32>(ini.read_if_exists<u32>(section, "select_mode", 0), 3));
    read_layers(ini, section, look.layers);
    return look;
}

SectionLook& look_of(const shared_str& section)
{
    if (g_ini != pSettings)
        sources::read_item_pictures();
    const auto [it, fresh] = g_looks.try_emplace(section);
    if (fresh)
        it->second = read_look(section);
    return it->second;
}

// What hangs on the weapon, over its icon.
void add_attachments(CWeapon& weapon, xr_vector<ui::ItemView::Layer>& layers)
{
    const auto add = [&layers](const shared_str& section, int x, int y)
    {
        const ItemDef& def = item_defs()[section];
        if (def.has_icon())
            layers.push_back({to_view(def.addon_icon), {float(x), float(y)}});
    };
    if (const auto& place = weapon.Definition().magazine_icon;
        place && !weapon.HasConditionType(eWeaponConditionMagazineRemoved))
    {
        add(weapon.MagazineAmmo(), place->x, place->y);
        add(weapon.cNameSect(), 0, 0);
    }
    if (weapon.SilencerAttachable() && weapon.IsSilencerAttached())
        add(weapon.GetSilencerName(), weapon.GetSilencerX(), weapon.GetSilencerY());
    if (weapon.ScopeAttachable() && weapon.IsScopeAttached())
        add(weapon.GetScopeName(), weapon.GetScopeX(), weapon.GetScopeY());
    if (weapon.GrenadeLauncherAttachable() && weapon.IsGrenadeLauncherAttached())
        add(weapon.GetGrenadeLauncherName(), weapon.GetGrenadeLauncherX(), weapon.GetGrenadeLauncherY());
}

u64 mixed(const u64 key, const u64 value) { return key ^ (value + 0x9E3779B97F4A7C15ull + (key << 12) + (key >> 4)); }

u32 stack_number(const u64 key) { return g_stacks.try_emplace(key, u32(g_stacks.size()) + 1).first->second; }

u64 hashed(const shared_str& words) { return std::hash<std::string_view>{}(words.c_str()); }

u64 worn_step(const CInventoryItem& item) { return u64(iFloor(item.GetCondition() * 100.f + 0.5f)); }

// Two things of one number lie in one cell: of one section, equally worn, with the same upgrades and attachments, and
// with the same things in them.
u32 stack_of(CInventoryItem& item, const ui::ItemView& view)
{
    if (!item.CanStack() || item.m_ItemCurrPlace.type == eItemPlaceSlot)
        return 0;

    u64 key = hashed(view.section);
    const auto mix = [&key](const u64 value) { key = mixed(key, value); };
    mix(worn_step(item));
    if (!view.rounds)
        mix(u64(view.uses + 1));
    item_container::for_each_inside(item, [&mix](const CInventoryItem& inside)
    {
        mix(hashed(inside.m_section_id));
        mix(worn_step(inside));
        return false;
    });
    for (const shared_str& upgrade : item.upgardes())
        mix(hashed(upgrade));
    if (CWeapon* weapon = item.cast_weapon())
    {
        mix(weapon->GetAddonsState());
        if (weapon->Definition().magazine_icon)
            mix(weapon->HasConditionType(eWeaponConditionMagazineRemoved) ? 0u : 1u + weapon->MagazineAmmoType());
        if (weapon->ScopeAttachable() && weapon->IsScopeAttached() && weapon->GetScopeName().size())
            mix(hashed(weapon->GetScopeName()));
    }
    return stack_number(key);
}

ui::ItemView of_section(const shared_str& section, const SectionLook& look)
{
    const ItemDef& def = item_defs()[section];
    ui::ItemView view;
    view.section = section;
    view.name = def.name();
    view.name_short = def.name_short();
    view.icon = to_view(def.icon);
    view.size = {std::max(view.icon.size.x, 1), std::max(view.icon.size.y, 1)};
    view.layers = look.layers;
    view.weight = def.weight;
    view.price = def.cost;
    view.quest = def.quest_item;
    view.select_mode = look.select_mode;
    return view;
}

// The name of a container with things of one kind in it is that of both; where the game names the pair as one item
// (af_medusa_lead_box), it is that name.
void name_with_inside(ui::ItemView& view, const ui::ItemView& first)
{
    string256 pair;
    strconcat(pair, first.section.c_str(), "_", view.section.c_str());
    if (pSettings->section_exist(pair) && pSettings->line_exist(pair, "inv_name"))
    {
        const ItemDef& def = item_defs()[pair];
        view.name = def.name();
        view.name_short = def.name_short();
        return;
    }
    const auto both = [](const shared_str& container, const shared_str& item) -> shared_str
    {
        if (container.empty() || item.empty())
            return container;
        return (xr_string(container.c_str()) + ": " + item.c_str()).c_str();
    };
    view.name = both(view.name, first.name);
    view.name_short = both(view.name_short, first.name_short);
}

// A container with something in it: its other look, the picture of the first thing over it, its name with that thing's.
void show_inside(CInventoryItem& container, const item_container::Rules& rules, ui::ItemView& view)
{
    const TIItemContainer& inside = item_container::contents(container);
    if (inside.empty())
        return;
    const ui::ItemView first = item_view(*inside.front());
    view.inside = u32(inside.size());
    if (rules.look.size())
    {
        view.icon = to_view(item_icon(rules.look));
        view.size = {std::max(view.icon.size.x, 1), std::max(view.icon.size.y, 1)};
        view.layers = look_of(rules.look).layers;
    }

    ui::ItemView::Layer& layer = view.layers.emplace_back();
    layer.icon = first.icon;
    layer.offset = {rules.layer.x, rules.layer.y};
    layer.scale = rules.layer.scale;
    if (fis_zero(layer.offset.x) && fis_zero(layer.offset.y) && fsimilar(layer.scale, 1.f))
    {
        // the container names no place: the lower right corner
        const Fvector2 whole{float(view.icon.size.x), float(view.icon.size.y)};
        const Fvector2 part{float(std::max(first.icon.size.x, 1)), float(std::max(first.icon.size.y, 1))};
        layer.scale = g_inside->share * std::min(whole.x / part.x, whole.y / part.y);
        // the offset is in the measure of the smaller picture
        const Fvector2& cell = ui::icons::g_sheets->cell;
        layer.offset = {(whole.x / layer.scale - part.x) * cell.x, (whole.y / layer.scale - part.y) * cell.y};
    }

    if (inside.size() == 1)
        view.condition = first.condition;
    if (&told_by(container) != &container)
        name_with_inside(view, first);
    view.quest = view.quest ||
        item_container::for_each_inside(container, [](const CInventoryItem& item) { return item.IsQuestItem(); });
}

std::optional<ui::ItemView> find_item(u16 id)
{
    if (!g_pGameLevel || id == ui::ItemView::NoObject)
        return {};
    CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
    CInventoryItem* item = object && !object->getDestroy() ? object->cast_inventory_item() : nullptr;
    if (!item)
        return {};
    return item_view(*item);
}

// ------------------------------------------------------------------------------------------------- people

CSE_ALifeTraderAbstract* find_person(u16 id)
{
    if (!g_pGameLevel || id == ui::PersonView::Nobody)
        return nullptr;
    if (ai().get_alife() && ai().get_game_graph())
        return smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(id, true));
    return Level().Server ? smart_cast<CSE_ALifeTraderAbstract*>(Level().Server->ID_to_entity(id)) : nullptr;
}

shared_str texture_if_any(pcstr name, pcstr suffix = "")
{
    string_path full, path;
    strconcat(full, name, suffix);
    const auto [it, fresh] = g_textures.try_emplace(full);
    if (fresh)
        it->second = CUITextureMaster::ItemExist(full) ||
            FS.exist_newest(path, "$game_textures$", full, {".dds", ".ktx2"});
    return it->second ? it->first : shared_str{};
}

std::optional<ui::WarView> find_war()
{
    if (!g_actor)
        return {};
    const pcstr team = g_actor->CharacterInfo().Community().id().c_str();
    const pcstr sides = pSettings->read_if_exists<pcstr>("actor_communities", team, nullptr);
    if (!sides || _GetItemCount(sides) != 2)
        return {};
    string128 ours, theirs;
    _GetItem(sides, 0, ours);
    _GetItem(sides, 1, theirs);
    if (!ours[0] || !theirs[0])
        return {};
    return ui::WarView{ours, theirs};
}

ui::Attitude attitude_of(ALife::ERelationType relation)
{
    switch (relation)
    {
    case ALife::eRelationTypeFriend: return ui::Attitude::Friend;
    case ALife::eRelationTypeEnemy: return ui::Attitude::Enemy;
    case ALife::eRelationTypeWorstEnemy: return ui::Attitude::Worst;
    default: return ui::Attitude::Neutral;
    }
}

shared_str words(pcstr id) { return StringTable().translate(id); }

// The scripts mark on the map whoever serves the player; the words of the mark are the scripts' too.
shared_str role_of(const u16 id)
{
    for (const shared_str& mark : g_trades->marks)
        if (const CMapLocation* const location = Level().MapManager().GetMapLocation(mark, id))
            if (const pcstr hint = location->GetHint())
                return ui::from_capital(hint);
    return {};
}

std::optional<ui::PersonView> make_person(u16 id)
{
    CSE_ALifeTraderAbstract* const who = find_person(id);
    if (!who)
        return {};
    CCharacterInfo info;
    info.Init(who);

    ui::PersonView view;
    view.id = id;
    view.player = g_actor && g_actor->ID() == id;
    view.name = words(who->m_character_name.c_str());
    view.bio = info.Bio();
    view.role = role_of(id);
    view.portrait = info.IconName();

    view.rank = info.Rank().id();
    view.rank_points = info.Rank().value();
    view.rank_words = ui::from_capital(words(InventoryUtilities::GetRankAsText(view.rank_points)));
    view.rank_sign = texture_if_any(view.rank.c_str());
    view.reputation_points = info.Reputation().value();
    view.reputation_words = words(InventoryUtilities::GetReputationAsText(view.reputation_points));
    view.reputation_color = InventoryUtilities::GetReputationColor(view.reputation_points);

    // The player, and who hides his faction, wear the sign of the player's side of the war, if there is one.
    view.faction = info.Community().id();
    view.faction_words = words(view.faction.c_str());
    shared_str side = view.faction;
    if (view.player || pSettings->line_exist("ignore_icons_communities", view.faction.c_str()))
    {
        const std::optional<ui::WarView> war = find_war();
        side = war && xr_strcmp(war->ours, "actor") ? war->ours : shared_str{};
    }
    if (side.size())
    {
        view.faction_sign = texture_if_any(side.c_str(), "_icon");
        view.faction_sign_wide = texture_if_any(side.c_str(), "_wide");
    }

    if (const auto* creature = smart_cast<CSE_ALifeCreatureAbstract*>(who))
        view.dead = !creature->g_Alive();

    CSE_ALifeTraderAbstract* const player = g_actor && !view.player ? find_person(g_actor->ID()) : nullptr;
    if (player && !view.dead)
    {
        view.goodwill = RELATION_REGISTRY::GetAttitude(who, player);
        view.attitude = attitude_of(RELATION_REGISTRY::GetRelationType(who, player));
        view.attitude_words = words(InventoryUtilities::GetGoodwillAsText(view.goodwill));
    }
    return view;
}
} // namespace items_source

void sources::read_item_pictures()
{
    using namespace items_source;
    g_looks.clear();
    g_textures.clear();
    g_ini = pSettings;
}

ui::ItemView item_view(const shared_str& section)
{
    const items_source::SectionLook& look = items_source::look_of(section);
    return items_source::of_section(section, look);
}

ui::ItemView item_view(CInventoryItem& item)
{
    items_source::SectionLook& look = items_source::look_of(item.m_section_id);
    if (!look.category)
        look.category = u8(inventory_tools::classify(item));

    ui::ItemView view = items_source::of_section(item.m_section_id, look);
    view.id = item.object_id();
    view.category = *look.category;
    view.weight = item.Weight();
    view.price = item.Cost();
    view.upgraded = item.has_any_upgrades();
    view.equipped = item.m_ItemCurrPlace.type == eItemPlaceSlot || item.m_ItemCurrPlace.type == eItemPlaceBelt;
    if (item.IsUsingCondition() && !item.object().cast_explosive())
        view.condition = std::clamp(item.GetCondition(), 0.f, 1.f);

    if (const CWeaponAmmo* box = item.cast_weapon_ammo())
    {
        view.rounds = true;
        view.uses = box->m_boxCurr;
        view.uses_most = box->m_boxSize;
        view.condition = -1.f;
    }
    else if (const CEatableItem* food = item.cast_eatable_item();
             food && view.condition >= 0.f && food->GetMaxUses() && food->GetRemainingUses() != u8(-1))
    {
        view.uses = food->GetRemainingUses();
        view.uses_most = food->GetMaxUses();
    }
    if (CWeapon* weapon = item.cast_weapon())
        items_source::add_attachments(*weapon, view.layers);
    if (const item_container::Rules* const rules = item_container::rules(item.m_section_id))
        items_source::show_inside(item, *rules, view);

    view.stack = items_source::stack_of(item, view);
    return view;
}

CInventoryItem& told_by(CInventoryItem& item)
{
    const TIItemContainer& inside = item_container::contents(item);
    const bool of_one_kind = !inside.empty() && std::ranges::all_of(inside,
        [&inside](const CInventoryItem* thing) { return thing->m_section_id == inside.front()->m_section_id; });
    return of_one_kind ? told_by(*inside.front()) : item;
}

ui::PersonView person_view(u16 id) { return items_source::make_person(id).value_or(ui::PersonView{}); }

void sources::attach_items()
{
    ui::items().of.Set(items_source::find_item);
    ui::items().of_section.Set([](const shared_str& section) -> std::optional<ui::ItemView>
    {
        if (!section.size() || !pSettings->section_exist(section) || !item_defs()[section].has_icon())
            return {};
        return item_view(section);
    });
    ui::person().Set(items_source::make_person);
    ui::war().Set(items_source::find_war);
}

void sources::detach_items()
{
    ui::items().of.Set({});
    ui::items().of_section.Set({});
    ui::person().Set({});
    ui::war().Set({});
}

void sources::limit_stacks(xr_vector<ui::ItemView>& things)
{
    xr_unordered_map<u32, xr_vector<ui::ItemView*>> limited;
    for (ui::ItemView& thing : things)
        if (thing.stack && item_defs()[thing.section].max_stack)
            limited[thing.stack].push_back(&thing);

    for (auto& [stack, same] : limited)
    {
        const size_t most = item_defs()[same.front()->section].max_stack;
        if (same.size() <= most)
            continue;
        std::ranges::sort(same, {}, &ui::ItemView::id);
        for (size_t i = most; i < same.size(); ++i)
            same[i]->stack = items_source::stack_number(items_source::mixed(stack, i / most));
    }
}
