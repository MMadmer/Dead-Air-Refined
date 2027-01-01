// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Definitions.h"

#include "xrCore/Tuning.h"
#include "xrCore/xr_ini.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <iterator>
#include <limits>
#include <set>

namespace effects::classic
{
namespace
{
constexpr u16 file_version = 1, sprite_version = 1, group_version = 3;

// What a line a preset of a simulated fire does not have stands for, and what it may say (configs\engine\simulated_fires.ltx).
struct PresetNumber
{
    float otherwise = 0, least = -std::numeric_limits<float>::infinity(), most = std::numeric_limits<float>::infinity();
};
struct Unsaid
{
    std::map<std::string, PresetNumber, std::less<>> numbers;

    void Read(const Tuning::Section& in)
    {
        for (const pcstr key : {"radius", "fluid_base", "fluid_bed", "fluid_radius", "fluid_cell", "fluid_ignition", "fluid_burn", "fluid_t_per_burn",
            "fluid_smoke_per_burn", "fluid_expansion", "fluid_cooling", "fluid_fuel", "fluid_couple", "fluid_inject",
            "fluid_buoyancy", "fluid_smoke_lift", "fluid_vorticity", "fluid_smoke_fade", "fluid_douse", "fluid_smoulder",
            "fluid_smoulder_soot", "fluid_wind_relax", "fluid_flame", "fluid_emission", "fluid_emission_pow", "fluid_core_t",
            "fluid_ceiling", "fluid_ember", "fluid_absorb", "fluid_absorb_hot", "fluid_albedo", "fluid_smoke_gain",
            "fluid_edge_fade", "fluid_detail", "fluid_detail_size", "fluid_detail_rise", "blast_radius", "blast_lift",
            "blast_duration", "blast_fade", "blast_cell", "blast_inject", "blast_speed", "blast_pilot", "blast_ring",
            "blast_dust", "blast_divergence", "blast_divergence_tau", "blast_divergence_neg", "blast_divergence_neg_tau",
            "blast_wind_floor"})
        {
            xr_vector<float> told;
            in(told, key);
            PresetNumber& number = numbers[key];
            float* const into[]{&number.otherwise, &number.least, &number.most};
            for (size_t i = 0; i < std::min(told.size(), std::size(into)); ++i)
                *into[i] = told[i];
            number.most = std::max(number.least, number.most);
        }
    }
};
const Tuning::Table<Unsaid> g_unsaid{"engine_simulated_fires"};

struct BlastStay
{
    float stays; // seconds in the group of an explosion

    void Read(const Tuning::Section& in) { in(stays, "stays"); }
};
const Tuning::Table<BlastStay> g_blast_stay{"engine_simulated_blast"};

namespace chunk
{
constexpr u32 version = 1, sprites = 3, groups = 4;
}
namespace sprite_chunk
{
constexpr u32 version = 1, name = 2, most = 3, actions = 4, flags = 5, frame = 6, look = 7, limit = 8, collision = 0x21, scale = 0x22, still = 0x25;
}
namespace group_chunk
{
constexpr u32 version = 1, name = 2, items = 4, limit = 5;
}

std::string text_of(IReader& file)
{
    xr_string text;
    file.r_stringZ(text);
    return text.c_str();
}

std::string lower(const std::string_view text)
{
    std::string made(text);
    std::ranges::transform(made, made.begin(), [](const unsigned char c) { return char(std::tolower(c)); });
    return made;
}

template <typename Made, typename Load>
bool each_of(IReader& file, const u32 id, Load&& load)
{
    IReader* const all = file.open_chunk(id);
    if (!all)
        return true;
    bool good = true;
    for (u32 number = 0; good; ++number)
    {
        IReader* const one = all->open_chunk(number);
        if (!one)
            break;
        good = load(*one);
        one->close();
    }
    all->close();
    return good;
}

bool load_sprite_chunk(IReader& file, Sprite& made)
{
    if (!file.find_chunk(sprite_chunk::version) || file.r_u16() != sprite_version || !file.find_chunk(sprite_chunk::name))
        return false;
    made.name = text_of(file);
    if (!file.find_chunk(sprite_chunk::most))
        return false;
    made.most = file.r_u32();
    if (const size_t size = file.find_chunk(sprite_chunk::actions))
    {
        const auto* const bytes = static_cast<const std::byte*>(file.pointer());
        made.actions.assign(bytes, bytes + size);
    }
    if (file.find_chunk(sprite_chunk::flags))
        made.flags = file.r_u32();
    if (made.has(Sprite::drawn) && file.find_chunk(sprite_chunk::look))
    {
        made.shader = text_of(file);
        made.texture = text_of(file);
    }
    if (made.has(Sprite::framed) && file.find_chunk(sprite_chunk::frame))
    {
        made.frame_size.x = file.r_float();
        made.frame_size.y = file.r_float();
        file.advance(sizeof(Fvector2));
        made.frame_columns = file.r_s32();
        made.frame_count = file.r_s32();
        made.frame_speed = file.r_float();
    }
    if (made.has(Sprite::time_limit) && file.find_chunk(sprite_chunk::limit))
        made.limit = file.r_float();
    if (made.has(Sprite::collides) && file.find_chunk(sprite_chunk::collision))
    {
        made.keeps = file.r_float();
        made.returns = file.r_float();
        made.least2 = file.r_float();
    }
    if (made.has(Sprite::velocity_scale) && file.find_chunk(sprite_chunk::scale))
        file.r_fvector3(made.scale);
    if (made.has(Sprite::along_path) && file.find_chunk(sprite_chunk::still))
        file.r_fvector3(made.still);
    return true;
}

bool load_group_chunk(IReader& file, Group& made)
{
    if (!file.find_chunk(group_chunk::version) || file.r_u16() != group_version || !file.find_chunk(group_chunk::name))
        return false;
    made.name = text_of(file);
    if (file.find_chunk(group_chunk::limit))
        made.limit = file.r_float();
    const bool given = made.limit > 0;
    if (!file.find_chunk(group_chunk::items))
        return true;
    made.items.resize(file.fits(file.r_u32(), 4 * sizeof(char) + 3 * sizeof(u32)));
    for (Group::Item& item : made.items)
    {
        item.effect = text_of(file);
        item.along_with = text_of(file);
        item.at_birth = text_of(file);
        item.at_death = text_of(file);
        item.from = file.r_float();
        item.till = file.r_float();
        item.flags = file.r_u32();
        if (!given)
            made.limit = std::max(made.limit, item.till);
    }
    return true;
}

// [actions] of a loose file: `size`, then the bytes of the action list in hex, split over data_0000, data_0001, ...
bool load_actions(const CInifile& file, std::vector<std::byte>& made, std::string& why)
{
    constexpr pcstr section = "actions";
    const pcstr size_text = file.line_exist(section, "size") ? file.r_string(section, "size") : nullptr;
    char* end = nullptr;
    const unsigned long long size = size_text ? strtoull(size_text, &end, 10) : 0;
    if (!size_text || !*size_text || *end || !isdigit(u8(*size_text)) || size > 16 * 1024 * 1024)
    {
        why = "[actions] has no size that is a byte count";
        return false;
    }
    const auto digit = [](const char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    const auto line_of = [&](const u32 number) {
        const std::string key = std::format("data_{:04}", number);
        return file.line_exist(section, key.c_str()) ? file.r_string(section, key.c_str()) : nullptr;
    };
    u32 line = 0;
    for (; made.size() < size; ++line)
    {
        const pcstr hex = line_of(line);
        if (!hex || !*hex)
        {
            why = std::format("[actions] ends before data_{:04}: {} of its {} bytes", line, made.size(), size);
            return false;
        }
        for (pcstr c = hex; *c; c += 2)
        {
            const int high = digit(c[0]), low = c[1] ? digit(c[1]) : -1;
            if (high < 0 || low < 0)
            {
                why = std::format("[actions] data_{:04} is no even run of hex digits", line);
                return false;
            }
            made.push_back(std::byte(high << 4 | low));
        }
    }
    if (made.size() != size || line_of(line))
    {
        why = std::format("[actions] holds more than its size of {} bytes", size);
        return false;
    }
    return true;
}
} // namespace

bool Definitions::load(IReader& file)
{
    if (!file.find_chunk(chunk::version) || file.r_u16() != file_version)
        return false;
    const auto into = [&](auto& all, auto&& load_one) {
        return [&all, load_one](IReader& one) {
            typename std::remove_reference_t<decltype(all)>::mapped_type made;
            if (!load_one(one, made))
                return false;
            std::string name = made.name;
            all.insert_or_assign(std::move(name), std::move(made));
            return true;
        };
    };
    return each_of<Sprite>(file, chunk::sprites, into(m_sprites, load_sprite_chunk)) &&
        each_of<Group>(file, chunk::groups, into(m_groups, load_group_chunk));
}

void Definitions::add(Sprite sprite)
{
    std::string name = sprite.name;
    m_sprites.insert_or_assign(std::move(name), std::move(sprite));
}

// A key that nothing follows, as the editor of particles writes a child that is not there, is an empty text.
static std::string text_of(const CInifile& file, const pcstr section, const pcstr key)
{
    const pcstr text = file.r_string(section, key);
    return text ? text : "";
}

bool Definitions::load_sprite(std::string name, const CInifile& file, std::string& why)
{
    Sprite made;
    made.name = name;
    made.most = file.r_u32("_effect", "max_particles");
    made.flags = file.r_u32("_effect", "flags");
    if (made.has(Sprite::drawn))
    {
        made.shader = text_of(file, "sprite", "shader");
        made.texture = text_of(file, "sprite", "texture");
    }
    if (made.has(Sprite::framed))
    {
        made.frame_size = file.r_fvector2("frame", "tex_size");
        made.frame_columns = file.r_s32("frame", "dim_x");
        made.frame_count = file.r_s32("frame", "frame_count");
        made.frame_speed = file.r_float("frame", "speed");
    }
    if (made.has(Sprite::time_limit))
        made.limit = file.r_float("timelimit", "value");
    if (made.has(Sprite::collides))
    {
        made.keeps = file.r_float("collision", "one_minus_friction");
        made.returns = file.r_float("collision", "collide_resilence");
        made.least2 = file.r_float("collision", "collide_sqr_cutoff");
    }
    if (made.has(Sprite::velocity_scale))
        made.scale = file.r_fvector3("velocity_scale", "value");
    if (made.has(Sprite::along_path))
        made.still = file.r_fvector3("align_to_path", "default_rotation");
    if (file.section_exist("actions") && !load_actions(file, made.actions, why))
        return false;
    m_sprites.insert_or_assign(std::move(name), std::move(made));
    return true;
}

bool Definitions::load_group(std::string name, const CInifile& file, std::string&)
{
    Group made;
    made.name = name;
    for (u32 i = 0, count = file.r_u32("_group", "effects_count"); i < count; ++i)
    {
        const std::string section = std::format("effect_{:04}", i);
        const pcstr s = section.c_str();
        made.items.push_back({text_of(file, s, "effect_name"), text_of(file, s, "on_play_child"), text_of(file, s, "on_birth_child"),
            text_of(file, s, "on_death_child"), file.r_float(s, "time0"), file.r_float(s, "time1"), file.r_u32(s, "flags")});
    }
    made.limit = file.r_float("_group", "timelimit");
    m_groups.insert_or_assign(std::move(name), std::move(made));
    return true;
}

float Fluid::number(const std::string_view key) const
{
    const auto known = g_unsaid->numbers.find(key);
    R_ASSERT2(known != g_unsaid->numbers.end(), std::string(key).c_str());
    const auto said = numbers.find(key);
    return std::clamp(said == numbers.end() ? known->second.otherwise : said->second, known->second.least, known->second.most);
}

// An exact name wins, otherwise the longest part of a name that is found in it decides, and nobody else takes any wind.
void Definitions::resolve_wind(const CInifile& rules)
{
    std::vector<std::pair<std::string, float>> table;
    if (rules.section_exist("particle_wind"))
        for (const auto& item : rules.r_section("particle_wind").Data)
            if (item.first.size() && item.second.size())
                table.emplace_back(lower(item.first.c_str()), std::clamp(float(atof(item.second.c_str())), 0.f, 1.f));
    std::ranges::stable_sort(table, std::greater(), [](const auto& rule) { return rule.first.size(); });

    u32 windy = 0;
    for (auto& [name, sprite] : m_sprites)
    {
        const std::string low = lower(name);
        auto found = std::ranges::find(table, low, [](const auto& rule) { return std::string_view(rule.first); });
        if (found == table.end())
            found = std::ranges::find_if(table, [&](const auto& rule) { return low.contains(rule.first); });
        sprite.wind = found == table.end() ? 0.f : found->second;
        windy += sprite.wind > 0;
    }
    Msg("* [wind] particle wind: %zu rule(s), %u of %zu effect(s) drift", table.size(), windy, m_sprites.size());
}

void Definitions::resolve_fluids(const CInifile& rules)
{
    const auto fluid_named = [&](const pcstr preset) {
        const std::string own = std::format("shader_volume_{}", preset), fire = std::format("shader_fire_{}", preset),
                          blast = std::format("shader_blast_{}", preset);
        const bool is_blast = rules.section_exist(blast.c_str());
        const pcstr section = is_blast ? blast.c_str() : rules.section_exist(own.c_str()) ? own.c_str() : fire.c_str();
        if (!rules.section_exist(section))
            return;
        Fluid made;
        made.blast = is_blast;
        for (const auto& item : rules.r_section(section).Data)
            if (item.first.size() && item.second.size())
                made.numbers[item.first.c_str()] = rules.r_float(section, item.first.c_str());
        m_fluids.insert_or_assign(preset, std::move(made));
    };
    u32 mapped = 0, groups = 0;
    // [shader_volume] names the sprites that a volume takes the place of beside the shared table's: the flame and the smoke of
    // the groups a camp fire is lit and put out with.
    for (const pcstr table : {"shader_fire", "shader_blast", "shader_volume"})
    {
        if (!rules.section_exist(table))
            continue;
        for (const auto& item : rules.r_section(table).Data)
        {
            if (!item.first.size() || !item.second.size())
                continue;
            const auto found = m_sprites.find(std::string_view(item.first.c_str()));
            if (found == m_sprites.end())
            {
                Msg("! [fire] %s names an effect that is not in particles.xr: [%s]", table, item.first.c_str());
                continue;
            }
            found->second.fluid = item.second.c_str();
            fluid_named(item.second.c_str());
            ++mapped;
        }
    }
    if (rules.section_exist("hot_air"))
        for (const auto& item : rules.r_section("hot_air").Data)
        {
            if (const auto found = m_sprites.find(std::string_view(item.first.c_str())); found != m_sprites.end())
                found->second.bends = std::clamp(rules.r_float("hot_air", item.first.c_str()), 0.f, 1.f);
            else
                Msg("! [fire] hot_air names an effect that is not in particles.xr: [%s]", item.first.c_str());
        }
    // An explosion is a group, not one of the sprites in it: the same sprite is played on its own elsewhere in the world. The
    // group gets one more effect, and the sprites it makes needless are silent inside of that group alone.
    if (rules.section_exist("shader_blast_group"))
        for (const auto& item : rules.r_section("shader_blast_group").Data)
        {
            if (!item.first.size() || !item.second.size())
                continue;
            const auto found = m_groups.find(std::string_view(item.first.c_str()));
            if (found == m_groups.end())
            {
                Msg("! [fire] shader_blast_group names a group that is not in particles.xr: [%s]", item.first.c_str());
                continue;
            }
            const std::string name = std::format("da_blast\\{}", item.second.c_str());
            Sprite& blast = m_sprites[name];
            blast.name = name;
            blast.fluid = item.second.c_str();
            fluid_named(item.second.c_str());
            Group& group = found->second;
            if (rules.section_exist("shader_blast_mute"))
                for (const auto& mute : rules.r_section("shader_blast_mute").Data)
                    for (Group::Item& other : group.items)
                        if (other.effect == mute.first.c_str())
                            other.flags &= ~Group::Item::enabled;
            Group::Item& added = group.items.emplace_back();
            added.effect = name;
            added.flags = Group::Item::enabled;
            added.till = g_blast_stay->stays;
            group.limit = std::max(group.limit, added.till);
            ++groups;
        }
    if (mapped || groups)
        Msg("* [fire] shader fire: %u effect(s) burn as gas on cells, %u explosion group(s)", mapped, groups);
}

bool Definitions::loops(const Sprite& sprite) const
{
    if (!sprite.fluid.empty())
    {
        const Fluid* const by = fluid(sprite.fluid);
        return sprite.fluid != "off" && by && !by->blast;
    }
    return !sprite.has(Sprite::time_limit) || sprite.limit < 0;
}

// An effect without an end as the child of a birth or of a death goes out too: nothing would ever stop it.
void Definitions::check_groups()
{
    for (auto& [name, group] : m_groups)
        for (Group::Item& item : group.items)
        {
            const auto check = [&](const u32 flag, std::string& effect, const bool must_end) {
                if (!(item.flags & flag))
                {
                    effect.clear();
                    return;
                }
                const Sprite* const found = sprite(effect);
                if (found && !(must_end && loops(*found)))
                    return;
                Msg("! Particle group '%s' does not play the effect '%s': %s", name.c_str(), effect.c_str(),
                    found ? "it never ends, and what a particle's birth or death plays has to" : "no effect has this name");
                effect.clear();
            };
            check(Group::Item::enabled, item.effect, false);
            check(Group::Item::plays_along, item.along_with, false);
            check(Group::Item::plays_at_birth, item.at_birth, true);
            check(Group::Item::plays_at_death, item.at_death, true);
        }
}

template <typename All>
static auto named(const All& all, const std::string_view name) -> decltype(&all.begin()->second)
{
    const auto found = all.find(name);
    return found == all.end() ? nullptr : &found->second;
}
const Sprite* Definitions::sprite(const std::string_view name) const { return named(m_sprites, name); }
const Group* Definitions::group(const std::string_view name) const { return named(m_groups, name); }
const Fluid* Definitions::fluid(const std::string_view name) const { return named(m_fluids, name); }

float Definitions::limit(const std::string_view name) const
{
    if (const Sprite* const one = sprite(name))
    {
        if (one->fluid.empty())
            return one->has(Sprite::time_limit) ? one->limit : -1.f;
        const Fluid* const by = fluid(one->fluid);
        return by && by->blast ? by->duration() : -1.f;
    }
    const Group* const one = group(name);
    return one ? one->limit : -1.f;
}

bool Definitions::is_left_out(const std::string_view name) const
{
    return std::ranges::any_of(m_left_out, [&](const std::string& other) {
        return std::ranges::equal(other, name, [](const char a, const char b) { return tolower(u8(a)) == tolower(u8(b)); });
    });
}

std::vector<std::pair<std::string, std::string>> Definitions::materials() const
{
    std::set<std::pair<std::string, std::string>> all;
    for (const auto& [name, sprite] : m_sprites)
        if (sprite.has(Sprite::drawn) && sprite.fluid.empty() && !sprite.shader.empty())
            all.emplace(sprite.shader, sprite.texture);
    return {all.begin(), all.end()};
}

std::vector<std::string> Definitions::names() const
{
    std::vector<std::string> all;
    all.reserve(m_sprites.size() + m_groups.size());
    for (const auto& [name, sprite] : m_sprites)
        all.push_back(name);
    for (const auto& [name, group] : m_groups)
        if (!m_sprites.contains(name))
            all.push_back(name);
    return all;
}
} // namespace effects::classic
