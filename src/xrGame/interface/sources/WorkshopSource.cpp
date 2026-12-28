// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "interface/sources/Sources.h"

#include "interface/GameUI.h"
#include "item/ActorHelmet.h"
#include "item/CustomOutfit.h"
#include "item/InventoryOwner.h"
#include "item/Weapon.h"
#include "item/WeaponRPG7.h"
#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/upgrade_rules.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/character_info.h"
#include "object/script_game_object.h"
#include "player/Actor.h"
#include "xrEngine/StringTable/StringTable.h"
#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"
#include "xrScriptEngine/script_function.hpp"

#include <array>
#include <charconv>

namespace
{
using BenchUpgrade = UpgradeGraph::Upgrade;

// inventory_upgrades.script. The first five are asked for by the game; a mod's own script may lack the last two.
CScriptFunction<bool> s_can_upgrade("inventory_upgrades.can_upgrade_item");
CScriptFunction<bool> s_can_repair("inventory_upgrades.can_repair_item");
CScriptFunction<pcstr> s_ask_repair("inventory_upgrades.question_repair_item");
CScriptFunction<void> s_repaired("inventory_upgrades.effect_repair_item");
CScriptFunction<void> s_upgraded("inventory_upgrades.effect_upgrade_item");
CScriptFunction<pcstr> s_cost("inventory_upgrades.get_upgrade_cost");
CScriptFunction<pcstr> s_missing_tools("inventory_upgrades.missing_tools");
CScriptFunction<pcstr> s_install_note("inventory_upgrades.install_note");

struct WorkshopSession
{
    // What the bench shows depends on; the same again: nothing is asked of the scripts.
    struct Seen
    {
        u16 item{ui::ItemView::NoObject};
        const UpgradeGraph* graph{};
        size_t installed{};
        int condition{};
        u32 faults{};
        u32 money{};
        u32 words{};
        u32 acts{};

        bool operator==(const Seen&) const = default;
    };

    u16 technician{ui::PersonView::Nobody};
    u16 item{ui::ItemView::NoObject};
    bool upgrades{}; // the technician takes it for that
    u32 acts{}; // of the player here
    Seen seen;
};
WorkshopSession s_workshop;

CInventoryOwner* bench_technician()
{
    return smart_cast<CInventoryOwner*>(Level().Objects.net_Find(s_workshop.technician));
}

// What the player has with him, else nothing.
CInventoryItem* bench_item(u16 id)
{
    IGameObject* const object = id == ui::ItemView::NoObject ? nullptr : Level().Objects.net_Find(id);
    return object && Actor() && object->H_Parent() == Actor() ? smart_cast<CInventoryItem*>(object) : nullptr;
}

u32 bench_faults(const CInventoryItem& item)
{
    const auto* const weapon = smart_cast<const CWeapon*>(&item);
    return weapon ? weapon->GetConditionType() : 0;
}

bool bench_needs_repair(const CInventoryItem& item)
{
    // A magazine taken out is no fault.
    if (item.GetCondition() > 0.99f && !(bench_faults(item) & ~u32(eWeaponConditionMagazineRemoved)))
        return false;
    return !smart_cast<const CEatableItem*>(&item) ||
        pSettings->read_if_exists<bool>(item.m_section_id, "allow_repair", false);
}

const UpgradeGraph::Item* bench_tree(const CInventoryItem& item)
{
    const UpgradeGraph::Item* const tree = upgrade_graph()->find_item(item.m_section_id);
    return tree && tree->upgrades.count ? tree : nullptr;
}

shared_str bench_words(const shared_str& id) { return id.empty() ? shared_str() : StringTable().translate(id); }

std::string_view bench_trimmed(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
        text.remove_suffix(1);
    return text;
}

shared_str bench_shared(std::string_view text) { return shared_str(xr_string(text).c_str()); }

// The price as the scripts word it: the last number there.
std::optional<u32> bench_price(const BenchUpgrade& upgrade)
{
    const pcstr words = s_cost.find() ? s_cost(upgrade.section.c_str()) : nullptr;
    if (!words)
        return {};
    const std::string_view text = words;
    const size_t last = text.find_last_of("0123456789");
    if (last == std::string_view::npos)
        return {};
    const size_t before = text.find_last_not_of("0123456789", last);
    const size_t first = before == std::string_view::npos ? 0 : before + 1;
    u32 price{};
    if (std::from_chars(text.data() + first, text.data() + last + 1, price).ec != std::errc())
        return {};
    return price;
}

// Which way of a property of the game is a gain. Those of mods are not known.
s8 bench_gain(const shared_str& property)
{
    static constexpr std::array less{"prop_recoil", "prop_weight", "prop_weightoutfit"};
    static constexpr std::array more{"prop_reliability", "prop_bullet_speed", "prop_rpm", "prop_dispersion",
        "prop_inertion", "prop_ammo_size", "prop_armor", "prop_damage", "prop_durability", "prop_restore_bleeding",
        "prop_restore_health", "prop_power", "prop_tonnage", "prop_electro", "prop_thermo", "prop_radio", "prop_chem",
        "prop_psy", "prop_artefact"};
    const auto is = [&](pcstr id) { return !xr_strcmp(property, id); };
    return s8(std::ranges::any_of(less, is) ? -1 : std::ranges::any_of(more, is) ? 1 : 0);
}

// The scripts word an effect as the name of the property and a number with its unit.
ui::EffectView bench_effect(const UpgradeGraph::Property& property, pcstr words)
{
    ui::EffectView effect;
    effect.property = property.id;
    effect.icon = property.icon;
    effect.color = property.color;
    effect.words = words;

    const shared_str name = bench_words(property.name);
    std::string_view rest = words;
    if (!name.empty() && rest.starts_with(name.c_str()))
        rest.remove_prefix(name.size());
    rest = bench_trimmed(rest);

    const bool sign = !rest.empty() && (rest.front() == '-' || rest.front() == '+');
    std::string_view number = bench_trimmed(rest.substr(sign ? 1 : 0));
    const size_t length = std::min(number.find_first_not_of("0123456789."), number.size());
    if (!length)
    {
        effect.value = bench_shared(rest);
        return effect;
    }
    const float value = float(atof(xr_string(number.substr(0, length)).c_str()));
    const std::string_view unit = bench_trimmed(number.substr(length));
    const bool less = sign && rest.front() == '-';
    if (!fis_zero(value))
        effect.way = less ? -1 : 1;
    effect.good = s8(effect.way * bench_gain(property.id));
    if (unit == "%")
        effect.percent = iFloor(value + .5f);

    string128 text;
    xr_sprintf(text, "%s%g%s%s", less ? "-" : "+", value, unit.empty() ? "" : " ", xr_string(unit).c_str());
    effect.value = text;
    return effect;
}

// What the scripts ask for before the upgrade, without the money: the price shows that.
shared_str bench_prerequisites(const BenchUpgrade& upgrade)
{
    constexpr std::string_view mark = "\\n";
    const shared_str money = StringTable().translate("st_upgr_enough_money");
    const std::string_view text = upgrades::prerequisites(upgrade);
    xr_string left;
    for (size_t from = 0; from <= text.size();)
    {
        const size_t to = std::min(text.find(mark, from), text.size());
        std::string_view line = bench_trimmed(text.substr(from, to - from));
        if (line.starts_with("- "))
            line = bench_trimmed(line.substr(2));
        if (!line.empty() && line != money.c_str())
            left.append(left.empty() ? "" : mark).append(line);
        from = to + mark.size();
    }
    return left.empty() ? shared_str() : shared_str(left.c_str());
}

ui::UpgradeView bench_upgrade(const CInventoryItem& item, const BenchUpgrade& upgrade)
{
    const UpgradeGraph& graph = *upgrade_graph();
    const UpgradeGraph::Group& group = graph.group(upgrade.group);

    ui::UpgradeView view;
    view.id = upgrade.id;
    view.name = bench_words(upgrade.name);
    view.description = bench_words(upgrade.description);
    view.picture = upgrade.icon;
    view.column = upgrade.cell.x;
    view.row = upgrade.cell.y;
    view.group = group.id;
    for (const BenchUpgrade& parent : graph.upgrades(group.parents))
        view.after.push_back(parent.id);

    using upgrades::State;
    const State state = upgrades::state(item, upgrade);
    if (state == State::Unknown)
    {
        view.state = ui::UpgradeState::Unknown;
        view.refusal = StringTable().translate("st_upgr_no_reason");
        return view;
    }

    if (state != State::Installed)
        view.price = bench_price(upgrade);
    view.affordable = !view.price || *view.price <= Actor()->get_money();

    switch (state)
    {
    case State::Installed: view.state = ui::UpgradeState::Installed; break;
    case State::Closed: view.state = ui::UpgradeState::Closed; break;
    case State::Taken: view.state = ui::UpgradeState::Taken; break;
    case State::Refused:
        view.state = ui::UpgradeState::Refused;
        view.refusal = StringTable().translate("st_upgr_cant_do");
        break;
    case State::Quest:
        if (s_missing_tools.find())
            view.kit = s_missing_tools(upgrade.section.c_str());
        view.refusal = bench_prerequisites(upgrade);
        view.state = !view.kit.empty() ? ui::UpgradeState::Tools :
            view.refusal.empty() && !view.affordable ? ui::UpgradeState::Money : ui::UpgradeState::Refused;
        break;
    default: view.state = ui::UpgradeState::Free; break;
    }

    for (const UpgradeGraph::Index index : upgrade.properties)
    {
        if (index == UpgradeGraph::none)
            continue;
        const UpgradeGraph::Property& property = graph.property(index);
        if (const pcstr words = upgrades::description(property, upgrade.section.c_str()); words[0])
            view.effects.push_back(bench_effect(property, words));
    }
    return view;
}

// Whether the large picture is the thing's own: a set of tools stands for the things of many schemes, and says nothing.
bool bench_own_picture(const CInventoryItem& item, const Irect& at)
{
    if (at.rb.x <= 0 || at.rb.y <= 0)
        return false;
    const UpgradeGraph& graph = *upgrade_graph();
    const UpgradeGraph::Item* const own = graph.find_item(item.m_section_id);
    return std::ranges::none_of(graph.items(), [&](const UpgradeGraph::Item& other)
    {
        const auto is = [&](pcstr key, int value)
        { return int(pSettings->read_if_exists<u32>(other.section, key, 0)) == value; };
        return (!own || other.scheme != own->scheme) && is("upgr_icon_x", at.lt.x) && is("upgr_icon_y", at.lt.y) &&
            is("upgr_icon_width", at.rb.x) && is("upgr_icon_height", at.rb.y);
    });
}

ui::BenchView bench_view(const CInventoryItem& item)
{
    ui::BenchView bench;
    bench.item = ui::items().of(s_workshop.item).value_or(ui::ItemView{});
    if (bench.item.id == ui::ItemView::NoObject)
        return bench;

    const bool outfit = smart_cast<const CCustomOutfit*>(&item) != nullptr;
    const bool helmet = smart_cast<const CHelmet*>(&item) != nullptr;
    const bool weapon = smart_cast<const CWeapon*>(&item) != nullptr;
    if (const Irect& at = item.GetUpgrIconRect(); (outfit || helmet || weapon) && bench_own_picture(item, at))
    {
        const bool of_weapons = weapon && !smart_cast<const CWeaponRPG7*>(&item);
        bench.sheet = of_weapons ? "ui" DELIMITER "ui_actor_weapons" : "ui" DELIMITER "ui_actor_armor";
        bench.at.set(at.lt.x, at.lt.y);
        bench.size.set(at.rb.x, at.rb.y); // the right bottom of the rectangle is its size
        bench.span.set(float(at.rb.x), float(at.rb.y));
    }
    else
    {
        // The points were marked on large pictures: so much larger is a thing there than in its icon.
        const float larger = weapon ? 1.17f : helmet ? 1.4f : 1.f;
        bench.span.set(bench.item.size.x * INV_GRID_WIDTH * larger, bench.item.size.y * INV_GRID_HEIGHT * larger);
    }
    if (const UpgradeGraph::Item* const tree = s_workshop.upgrades ? bench_tree(item) : nullptr)
        bench.scheme = tree->scheme;
    if (item.IsUsingCondition())
        bench.condition = iFloor(clampr(item.GetCondition(), 0.f, 1.f) * 100.f + .5f);
    bench.faults = (bench_faults(item) & ~u32(eWeaponConditionMagazineRemoved)) != 0;
    bench.repair = bench_needs_repair(item);
    return bench;
}

void fill_workshop()
{
    ui::Workshop& workshop = ui::workshop();
    const CInventoryItem* const item = bench_item(s_workshop.item);
    if (!item)
        s_workshop.item = ui::ItemView::NoObject;

    WorkshopSession::Seen now;
    now.item = s_workshop.item;
    now.acts = s_workshop.acts;
    if (item)
    {
        now.graph = upgrade_graph().get();
        now.installed = item->upgardes().size();
        now.condition = iFloor(item->GetCondition() * 100.f + .5f);
        now.faults = bench_faults(*item);
        now.money = Actor()->get_money();
        now.words = CStringTable::Revision();
    }
    if (std::exchange(s_workshop.seen, now) == now)
        return;

    if (!item)
    {
        workshop.bench = {};
        workshop.upgrades.Clear();
        workshop.question = std::nullopt;
        return;
    }
    workshop.bench = bench_view(*item);
    xr_vector<ui::UpgradeView> upgrades;
    if (const UpgradeGraph::Item* const tree = s_workshop.upgrades ? bench_tree(*item) : nullptr)
    {
        upgrades.reserve(tree->upgrades.count);
        for (const BenchUpgrade& upgrade : upgrade_graph()->upgrades(tree->upgrades))
            upgrades.push_back(bench_upgrade(*item, upgrade));
    }
    workshop.upgrades.Set(std::move(upgrades));
}

// The player did something here: whatever windows show of his things is asked again.
void workshop_changed()
{
    ++s_workshop.acts;
    ui::workshop().Expire();
    ui::inventory().Expire();
}

pcstr lay_on_bench(u16 id)
{
    if (s_workshop.item == id && id != ui::ItemView::NoObject)
        return nullptr;
    const CInventoryItem* const item = bench_item(id);
    s_workshop.item = item ? id : ui::ItemView::NoObject;
    CInventoryOwner* const owner = bench_technician();
    // The scripts work out his discount here, so they are asked even for a thing without upgrades.
    s_workshop.upgrades = item && owner && s_can_upgrade.find() &&
        s_can_upgrade(item->m_section_id.c_str(), owner->CharacterInfo().Profile().c_str());
    ui::workshop().question = std::nullopt;
    workshop_changed();
    return nullptr;
}

pcstr open_workshop(u16 id)
{
    s_workshop = {.technician = id, .acts = s_workshop.acts};
    ui::Workshop& workshop = ui::workshop();
    workshop.technician = ui::person()(id).value_or(ui::PersonView{});
    workshop.question = std::nullopt;
    if (CInventoryOwner* const owner = bench_technician())
        owner->StartTrading();
    workshop_changed();
    return nullptr;
}

pcstr close_workshop()
{
    if (CInventoryOwner* const owner = bench_technician())
        owner->StopTrading();
    s_workshop = {.acts = s_workshop.acts};
    ui::workshop().question = std::nullopt;
    workshop_changed();
    // What was repaired or installed may give the talk something to say.
    if (CGameUI* const game_ui = CurrentGameUI(); game_ui && game_ui->TalkMenu && game_ui->TalkMenu->IsShown())
        game_ui->TalkMenu->NeedUpdateQuestions();
    return nullptr;
}

pcstr ask_to_install(const shared_str& id)
{
    const CInventoryItem* const item = bench_item(s_workshop.item);
    const BenchUpgrade* const upgrade = item && s_workshop.upgrades ? upgrade_graph()->find(id) : nullptr;
    if (!upgrade)
        return "st_upgr_disable";
    using upgrades::State;
    switch (upgrades::state(*item, *upgrade))
    {
    case State::Free: break;
    case State::Installed: return "st_upgr_installed";
    case State::Closed: return "st_upgr_parents";
    case State::Taken: return "st_upgr_group";
    case State::Quest: return "st_upgr_condlist";
    default: return "st_upgr_cant_do";
    }
    ui::BenchQuestion question{.words = StringTable().translate("st_upgrade_install"), .upgrade = id};
    if (const pcstr note = s_install_note.find() ? s_install_note(upgrade->section.c_str()) : nullptr; note && note[0])
        question.note = StringTable().translate(note);
    ui::workshop().question = question;
    return nullptr;
}

pcstr ask_to_repair()
{
    const CInventoryItem* const item = bench_item(s_workshop.item);
    CInventoryOwner* const owner = bench_technician();
    if (!item || !owner || !bench_needs_repair(*item) || !s_can_repair.find() || !s_ask_repair.find())
        return "st_workshop_no_repair";
    const pcstr section = item->m_section_id.c_str();
    const pcstr profile = owner->CharacterInfo().Profile().c_str();
    const u32 faults = bench_faults(*item);
    const bool can = s_can_repair(section, item->GetCondition(), faults, profile);
    const pcstr words = s_ask_repair(section, item->GetCondition(), faults, can, profile);
    ui::workshop().question = ui::BenchQuestion{.words = words ? words : "", .refusal = !can};
    return nullptr;
}

pcstr answer_question(bool yes)
{
    const std::optional<ui::BenchQuestion> question = ui::workshop().question.Get();
    ui::workshop().question = std::nullopt;
    CInventoryItem* const item = question && yes && !question->refusal ? bench_item(s_workshop.item) : nullptr;
    if (!item)
        return nullptr;

    if (question->upgrade.empty())
    {
        const u16 id = item->object_id();
        const float condition = item->GetCondition();
        const shared_str section = item->m_section_id;
        workshop_changed();
        if (s_repaired.find())
            s_repaired(section.c_str(), condition);
        // The scripts may have left the thing with the technician.
        if (auto* const repaired = smart_cast<CInventoryItem*>(Level().Objects.net_Find(id)))
            repaired->SetCondition(1.f);
    }
    else if (upgrades::install(*item, question->upgrade))
    {
        workshop_changed();
        if (s_upgraded.find())
            s_upgraded(item->object().lua_game_object(), question->upgrade.c_str());
    }
    workshop_changed();
    return nullptr;
}

bool fits_bench(u16 id)
{
    const CInventoryItem* const item = bench_item(id);
    return item && (bench_tree(*item) || bench_needs_repair(*item));
}
} // namespace

void sources::attach_workshop()
{
    s_workshop = {};
    ui::Workshop& workshop = ui::workshop();
    workshop.technician = {};
    workshop.bench = {};
    workshop.upgrades.Clear();
    workshop.question = std::nullopt;
    workshop.SetSource(fill_workshop);
    workshop.open.Set(open_workshop);
    workshop.close.Set(close_workshop);
    workshop.lay.Set(lay_on_bench);
    workshop.install.Set(ask_to_install);
    workshop.repair.Set(ask_to_repair);
    workshop.answer.Set(answer_question);
    workshop.fits.Set(fits_bench);
}

void sources::detach_workshop()
{
    ui::Workshop& workshop = ui::workshop();
    workshop.SetSource({});
    workshop.open.Set({});
    workshop.close.Set({});
    workshop.lay.Set({});
    workshop.install.Set({});
    workshop.repair.Set({});
    workshop.answer.Set({});
    workshop.fits.Set({});
}
