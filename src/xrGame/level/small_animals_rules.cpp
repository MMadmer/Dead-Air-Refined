// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "small_animals_rules.h"

#include "xrCore/xr_ini.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <span>

namespace Animals
{
namespace
{
using Net::Trim;

// A name goes between quotes into the text of an effect.
bool read_text(const std::string_view text, std::string& to)
{
    to = text;
    return !text.empty() && text.find('"') == text.npos;
}

bool read_number(const std::string_view text, float& to, const float least, const float greatest)
{
    return Net::ReadNumber(text, to) && to >= least && to <= greatest;
}

template <typename Visit>
bool each_part(std::string_view text, Visit&& visit)
{
    while (true)
    {
        const size_t comma = text.find(',');
        if (!visit(Trim(text.substr(0, comma))))
            return false;
        if (comma == text.npos)
            return true;
        text.remove_prefix(comma + 1);
    }
}

size_t parts_in(const std::string_view text) { return text.empty() ? 0 : size_t(std::ranges::count(text, ',')) + 1; }

// Two numbers with a comma between them, the second one not below the first.
bool read_range(const std::string_view text, float& from, float& to, const float greatest)
{
    const size_t comma = text.find(',');
    return comma != text.npos && read_number(Trim(text.substr(0, comma)), from, 0, greatest) &&
        read_number(Trim(text.substr(comma + 1)), to, from, greatest);
}

template <typename Word>
bool read_word(const std::string_view text, const std::span<const std::pair<std::string_view, Word>> words, auto& to)
{
    const auto known = std::ranges::find_if(words, [&](const auto& one) { return Net::SameWord(one.first, text); });
    if (known == words.end())
        return false;
    to = known->second;
    return true;
}

constexpr std::pair<std::string_view, Where> places[]{{"carrion", Where::Carrion}, {"nook", Where::Nook},
    {"water_edge", Where::WaterEdge}, {"wood", Where::Wood}, {"ground", Where::Ground}};
constexpr std::pair<std::string_view, Sky> skies[]{{"any", Sky::Any}, {"open", Sky::Open}, {"closed", Sky::Closed}};

bool is_name(const std::string_view text)
{
    return !text.empty() && std::ranges::all_of(text, [](const char sign) {
        return (sign >= 'a' && sign <= 'z') || (sign >= 'A' && sign <= 'Z') || (sign >= '0' && sign <= '9') || sign == '_';
    });
}

// my_mod/frogs.effect/pond
bool read_behaviour(const std::string_view text, std::string& to)
{
    constexpr std::string_view extension = ".effect";
    const size_t slash = text.rfind('/');
    if (slash == text.npos || !is_name(text.substr(slash + 1)) || !text.substr(0, slash).ends_with(extension))
        return false;
    std::string_view file = text.substr(0, slash - extension.size());
    while (true)
    {
        const size_t folder = file.find('/');
        if (!is_name(file.substr(0, folder)))
            return false;
        if (folder == file.npos)
            break;
        file.remove_prefix(folder + 1);
    }
    to = text;
    return true;
}

struct Key
{
    std::string_view name;
    bool (*read)(std::string_view text, Kind& kind);
    std::string_view needs;
};

constexpr Key keys[]{
    {"behaviour", [](const std::string_view text, Kind& k) { return read_behaviour(text, k.behaviour); }, "<file>.effect/<emitter>"},
    {"models", [](const std::string_view text, Kind& k) { return read_text(text, k.models); }, "the names of models"},
    {"motions", [](const std::string_view text, Kind& k) { return read_text(text, k.motions); }, "the names of motions"},
    {"lengths", [](const std::string_view text, Kind& k) {
         k.lengths.clear();
         return each_part(text, [&](const std::string_view one) { return read_number(one, k.lengths.emplace_back(), 0.01f, 60); });
     }, "seconds from 0.01 to 60 for each motion"},
    {"count", [](const std::string_view text, Kind& k) {
         const size_t comma = text.find(',');
         return comma != text.npos && Net::ReadNumber(Trim(text.substr(0, comma)), k.fewest) &&
             Net::ReadNumber(Trim(text.substr(comma + 1)), k.greatest) && k.fewest && k.fewest <= k.greatest && k.greatest <= Kind::most_in_flock;
     }, "the fewest and the most of a flock, from 1 to 64,"},
    {"where", [](const std::string_view text, Kind& k) { return read_word<Where>(text, places, k.where); }, "carrion, nook, water_edge, wood or ground"},
    {"levels", [](const std::string_view text, Kind& k) {
         k.levels.clear();
         return each_part(text, [&](const std::string_view one) { return read_text(one, k.levels.emplace_back()); });
     }, "the names of levels"},
    {"sky", [](const std::string_view text, Kind& k) { return read_word<Sky>(text, skies, k.sky); }, "any, open or closed"},
    {"hours", [](const std::string_view text, Kind& k) {
         const auto hours = HourRange::read(text);
         k.hours = hours.value_or(HourRange{});
         return hours.has_value();
     }, "<from>-<until>, hours from 0 to 24,"},
    {"carrion_age", [](const std::string_view text, Kind& k) { return read_number(text, k.carrion_age, 0, 1e6f); }, "a number of minutes"},
    {"most_rain", [](const std::string_view text, Kind& k) { return read_number(text, k.most_rain, 0, 1e6f); }, "a number of millimetres"},
    {"distance", [](const std::string_view text, Kind& k) {
         return read_range(text, k.nearest, k.farthest, Kind::farthest_seen) && k.farthest > 0;
     }, "the nearest and the farthest, up to 150 metres,"},
    {"most", [](const std::string_view text, Kind& k) { return Net::ReadNumber(text, k.most) && k.most && k.most <= 32; }, "a number from 1 to 32"},
    {"chance", [](const std::string_view text, Kind& k) { return read_number(text, k.chance, 0, 1); }, "a number from 0 to 1"},
    {"again", [](const std::string_view text, Kind& k) { return read_number(text, k.again, 0, 1e6f); }, "a number of minutes"},
    {"wary_radius", [](const std::string_view text, Kind& k) { return read_number(text, k.wary_radius, 0, 1000); }, "a number of metres"},
    {"rush_radius", [](const std::string_view text, Kind& k) { return read_number(text, k.rush_radius, 0, 1000); }, "a number of metres"},
    {"rush_speed", [](const std::string_view text, Kind& k) { return read_number(text, k.rush_speed, 0, 1000); }, "a speed in metres a second"},
    {"shot_radius", [](const std::string_view text, Kind& k) { return read_number(text, k.shot_radius, 0, 1000); }, "a number of metres"},
    {"blast_radius", [](const std::string_view text, Kind& k) { return read_number(text, k.blast_radius, 0, 1000); }, "a number of metres"},
    {"hit_radius", [](const std::string_view text, Kind& k) { return read_number(text, k.hit_radius, 0, 10); }, "a number of metres up to 10"},
    {"voice", [](const std::string_view text, Kind& k) { return read_text(text, k.voice); }, "the name of a sound"},
    {"voice_every", [](const std::string_view text, Kind& k) { return read_range(text, k.voice_least, k.voice_most, 3600); }, "the least and the most seconds"},
    {"voice_frightened", [](const std::string_view text, Kind& k) { return read_text(text, k.voice_frightened); }, "the name of a sound"},
    {"voice_shot", [](const std::string_view text, Kind& k) { return read_text(text, k.voice_shot); }, "the name of a sound"},
};

// user.speed, but not what the kind says by keys of its own.
bool read_number_of_behaviour(const std::string_view name, const std::string_view text, Kind& kind)
{
    float number{};
    if (!is_name(name) || name == "count" || name.starts_with("length_") || !read_number(text, number, -1e6f, 1e6f))
        return false;
    kind.numbers.emplace_back(name, number);
    return true;
}
} // namespace

std::optional<Kind> Kind::read(const CInifile& config, const pcstr section, std::string& mistake)
{
    if (!section || !config.section_exist(section))
    {
        mistake = "there is no such section";
        return {};
    }
    constexpr std::string_view own = "user.";
    Kind kind;
    for (const auto& [name, value] : config.r_section(section).Data)
    {
        const std::string_view key = name.c_str() ? name.c_str() : "", text = Trim(value.c_str() ? value.c_str() : "");
        const auto known = std::ranges::find(keys, key, &Key::name);
        std::string_view needs;
        if (known != std::end(keys))
            needs = known->read(text, kind) ? std::string_view() : known->needs;
        else if (!key.starts_with(own))
        {
            mistake = std::format("'{}' is not known", key);
            return {};
        }
        else if (!read_number_of_behaviour(key.substr(own.size()), text, kind))
            needs = "a number under a name of the behaviour's own";
        if (!needs.empty())
        {
            mistake = std::format("{} = {}: {} is needed", key, text, needs);
            return {};
        }
    }
    const std::pair<std::string_view, bool> needed[]{{"behaviour", !kind.behaviour.empty()}, {"models", !kind.models.empty()},
        {"motions", !kind.motions.empty()}, {"where", kind.where.has_value()}};
    for (const auto& [key, is_given] : needed)
        if (!is_given)
        {
            mistake = std::format("'{}' is missing", key);
            return {};
        }
    if (kind.lengths.size() > parts_in(kind.motions))
    {
        mistake = "lengths: there are more of them than motions";
        return {};
    }
    kind.lengths.resize(parts_in(kind.motions), 1.f);
    return kind;
}

bool Kind::lives_on(const std::string_view level) const
{
    return levels.empty() || std::ranges::any_of(levels, [&](const std::string& one) { return Net::SameWord(one, level); });
}

std::string Kind::effect_text() const
{
    constexpr std::string_view voices = "animals.effect"; // where the modules of the voices are
    const std::string_view file = std::string_view(behaviour).substr(0, behaviour.rfind('/'));
    std::string text = std::format("use \"{}\"\n", voices);
    if (file != voices)
        text += std::format("use \"{}\"\n", file);
    text += std::format("effect any {{\n    distance = {0}   fade = {0}   culled = remove   margin = 1   budget = 0\n", reach());
    text += std::format("    user.count = {}\n", fewest);
    for (size_t i = 0; i < lengths.size(); ++i)
        text += std::format("    user.length_{} = {}\n", i, lengths[i]);
    for (const auto& [name, number] : numbers)
        text += std::format("    user.{} = {}\n", name, number);
    text += std::format("    emitter flock like {} {{\n        agent.update {{\n", behaviour);
    if (!voice.empty())
        text += std::format("            voice(name = \"{}\", least = {}, most = {})\n", voice, voice_least, voice_most);
    if (!voice_frightened.empty())
        text += std::format("            cry(name = \"{}\")\n", voice_frightened);
    if (!voice_shot.empty())
        text += std::format("            cry_shot(name = \"{}\")\n", voice_shot);
    text += std::format("        }}\n        mesh {{ models = \"{}\" motions = \"{}\" }}\n    }}\n}}\n", models, motions);
    return text;
}
} // namespace Animals
