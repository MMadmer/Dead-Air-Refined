// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/InventoryToolsSource.h"

#include "interface/sources/ItemCompare.h"
#include "interface/sources/Sources.h"

#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/ai_space.h"
#include "base/xrServer_Space.h"
#include "item/ActorBackpack.h"
#include "item/ActorHelmet.h"
#include "item/Artefact.h"
#include "item/CustomOutfit.h"
#include "item/Grenade.h"
#include "item/InventoryBox.h"
#include "item/InventoryOwner.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponBinoculars.h"
#include "item/da_artefact_container.h"
#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/item_kinds.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "player/Actor.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrEngine/xr_object_list.h"
#include "xrInterface/Model/Inventory.h"
#include "xrScriptEngine/script_engine.hpp"

namespace
{
constexpr pcstr tools_cfg = "dead_air_x64_inventory_tools.ltx";
constexpr pcstr sort_section = "inventory_sort";

using section_set = xr_flat_hash_map<shared_str, bool>;

bool g_tools_loaded = false;
section_set g_stackable; // bases of numbered-section stacks
section_set g_addons; // sections some weapon names as its scope, silencer or launcher
xr_flat_hash_map<shared_str, u16> g_family_max;
xr_flat_hash_map<shared_str, EItemCategory> g_eatables;

void add_keys_of(const CInifile& ini, pcstr section, section_set& out)
{
    if (!ini.section_exist(section))
        return;
    for (const auto& item : ini.r_section(section).Data)
        out.emplace(item.first, true);
}

void load_tools()
{
    g_tools_loaded = true;

    // An addon is whatever a weapon section says it is. Scopes kept in another class, as the
    // scopes a script attaches, are found the same way.
    string256 name;
    for (CInifile::Sect* sect : pSettings->sections())
    {
        for (pcstr key : {"scopes", "scope_name", "silencer_name", "grenade_launcher_name"})
        {
            pcstr value = nullptr;
            if (!sect->line_exist(key, &value) || !value || !value[0])
                continue;
            const int count = _GetItemCount(value);
            for (int i = 0; i < count; ++i)
            {
                if (_GetItem(value, i, name)[0])
                    g_addons.emplace(shared_str(name), true);
            }
        }
    }

    string_path path;
    FS.update_path(path, "$game_config$", tools_cfg);
    if (!FS.exist(path))
        return;
    const CInifile ini(path, TRUE);

    // Where the installed game keeps its list of numbered-section stacks. The file and the
    // section are data because both belong to the game's own scripts.
    if (ini.line_exist(sort_section, "stack_source_file") && ini.line_exist(sort_section, "stack_source_section"))
    {
        string_path source;
        FS.update_path(source, "$game_config$", ini.r_string(sort_section, "stack_source_file"));
        if (FS.exist(source))
        {
            const CInifile from_game(source, TRUE);
            add_keys_of(from_game, ini.r_string(sort_section, "stack_source_section"), g_stackable);
        }
    }
    add_keys_of(ini, "inventory_sort_stackable", g_stackable);
}

void ensure_loaded()
{
    if (!g_tools_loaded)
        load_tools();
}

bool in_section_set(const section_set& set, const shared_str& section) { return set.find(section) != set.end(); }

float tools_value(const shared_str& section, pcstr key) { return pSettings->read_if_exists<float>(section, key, 0.0f); }

// "base_2" .. "base_N" as long as they exist without a gap.
u16 family_max(const shared_str& base)
{
    if (const auto it = g_family_max.find(base); it != g_family_max.end())
        return it->second;

    string256 name;
    u16 maximum = 1;
    while (maximum < 999)
    {
        xr_sprintf(name, "%s_%u", base.c_str(), u32(maximum + 1));
        if (!pSettings->section_exist(name))
            break;
        ++maximum;
    }
    g_family_max.emplace(base, maximum);
    return maximum;
}

// The stack a section is part of: "vodka" holds one of the "vodka" stack, "vodka_3" three.
bool family_of(const shared_str& section, shared_str& base, u16& amount, u16& maximum)
{
    if (in_section_set(g_stackable, section))
    {
        base = section;
        amount = 1;
        maximum = family_max(section);
        return true;
    }

    pcstr name = section.c_str();
    pcstr tail = strrchr(name, '_');
    if (!tail || !tail[1])
        return false;
    for (pcstr c = tail + 1; *c; ++c)
    {
        if (!isdigit(u8(*c)))
            return false;
    }

    string256 head;
    const size_t length = size_t(tail - name);
    if (length >= sizeof(head))
        return false;
    std::memcpy(head, name, length);
    head[length] = 0;

    const shared_str candidate(head);
    if (!in_section_set(g_stackable, candidate) || !pSettings->section_exist(candidate.c_str()))
        return false;

    const int count = atoi(tail + 1);
    maximum = family_max(candidate);
    if (count < 1 || count > maximum)
        return false;

    base = candidate;
    amount = u16(count);
    return true;
}

shared_str family_section(const shared_str& base, u32 amount)
{
    if (amount == 1)
        return base;
    string256 name;
    xr_sprintf(name, "%s_%u", base.c_str(), amount);
    return shared_str(name);
}

EItemCategory classify_eatable(const shared_str& section)
{
    if (const auto it = g_eatables.find(section); it != g_eatables.end())
        return it->second;

    const auto result = [&section](EItemCategory category)
    {
        g_eatables.emplace(section, category);
        return category;
    };

    // Heals, stops bleeding, protects, purges a real dose of radiation or dulls hunger the way
    // drugs do: medicine, whatever food value it has on top.
    constexpr pcstr protection[] = { "boost_radiation_protection", "boost_telepat_protection",
        "boost_chemburn_protection", "boost_burn_immunity", "boost_shock_immunity", "boost_radiation_immunity",
        "boost_telepat_immunity", "boost_chemburn_immunity", "boost_strike_immunity", "boost_wound_immunity",
        "boost_explosion_immunity", "boost_fire_wound_immunity" };
    bool medical = tools_value(section, "wounds_heal_perc") > 0.0f ||
        tools_value(section, "boost_health_restore") > 0.0f || tools_value(section, "boost_bleeding_restore") > 0.0f ||
        tools_value(section, "eat_health") >= 0.02f ||
        tools_value(section, "boost_radiation_restore") >= 0.0002f || tools_value(section, "eat_radiation") <= -0.05f ||
        tools_value(section, "eat_satiety") <= -0.03f;
    for (pcstr key : protection)
        medical = medical || tools_value(section, key) > 0.0f;
    if (medical)
        return result(EItemCategory::Medicine);

    if (tools_value(section, "eat_satiety") > 0.0f || tools_value(section, "eat_thirst") > 0.0f)
        return result(EItemCategory::Food);

    // Water and canteens: a sip of health and nothing a medicine does.
    if (tools_value(section, "eat_health") > 0.0f)
        return result(EItemCategory::Food);

    // Alcohol and nothing else a drug would do: a drink.
    constexpr pcstr side_effects[] = { "eat_power", "eat_max_power", "eat_psy", "eat_sleepiness",
        "wounds_heal_perc", "boost_max_weight", "boost_power_restore" };
    bool side = false;
    for (pcstr key : side_effects)
        side = side || !fis_zero(tools_value(section, key));
    if (tools_value(section, "eat_alcohol") > 0.0f && !side)
        return result(EItemCategory::Food);

    constexpr pcstr other_effects[] = { "eat_health", "eat_radiation", "eat_alcohol", "eat_satiety",
        "boost_radiation_restore" };
    for (pcstr key : other_effects)
        side = side || !fis_zero(tools_value(section, key));

    // An eatable with no effect at all is a tool some script does the work of.
    return result(side ? EItemCategory::Medicine : EItemCategory::Misc);
}

struct SStack
{
    xr_vector<CInventoryItem*> items;
    u32 total{};
    u32 maximum{};
};

using stack_map = xr_flat_hash_map<shared_str, SStack>;

void add_to(stack_map& stacks, const shared_str& key, CInventoryItem* item, u32 amount, u32 maximum)
{
    SStack& stack = stacks[key];
    stack.items.push_back(item);
    stack.total += amount;
    stack.maximum = maximum;
}

// Full stacks first, then the remainder, in the order the items were created.
template <typename Apply>
void redistribute(stack_map& stacks, Apply&& apply)
{
    for (auto& [key, stack] : stacks)
    {
        if (stack.items.size() < 2 || !stack.maximum)
            continue;

        std::sort(stack.items.begin(), stack.items.end(),
            [](CInventoryItem* left, CInventoryItem* right) { return left->object_id() < right->object_id(); });

        const u32 full = stack.total / stack.maximum;
        const u32 rest = stack.total % stack.maximum;
        const u32 keep = full + (rest ? 1 : 0);
        for (u32 i = 0; i < stack.items.size(); ++i)
            apply(stack.items[i], i < full ? stack.maximum : (i < keep ? rest : 0));
    }
}
} // namespace

EItemCategory inventory_tools::classify(CInventoryItem& item)
{
    ensure_loaded();

    const shared_str& section = item.object().cNameSect();
    if (smart_cast<CArtefact*>(&item) || da_af_container::is_container(section.c_str()))
        return EItemCategory::Artefacts;

    if (CWeapon* weapon = smart_cast<CWeapon*>(&item))
        return smart_cast<CWeaponBinoculars*>(weapon) ? EItemCategory::Misc : EItemCategory::Weapons;
    if (smart_cast<CWeaponAmmo*>(&item) || smart_cast<CGrenade*>(&item) || smart_cast<CScope*>(&item) ||
        smart_cast<CSilencer*>(&item) || smart_cast<CGrenadeLauncher*>(&item))
    {
        return EItemCategory::Weapons;
    }

    if (smart_cast<CCustomOutfit*>(&item) || smart_cast<CHelmet*>(&item) || smart_cast<CBackpack*>(&item))
        return EItemCategory::Armour;

    if (in_section_set(g_addons, section) || pSettings->line_exist(section.c_str(), "scope_texture"))
        return EItemCategory::Weapons;

    if (item.cast_eatable_item())
        return classify_eatable(section);

    return EItemCategory::Misc;
}

inventory_tools::SSortPlan inventory_tools::consolidate(
    const xr_vector<CInventoryItem*>& items, bool keep_sections, bool merge_ammo)
{
    ensure_loaded();

    SSortPlan plan;
    stack_map ammo_stacks, families, charges;
    for (CInventoryItem* item : items)
    {
        const shared_str& section = item->object().cNameSect();
        if (CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(item))
        {
            if (merge_ammo && ammo->m_boxSize > 1)
                add_to(ammo_stacks, section, item, ammo->m_boxCurr, ammo->m_boxSize);
            continue;
        }

        shared_str base;
        u16 amount, maximum;
        if (family_of(section, base, amount, maximum))
        {
            // Merging a family trades sections, which a trader's lists may not offer.
            if (!keep_sections && maximum > 1)
                add_to(families, base, item, amount, maximum);
            continue;
        }

        CEatableItem* eatable = item->cast_eatable_item();
        if (eatable && item->IsUsingCondition() && eatable->CanDelete() && eatable->GetMaxUses() > 1 &&
            eatable->GetRemainingUses() != u8(-1) && !pSettings->line_exist(section.c_str(), "next_use_item"))
        {
            add_to(charges, section, item, eatable->GetRemainingUses(), eatable->GetMaxUses());
        }
    }

    redistribute(ammo_stacks, [&plan](CInventoryItem* item, u32 target)
    {
        CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(item);
        if (ammo->m_boxCurr != target)
            ammo->SetRounds(u16(target));
        // An emptied box goes, unless its section keeps empty boxes as things of their own.
        if (!target && !ammo->Useful())
            plan.release.push_back(item);
    });

    redistribute(charges, [&plan](CInventoryItem* item, u32 target)
    {
        CEatableItem* eatable = item->cast_eatable_item();
        if (eatable->GetRemainingUses() != target)
        {
            eatable->SetRemainingUses(u8(target));
            eatable->SyncUseCondition();
        }
        if (!target)
            plan.release.push_back(item);
    });

    for (auto& [base, stack] : families)
    {
        if (stack.items.size() < 2)
            continue;

        xr_vector<shared_str> wanted(stack.total / stack.maximum, family_section(base, stack.maximum));
        if (const u32 rest = stack.total % stack.maximum)
            wanted.push_back(family_section(base, rest));

        xr_vector<shared_str> have;
        for (CInventoryItem* item : stack.items)
            have.push_back(item->object().cNameSect());

        const auto by_name = [](const shared_str& left, const shared_str& right) { return xr_strcmp(left, right) < 0; };
        std::sort(wanted.begin(), wanted.end(), by_name);
        std::sort(have.begin(), have.end(), by_name);
        if (wanted == have)
            continue;

        plan.release.insert(plan.release.end(), stack.items.begin(), stack.items.end());
        plan.spawn.insert(plan.spawn.end(), wanted.begin(), wanted.end());
    }

    return plan;
}

bool inventory_tools::split_family(const shared_str& section, shared_str& first, shared_str& second)
{
    ensure_loaded();
    shared_str base;
    u16 amount, maximum;
    if (!family_of(section, base, amount, maximum) || amount < 2)
        return false;
    first = family_section(base, amount - amount / 2);
    second = family_section(base, amount / 2);
    return true;
}

namespace
{
// What the merge or the cut of a moment ago waits for: the old things leave and the new ones come a frame or two later.
struct SToolsWork
{
    bool active{};
    u32 started{};
    u32 quiet_frames{};
    // The second half of what was cut on its way to the other side: its section, the list it comes to and what lay
    // there. It goes nowhere once the window is about somebody else.
    shared_str half;
    u32 session{};
    EInventoryPane half_pane{};
    xr_vector<u16> known;
};
SToolsWork g_tools_work;

CInventoryItem* tools_item(u16 id) { return smart_cast<CInventoryItem*>(Level().Objects.net_Find(id)); }

const ui::List<ui::ItemView>& tools_list(EInventoryPane pane)
{
    return pane == EInventoryPane::Actor ? ui::inventory().bag : ui::inventory().theirs;
}

// Whose inventory the item lies in, when the player may change it: a box or a body he may not take from is left as it
// is.
CGameObject* tools_owner(CInventoryItem& item)
{
    CGameObject* owner = smart_cast<CGameObject*>(item.object().H_Parent());
    if (CInventoryBox* box = smart_cast<CInventoryBox*>(owner))
        return box->can_take() ? owner : nullptr;
    CInventoryOwner* holder = smart_cast<CInventoryOwner*>(owner);
    if (!holder)
        return nullptr;
    const bool searched = owner != Actor() && ui::inventory().mode == mmDeadBodySearch;
    return !searched || holder->deadbody_can_take_status() ? owner : nullptr;
}

void tools_spawn(CGameObject& to, pcstr section, u16 rounds = 0)
{
    u32 vertex = to.ai_location().level_vertex_id();
    if ((!ai().get_level_graph() || !ai().level_graph().valid_vertex_id(vertex)) && Actor())
        vertex = Actor()->ai_location().level_vertex_id();
    CSE_Abstract* abstract = Level().spawn_item(section, to.Position(), vertex, to.ID(), true);
    if (CSE_ALifeItemAmmo* ammo = smart_cast<CSE_ALifeItemAmmo*>(abstract); ammo && rounds)
        ammo->a_elapsed = rounds;
    NET_Packet packet;
    abstract->Spawn_Write(packet, TRUE);
    Level().Send(packet);
    F_entity_Destroy(abstract);
}

void begin_tools_work(const xr_vector<CInventoryItem*>& release)
{
    xr_vector<u16> leaving;
    for (CInventoryItem* item : release)
    {
        leaving.push_back(item->object_id());
        item->object().DestroyObject();
    }
    ui::inventory_tools().leaving = leaving;
    g_tools_work = {};
    g_tools_work.active = true;
    g_tools_work.started = Device.dwTimeContinual;
    ui::inventory_tools().Expire();
    ui::inventory().Expire();
}

pcstr repack_pane(EInventoryPane pane)
{
    if (g_tools_work.active || ui::inventory().mode == mmUpgrade)
        return "";

    // What the pane holds, those its filter hides included; quest items are never touched.
    xr_vector<CInventoryItem*> items;
    CGameObject* owner = nullptr;
    for (const auto& row : tools_list(pane).Rows())
    {
        CInventoryItem* item = tools_item(row.value.id);
        if (!item || item->IsQuestItem())
            continue;
        items.push_back(item);
        if (!owner)
            owner = tools_owner(*item);
    }
    // Nothing to merge: the pane is only laid out in order.
    if (!owner)
        return nullptr;

    // A trader keeps his sections: his trade lists decide what of his stock he shows at all. A living NPC keeps his
    // ammo as it is: with infinite ammo (CObjectHandler) every emptied box that leaves him is replaced by a full one,
    // and a merge would print rounds.
    CInventoryOwner* holder = smart_cast<CInventoryOwner*>(owner);
    const bool living_partner = pane != EInventoryPane::Actor && holder && holder->is_alive();
    const inventory_tools::SSortPlan plan =
        inventory_tools::consolidate(items, pane == EInventoryPane::Trader, !living_partner);

    begin_tools_work(plan.release);
    for (const shared_str& section : plan.spawn)
        tools_spawn(*owner, section.c_str());
    return nullptr;
}

pcstr halve_item(u16 id, bool across)
{
    CInventoryItem* item = tools_item(id);
    const EMenuMode mode = ui::inventory().mode;
    if (!item || item->IsQuestItem() || g_tools_work.active || mode == mmUpgrade)
        return "";
    CGameObject* owner = tools_owner(*item);
    // A trader keeps his goods as they are.
    if (!owner || (owner != Actor() && mode != mmDeadBodySearch))
        return "";

    shared_str half;
    if (CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(item))
    {
        // The odd round stays in the first part.
        if (ammo->m_boxCurr < 2)
            return "";
        const u16 rounds = ammo->m_boxCurr / 2;
        half = ammo->object().cNameSect();
        begin_tools_work({});
        ammo->SetRounds(u16(ammo->m_boxCurr - rounds));
        tools_spawn(*owner, half.c_str(), rounds);
    }
    else
    {
        shared_str rest;
        if (!inventory_tools::split_family(item->object().cNameSect(), rest, half))
            return "";
        begin_tools_work({item});
        tools_spawn(*owner, rest.c_str());
        tools_spawn(*owner, half.c_str());
    }

    if (across)
    {
        g_tools_work.half = half;
        g_tools_work.session = ui::inventory().session;
        g_tools_work.half_pane = owner == Actor() ? EInventoryPane::Actor : EInventoryPane::Loot;
        for (const auto& row : tools_list(g_tools_work.half_pane).Rows())
            g_tools_work.known.push_back(row.value.id);
    }
    return nullptr;
}

// The second half has come: it goes where a double click would send it.
void send_half()
{
    for (const auto& row : tools_list(g_tools_work.half_pane).Rows())
    {
        const ui::ItemView& item = row.value;
        if (item.section != g_tools_work.half || std::ranges::contains(g_tools_work.known, item.id))
            continue;
        const ui::Inventory& inventory = ui::inventory();
        const EDDListType from = g_tools_work.half_pane == EInventoryPane::Actor ? iActorBag : iDeadBodyBag;
        const u16 id = item.id;
        g_tools_work.half = nullptr;
        if (inventory.way(id, from) != iInvalid)
            inventory.send(id, from);
        return;
    }
}

void settle_tools()
{
    if (!g_tools_work.active)
        return;
    if (g_tools_work.half.size() && g_tools_work.session != ui::inventory().session)
        g_tools_work.half = nullptr;
    if (g_tools_work.half.size())
        send_half();

    ui::InventoryTools& tools = ui::inventory_tools();
    const bool gone = std::ranges::none_of(
        tools.leaving.Get(), [](u16 id) { return Level().Objects.net_Find(id) != nullptr; });
    if (gone && !g_tools_work.half.size())
        ++g_tools_work.quiet_frames;

    constexpr u32 settle_frames = 3;
    constexpr u32 give_up_ms = 3000;
    if (g_tools_work.quiet_frames < settle_frames && Device.dwTimeContinual - g_tools_work.started < give_up_ms)
        return;
    g_tools_work = {};
    tools.leaving.Set({});
    tools.settled.Set(tools.settled + 1);
}

pcstr run_tools_script(const shared_str& function, u16 id, pcstr window)
{
    luabind::functor<void> act;
    if (!GEnv.ScriptEngine->functor(function.c_str(), act))
    {
        Msg("! [ui] inventory hotkey: no function [%s]", function.c_str());
        return "";
    }
    CInventoryItem* item = tools_item(id);
    act(item ? item->object().lua_game_object() : nullptr, window);
    return nullptr;
}
} // namespace

void sources::attach_inventory_tools()
{
    ui::InventoryTools& tools = ui::inventory_tools();
    tools.SetSource(settle_tools);
    tools.repack.Set(repack_pane);
    tools.halve.Set(halve_item);
    tools.script.Set(run_tools_script);
    tools.kind.Set([](u16 id)
        {
            CInventoryItem* item = tools_item(id);
            return u8(item ? item_compare::kind_of(*item) : item_compare::EKind::None);
        });
    tools.most.Set(item_compare::max_items);
}

void sources::detach_inventory_tools()
{
    ui::InventoryTools& tools = ui::inventory_tools();
    tools.SetSource({});
    tools.repack.Set({});
    tools.halve.Set({});
    tools.script.Set({});
    tools.kind.Set({});
    tools.most.Set({});
    tools.leaving.Set({});
    g_tools_work = {};
}
