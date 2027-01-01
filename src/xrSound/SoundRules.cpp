// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundAcoustics.h"
#include "SoundNames.h"
#include "SoundRules.h"
#include "SoundTable.h"

#include "xrCore/Tuning.h"

#include <bit>

namespace
{
// What a rule that leaves the word out has (configs\engine\sound_mixing.ltx).
struct SoundRuleRowData
{
    float size_share, size_most, falloff;

    void Read(const Tuning::Section& in)
    {
        in(size_share, "size_share");
        in(size_most, "size_most");
        in(falloff, "falloff", 0.f, 4.f);
    }
};
const Tuning::Table<SoundRuleRowData> g_sound_rule_row{"engine_sound_rule_row"};

SoundRule usual_rule()
{
    SoundRule rule;
    rule.size_share = g_sound_rule_row->size_share;
    rule.size_most = g_sound_rule_row->size_most;
    rule.falloff = g_sound_rule_row->falloff;
    return rule;
}

constexpr pcstr LIMITS = "limits";
constexpr std::string_view RULE = "rule_"; // what the section of a rule begins with
} // namespace

float SoundRule::change(float loudness_now, float peak) const
{
    if (within < 0.f || loudness_now < silence)
        return 0.f;
    const float decibels = std::clamp(loudness_now, loudness - within, loudness + within) - loudness_now;
    if (decibels <= 0.f)
        return decibels;
    return std::max(std::min({ decibels, raise_most, highest - gain_to_decibels(peak) }), 0.f);
}

SoundRules::SoundRules() { m_rules.push_back(usual_rule()); }

SoundRules::SoundRules(const CInifile& ini, const SoundMixTable& mix) : SoundRules()
{
    float raise_most = 0.f, highest = 0.f, silence = -120.f;
    SoundTable::read_bounded(ini, LIMITS, "raise", raise_most, 0.f, 40.f);
    SoundTable::read_bounded(ini, LIMITS, "highest", highest, -40.f, 20.f);
    SoundTable::read_bounded(ini, LIMITS, "silence", silence, -120.f, 0.f);
    for (const CInifile::Sect* section : ini.sections())
        if (std::string_view(section->Name.c_str()).starts_with(RULE))
            read_rule(ini, section->Name.c_str(), mix);
    for (SoundRule& rule : m_rules)
    {
        rule.raise_most = raise_most;
        rule.highest = highest;
        rule.silence = silence;
    }

    read_names(ini, "names", m_names);
    const auto whole = std::ranges::stable_partition(
        m_names, [](const auto& line) { return line.first.find('*') != xr_string::npos; });
    m_own.assign(whole.begin(), whole.end());
    m_names.erase(whole.begin(), whole.end());
    read_names(ini, "otherwise", m_otherwise);
    SoundTable::each_line(ini, "types", [this](pcstr word, pcstr name) {
        const u8 rule = find(name);
        u32 type;
        // No type at all is what every sound has.
        if (rule != NONE && SoundNames::type_of(word, type) && type)
            m_types.emplace_back(type, rule);
        else
            Msg("! [sound rules] [types]: '%s = %s' is left out: there is no such type or no such rule", word, name);
    });
    SoundTable::each_line(ini, "cuts", [this](pcstr sound, pcstr seconds) {
        const Fvector2 cut = SoundTable::two_numbers(seconds, { 0.f, 0.f });
        m_cuts.emplace_back(SoundNames::normal(sound), Cut{ std::max(cut.x, 0.f), std::max(cut.y, 0.f) });
    });
    SoundTable::each_line(ini, "instead", [this](pcstr sound, pcstr other) {
        m_instead.emplace_back(SoundNames::normal(sound), SoundNames::normal(other));
    });
}

void SoundRules::read_rule(const CInifile& ini, pcstr section, const SoundMixTable& mix)
{
    if (m_rules.size() == MOST)
    {
        Msg("! [sound rules] there are %u rules at most, [%s] is left out", MOST - 1u, section);
        return;
    }
    SoundRule& rule = m_rules.emplace_back(usual_rule());
    rule.name = section + RULE.size();
    if (ini.line_exist(section, "loudness"))
        rule.within = 0.f;
    SoundTable::read_two(ini, section, "loudness", rule.loudness, rule.within);
    SoundTable::read_two(ini, section, "min_distance", rule.whole.least, rule.whole.most);
    SoundTable::read_two(ini, section, "max_distance", rule.silent.least, rule.silent.most);
    SoundTable::read_two(ini, section, "size", rule.size_share, rule.size_most);
    // Nothing is loud beyond where it is heard, and no bound is above the one it is under.
    rule.whole.most = std::max(rule.whole.least, rule.whole.most);
    rule.silent.least = std::max(rule.silent.least, rule.whole.least);
    rule.silent.most = std::max(rule.silent.least, rule.silent.most);
    SoundTable::read_bounded(ini, section, "falloff", rule.falloff, 0.f, 4.f);
    SoundTable::read_bounded(ini, section, "priority", rule.priority, 0.f, 100.f);
    SoundTable::read_bounded(ini, section, "occlusion", rule.occlusion, 0.f, 1.f);
    SoundTable::read_bounded(ini, section, "spread", rule.spread, 0.f, 100.f);
    rule.shared = ini.read_if_exists<bool>(section, "shared", false);
    rule.layers = SoundTable::read_word(ini, section, "layers");

    const auto listed = [&](pcstr key, u8& index, auto&& find) {
        const xr_string word = SoundTable::read_word(ini, section, key);
        if (word.empty())
            return;
        index = find(word);
        if (index == SoundMixTable::NONE)
            Msg("! [sound rules] [%s]: the mix has no %s '%s'", section, key, word.c_str());
    };
    listed("bus", rule.bus, [&mix](const xr_string& word) { return mix.find(word); });
    listed("place", rule.place, [&mix](const xr_string& word) { return mix.find_place(word); });
    listed("limit", rule.limit, [&mix](const xr_string& word) { return mix.find_limit(word); });
}

void SoundRules::read_names(const CInifile& ini, pcstr section, ByName<u8>& list)
{
    SoundTable::each_line(ini, section, [&](pcstr sound, pcstr name) {
        if (const u8 rule = find(name); rule != NONE)
            list.emplace_back(SoundNames::normal(sound), rule);
        else
            Msg("! [sound rules] [%s]: '%s' follows the rule '%s', which there is not", section, sound, name);
    });
}

u8 SoundRules::find(const xr_string& rule) const
{
    // The first has no name: it is for what no other is for.
    const auto it = std::ranges::find(m_rules.begin() + 1, m_rules.end(), rule, &SoundRule::name);
    return it != m_rules.end() ? u8(it - m_rules.begin()) : NONE;
}

template <typename Value>
const std::pair<xr_string, Value>* SoundRules::closest(const ByName<Value>& list, pcstr sound)
{
    const std::pair<xr_string, Value>* best = nullptr;
    size_t most = 0;
    for (const auto& line : list)
    {
        const xr_string& mask = line.first;
        if (!SoundNames::matches(mask.c_str(), sound))
            continue;
        const size_t said = mask.size() - std::ranges::count(mask, '*') + 1;
        if (said > most)
        {
            most = said;
            best = &line;
        }
    }
    return best;
}

u8 SoundRules::own(pcstr sound) const
{
    const auto* line = closest(m_own, sound);
    return line ? line->second : NONE;
}

u8 SoundRules::named(pcstr sound) const
{
    const auto* line = closest(m_names, sound);
    return line ? line->second : NONE;
}

u8 SoundRules::typed(u32 type) const
{
    u8 best = NONE;
    int most = 0;
    for (const auto& [one, rule] : m_types)
        if (const int said = std::popcount(one); (type & one) == one && said > most)
        {
            most = said;
            best = rule;
        }
    return best;
}

u8 SoundRules::otherwise(pcstr sound) const
{
    const auto* line = closest(m_otherwise, sound);
    return line ? line->second : 0;
}

SoundRules::Cut SoundRules::cut(pcstr sound) const
{
    const auto* line = closest(m_cuts, sound);
    return line ? line->second : Cut();
}

bool SoundRules::replaces(std::string_view beginning) const
{
    return std::ranges::any_of(m_instead, [beginning](const auto& line) {
        const std::string_view mask = line.first;
        const size_t star = mask.find('*');
        const std::string_view plain = mask.substr(0, star);
        return plain.starts_with(beginning) || (star != mask.npos && beginning.starts_with(plain));
    });
}

xr_string SoundRules::instead(pcstr sound) const
{
    const auto* line = closest(m_instead, sound);
    if (!line)
        return {};
    // A star at the end of both stands for the same: a family of recordings under another name.
    const auto& [mask, other] = *line;
    const size_t star = mask.find('*');
    if (star + 1 != mask.size() || !other.ends_with('*'))
        return other;
    return other.substr(0, other.size() - 1) + (sound + star);
}
