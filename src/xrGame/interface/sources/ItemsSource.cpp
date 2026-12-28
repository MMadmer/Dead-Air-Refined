// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/InventoryToolsSource.h"
#include "interface/sources/Sources.h"

#include "Include/xrRender/Kinematics.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_simulator_base.h"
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
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/character_info.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "xrCommon/xr_set.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrEngine/xr_object.h"
#include "xrUICore/XML/UITextureMaster.h"

namespace items_source
{
constexpr pcstr ATLAS = "ui" DELIMITER "ui_icon_equipment";

// What the configs say of how things of one section look.
struct SectionLook
{
    bool pictured{};
    bool chosen{};    // the section asks for the picture itself
    bool layered{};   // the icon is put together from several (Nicon_layer)
    bool own_model{}; // icon_3d_visual, not the model the object wears
    UIModelPicture model;

    xr_vector<ui::ItemView::Layer> layers;
    u8 select_mode{};
    std::optional<u8> category; // once one of them was seen
};

const CInifile* g_ini{}; // the configs everything below was read from
bool g_atlas_replaced{};
xr_set<xr_string> g_shared_models; // worn by sections with different icons
xr_unordered_map<shared_str, SectionLook> g_looks;
xr_unordered_map<u64, u32> g_stacks; // the numbers of the kinds of things that lie in one cell
xr_unordered_map<shared_str, bool> g_textures; // whether there is one of the name

xr_string model_name(pcstr visual)
{
    xr_string name = visual;
    for (char& c : name)
        c = c == '/' ? '\\' : char(tolower(u8(c)));
    if (name.ends_with(".ogf"))
        name.resize(name.size() - 4);
    return name;
}

// An atlas over the settings of somebody else is a mod's redrawing, and what it drew is to be seen. One that came with
// settings of its own is a game of its own, whose pictures and models are of the same things.
bool atlas_replaced()
{
    using Source = CLocatorAPI::Source;
    string_path path;
    if (!FS.exist_newest(path, "$game_textures$", ATLAS, {".dds", ".ktx2"}))
        return false;
    const CLocatorAPI::file* atlas = FS.GetFileDesc(path);
    const Source source = atlas ? FS.source_of(*atlas) : Source::Disk;
    if (source != Source::Mod)
        return source == Source::Disk;

    FS.update_path(path, "$game_config$", "system.ltx");
    return std::ranges::none_of(FS.versions(path),
        [set = FS.set_of(*atlas)](const CLocatorAPI::file& settings) { return FS.set_of(settings) == set; });
}

// Many sections wear a stand-in for their model - one box for a dozen foods -, and only their icons tell them apart.
// The picture of such a model is the section's that is named like it.
bool tells_apart(const shared_str& section, pcstr visual)
{
    const xr_string model = model_name(visual);
    if (!g_shared_models.contains(model))
        return true;
    const auto letters = [](std::string_view text)
    {
        xr_string out;
        for (const char c : text)
            if (isalnum(u8(c)))
                out += char(tolower(u8(c)));
        return out;
    };
    return letters(section.c_str()) == letters(std::string_view(model).substr(model.find_last_of('\\') + 1));
}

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
    look.layered = !look.layers.empty();

    look.own_model = ini.line_exist(section, "icon_3d_visual");
    look.chosen = ini.read_if_exists<bool>(section, "icon_3d", look.own_model);
    const pcstr visual = ini.read_if_exists<pcstr>(section, look.own_model ? "icon_3d_visual" : "visual", nullptr);
    if (!visual || !visual[0])
        return look;

    const pcstr texture = ini.read_if_exists<pcstr>(section, "icons_texture", nullptr);
    const bool own_icon = texture && texture[0] ? xr_stricmp(texture, ATLAS) != 0 : g_atlas_replaced;
    look.pictured = look.chosen || (!ini.line_exist(section, "icon_3d") && !own_icon && tells_apart(section, visual));

    look.model.visual = visual;
    look.model.turned = ini.read_if_exists(look.model.rotation, section, "icon_3d_rotation");
    look.model.scale = std::clamp(ini.read_if_exists<float>(section, "icon_3d_scale", 1.f), 0.1f, 5.f);
    ini.read_if_exists(look.model.offset, section, "icon_3d_offset");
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

// Whether the model has the bone the attachment hangs on: without it the picture would not show what the icon shows.
bool shows_attachments(CWeapon& weapon, IKinematics* skeleton)
{
    const auto shows = [skeleton](std::initializer_list<pcstr> bones)
    {
        const auto has = [skeleton](pcstr bone) { return skeleton->LL_BoneID(bone) != BI_NONE; };
        return skeleton && std::ranges::any_of(bones, has);
    };
    return (!weapon.ScopeAttachable() || !weapon.IsScopeAttached() || shows({"wpn_scope"})) &&
        (!weapon.SilencerAttachable() || !weapon.IsSilencerAttached() || shows({"wpn_silencer"})) &&
        (!weapon.GrenadeLauncherAttachable() || !weapon.IsGrenadeLauncherAttached() ||
            shows({"wpn_launcher", "wpn_grenade_launcher"}));
}

std::optional<UIModelPicture> model_of(CInventoryItem& item, const SectionLook& look)
{
    if (!look.pictured)
        return {};

    CWeapon* weapon = item.cast_weapon();
    // An outfit on the ground is the same crumpled bundle for all of them; the icon shows the suit.
    if (!look.chosen && ((look.layered && !weapon) || smart_cast<CCustomOutfit*>(&item)))
        return {};

    UIModelPicture model = look.model;
    model.gun = weapon && !smart_cast<CWeaponKnife*>(weapon) && !smart_cast<CWeaponBinoculars*>(weapon);
    if (look.own_model)
        return model;

    CGameObject& object = item.object();
    IRenderVisual* visual = object.Visual();
    IKinematics* skeleton = visual ? visual->dcast_PKinematics() : nullptr;
    if (weapon && !look.chosen && !shows_attachments(*weapon, skeleton))
        return {};
    if (object.cNameVisual().size())
        model.visual = object.cNameVisual();
    if (skeleton)
        model.bones = skeleton->LL_GetBonesVisible();
    return model;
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
    if (weapon.SilencerAttachable() && weapon.IsSilencerAttached())
        add(weapon.GetSilencerName(), weapon.GetSilencerX(), weapon.GetSilencerY());
    if (weapon.ScopeAttachable() && weapon.IsScopeAttached())
        add(weapon.GetScopeName(), weapon.GetScopeX(), weapon.GetScopeY());
    if (weapon.GrenadeLauncherAttachable() && weapon.IsGrenadeLauncherAttached())
        add(weapon.GetGrenadeLauncherName(), weapon.GetGrenadeLauncherX(), weapon.GetGrenadeLauncherY());
}

// Two things of one number lie in one cell: of one section, equally worn, with the same upgrades and attachments.
u32 stack_of(CInventoryItem& item, const ui::ItemView& view)
{
    if (!item.CanStack() || item.m_ItemCurrPlace.type == eItemPlaceSlot)
        return 0;

    u64 key = std::hash<std::string_view>{}(view.section.c_str());
    const auto mix = [&key](u64 value) { key ^= value + 0x9E3779B97F4A7C15ull + (key << 12) + (key >> 4); };
    mix(u64(iFloor(item.GetCondition() * 100.f + 0.5f)));
    if (!view.rounds)
        mix(u64(view.uses + 1));
    for (const shared_str& upgrade : item.upgardes())
        mix(std::hash<std::string_view>{}(upgrade.c_str()));
    if (CWeapon* weapon = item.cast_weapon())
    {
        mix(weapon->GetAddonsState());
        if (weapon->ScopeAttachable() && weapon->IsScopeAttached() && weapon->GetScopeName().size())
            mix(std::hash<std::string_view>{}(weapon->GetScopeName().c_str()));
    }
    return g_stacks.try_emplace(key, u32(g_stacks.size()) + 1).first->second;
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
    view.portrait = info.IconName();

    view.rank = info.Rank().id();
    view.rank_points = info.Rank().value();
    view.rank_words = words(InventoryUtilities::GetRankAsText(view.rank_points));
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
    g_shared_models.clear();
    g_atlas_replaced = atlas_replaced();

    using Cell = std::array<xr_string, 5>;
    xr_unordered_map<xr_string, Cell> first;
    const CInifile& ini = *pSettings;
    for (const CInifile::Sect* section : ini.sections())
    {
        const shared_str& name = section->Name;
        const pcstr visual = ini.read_if_exists<pcstr>(name, "visual", nullptr);
        if (!visual || !visual[0] || !ini.line_exist(name, "inv_grid_x"))
            continue;
        Cell cell;
        constexpr pcstr keys[] = {"icons_texture", "inv_grid_x", "inv_grid_y", "inv_grid_width", "inv_grid_height"};
        for (u32 i = 0; i < std::size(keys); ++i)
            if (const pcstr value = ini.read_if_exists<pcstr>(name, keys[i], nullptr))
                cell[i] = value;
        xr_string model = model_name(visual);
        if (const auto [it, fresh] = first.try_emplace(model, cell); !fresh && it->second != cell)
            g_shared_models.insert(std::move(model));
    }
}

ui::ItemView item_view(const shared_str& section)
{
    const items_source::SectionLook& look = items_source::look_of(section);
    ui::ItemView view = items_source::of_section(section, look);
    if (look.pictured && (!look.layered || look.chosen))
        view.model = look.model;
    return view;
}

ui::ItemView item_view(CInventoryItem& item)
{
    items_source::SectionLook& look = items_source::look_of(item.m_section_id);
    if (!look.category)
        look.category = u8(inventory_tools::classify(item));

    ui::ItemView view = items_source::of_section(item.m_section_id, look);
    view.id = item.object_id();
    view.category = *look.category;
    view.model = items_source::model_of(item, look);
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

    view.stack = items_source::stack_of(item, view);
    return view;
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
