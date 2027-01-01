// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/container_rules.h"

#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/boosters.h"
#include "base/clsid_game.h"
#include "base/item_def.h"
#include "base/xrServer_Space.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCore/xr_ini.h"
#include "xrCore/xr_trims.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <optional>

namespace
{
using item_container::Rules;

constexpr pcstr registry_file = "dead_air_x64_af_container.ltx";
constexpr pcstr registry_section = "artefact_containers";

constexpr pcstr artefact_kind = "artefact", weapon_kind = "weapon", knife_kind = "knife", ammo_kind = "ammo",
                grenade_kind = "grenade", addon_kind = "addon", outfit_kind = "outfit", helmet_kind = "helmet",
                backpack_kind = "backpack", food_kind = "food", medicine_kind = "medicine", detector_kind = "detector",
                container_kind = "container", misc_kind = "misc";
constexpr pcstr kinds[]{artefact_kind, weapon_kind, knife_kind, ammo_kind, grenade_kind, addon_kind, outfit_kind,
    helmet_kind, backpack_kind, food_kind, medicine_kind, detector_kind, container_kind, misc_kind};
// Eatables of either kind: their keys tell which.
constexpr pcstr eatable_class = "eatable";

// Of the classes of the engine and of those the game's scripts register; null for one a mod registers itself.
constexpr pcstr kind_of_class(const CLASS_ID clsid)
{
    using xray::make_clsid;
    switch (clsid)
    {
    case CLSID_ARTEFACT:
    case CLSID_AF_MERCURY_BALL:
    case CLSID_AF_GRAVI:
    case CLSID_AF_BLACKDROPS:
    case CLSID_AF_NEEDLES:
    case CLSID_AF_BAST:
    case CLSID_AF_BLACK_GRAVI:
    case CLSID_AF_DUMMY:
    case CLSID_AF_ZUDA:
    case CLSID_AF_THORN:
    case CLSID_AF_FADED_BALL:
    case CLSID_AF_ELECTRIC_BALL:
    case CLSID_AF_RUSTY_HAIR:
    case CLSID_AF_GALANTINE:
    case CLSID_AF_CTA:
    case make_clsid("SCRPTART"): return artefact_kind;

    case CLSID_OBJECT_W_KNIFE:
    case make_clsid("WP_KNIFE"): return knife_kind;

    case CLSID_OBJECT_W_M134:
    case CLSID_OBJECT_W_FN2000:
    case CLSID_OBJECT_W_AK74:
    case CLSID_OBJECT_W_LR300:
    case CLSID_OBJECT_W_HPSA:
    case CLSID_OBJECT_W_PM:
    case CLSID_OBJECT_W_FORT:
    case CLSID_OBJECT_W_SHOTGUN:
    case CLSID_OBJECT_W_ASHOTGUN:
    case CLSID_OBJECT_W_MAGAZINED:
    case CLSID_OBJECT_W_MAGAZWGL:
    case CLSID_OBJECT_W_SVD:
    case CLSID_OBJECT_W_SVU:
    case CLSID_OBJECT_W_RPG7:
    case CLSID_OBJECT_W_VAL:
    case CLSID_OBJECT_W_VINTOREZ:
    case CLSID_OBJECT_W_WALTHER:
    case CLSID_OBJECT_W_USP45:
    case CLSID_OBJECT_W_GROZA:
    case CLSID_OBJECT_W_BM16:
    case CLSID_OBJECT_W_RG6:
    case make_clsid("WP_AK74 "):
    case make_clsid("WP_ASHTG"):
    case make_clsid("WP_BM16 "):
    case make_clsid("WP_GROZA"):
    case make_clsid("WP_HPSA "):
    case make_clsid("WP_LR300"):
    case make_clsid("WP_MAGAZ"):
    case make_clsid("WP_PM   "):
    case make_clsid("WP_RG6  "):
    case make_clsid("WP_RPG7 "):
    case make_clsid("WP_SHOTG"):
    case make_clsid("WP_SVD  "):
    case make_clsid("WP_SVU  "):
    case make_clsid("WP_USP45"):
    case make_clsid("WP_VAL  "):
    case make_clsid("WP_VINT "):
    case make_clsid("WP_WALTH"): return weapon_kind;

    case CLSID_OBJECT_AMMO:
    case CLSID_OBJECT_A_VOG25:
    case CLSID_OBJECT_A_OG7B:
    case CLSID_OBJECT_A_M209:
    case make_clsid("AMMO_S  "):
    case make_clsid("S_VOG25 "):
    case make_clsid("S_OG7B  "):
    case make_clsid("S_M209  "): return ammo_kind;

    case CLSID_GRENADE_F1:
    case CLSID_GRENADE_RGD5:
    case make_clsid("G_F1_S  "):
    case make_clsid("G_RGD5_S"): return grenade_kind;

    case CLSID_OBJECT_W_SCOPE:
    case CLSID_OBJECT_W_SILENCER:
    case CLSID_OBJECT_W_GLAUNCHER:
    case make_clsid("WP_SCOPE"):
    case make_clsid("WP_SILEN"):
    case make_clsid("WP_GLAUN"): return addon_kind;

    case CLSID_EQUIPMENT_SIMPLE:
    case CLSID_EQUIPMENT_SCIENTIFIC:
    case CLSID_EQUIPMENT_STALKER:
    case CLSID_EQUIPMENT_MILITARY:
    case CLSID_EQUIPMENT_EXO:
    case make_clsid("E_STLK  "): return outfit_kind;

    case CLSID_EQUIPMENT_HELMET:
    case make_clsid("E_HLMET "): return helmet_kind;

    case CLSID_EQUIPMENT_BACKPACK: return backpack_kind;

    case CLSID_IITEM_FOOD:
    case CLSID_IITEM_BOTTLE:
    case CLSID_IITEM_MEDKIT:
    case CLSID_IITEM_BANDAGE:
    case CLSID_IITEM_ANTIRAD:
    case make_clsid("S_FOOD  "): return eatable_class;

    case CLSID_DETECTOR_SIMPLE:
    case CLSID_DETECTOR_VISUAL:
    case CLSID_DETECTOR_ADVANCED:
    case CLSID_DETECTOR_ELITE:
    case CLSID_DETECTOR_SCIENTIFIC:
    case make_clsid("DET_SIMP"):
    case make_clsid("DET_ADVA"):
    case make_clsid("DET_ELIT"):
    case make_clsid("DET_SCIE"): return detector_kind;

    case CLSID_OBJECT_W_BINOCULAR:
    case CLSID_OBJECT_W_STATMGUN:
    case CLSID_DEVICE_PDA:
    case CLSID_DEVICE_TORCH:
    case CLSID_DEVICE_FLARE:
    case CLSID_IITEM_BOLT:
    case CLSID_IITEM_EXPLOSIVE:
    case CLSID_IITEM_DOCUMENT:
    case CLSID_IITEM_ATTACH:
    case make_clsid("WP_BINOC"):
    case make_clsid("WP_PDA3D"):
    case make_clsid("S_PDA   "):
    case make_clsid("S_EXPLO "):
    case make_clsid("TORCH_S "): return misc_kind;
    }
    return nullptr;
}

// Of a class only a mod knows: by what its entity descends from.
pcstr kind_of_entity(const shared_str& section)
{
    CSE_Abstract* entity = F_entity_Create(section.c_str(), true);
    if (!entity)
        return misc_kind;
    pcstr kind = pSettings->line_exist(section.c_str(), "eat_health") ? eatable_class : misc_kind;
    if (smart_cast<CSE_ALifeItemArtefact*>(entity))
        kind = artefact_kind;
    else if (smart_cast<CSE_ALifeItemWeapon*>(entity))
        kind = weapon_kind;
    else if (smart_cast<CSE_ALifeItemAmmo*>(entity))
        kind = ammo_kind;
    else if (smart_cast<CSE_ALifeItemGrenade*>(entity))
        kind = grenade_kind;
    else if (smart_cast<CSE_ALifeItemHelmet*>(entity))
        kind = helmet_kind;
    else if (smart_cast<CSE_ALifeItemCustomOutfit*>(entity))
        kind = outfit_kind;
    else if (smart_cast<CSE_ALifeItemDetector*>(entity))
        kind = detector_kind;
    F_entity_Destroy(entity);
    return kind;
}

// configs\engine\containers.ltx
struct Medicine
{
    float health, boost_radiation, radiation, satiety;

    void Read(const Tuning::Section& in)
    {
        in(health, "health");
        in(boost_radiation, "boost_radiation");
        in(radiation, "radiation");
        in(satiety, "satiety");
    }
};
const Tuning::Table<Medicine> g_medicine{"engine_medicine"};

float value_of(const shared_str& section, const pcstr key)
{
    return pSettings->read_if_exists<float>(section.c_str(), key, 0.f);
}

pcstr kind_of_eatable(const shared_str& section)
{
    const auto above = [&section](const std::initializer_list<pcstr> keys) {
        return std::ranges::any_of(keys, [&section](const pcstr key) { return value_of(section, key) > 0.f; });
    };
    const auto any = [&section](const std::initializer_list<pcstr> keys) {
        return std::ranges::any_of(keys, [&section](const pcstr key) { return !fis_zero(value_of(section, key)); });
    };

    // Heals, stops bleeding, protects, purges a real dose of radiation or dulls hunger the way drugs do: medicine,
    // whatever food value it has on top.
    constexpr auto& boost = ef_boosters_section_names;
    if (above({"wounds_heal_perc", boost[eBoostHpRestore], boost[eBoostBleedingRestore], boost[eBoostRadiationProtection],
            boost[eBoostTelepaticProtection], boost[eBoostChemicalBurnProtection], boost[eBoostBurnImmunity],
            boost[eBoostShockImmunity], boost[eBoostRadiationImmunity], boost[eBoostTelepaticImmunity],
            boost[eBoostChemicalBurnImmunity], boost[eBoostStrikeImmunity], boost[eBoostWoundImmunity],
            boost[eBoostExplImmunity], boost[eBoostFireWoundImmunity]}) ||
        value_of(section, "eat_health") >= g_medicine->health ||
        value_of(section, boost[eBoostRadiationRestore]) >= g_medicine->boost_radiation ||
        value_of(section, "eat_radiation") <= g_medicine->radiation ||
        value_of(section, "eat_satiety") <= g_medicine->satiety)
    {
        return medicine_kind;
    }

    // Water and canteens give a sip of health and do nothing a medicine does.
    if (above({"eat_satiety", "eat_thirst", "eat_health"}))
        return food_kind;

    // Alcohol and nothing else a drug would do: a drink.
    const bool side_effects = any({"eat_power", "eat_max_power", "eat_psy", "eat_sleepiness", "wounds_heal_perc",
        boost[eBoostMaxWeight], boost[eBoostPowerRestore]});
    if (above({"eat_alcohol"}) && !side_effects)
        return food_kind;

    // An eatable with no effect at all is a tool some script does the work of.
    return side_effects ||
            any({"eat_health", "eat_radiation", "eat_alcohol", "eat_satiety", boost[eBoostRadiationRestore]}) ?
        medicine_kind :
        misc_kind;
}

bool is_kind(const shared_str& word)
{
    return std::ranges::any_of(kinds, [&word](const pcstr kind) { return !xr_strcmp(word.c_str(), kind); });
}

using Names = xr_flat_hash_set<shared_str>;

void add_keys(const CInifile& ini, const pcstr section, Names& names)
{
    if (!ini.section_exist(section))
        return;
    for (const auto& line : ini.r_section(section).Data)
        names.insert(line.first);
}

// By scripts, for whatever settings come.
Names& enlisted()
{
    static Names names;
    return names;
}

// What was read of the settings as they are now; other settings make another one.
class Book
{
public:
    explicit Book(const u32 revision) : m_revision(revision), m_listed(enlisted())
    {
        read_registry();
        read_words();
    }

    const Rules* rules_of(const shared_str& section)
    {
        const auto [entry, first] = m_rules.try_emplace(section);
        if (first)
            entry->second = read(section);
        return entry->second ? &*entry->second : nullptr;
    }

    pcstr kind_of(const shared_str& section)
    {
        if (const auto known = m_kinds.find(section); known != m_kinds.end())
            return known->second;
        const pcstr kind = tell_kind(section);
        m_kinds.emplace(section, kind);
        return kind;
    }

    bool fits(const Rules& container, const shared_str& item)
    {
        if (item == container.section || !pSettings->section_exist(item))
            return false;
        const pcstr kind = kind_of(item);
        if (!say(container.holds, item, kind) || say(container.holds_not, item, kind))
            return false;
        if (!container.size.x)
            return true;
        const ItemIcon& icon = item_defs()[item].icon;
        return icon.width <= float(container.size.x) && icon.height <= float(container.size.y);
    }

    // Its item is empty for a section that is no pair.
    struct Pair
    {
        shared_str item, container;
    };
    const Pair& pair_of(const shared_str& section)
    {
        const auto [entry, first] = m_pairs.try_emplace(section);
        if (first)
            entry->second = split(section);
        return entry->second;
    }

    [[nodiscard]] bool is_addon(const shared_str& section) const
    {
        return m_addons.contains(section) || pSettings->line_exist(section.c_str(), "scope_texture");
    }

    [[nodiscard]] bool looked_into() const { return m_looked_into; }
    [[nodiscard]] u32 revision() const { return m_revision; }

private:
    void read_registry()
    {
        string_path path;
        FS.update_path(path, "$game_config$", registry_file);
        if (!FS.exist(path))
            return;
        m_registry = std::make_unique<CInifile>(path);
        add_keys(*m_registry, "artefact_containers_extra", m_listed);
        m_registry->read_if_exists(m_looked_into, registry_section, "quest_visible");

        if (!m_registry->line_exist(registry_section, "source_file"))
            return;
        FS.update_path(path, "$game_config$", m_registry->r_string(registry_section, "source_file"));
        if (!FS.exist(path))
            return;
        const CInifile game(path);
        if (m_registry->line_exist(registry_section, "source_section"))
            add_keys(game, m_registry->r_string(registry_section, "source_section"), m_listed);
        add_keys(game, "not_artefact", m_no_artefacts);
    }

    // An addon is whatever a weapon says it is: scopes kept in another class, as those a script attaches, are found the
    // same way.
    void read_words()
    {
        xr_vector<shared_str> words;
        for (const CInifile::Sect* const section : pSettings->sections())
        {
            for (const pcstr key : {"scopes", "scope_name", "silencer_name", "grenade_launcher_name", "stored_as"})
            {
                if (!pSettings->line_exist(section->Name.c_str(), key))
                    continue;
                _SequenceToList(words, pSettings->r_string(section->Name.c_str(), key));
                (xr_strcmp(key, "stored_as") ? m_addons : m_stored_as).insert(words.begin(), words.end());
            }
        }
    }

    pcstr tell_kind(const shared_str& section)
    {
        if (rules_of(section))
            return container_kind;
        if (!pSettings->line_exist(section.c_str(), "class"))
            return misc_kind;
        pcstr kind = kind_of_class(pSettings->r_clsid(section.c_str(), "class"));
        if (!kind)
            kind = kind_of_entity(section);
        if (kind == artefact_kind && m_no_artefacts.contains(section))
            kind = misc_kind;
        if ((kind == misc_kind || kind == eatable_class) && is_addon(section))
            return addon_kind;
        return kind == eatable_class ? kind_of_eatable(section) : kind;
    }

    // Whether one of the words means the item. A container is meant by its kind and its name alone.
    static bool say(const xr_vector<shared_str>& words, const shared_str& item, const pcstr kind)
    {
        const bool container = kind == container_kind;
        xr_vector<shared_str> own;
        if (!container && pSettings->line_exist(item.c_str(), "stored_as"))
            _SequenceToList(own, pSettings->r_string(item.c_str(), "stored_as"));
        return std::ranges::any_of(words, [&](const shared_str& word) {
            return word == item || !xr_strcmp(word.c_str(), kind) ||
                (!container && (!xr_strcmp(word.c_str(), "all") || std::ranges::find(own, word) != own.end()));
        });
    }

    // The settings that have the key: the item's own first.
    const CInifile* source_of(const shared_str& section, const pcstr key) const
    {
        if (pSettings->line_exist(section.c_str(), key))
            return pSettings;
        return m_registry && m_registry->line_exist(section.c_str(), key) ? m_registry.get() : nullptr;
    }

    xr_vector<shared_str> words_of(const shared_str& section, const pcstr key) const
    {
        xr_vector<shared_str> words;
        if (const CInifile* const ini = source_of(section, key))
            _SequenceToList(words, ini->r_string(section.c_str(), key));
        std::erase_if(words, [&](const shared_str& word) {
            if (word == section)
            {
                Msg("! [%s] %s: a container takes none of its own section", section.c_str(), key);
                return true;
            }
            if (!xr_strcmp(word.c_str(), "all") || is_kind(word) || m_stored_as.contains(word) ||
                pSettings->section_exist(word))
                return false;
            Msg("! [%s] %s: \"%s\" is no kind of items, no item and no word of stored_as", section.c_str(), key,
                word.c_str());
            return true;
        });
        return words;
    }

    std::optional<Rules> read(const shared_str& section) const
    {
        if (!pSettings->section_exist(section))
            return std::nullopt;
        const bool says = source_of(section, "holds") != nullptr;
        if (!says && !m_listed.contains(section))
            return std::nullopt;

        Rules rules;
        rules.section = section;
        rules.holds = says ? words_of(section, "holds") : xr_vector<shared_str>{artefact_kind};
        rules.holds_not = words_of(section, "holds_not");
        rules.worn = !says;
        if (const CInifile* const ini = source_of(section, "holds_worn"))
            rules.worn = ini->r_bool(section.c_str(), "holds_worn");
        if (const CInifile* const ini = source_of(section, "antirad"))
            rules.antirad = ini->r_float(section.c_str(), "antirad");

        if (const CInifile* const ini = source_of(section, "holds_count"))
        {
            if (const s32 count = ini->r_s32(section.c_str(), "holds_count"); count > 0)
                rules.count = u32(count);
            else
                Msg("! [%s] holds_count: %d items cannot lie inside, one can", section.c_str(), count);
        }
        if (const CInifile* const ini = source_of(section, "holds_weight"))
        {
            if (const float weight = ini->r_float(section.c_str(), "holds_weight"); weight > 0.f)
                rules.weight = weight;
            else
                Msg("! [%s] holds_weight: %g kg is no limit, there is none", section.c_str(), weight);
        }
        if (const CInifile* const ini = source_of(section, "holds_size"))
        {
            if (const Ivector2 size = ini->r_ivector2(section.c_str(), "holds_size"); size.x > 0 && size.y > 0)
                rules.size = size;
            else
                Msg("! [%s] holds_size: %d, %d cells are no size, there is no limit", section.c_str(), size.x, size.y);
        }
        if (const CInifile* const ini = source_of(section, "holds_look"))
        {
            const shared_str look = ini->r_string(section.c_str(), "holds_look");
            if (pSettings->section_exist(look))
                rules.look = look;
            else
                Msg("! [%s] holds_look: there is no section [%s]", section.c_str(), look.c_str());
        }

        const auto layer = [&](float& value, const pcstr key) {
            if (const CInifile* const ini = source_of(section, key))
                value = ini->r_float(section.c_str(), key);
        };
        layer(rules.layer.x, "1icon_layer_x");
        layer(rules.layer.y, "1icon_layer_y");
        layer(rules.layer.scale, "1icon_layer_scale");
        return rules;
    }

    Pair split(const shared_str& section)
    {
        // The first cut whose halves are an item and a container: the names of both have underscores themselves.
        for (pcstr cut = strchr(section.c_str(), '_'); cut; cut = strchr(cut + 1, '_'))
        {
            if (cut == section.c_str() || !cut[1] || !pSettings->line_exist(cut + 1, "class"))
                continue;
            const xr_string head(section.c_str(), cut);
            if (!pSettings->line_exist(head.c_str(), "class"))
                continue;
            const Rules* const container = rules_of(cut + 1);
            if (const shared_str item = head.c_str(); container && fits(*container, item))
                return {item, container->section};
        }
        return {};
    }

    const u32 m_revision;
    std::unique_ptr<CInifile> m_registry; // null: the game has none
    Names m_listed; // containers whose sections say nothing of it themselves
    Names m_no_artefacts, m_addons, m_stored_as;
    bool m_looked_into{true};

    // Asking for the rules of one section may ask for those of another.
    xr_node_hash_map<shared_str, std::optional<Rules>> m_rules;
    xr_node_hash_map<shared_str, Pair> m_pairs;
    xr_flat_hash_map<shared_str, pcstr> m_kinds;
};

std::unique_ptr<Book>& read_book()
{
    static std::unique_ptr<Book> read;
    return read;
}

Book& book()
{
    std::unique_ptr<Book>& read = read_book();
    if (const u32 revision = pSettings->revision(); !read || read->revision() != revision)
        read = std::make_unique<Book>(revision);
    return *read;
}
} // namespace

namespace item_container
{
const Rules* rules(const shared_str& section) { return book().rules_of(section); }

void enlist(const shared_str& section)
{
    if (enlisted().insert(section).second)
        read_book().reset();
}

bool fits(const Rules& container, const shared_str& item_section) { return book().fits(container, item_section); }

pcstr kind_of(const shared_str& section) { return book().kind_of(section); }

bool is_addon(const shared_str& section) { return book().is_addon(section); }

bool split_fused(const pcstr section, shared_str& item, shared_str& container)
{
    const auto& pair = book().pair_of(section);
    if (pair.item.empty())
        return false;
    item = pair.item;
    container = pair.container;
    return true;
}

bool looked_into() { return book().looked_into(); }
} // namespace item_container
