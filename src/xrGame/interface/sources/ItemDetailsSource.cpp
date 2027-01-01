// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "Words.h"
#include "interface/sources/Sources.h"

#include "base/hit_immunity.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "base/trade_terms.h"
#include "interface/sources/ItemCompare.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/SourceData.h"
#include "item/ActorBackpack.h"
#include "item/ActorHelmet.h"
#include "item/Artefact.h"
#include "item/CustomOutfit.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/item_container.h"
#include "item/upgrade_rules.h"
#include "object/EntityCondition.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "xrCore/Tuning.h"
#include "xrCore/Text/CodePage.h"
#include "xrLocalization/StringTable.h"
#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrScriptEngine/script_engine.hpp"

#include <algorithm>
#include <bit>
#include <functional>
#include <utility>

namespace item_details
{
namespace
{
using ui::Tone;

struct CardData
{
    std::array<float, 2> worn_from;
    float fouling_told, fouling_heavy;
    xr_vector<shared_str> no_weapons, survives_surge, heading_signs;
    void Read(const Tuning::Section& in)
    {
        in(worn_from, "worn_from");
        in(fouling_told, "fouling_told");
        in(fouling_heavy, "fouling_heavy");
        in(no_weapons, "no_weapons");
        in(survives_surge, "survives_surge");
        in(heading_signs, "heading_signs");
    }
};
const Tuning::Table<CardData> g_card{"engine_item_card"};

struct ComparedData
{
    float equal_within;
    void Read(const Tuning::Section& in) { in(equal_within, "equal_within"); }
};
const Tuning::Table<ComparedData> g_compared_data{"engine_item_compare"};

shared_str told_as(const pcstr id) { return StringTable().translate(id); }

CInventoryItem* thing_of(const u16 id)
{
    if (id == ui::ItemView::NoObject || !g_pGameLevel)
        return nullptr;
    IGameObject* const object = Level().Objects.net_Find(id);
    return object && !object->getDestroy() ? smart_cast<CInventoryItem*>(object) : nullptr;
}

// ---- scales

// By the scripts, which a mod may replace; 0 to 100 of theirs.
float mark_of(const pcstr function, const shared_str& section, const pcstr upgrades)
{
    luabind::functor<float> mark;
    return GEnv.ScriptEngine->functor(function, mark) ? clampr(mark(section.c_str(), upgrades) / 100.f, 0.f, 1.f) : 0.f;
}

constexpr struct
{
    pcstr row, name, function;
} weapon_marks[] = {
    {"reliability", "ui_inv_reliablility", "ui_wpn_params.GetReliability"},
    {"accuracy", "ui_inv_accuracy", "ui_wpn_params.GetAccuracy"},
    {"handling", "ui_inv_handling", "ui_wpn_params.GetHandling"},
    {"damage", "ui_inv_damage", "ui_wpn_params.GetDamage"},
    {"rpm", "ui_inv_rate_of_fire", "ui_wpn_params.GetRPM"},
};

constexpr struct
{
    ALife::EHitType type;
    pcstr row, name;
} guards[] = {
    {ALife::eHitTypeBurn, "burn_immunity", "ui_inv_outfit_burn_protection"},
    {ALife::eHitTypeShock, "shock_immunity", "ui_inv_outfit_shock_protection"},
    {ALife::eHitTypeChemicalBurn, "chemical_burn_immunity", "ui_inv_outfit_chemical_burn_protection"},
    {ALife::eHitTypeRadiation, "radiation_immunity", "ui_inv_outfit_radiation_protection"},
    {ALife::eHitTypeTelepatic, "telepatic_immunity", "ui_inv_outfit_telepatic_protection"},
    {ALife::eHitTypeWound, "wound_immunity", "ui_inv_outfit_wound_protection"},
    {ALife::eHitTypeFireWound, "fire_wound_immunity", "ui_inv_outfit_fire_wound_protection"},
    {ALife::eHitTypeStrike, "strike_immunity", "ui_inv_outfit_strike_protection"},
    {ALife::eHitTypeExplosion, "explosion_immunity", "ui_inv_outfit_explosion_protection"},
};

bool fires(const shared_str& section)
{
    if (!pSettings->line_exist(section, "fire_dispersion_base") || pSettings->read_if_exists<u32>(section, "ammo_mag_size", 1) == 0)
        return false;
    // binoculars and what only looks like a weapon to the engine
    return 0 != xr_strcmp(pSettings->read_if_exists<pcstr>(section, "class", ""), "WP_KNIFE") &&
        !std::ranges::contains(g_card->no_weapons, section);
}

ui::ItemCard::Kind card_kind(CInventoryItem& item)
{
    const shared_str& section = item.object().cNameSect();
    if (item.cast_weapon() && fires(section))
        return ui::ItemCard::Kind::Weapon;
    if (smart_cast<CCustomOutfit*>(&item) || smart_cast<CHelmet*>(&item))
        return ui::ItemCard::Kind::Armour;
    if (smart_cast<CBackpack*>(&item) ||
        (pSettings->line_exist(section, "af_actor_properties") && !item_container::rules(section)))
        return ui::ItemCard::Kind::Worth;
    return ui::ItemCard::Kind::Plain;
}

float share_left(CInventoryItem& item) { return clampr(item.cast_weapon() ? item.GetCondition() : item.GetConditionToShow(), 0.f, 1.f); }

void mark(xr_vector<ui::ItemScale>& scales, const shared_str& section, const pcstr upgrades)
{
    for (const auto& [row, name, function] : weapon_marks)
        scales.push_back({.row = row, .name = told_as(name), .share = mark_of(function, section, upgrades)});
}

Tone wear_tone(const float left)
{
    const auto& [good, warning] = g_card->worn_from;
    return left > good ? Tone::Good : left > warning ? Tone::Warn : Tone::Bad;
}

xr_vector<ui::ItemScale> scales_of(CInventoryItem& item, const ui::ItemCard::Kind kind)
{
    xr_vector<ui::ItemScale> made;
    if (item.IsUsingCondition())
    {
        const float left = share_left(item);
        made.push_back({.row = "condition", .name = told_as("ui_inv_condition"), .share = left, .tone = wear_tone(left)});
    }
    if (kind == ui::ItemCard::Kind::Weapon)
    {
        string2048 upgrades{};
        item.get_upgrades_str(upgrades);
        mark(made, item.object().cNameSect(), upgrades);
    }
    else if (kind == ui::ItemCard::Kind::Armour)
    {
        for (const auto& [type, row, name] : guards)
        {
            if (const std::optional<float> share = item_compare::guard_share(item, type))
                made.push_back({.row = row, .name = told_as(name), .share = clampr(*share, 0.f, 1.f)});
        }
    }
    return made;
}

void measure(xr_vector<ui::ItemScale>& scales, const xr_vector<ui::ItemScale>& against)
{
    for (ui::ItemScale& scale : scales)
    {
        const auto it = std::ranges::find(against, scale.row, &ui::ItemScale::row);
        if (it == against.end())
            continue;
        scale.was = it->share;
        // what the two have in common has the tone of the worse one
        if (scale.tone != Tone::Plain)
            scale.tone = wear_tone(std::min(scale.share, scale.was));
    }
}

// ---- numbers

constexpr struct
{
    ALife::EConditionRestoreType type;
    pcstr row, name;
    bool good; // more of it
} restores[] = {
    {ALife::eHealthRestoreSpeed, "health_restore_speed", "ui_inv_health", true},
    {ALife::eSatietyRestoreSpeed, "satiety_restore_speed", "ui_inv_satiety", true},
    {ALife::ePowerRestoreSpeed, "power_restore_speed", "ui_inv_power", true},
    {ALife::eBleedingRestoreSpeed, "bleeding_restore_speed", "ui_inv_bleeding", true},
    {ALife::eRadiationRestoreSpeed, "radiation_restore_speed", "ui_inv_radiation", false},
};

float restored_by(const CArtefact& artefact, const ALife::EConditionRestoreType type)
{
    switch (type)
    {
    case ALife::eHealthRestoreSpeed: return artefact.GetHealthPower();
    case ALife::eSatietyRestoreSpeed: return artefact.GetSatietyPower();
    case ALife::ePowerRestoreSpeed: return artefact.GetPowerPower();
    case ALife::eBleedingRestoreSpeed: return artefact.GetBleedingPower();
    case ALife::eRadiationRestoreSpeed: return item_container::shielded_radiation(artefact);
    default: return 0.f;
    }
}

Tone tone_of(const float value, const bool more_is_good) { return (value > 0.f) == more_is_good ? Tone::Good : Tone::Bad; }

void tell(xr_vector<ui::ItemFact>& facts, const pcstr row, const pcstr name, const float value, const bool more_is_good)
{
    if (!fis_zero(value))
        facts.push_back({.row = row, .name = told_as(name), .value = value, .tone = tone_of(value, more_is_good)});
}

// What a worn artefact or a backpack does, less as it wears.
xr_vector<ui::ItemFact> worth_of(CInventoryItem& item)
{
    xr_vector<ui::ItemFact> made;
    const shared_str& section = item.object().cNameSect();
    const float left = item.GetCondition();
    if (item.IsUsingCondition())
        made.push_back({.row = "condition", .name = told_as("ui_inv_af_condition"), .value = left});

    const CArtefact* const artefact = item.object().cast_artefact();
    const CBackpack* const backpack = smart_cast<CBackpack*>(&item);
    for (const auto& [type, row, name, good] : restores)
        tell(made, row, name, (artefact ? restored_by(*artefact, type) : pSettings->read_if_exists<float>(section, row, 0.f)) * left, good);

    CHitImmunity immunities;
    const pcstr absorbs = artefact ? nullptr : pSettings->read_if_exists<pcstr>(section, "hit_absorbation_sect", nullptr);
    if (absorbs)
        immunities.LoadImmunities(absorbs, pSettings, false);
    for (const auto& [type, row, name] : guards)
    {
        const float guard = artefact ? artefact->ArtefactHitImmunity(type) : absorbs ? immunities.GetHitImmunity(type) : 0.f;
        tell(made, row, name, guard * left / item_compare::zone_max(type), true);
    }

    const CCustomOutfit* const outfit = smart_cast<CCustomOutfit*>(&item);
    const float carries = artefact ? artefact->AdditionalInventoryWeight() :
        backpack                   ? backpack->m_additional_weight :
        outfit                     ? outfit->m_additional_weight :
                                     pSettings->read_if_exists<float>(section, "additional_inventory_weight", 0.f);
    tell(made, "additional_weight", "ui_inv_weight", carries * left, true);
    return made;
}

// How long the filters of a mask last yet.
xr_vector<ui::ItemFact> filters_of(CInventoryItem& item)
{
    xr_vector<ui::ItemFact> made;
    if (const CHelmet* const helmet = smart_cast<CHelmet*>(&item); helmet && helmet->UseFilters())
        made.push_back({.row = "filters", .name = told_as("st_item_filters"), .left = helmet->GetFiltersElapsed()});
    return made;
}

// What it does to who eats, drinks or injects it: the lines of its section.
xr_vector<ui::ItemFact> effect_of(const shared_str& section)
{
    xr_vector<ui::ItemFact> made;
    const auto line = [&section](const pcstr key) { return pSettings->read_if_exists<float>(section, key, 0.f); };
    for (u32 i = 0; i < eBoostExplImmunity; ++i)
    {
        if (auto fact = sources::boost_fact(EBoostParams(i), line(ef_boosters_section_names[i])))
            made.push_back(std::move(*fact));
    }
    tell(made, "boost_satiety", "ui_inv_satiety", line("eat_satiety"), true);
    tell(made, "boost_bleeding", "ui_inv_bleeding", line("wounds_heal_perc"), true);
    tell(made, "boost_radiation", "ui_inv_radiation", line("eat_radiation"), false);
    // it carries through an emission: there is no number to tell
    if (std::ranges::contains(g_card->survives_surge, section))
        made.push_back({.row = "boost_anabiotic", .name = told_as("ui_inv_survive_surge"), .tone = Tone::Good});
    if (const float time = line("boost_time"); !fis_zero(time) && !made.empty())
        made.push_back({.row = "boost_time", .name = told_as("ui_inv_effect_time"), .value = time});
    return made;
}

// ---- words

// The lines of a text without its colours and the spaces that stood for a margin. The strings write a new line as \n.
xr_vector<xr_string> plain_lines(pcstr text)
{
    xr_vector<xr_string> made(1);
    for (pcstr at = text; *at;)
    {
        if (const pcstr next = ui::skipped_color(at); next != at)
        {
            at = next;
            continue;
        }
        const bool written = at[0] == '\\' && at[1] == 'n';
        if (written || *at == '\n')
            made.emplace_back();
        else if (*at != '\r' && (!strchr(" \t", *at) || (!made.back().empty() && made.back().back() != ' ')))
            made.back() += *at == '\t' ? ' ' : *at;
        at += written ? 2 : 1;
    }
    for (xr_string& line : made)
    {
        while (!line.empty() && line.back() == ' ')
            line.pop_back();
    }
    return made;
}

constexpr char32_t bullet = U'\u2022';

bool capital(const char32_t letter) { return letter < 0x10000 && char32_t(LowerOf(char16_t(letter))) != letter; }

// "Calibre: 5.45" as the middle of a line.
xr_string from_small(const std::string_view line)
{
    size_t rest = 0;
    const char32_t first = NextCharacter(line, rest);
    return capital(first) ? InPage(LowerOf(char16_t(first))).append(line.substr(rest)) : xr_string(line);
}

// SOME CAPITALS: with nothing after them
bool heading(const std::string_view line)
{
    if (line.size() <= 2 || line.back() != ':')
        return false;
    for (size_t at = 0; at + 1 < line.size();)
    {
        const bool leads = at == 0;
        const char32_t c = NextCharacter(line, at);
        if (!capital(c) && (leads || (c != ' ' && c != ',' && c != '-')))
            return false;
    }
    return true;
}

// Where the words of a line of a list begin: behind its bullets.
size_t behind_bullets(const std::string_view line)
{
    size_t words = 0;
    for (size_t at = 0; at < line.size(); words = at)
    {
        if (const char32_t c = NextCharacter(line, at); c != ' ' && c != bullet)
            break;
    }
    return words;
}

// Whether the words are among those a string lists, divided by |.
bool listed(const pcstr id, const std::string_view words)
{
    const shared_str list = StringTable().translate(id);
    for (std::string_view rest = list.c_str(); !rest.empty();)
    {
        const size_t end = rest.find('|');
        if (rest.substr(0, end) == words)
            return true;
        rest = end == rest.npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

// The headings each sign stands for: the string st_item_heads_<sign>.
shared_str sign_for(const std::string_view heading)
{
    for (const shared_str& sign : g_card->heading_signs)
    {
        if (listed(("st_item_heads_" + xr_string(sign.c_str())).c_str(), heading))
            return sign;
    }
    return {};
}

// A list "* of an item" leaves out: such a thing is absent.
bool absent(const xr_string& line)
{
    const size_t space = line.rfind(' ');
    return space != xr_string::npos && listed("st_item_note_absent", std::string_view(line).substr(space + 1));
}

// The words of a description, and its lists under signs in place of headings.
void read_story(const pcstr text, ui::ItemCard& card)
{
    bool in_list = false;
    for (xr_string& line : plain_lines(text))
    {
        if (line.empty())
            continue;
        if (heading(line))
        {
            card.notes.push_back({sign_for(std::string_view(line).substr(0, line.size() - 1)), {}});
            in_list = true;
        }
        else if (const size_t words_at = behind_bullets(line))
        {
            line.erase(0, words_at);
            if (line.empty() || absent(line))
                continue;
            if (!in_list)
                card.notes.emplace_back();
            in_list = true;
            // "Calibre: 5.45" goes on after the first one as "..., calibre: 5.45"
            xr_string& words = card.notes.back().words;
            words += words.empty() ? line : ", " + (line.find(':') != line.npos ? from_small(line) : line);
        }
        else
        {
            if (!card.story.empty())
                card.story += "\\n";
            card.story += line;
            in_list = false;
        }
    }
    std::erase_if(card.notes, [](const ui::ItemNote& note) { return note.words.empty(); });
    for (ui::ItemNote& note : card.notes)
    {
        if (!note.sign)
            note.words = Capitalised(note.words);
    }
}

// The faults of a weapon the way the game writes them, a line each: only those the original tells the player of.
xr_string faults_text(const CWeapon& weapon)
{
    xr_string made;
    for (u32 left = weapon.GetConditionType() & kWeaponDisplayableFaultMask; left; left &= left - 1)
    {
        string64 id;
        xr_sprintf(id, "st_condition_type_%u", std::countr_zero(left) + 1);
        made += StringTable().translate(id).c_str();
    }
    // Fouling before it becomes a fault, so a cleaning is a decision and not a surprise.
    if (const float fouling = weapon.GetFoulingRatio(); fouling >= g_card->fouling_told)
        made += StringTable().translate(fouling >= g_card->fouling_heavy ? "st_da_x64_fouling_heavy" : "st_da_x64_fouling_light").c_str();
    return made;
}

xr_string in_a_row(const pcstr text)
{
    xr_string made;
    for (xr_string& line : plain_lines(text))
    {
        line.erase(0, behind_bullets(line));
        if (!line.empty())
            made += made.empty() ? line : ", " + line;
    }
    return made;
}

// ---- the parts of a card

ui::ItemRounds rounds_of(CWeapon& weapon)
{
    ui::ItemRounds made;
    made.left = weapon.GetAmmoElapsed();
    made.most = weapon.GetAmmoMagSize();
    for (size_t i = 0; i < weapon.m_ammoTypes.size(); ++i)
        made.kinds.push_back({item_view(weapon.m_ammoTypes[i]), made.left > 0 && i == weapon.LoadedAmmoType()});
    return made;
}

xr_vector<ui::EffectView> upgrades_of(const CInventoryItem& item)
{
    xr_vector<ui::EffectView> made;
    if (item.upgardes().empty())
        return made;
    const std::shared_ptr<const UpgradeGraph> graph = upgrade_graph();
    for (const UpgradeGraph::Property& property : graph->properties())
    {
        xr_string sections;
        for (const shared_str& id : item.upgardes())
        {
            const UpgradeGraph::Upgrade* const upgrade = graph->find(id);
            if (!upgrade)
                continue;
            for (const UpgradeGraph::Index index : upgrade->properties)
            {
                if (index != UpgradeGraph::none && &graph->property(index) == &property)
                    sections += (sections.empty() ? "" : ", ") + xr_string(upgrade->section.c_str());
            }
        }
        const pcstr words = sections.empty() ? "" : upgrades::description(property, sections.c_str());
        if (!words[0])
            continue;

        ui::EffectView effect{.property = property.id, .icon = property.icon, .color = property.color, .words = words};
        const shared_str name = StringTable().translate(property.name);
        if (0 == strncmp(words, name.c_str(), name.size()))
        {
            // the scripts pad their numbers for a column
            pcstr value = words + name.size();
            value += strspn(value, " ");
            effect.value = value;
            effect.way = value[0] == '-' ? -1 : value[0] ? 1 : 0;
        }
        const bool grows_worse = std::ranges::contains(sources::g_item_windows->better_low, property.id);
        effect.good = (effect.way < 0) == grows_worse ? 1 : -1;
        made.push_back(std::move(effect));
    }
    return made;
}

void describe(ui::ItemCard& card, const shared_str& description, const CWeapon* weapon)
{
    card.text = description.c_str();
    if (weapon)
    {
        const xr_string faults = faults_text(*weapon);
        card.faults = in_a_row(faults.c_str());
        card.text += StringTable().translate("st_condition_type").c_str();
        card.text += faults.empty() ? StringTable().translate("st_condition_type_0").c_str() : faults.c_str();
    }
    read_story(description.c_str(), card);
}

ui::ItemCard card_now(CInventoryItem& item)
{
    CInventoryItem& told = told_by(item);
    ui::ItemCard card;
    card.item = item_view(item);
    card.kind = card_kind(told);
    card.weight = item.Weight();
    card.scales = scales_of(told, card.kind);
    card.facts = card.kind == ui::ItemCard::Kind::Worth ? worth_of(told) :
        told.cast_eatable_item()                        ? effect_of(told.object().cNameSect()) :
                                                          filters_of(told);
    CWeapon* const weapon = card.kind == ui::ItemCard::Kind::Weapon ? told.cast_weapon() : nullptr;
    if (weapon)
        card.rounds = rounds_of(*weapon);
    card.upgrades = upgrades_of(told);
    describe(card, told.ItemDescription(), weapon);
    return card;
}

std::optional<ui::ItemCard> card_of(const ui::ItemAsk& ask)
{
    CInventoryItem* const item = thing_of(ask.id);
    if (!item)
        return {};

    ui::ItemCard card = card_now(*item);
    if (ask.pristine)
    {
        const xr_vector<ui::ItemScale> now = std::move(card.scales);
        CInventoryItem& told = told_by(*item);
        told.BeginPristineView();
        card = card_now(*item);
        told.EndPristineView();
        measure(card.scales, now);
    }
    else if (CInventoryItem* const other = ask.compare != ask.id ? thing_of(ask.compare) : nullptr;
             other && card_kind(told_by(*other)) == card.kind)
        measure(card.scales, scales_of(told_by(*other), card.kind));

    // As the price beside it: that of the pile for cartridges only.
    const std::span<const u16> pile = ask.pile;
    for (const u16 id : pile.first(smart_cast<const CWeaponAmmo*>(item) ? pile.size() : 0))
    {
        if (const CInventoryItem* const more = id != ask.id ? thing_of(id) : nullptr)
            card.weight += more->Weight();
    }
    return card;
}

std::optional<ui::ItemCard> card_of_kind(const shared_str& section)
{
    if (!pSettings->section_exist(section))
        return {};
    const ItemDef& def = item_defs()[section];
    ui::ItemCard card;
    card.item = item_view(section);
    card.weight = def.weight;
    if (fires(section))
    {
        card.kind = ui::ItemCard::Kind::Weapon;
        mark(card.scales, section, "");
    }
    card.facts = effect_of(section);
    describe(card, def.description(), nullptr);
    return card;
}

u32 state_of(const u16 id)
{
    CInventoryItem* const thing = thing_of(id);
    if (!thing)
        return 0;
    CInventoryItem* const item = &told_by(*thing);
    u32 made = 2166136261u;
    const auto add = [&made](const int part) { made = (made ^ u32(part)) * 16777619u; };
    add(iFloor(item->GetCondition() * 100.f));
    add(iFloor(thing->Weight() * 1000.f + 0.5f));
    add(int(item->upgardes().size()));
    for (const CInventoryItem* const inside : item_container::contents(*thing))
        add(inside->object_id());
    if (const CEatableItem* const eaten = item->cast_eatable_item())
        add(eaten->GetRemainingUses());
    if (const CHelmet* const helmet = smart_cast<CHelmet*>(item); helmet && helmet->UseFilters())
    {
        // No oftener than the words of the card change.
        const int left = helmet->GetFiltersElapsed();
        add(left < 60 ? left : left / 60 * 60);
    }
    if (CWeapon* const weapon = item->cast_weapon())
    {
        add(weapon->GetAmmoElapsed());
        add(weapon->GetAmmoMagSize());
        add(weapon->LoadedAmmoType());
        add(int(weapon->GetConditionType() & kWeaponDisplayableFaultMask));
        add(iFloor(weapon->GetFoulingRatio() * 20.f));
    }
    return made ? made : 1;
}

// ---- side by side

struct SCompared
{
    xr_vector<std::pair<u16, u32 /*state*/>> things;
    bool stale{};
};
SCompared g_compared;

u32 worth_in_money(CInventoryItem& item)
{
    // a trader's price where there is one, the way the card shows it
    if (const std::optional<u32> price = ui::inventory().price(item.object_id()))
        return *price;
    // elsewhere the base price the condition leaves, on the trade's own curve
    const float power = pSettings->read_if_exists<float>("trade", "buy_condition_koeff", 1.0f);
    const float factor = item.GetDrainCondition() ? 1.0f : condition_share(item.GetCondition(), power);
    return u32(float(item.Cost()) * factor);
}

// The rows that count for the purpose and tell the things apart, the weightiest first; then what is left to know of them.
xr_vector<ui::ComparedRow> rows_of(const item_compare::SResult& result, const item_compare::EProfile profile)
{
    xr_vector<std::pair<float, ui::ComparedRow>> found;
    for (size_t r = 0; r < result.rows.size(); ++r)
    {
        const item_compare::SParam& param = *result.rows[r];
        ui::ComparedRow row{param.id, StringTable().translate(param.caption)};
        float best = 0.f;
        for (const item_compare::SCell& cell : result.cells[r])
        {
            row.cells.push_back(cell.known ? ui::ComparedRow::Cell{cell.norm, item_compare::format_value(param, cell.shown).c_str()} :
                                             ui::ComparedRow::Cell{});
            best = std::max(best, cell.known ? cell.norm : 0.f);
        }
        const bool weighed = param.weight[profile] > 0.f || result.weight_sum <= 0.f;
        row.counts = weighed &&
            !std::ranges::all_of(row.cells, [&](const ui::ComparedRow::Cell& cell) { return cell.words == row.cells.front().words; });
        for (ui::ComparedRow::Cell& cell : row.cells)
            cell.best = row.counts && cell.share > best - g_compared_data->equal_within;
        found.emplace_back(row.counts ? param.weight[profile] : -1.f, std::move(row));
    }
    std::ranges::stable_sort(found, std::greater<>{}, &std::pair<float, ui::ComparedRow>::first);
    xr_vector<ui::ComparedRow> made;
    for (auto& [weight, row] : found)
        made.push_back(std::move(row));
    return made;
}

void compare_now()
{
    xr_vector<CInventoryItem*> items;
    for (auto& [id, was] : g_compared.things)
    {
        const u32 state = state_of(id);
        g_compared.stale |= state != was;
        was = state;
        if (state)
            items.push_back(thing_of(id));
    }
    std::erase_if(g_compared.things, [](const auto& thing) { return !thing.second; });
    if (!std::exchange(g_compared.stale, false))
        return;

    ui::Comparison& model = ui::comparison();
    const item_compare::EProfile profile = model.purpose.Get() == ui::ComparePurpose::Sale ? item_compare::Sale : item_compare::Use;
    const item_compare::SResult result = item_compare::evaluate(items, profile, worth_in_money);
    xr_vector<ui::ComparedItem> shown;
    for (size_t i = 0; i < items.size(); ++i)
    {
        const bool scored = result.weight_sum > 0.f;
        shown.push_back({item_view(*items[i]), scored ? result.score[i] / 100.f : -1.f, scored && int(i) == result.winner});
    }
    model.items.Set(std::move(shown));
    model.rows.Set(rows_of(result, profile));
}

pcstr open_comparison(const std::span<const u16> things)
{
    g_compared.things.clear();
    for (const u16 id : things.first(std::min<size_t>(things.size(), item_compare::max_items())))
        g_compared.things.emplace_back(id, 0);
    g_compared.stale = true;
    ui::comparison().Expire();
    return nullptr;
}

pcstr choose_purpose(const ui::ComparePurpose purpose)
{
    ui::comparison().purpose = purpose;
    ui::comparison().Expire();
    g_compared.stale = true;
    return nullptr;
}
} // namespace
} // namespace item_details

std::optional<ui::ItemFact> sources::boost_fact(const EBoostParams type, const float value)
{
    using namespace item_details;

    constexpr pcstr names[eBoostExplImmunity] = {"ui_inv_health", "ui_inv_power", "ui_inv_radiation", "ui_inv_bleeding",
        "ui_inv_outfit_additional_weight", "ui_inv_outfit_radiation_protection", "ui_inv_outfit_telepatic_protection",
        "ui_inv_outfit_chemical_burn_protection", "ui_inv_outfit_burn_immunity", "ui_inv_outfit_shock_immunity",
        "ui_inv_outfit_radiation_immunity", "ui_inv_outfit_telepatic_immunity", "ui_inv_outfit_chemical_burn_immunity"};
    if (type >= std::size(names) || fis_zero(value))
        return std::nullopt;

    const auto share_of = [](const ALife::EHitType hit) { return 1.f / item_compare::zone_max(hit); };
    float scale = 1.f;
    switch (type)
    {
    // radiation taken out of the body
    case eBoostRadiationRestore: scale = -1.f; break;
    case eBoostBurnImmunity: scale = share_of(ALife::eHitTypeBurn); break;
    case eBoostShockImmunity: scale = share_of(ALife::eHitTypeShock); break;
    case eBoostRadiationImmunity:
    case eBoostRadiationProtection: scale = share_of(ALife::eHitTypeRadiation); break;
    case eBoostTelepaticImmunity:
    case eBoostTelepaticProtection: scale = share_of(ALife::eHitTypeTelepatic); break;
    case eBoostChemicalBurnImmunity:
    case eBoostChemicalBurnProtection: scale = share_of(ALife::eHitTypeChemicalBurn); break;
    default: break;
    }
    return ui::ItemFact{.row = ef_boosters_section_names[type], .name = told_as(names[type]), .value = value * scale,
        .tone = tone_of(value * scale, type != eBoostRadiationRestore)};
}

void sources::attach_item_details()
{
    using namespace item_details;

    ui::ItemDetails& details = ui::item_details();
    details.card.Set(card_of);
    details.card_of_section.Set(card_of_kind);
    details.state.Set(state_of);

    item_compare::reset();
    ui::Comparison& comparison = ui::comparison();
    comparison.SetSource(compare_now);
    comparison.open.Set(open_comparison);
    comparison.choose.Set(choose_purpose);
}

void sources::detach_item_details()
{
    ui::ItemDetails& details = ui::item_details();
    details.card.Set({});
    details.card_of_section.Set({});
    details.state.Set({});

    ui::Comparison& comparison = ui::comparison();
    comparison.SetSource({});
    comparison.open.Set({});
    comparison.choose.Set({});
    comparison.items.Clear();
    comparison.rows.Clear();
    item_details::g_compared = {};
}
