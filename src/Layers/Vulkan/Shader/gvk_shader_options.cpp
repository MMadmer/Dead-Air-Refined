// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "gvk_shader_options.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

namespace gvk::shader
{
namespace
{
enum class Kind : uint8_t
{
    Setting,
    Number,
    Switch,
    Pass,
    Native,
    Device,
};

struct Info
{
    const char* id;
    Kind kind;
    const char* detail;         // the macro of a number and of a device's property, the files of a pass
    const char* values[8] = {}; // null past the last
};

constexpr Info kOptions[] = {
#define GVK_SETTING(id, ...) {#id, Kind::Setting, "", {__VA_ARGS__}},
#define GVK_NUMBER(id, macro, ...) {#id, Kind::Number, #macro, {__VA_ARGS__}},
#define GVK_SWITCH(id, ...) {#id, Kind::Switch, "", {__VA_ARGS__}},
#define GVK_PASS(id, files, ...) {#id, Kind::Pass, files, {__VA_ARGS__}},
#define GVK_NATIVE(id, ...) {#id, Kind::Native, "", {__VA_ARGS__}},
#define GVK_DEVICE(id, macro, ...) {#id, Kind::Device, #macro, {__VA_ARGS__}},
#include "gvk_shader_options.inl"
};
static_assert(std::size(kOptions) == size_t(Option::Count));

constexpr Define kConstants[] = {
#define GVK_CONSTANT(macro, value) {#macro, value},
#include "gvk_shader_options.inl"
};

struct Preset
{
    const char* name;
    const char* picks;
};
constexpr Preset kPresets[] = {
#define GVK_PRESET(name, picks) {#name, picks},
#include "gvk_shader_options.inl"
};

constexpr const char* kLeftOut[] = {
#define GVK_LEFT_OUT(part) part,
#include "gvk_shader_options.inl"
};

uint32_t CountOf(const Info& option)
{
    uint32_t count = 0;
    while (count < std::size(option.values) && option.values[count])
        ++count;
    return count;
}

// Calls `each` with every word of a list set apart by spaces.
template <typename Each>
void ForWords(std::string_view text, Each each)
{
    while (!text.empty())
    {
        const size_t end = std::min(text.find(' '), text.size());
        if (end)
            each(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
}

// "A=1" -> A, 1.
std::pair<std::string_view, std::string_view> SplitWord(std::string_view word)
{
    const size_t equals = std::min(word.find('='), word.size());
    return {word.substr(0, equals), word.substr(std::min(equals + 1, word.size()))};
}

void AddValue(std::vector<Definition>& defines, const Info& option, uint32_t value)
{
    const std::string_view text = option.values[std::min(value, CountOf(option) - 1)];
    if (option.kind == Kind::Number)
        defines.push_back({option.detail, std::string(text)});
    else if (option.kind != Kind::Device)
    {
        ForWords(text, [&defines](std::string_view word) {
            const auto [name, number] = SplitWord(word);
            defines.push_back({std::string(name), std::string(number)});
        });
    }
}

// Whether a file of the closure names a macro of the option.
bool Reads(const std::vector<std::shared_ptr<const SourceFile>>& closure, const Info& option)
{
    const auto named = [&closure](std::string_view macro) {
        return std::ranges::any_of(closure, [macro](const auto& file) { return file->names(macro); });
    };
    if (option.kind == Kind::Number || option.kind == Kind::Device)
        return named(option.detail);
    bool reads = false;
    for (uint32_t value = 0; value < CountOf(option); ++value)
        ForWords(option.values[value], [&](std::string_view word) { reads |= named(SplitWord(word).first); });
    return reads;
}

// A pass's options are for the files whose paths begin with one of its words, all of them without a word.
bool PassDraws(const Info& option, std::string_view path)
{
    bool any = false, draws = false;
    ForWords(option.detail, [&](std::string_view start) {
        any = true;
        draws |= path.starts_with(start);
    });
    return draws || !any;
}

// The place a preset gives a setting; nothing for a word that names no value of the option.
std::optional<uint32_t> PlaceOf(const Info& option, std::string_view value)
{
    if (option.kind == Kind::Number)
    {
        const auto found = std::ranges::find_if(option.values, [value](const char* v) { return !v || value == v; });
        return found != std::end(option.values) && *found ? std::optional(uint32_t(found - option.values)) : std::nullopt;
    }
    uint32_t place = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), place);
    const bool whole = error == std::errc() && end == value.data() + value.size();
    return whole && place < CountOf(option) ? std::optional(place) : std::nullopt;
}

uint32_t PickOf(const Preset& preset, const Info& option)
{
    uint32_t place = 0;
    ForWords(preset.picks, [&](std::string_view word) {
        const auto [id, value] = SplitWord(word);
        if (id == option.id)
            place = PlaceOf(option, value).value_or(0);
    });
    return place;
}
} // namespace

void AddConstants(std::vector<Definition>& defines)
{
    for (const Define& constant : kConstants)
        defines.push_back({constant.name, constant.value});
}

void AddOption(std::vector<Definition>& defines, Option option, uint32_t value)
{
    AddValue(defines, kOptions[size_t(option)], value);
}

void AddNumber(std::vector<Definition>& defines, Option option, uint32_t number)
{
    defines.push_back({kOptions[size_t(option)].detail, std::to_string(number)});
}

bool ReadsOption(const Closure& files, Option option) { return Reads(files, kOptions[size_t(option)]); }

std::vector<DeclaredPermutation> DeclaredPermutations(Sources& sources, const std::string& path, std::string_view source,
    bool native)
{
    if (std::ranges::any_of(kLeftOut, [&path](const char* part) { return path.find(part) != std::string::npos; }))
        return {};
    const std::string folder = native ? path.substr(0, path.find_last_of('/') + 1) : std::string();
    const auto closure = sources.closure(folder, source);

    // What the settings are told apart by, and what every one of their combinations is multiplied with.
    std::vector<const Info*> settings, products;
    for (const Info& option : kOptions)
    {
        const bool own = option.kind == Kind::Native ? native :
            option.kind == Kind::Device ? true :
            option.kind == Kind::Pass ? !native && PassDraws(option, path) : !native;
        if (!own || option.kind == Kind::Switch || !Reads(closure, option))
            continue;
        (option.kind == Kind::Setting || option.kind == Kind::Number ? settings : products).push_back(&option);
    }

    // The place of each setting's value, in the order of `settings`.
    using Picks = std::vector<uint32_t>;
    std::set<Picks> combinations;
    for (const Preset& preset : kPresets)
    {
        Picks picks;
        for (const Info* option : settings)
            picks.push_back(PickOf(preset, *option));
        combinations.insert(picks);
        for (size_t i = 0; i < settings.size(); ++i)
        {
            for (uint32_t value = 0; value < CountOf(*settings[i]); ++value)
            {
                Picks changed = picks;
                changed[i] = value;
                combinations.insert(std::move(changed));
            }
        }
    }

    std::vector<DeclaredPermutation> result;
    for (const Picks& picks : combinations)
    {
        DeclaredPermutation permutation;
        if (!native)
            AddConstants(permutation.defines);
        for (size_t i = 0; i < settings.size(); ++i)
            AddValue(permutation.defines, *settings[i], picks[i]);
        result.push_back(std::move(permutation));
    }
    for (const Info* option : products)
    {
        std::vector<DeclaredPermutation> multiplied;
        for (const DeclaredPermutation& permutation : result)
        {
            for (uint32_t value = 0; value < CountOf(*option); ++value)
            {
                DeclaredPermutation& added = multiplied.emplace_back(permutation);
                AddValue(added.defines, *option, value);
                if (option->kind == Kind::Device)
                {
                    const std::string_view lanes = option->values[value];
                    std::from_chars(lanes.data(), lanes.data() + lanes.size(), added.waveLanes);
                }
            }
        }
        result = std::move(multiplied);
    }
    return result;
}

std::string OptionsFault()
{
    for (const Preset& preset : kPresets)
    {
        std::string fault;
        ForWords(preset.picks, [&](std::string_view word) {
            const auto [id, value] = SplitWord(word);
            const auto option = std::ranges::find_if(kOptions, [&id](const Info& info) {
                return id == info.id && (info.kind == Kind::Setting || info.kind == Kind::Number);
            });
            if (option == std::end(kOptions))
                fault = "the preset " + std::string(preset.name) + " names no setting with " + std::string(word);
            else if (!PlaceOf(*option, value))
                fault = "the preset " + std::string(preset.name) + " gives no value of a setting with " + std::string(word);
        });
        if (!fault.empty())
            return fault;
    }
    return {};
}
} // namespace gvk::shader
