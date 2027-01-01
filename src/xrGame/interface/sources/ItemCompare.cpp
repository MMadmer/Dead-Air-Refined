// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/ItemCompare.h"

#include "Include/xrRender/Kinematics.h"
#include "base/alife_space.h"
#include "base/ammo_def.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "interface/sources/InventoryToolsSource.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/SourceData.h"
#include "item/ActorBackpack.h"
#include "item/ActorHelmet.h"
#include "item/Artefact.h"
#include "item/CustomDetector.h"
#include "item/CustomOutfit.h"
#include "item/Grenade.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponBinoculars.h"
#include "item/WeaponKnife.h"
#include "item/eatable_item.h"
#include "item/inventory_item.h"
#include "item/item_container.h"
#include "item/item_kinds.h"
#include "object/GameObject.h"
#include "object/script_game_object.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "xrCore/Tuning.h"
#include "xrCore/Text/CodePage.h"
#include "xrLocalization/StringTable.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrScriptEngine/script_engine.hpp"

#include <bit>

namespace item_compare
{
namespace
{
constexpr pcstr config_file = "dead_air_x64_item_compare.ltx";
constexpr pcstr config_mask = "item_compare_*.ltx";

constexpr pcstr kind_names[] = { "none", "firearm", "melee", "outfit", "helmet", "backpack", "artefact", "ammo",
    "grenade", "addon", "detector", "food", "medicine", "misc" };
static_assert(std::size(kind_names) == size_t(EKind::Count));

struct CompareData
{
    float unlisted_part, unlisted_state, lightest, endurance_share;
    void Read(const Tuning::Section& in)
    {
        in(unlisted_part, "unlisted_part");
        in(unlisted_state, "unlisted_state");
        in(lightest, "lightest", 0.001f);
        in(endurance_share, "endurance_share");
    }
};
const Tuning::Table<CompareData> g_data{"engine_item_compare"};

// What an engine source is when its line in the data says no more than the weights.
struct CompareRows
{
    struct Source
    {
        shared_str id;
        bool higher{true};
        shared_str format;
        float scale{1.f};
    };
    xr_vector<Source> sources;

    void Read(const Tuning::Section& in)
    {
        static constexpr std::array<pcstr, 2> ways{"low", "high"};
        in.each([&](const pcstr id, pcstr) {
            std::array<shared_str, 3> said;
            in(said, id);
            const auto higher = ::sources::enumerator<size_t>(in, id, said[0], ways);
            sources.push_back({id, higher.value_or(1) != 0, said[1], said[2].size() ? float(atof(said[2].c_str())) : 1.f});
        });
    }

    [[nodiscard]] const Source* find(const shared_str& id) const
    {
        const auto source = std::ranges::find(sources, id, &Source::id);
        return source != sources.end() ? &*source : nullptr;
    }
};
const Tuning::Table<CompareRows> g_rows{"engine_item_compare_rows"};

struct CompareDigits
{
    int pct, kg, sec, mps, deg, small_money;
    float small_money_under;
    std::array<float, 3> num_from;
    std::array<int, 4> num;
    void Read(const Tuning::Section& in)
    {
        constexpr int most = 9;
        in(pct, "pct", 0, most);
        in(kg, "kg", 0, most);
        in(sec, "sec", 0, most);
        in(mps, "mps", 0, most);
        in(deg, "deg", 0, most);
        in(small_money, "small_money", 0, most);
        in(small_money_under, "small_money_under");
        in(num_from, "num_from");
        in(num, "num", 0, most);
    }
};
const Tuning::Table<CompareDigits> g_digits{"engine_item_compare_digits"};

constexpr std::pair<pcstr, ALife::EHitType> hit_types[] = { { "burn", ALife::eHitTypeBurn },
    { "shock", ALife::eHitTypeShock }, { "chemical", ALife::eHitTypeChemicalBurn },
    { "radiation", ALife::eHitTypeRadiation }, { "psi", ALife::eHitTypeTelepatic }, { "strike", ALife::eHitTypeStrike },
    { "wound", ALife::eHitTypeWound }, { "explosion", ALife::eHitTypeExplosion },
    { "fire_wound", ALife::eHitTypeFireWound } };

// A fault of a weapon: the part it hits and how bad its state is.
struct SFault
{
    float penalty{};
    u8 state{}; // 0 fouled, 1 worn, 2 broken
};

struct SConfig
{
    bool loaded{};
    u32 max_items{ 8 };
    // [kind][row]
    xr_vector<SParam> params[u32(EKind::Count)];
    SFault faults[32]{};
};

SConfig g_config;

shared_str param_default_format(const shared_str& source)
{
    if (const CompareRows::Source* const known = g_rows->find(source))
        return known->format;
    if (0 == strncmp(source.c_str(), "prot_", 5) || 0 == strncmp(source.c_str(), "imm_", 4))
        return "pct";
    return "num";
}

void apply_defaults(SParam& param)
{
    param.higher = true;
    param.scale = 1.0f;
    param.format = param_default_format(param.source);
    if (const CompareRows::Source* const known = g_rows->find(param.source))
    {
        param.higher = known->higher;
        param.scale = known->scale;
    }
    if (!param.caption.size())
    {
        string128 caption;
        xr_sprintf(caption, "st_cmp_p_%s", param.id.c_str());
        param.caption = caption;
    }
}

// <weight to keep>, <weight to sell> [| <source> | <better: high, low> | <caption> | <format> | <scale>]
void read_param(xr_vector<SParam>& params, pcstr id, pcstr line)
{
    const auto it = std::find_if(params.begin(), params.end(), [id](const SParam& p) { return p.id == id; });
    if (!line || 0 == xr_stricmp(line, "remove"))
    {
        if (it != params.end())
            params.erase(it);
        return;
    }

    SParam param;
    param.id = id;
    param.source = id;
    string256 part;
    const int parts = _GetItemCount(line, '|');
    _GetItem(line, 0, part, '|');
    string64 number;
    param.weight[Use] = float(atof(_GetItem(part, 0, number)));
    param.weight[Sale] = _GetItemCount(part) > 1 ? float(atof(_GetItem(part, 1, number))) : 0.0f;
    if (parts > 1 && _Trim(_GetItem(line, 1, part, '|'))[0])
        param.source = part;
    apply_defaults(param);
    if (parts > 2 && _Trim(_GetItem(line, 2, part, '|'))[0])
        param.higher = 0 != xr_stricmp(part, "low");
    if (parts > 3 && _Trim(_GetItem(line, 3, part, '|'))[0])
        param.caption = part;
    if (parts > 4 && _Trim(_GetItem(line, 4, part, '|'))[0])
        param.format = part;
    if (parts > 5 && _Trim(_GetItem(line, 5, part, '|'))[0])
        param.scale = float(atof(part));

    if (it != params.end())
        *it = param;
    else
        params.push_back(param);
}

void read_config(const CInifile& ini)
{
    if (ini.section_exist("item_compare"))
        g_config.max_items = std::max(2u, ini.read_if_exists<u32>("item_compare", "max_items", g_config.max_items));

    // The rows of a kind: those named by rows= in that order, then the rest of its lines.
    string128 section;
    for (u32 k = 1; k < u32(EKind::Count); ++k)
    {
        xr_sprintf(section, "item_compare_%s", kind_names[k]);
        if (!ini.section_exist(section))
            continue;
        xr_vector<SParam>& params = g_config.params[k];
        xr_vector<shared_str> order;
        if (pcstr rows = ini.read_if_exists<pcstr>(section, "rows", nullptr))
        {
            string128 id;
            for (int i = 0, n = _GetItemCount(rows); i < n; ++i)
                order.emplace_back(_Trim(_GetItem(rows, i, id)));
        }
        for (const auto& [name, value] : ini.r_section(section).Data)
        {
            if (name.size() && name != "rows")
                read_param(params, name.c_str(), value.c_str());
        }
        // the named rows first, in their order; the rest after them as they were
        size_t placed = 0;
        for (const shared_str& id : order)
        {
            const auto it = std::find_if(params.begin() + placed, params.end(), [&id](const SParam& p) { return p.id == id; });
            if (it != params.end())
                std::rotate(params.begin() + placed++, it, it + 1);
        }
    }

    // A weapon's faults: the part's importance times the state's badness.
    if (ini.section_exist("item_compare_faults"))
    {
        for (const auto& [name, value] : ini.r_section("item_compare_faults").Data)
        {
            const int id = atoi(name.c_str());
            if (id < 1 || id > 32 || !value.size())
                continue;
            string64 part, state;
            _Trim(_GetItem(value.c_str(), 0, part));
            _Trim(_GetItem(value.c_str(), 1, state));
            const float importance = ini.read_if_exists<float>("item_compare_parts", part, g_data->unlisted_part);
            const float badness = ini.read_if_exists<float>("item_compare_fault_states", state, g_data->unlisted_state);
            SFault& fault = g_config.faults[id - 1];
            fault.penalty = importance * badness;
            fault.state = 0 == xr_stricmp(state, "fouled") ? 0 : (0 == xr_stricmp(state, "broken") ? 2 : 1);
        }
    }
}

void load()
{
    g_config = {};
    g_config.loaded = true;

    string_path path;
    FS.update_path(path, "$game_config$", config_file);
    if (FS.exist(path))
        read_config(CInifile(path, TRUE));

    FS_FileSet files;
    FS.file_list(files, "$game_config$", FS_ListFiles | FS_RootOnly, config_mask);
    for (const auto& file : files)
    {
        FS.update_path(path, "$game_config$", file.name.c_str());
        read_config(CInifile(path, TRUE));
    }
}

const SConfig& config()
{
    if (!g_config.loaded)
        load();
    return g_config;
}

bool hit_type_of(pcstr name, ALife::EHitType& type)
{
    for (const auto& [id, hit] : hit_types)
    {
        if (0 == xr_strcmp(name, id))
        {
            type = hit;
            return true;
        }
    }
    return false;
}

float restore_of(CInventoryItem& item, ALife::EConditionRestoreType type, bool& known)
{
    known = true;
    const auto pick = [type](float health, float power, float bleeding, float satiety, float radiation)
    {
        switch (type)
        {
        case ALife::eHealthRestoreSpeed: return health;
        case ALife::ePowerRestoreSpeed: return power;
        case ALife::eBleedingRestoreSpeed: return bleeding;
        case ALife::eSatietyRestoreSpeed: return satiety;
        default: return radiation;
        }
    };
    if (CArtefact* af = smart_cast<CArtefact*>(&item))
    {
        return pick(af->GetHealthPower(), af->GetPowerPower(), af->GetBleedingPower(), af->GetSatietyPower(),
                   item_container::shielded_radiation(*af)) * item.GetCondition();
    }
    if (CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&item))
    {
        return pick(outfit->m_fHealthRestoreSpeed, outfit->m_fPowerRestoreSpeed, outfit->m_fBleedingRestoreSpeed,
            outfit->m_fSatietyRestoreSpeed, outfit->m_fRadiationRestoreSpeed);
    }
    if (CHelmet* helmet = smart_cast<CHelmet*>(&item))
    {
        return pick(helmet->m_fHealthRestoreSpeed, helmet->m_fPowerRestoreSpeed, helmet->m_fBleedingRestoreSpeed,
            helmet->m_fSatietyRestoreSpeed, helmet->m_fRadiationRestoreSpeed);
    }
    if (CBackpack* backpack = smart_cast<CBackpack*>(&item))
        return type == ALife::ePowerRestoreSpeed ? backpack->m_fPowerRestoreSpeed : 0.0f;
    known = false;
    return 0.0f;
}

// The value of one parameter of one item; `shown` is what its cell prints.
bool read_value(const SParam& param, CInventoryItem& thing, const price_function& price, float& value, float& shown)
{
    CInventoryItem& item = told_by(thing);
    const shared_str& source = param.source;
    pcstr id = source.c_str();
    CWeapon* weapon = smart_cast<CWeapon*>(&item);
    bool known = true;

    const auto weapon_stats = [weapon]() { return weapon->CompareStats(); };

    if (0 == strncmp(id, "key:", 4))
    {
        value = pSettings->read_if_exists<float>(item.object().cNameSect(), id + 4, 0.0f);
    }
    else if (0 == strncmp(id, "script:", 7))
    {
        luabind::functor<float> function;
        if (!GEnv.ScriptEngine->functor(id + 7, function))
            return false;
        // a function that returns nothing for an item says it has no such value
        try
        {
            value = function(item.object().lua_game_object());
        }
        catch (...)
        {
            return false;
        }
    }
    else if (source == "condition")
        value = item.GetCondition();
    else if (source == "weight")
        value = thing.Weight();
    else if (source == "price")
        value = float(price(thing));
    else if (source == "price_per_kg")
        value = float(price(thing)) / std::max(thing.Weight(), g_data->lightest);
    else if (source == "uses")
    {
        CEatableItem* eatable = item.cast_eatable_item();
        value = eatable && eatable->GetRemainingUses() != u8(-1) ? float(eatable->GetRemainingUses()) : 1.0f;
    }
    else if (weapon && (source == "damage" || source == "damage_heavy" || source == "rpm" || source == "accuracy" ||
                 source == "recoil" || source == "aim_time" || source == "mag_size" || source == "bullet_speed" ||
                 source == "endurance"))
    {
        const CWeapon::SCompareStats stats = weapon_stats();
        if (source == "damage")
            value = stats.damage;
        else if (source == "damage_heavy")
            value = stats.damage_heavy;
        else if (source == "rpm")
            value = stats.rpm;
        else if (source == "accuracy")
            value = stats.dispersion;
        else if (source == "recoil")
            value = stats.recoil;
        else if (source == "aim_time")
            value = stats.aim_time;
        else if (source == "mag_size")
            value = float(stats.magazine);
        else if (source == "bullet_speed")
            value = stats.bullet_speed;
        else
            value = g_data->endurance_share / std::max(stats.wear, 1e-6f);
        known = value > 0.0f || source == "mag_size";
    }
    else if (weapon && source == "handling")
        value = weapon->GetControlInertionFactor();
    else if (weapon && source == "misfire")
        value = weapon->GetConditionMisfireProbability();
    else if (weapon && (source == "fouled" || source == "deformed" || source == "broken"))
    {
        const u8 state = source == "fouled" ? 0 : (source == "deformed" ? 1 : 2);
        const u32 faults = weapon->GetConditionType() & kWeaponDisplayableFaultMask;
        u32 count = 0;
        value = 0.0f;
        for (u32 bits = faults; bits; bits &= bits - 1)
        {
            const SFault& fault = config().faults[std::countr_zero(bits)];
            if (fault.state != state)
                continue;
            value += fault.penalty;
            ++count;
        }
        shown = float(count);
        return true;
    }
    else if (weapon && (source == "addons" || source == "mounts"))
    {
        const bool attached[] = { weapon->IsScopeAttached(), weapon->IsSilencerAttached(), weapon->IsGrenadeLauncherAttached() };
        const ALife::EWeaponAddonStatus status[] = { weapon->get_ScopeStatus(), weapon->get_SilencerStatus(),
            weapon->get_GrenadeLauncherStatus() };
        value = 0.0f;
        for (u32 i = 0; i < 3; ++i)
        {
            if (source == "addons")
                value += attached[i] && status[i] == ALife::eAddonAttachable ? 1.0f : 0.0f;
            else
                value += status[i] != ALife::eAddonDisabled ? 1.0f : 0.0f;
        }
    }
    else if (source == "upgrades")
        value = float(item.upgardes().size());
    else if (weapon && source == "ammo_cost")
    {
        // what a round of the weapon's first ammunition costs
        if (weapon->m_ammoTypes.empty())
            return false;
        const shared_str& ammo = weapon->m_ammoTypes[0];
        value = float(item_defs()[ammo].cost) / std::max<float>(1.0f, def_of<AmmoDef>(ammo).box_size);
    }
    else if (0 == strncmp(id, "prot_", 5) || source == "armor")
    {
        ALife::EHitType type = ALife::eHitTypeFireWound;
        if (source != "armor" && !hit_type_of(id + 5, type))
            return false;
        const std::optional<float> share = guard_share(item, type);
        if (!share)
            return false;
        value = *share;
    }
    else if (0 == strncmp(id, "imm_", 4))
    {
        ALife::EHitType type;
        CArtefact* af = smart_cast<CArtefact*>(&item);
        if (!af || !hit_type_of(id + 4, type))
            return false;
        value = af->ArtefactHitImmunity(type) * item.GetCondition() / zone_max(type);
    }
    else if (source == "artefact_slots")
    {
        CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&item);
        if (!outfit)
            return false;
        value = float(outfit->get_artefact_count());
    }
    else if (source == "carry")
    {
        if (CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&item))
            value = outfit->m_additional_weight;
        else if (CBackpack* backpack = smart_cast<CBackpack*>(&item))
            value = backpack->m_additional_weight;
        else if (CArtefact* af = smart_cast<CArtefact*>(&item))
            value = af->AdditionalInventoryWeight();
        else
            return false;
        value *= item.GetCondition();
    }
    else if (source == "power_loss")
    {
        if (CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&item))
            value = outfit->GetPowerLoss();
        else if (CHelmet* helmet = smart_cast<CHelmet*>(&item))
            value = helmet->m_fPowerLoss;
        else if (CBackpack* backpack = smart_cast<CBackpack*>(&item))
            value = backpack->m_fPowerLoss;
        else
            return false;
    }
    else if (source == "night_vision")
    {
        if (CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&item))
            value = outfit->m_NightVisionSect.size() ? 1.0f : 0.0f;
        else if (CHelmet* helmet = smart_cast<CHelmet*>(&item))
            value = helmet->m_NightVisionSect.size() ? 1.0f : 0.0f;
        else
            return false;
    }
    else if (0 == strncmp(id, "restore_", 8))
    {
        constexpr std::pair<pcstr, ALife::EConditionRestoreType> restores[] = { { "health", ALife::eHealthRestoreSpeed },
            { "power", ALife::ePowerRestoreSpeed }, { "bleeding", ALife::eBleedingRestoreSpeed },
            { "satiety", ALife::eSatietyRestoreSpeed }, { "radiation", ALife::eRadiationRestoreSpeed } };
        const auto it = std::find_if(std::begin(restores), std::end(restores), [id](const auto& r) { return 0 == xr_strcmp(id + 8, r.first); });
        if (it == std::end(restores))
            return false;
        value = restore_of(item, it->second, known);
    }
    else if (source == "rounds" || source == "round_cost")
    {
        CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(&item);
        if (!ammo)
            return false;
        if (source == "rounds")
            value = float(ammo->m_boxCurr);
        else
            value = float(item_defs()[item.object().cNameSect()].cost) / std::max<float>(1.0f, ammo->m_boxSize);
    }
    else
        return false;

    shown = value;
    return known;
}
} // namespace

float zone_max(ALife::EHitType type)
{
    const CActor* actor = Actor();
    const float max = actor ? actor->conditions().GetZoneMaxPower(type) : 1.0f;
    return max > EPS ? max : 1.0f;
}

std::optional<float> guard_share(CInventoryItem& item, ALife::EHitType type)
{
    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&item);
    CHelmet* helmet = smart_cast<CHelmet*>(&item);
    if (!outfit && !helmet)
        return {};
    if (outfit && outfit->GetHitFracType() == SBoneProtections::HitFraction)
        return outfit->GetDefHitTypeProtection(type);
    if (type != ALife::eHitTypeFireWound)
        return (outfit ? outfit->GetDefHitTypeProtection(type) : helmet->GetDefHitTypeProtection(type)) / zone_max(type);

    // the armour class of the chest or the head
    const CActor* actor = Actor();
    IKinematics* skeleton = actor ? smart_cast<IKinematics*>(actor->Visual()) : nullptr;
    const sources::ItemWindows& data = *sources::g_item_windows;
    const u16 bone = skeleton ? skeleton->LL_BoneID(outfit ? data.body_bone : data.head_bone) : BI_NONE;
    if (bone == BI_NONE)
        return {};
    const float armor = (outfit ? outfit->GetBoneArmor(bone) : helmet->GetBoneArmor(bone)) * item.GetCondition();
    const float most = actor->conditions().GetMaxFireWoundProtection();
    return most > EPS ? armor / most : armor;
}

EKind kind_of(CInventoryItem& thing)
{
    CInventoryItem& item = told_by(thing);
    if (CWeapon* weapon = smart_cast<CWeapon*>(&item))
    {
        if (smart_cast<CWeaponKnife*>(weapon))
            return EKind::Melee;
        return smart_cast<CWeaponBinoculars*>(weapon) ? EKind::Detector : EKind::Firearm;
    }
    if (smart_cast<CCustomOutfit*>(&item))
        return EKind::Outfit;
    if (smart_cast<CHelmet*>(&item))
        return EKind::Helmet;
    if (smart_cast<CBackpack*>(&item))
        return EKind::Backpack;
    if (item_container::rules(item.m_section_id))
        return EKind::Misc;
    if (smart_cast<CArtefact*>(&item))
        return EKind::Artefact;
    if (smart_cast<CWeaponAmmo*>(&item))
        return EKind::Ammo;
    if (smart_cast<CGrenade*>(&item))
        return EKind::Grenade;
    if (smart_cast<CScope*>(&item) || smart_cast<CSilencer*>(&item) || smart_cast<CGrenadeLauncher*>(&item))
        return EKind::Addon;
    if (smart_cast<CCustomDetector*>(&item))
        return EKind::Detector;
    switch (inventory_tools::classify(item))
    {
    case EItemCategory::Food: return EKind::Food;
    case EItemCategory::Medicine: return EKind::Medicine;
    case EItemCategory::Weapons: return EKind::Addon; // an addon of a class of a script's own
    default: return EKind::Misc;
    }
}

u32 max_items() { return config().max_items; }

void reset() { g_config.loaded = false; }

SResult evaluate(const xr_vector<CInventoryItem*>& items, EProfile profile, const price_function& price)
{
    SResult result;
    if (items.empty())
        return result;
    result.kind = kind_of(*items.front());

    const size_t n = items.size();
    for (const SParam& param : config().params[u32(result.kind)])
    {
        xr_vector<SCell> row(n);
        bool any = false, nonzero = false;
        for (size_t i = 0; i < n; ++i)
        {
            SCell& cell = row[i];
            cell.known = read_value(param, *items[i], price, cell.value, cell.shown) && std::isfinite(cell.value);
            any |= cell.known;
            nonzero |= cell.known && !fis_zero(cell.value, 1e-7f);
        }
        // a row nobody has says nothing
        if (!any || !nonzero)
            continue;

        // Each value against the best of the row, on the scale of the biggest magnitude: a ratio
        // for positive values, still sound for the signed ones (an artefact's radiation).
        float lo = flt_max, hi = -flt_max;
        for (const SCell& cell : row)
        {
            if (cell.known)
            {
                lo = std::min(lo, cell.value);
                hi = std::max(hi, cell.value);
            }
        }
        const float best = param.higher ? hi : lo;
        const float ref = std::max(std::abs(hi), std::abs(lo));
        for (SCell& cell : row)
            cell.norm = !cell.known ? 0.0f : (ref < 1e-9f ? 1.0f : clampr(1.0f - std::abs(best - cell.value) / ref, 0.0f, 1.0f));

        result.rows.push_back(&param);
        result.cells.push_back(std::move(row));
    }

    result.score.assign(n, 0.0f);
    for (size_t r = 0; r < result.rows.size(); ++r)
    {
        const float weight = result.rows[r]->weight[profile];
        if (weight <= 0.0f)
            continue;
        result.weight_sum += weight;
        for (size_t i = 0; i < n; ++i)
            result.score[i] += weight * result.cells[r][i].norm;
    }
    if (result.weight_sum > 0.0f)
    {
        for (float& score : result.score)
            score = score * 100.0f / result.weight_sum;
        result.winner = int(std::max_element(result.score.begin(), result.score.end()) - result.score.begin());
    }
    return result;
}

xr_string format_value(const SParam& param, float shown)
{
    const float v = shown * param.scale;
    const auto told = [v](int decimals, pcstr unit) { return ui::decimal(v, decimals) + " " + StringTable().translate(unit).c_str(); };
    const shared_str& f = param.format;
    if (f == "int" || f == "faults")
        return ui::decimal(v, 0);
    if (f == "pct")
        return ui::decimal(v * 100.0f, g_digits->pct) + "%";
    if (f == "kg")
        return told(g_digits->kg, "st_cmp_unit_kg");
    if (f == "money")
        return ui::decimal(v, v < g_digits->small_money_under ? g_digits->small_money : 0) + " " + StringTable().GetCurrency().c_str();
    if (f == "sec")
        return told(g_digits->sec, "st_cmp_unit_sec");
    if (f == "mps")
        return told(g_digits->mps, "st_cmp_unit_mps");
    if (f == "deg")
        return ui::decimal(rad2deg(v), g_digits->deg) + InPage(U'\u00B0');
    if (f == "yes")
        return StringTable().translate(v > 0.5f ? "st_cmp_yes" : "st_cmp_no").c_str();
    // as many decimals as the size needs
    size_t digits = 0;
    while (digits < g_digits->num_from.size() && !(std::abs(v) >= g_digits->num_from[digits]))
        ++digits;
    return ui::decimal(v, g_digits->num[digits]);
}
} // namespace item_compare
