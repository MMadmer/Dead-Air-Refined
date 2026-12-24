// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundAcoustics.h"
#include "SoundMixTable.h"
#include "SoundNames.h"

#include <bit>

float psSoundVVoices = 1.f;
float psSoundVAmbience = 1.f;
float psSoundVInterface = 1.f;
float psSoundVRadio = 1.f;

namespace
{
constexpr pcstr MIX_SECTION = "mix";

// The player's volumes a bus may have, by the last word of their console commands (snd_volume_<word>).
constexpr std::pair<pcstr, const float*> SLIDERS[] = {
    { "voices", &psSoundVVoices },
    { "ambience", &psSoundVAmbience },
    { "interface", &psSoundVInterface },
    { "radio", &psSoundVRadio },
};

template <typename Function>
void each_listed(const CInifile& ini, pcstr section, pcstr key, Function&& function)
{
    if (!ini.line_exist(section, key))
        return;
    pcstr list = ini.r_string(section, key);
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
    {
        string_path item;
        _GetItem(list, i, item);
        if (*item)
            function(xr_string(item));
    }
}

xr_string read_word(const CInifile& ini, pcstr section, pcstr key)
{
    pcstr word = ini.line_exist(section, key) ? ini.r_string(section, key) : nullptr;
    return word ? word : "";
}

void read_bounded(const CInifile& ini, pcstr section, pcstr key, float& value, float least, float most)
{
    if (ini.line_exist(section, key))
        value = std::clamp(ini.r_float(section, key), least, most);
}

SoundSelector read_selector(const CInifile& ini, pcstr section)
{
    SoundSelector sounds;
    each_listed(ini, section, "names", [&sounds](const xr_string& mask) {
        sounds.names.push_back(SoundNames::normal(mask.c_str()));
    });
    each_listed(ini, section, "types", [&](const xr_string& word) {
        // No type at all is what every sound has.
        if (u32 type; SoundNames::type_of(word, type) && type)
            sounds.types.push_back(type);
        else
            Msg("! [sound mix] [%s]: '%s' is no sound type - left out", section, word.c_str());
    });
    return sounds;
}
} // namespace

u32 SoundSelector::by_name(pcstr name) const
{
    u32 closest = 0;
    for (const xr_string& mask : names)
        if (SoundNames::matches(mask.c_str(), name))
            closest = std::max(closest, u32(mask.size() - std::ranges::count(mask, '*')) + 1);
    return closest;
}

u32 SoundSelector::by_type(u32 type) const
{
    u32 closest = 0;
    for (const u32 one : types)
        if ((type & one) == one)
            closest = std::max(closest, u32(std::popcount(one)));
    return closest;
}

float SoundRange::change(float loudness) const
{
    if (loudness > loud)
        return (loud - loudness) * (1.f - 1.f / loud_ratio);
    if (loudness < quiet)
        return std::min((quiet - loudness) * (1.f - 1.f / quiet_ratio), raise);
    return 0.f;
}

SoundMixTable::SoundMixTable()
{
    SoundBus& effects = m_buses.emplace_back();
    effects.name = "effects";
    effects.flat_room = 1.f;
    m_buses.emplace_back().name = "music";
}

SoundMixTable::SoundMixTable(const CInifile& ini) : SoundMixTable()
{
    const auto each = [this, &ini](pcstr key, void (SoundMixTable::*read)(const CInifile&, const xr_string&)) {
        each_listed(ini, MIX_SECTION, key, [this, &ini, read](const xr_string& name) { (this->*read)(ini, name); });
    };
    // The two that are always there may have a row too.
    for (const pcstr root : { "effects", "music" })
        if (ini.section_exist((xr_string("bus_") + root).c_str()))
            read_bus(ini, root);
    each("buses", &SoundMixTable::read_bus);
    each_listed(ini, MIX_SECTION, "rest", [this](const xr_string& name) {
        const u8 bus = find(name);
        if (bus != NONE && !musical(bus))
            m_rest = bus;
        else
            Msg("! [sound mix] the rest cannot be on '%s'", name.c_str());
    });
    each("ducking", &SoundMixTable::read_duck);
    each("places", &SoundMixTable::read_place);
    read_range(ini, SoundRanges::Headphones, "range_headphones");
    read_range(ini, SoundRanges::Speakers, "range_speakers");
    read_range(ini, SoundRanges::Night, "range_night");
}

u8 SoundMixTable::find(const xr_string& bus) const
{
    const auto it = std::ranges::find(m_buses, bus, &SoundBus::name);
    return it != m_buses.end() ? u8(it - m_buses.begin()) : NONE;
}

bool SoundMixTable::musical(u8 bus) const
{
    while (bus > MUSIC)
        bus = m_buses[bus].parent;
    return bus == MUSIC;
}

void SoundMixTable::read_bus(const CInifile& ini, const xr_string& name)
{
    const xr_string section = "bus_" + name;
    pcstr s = section.c_str();
    if (!ini.section_exist(s))
    {
        Msg("! [sound mix] there is no [%s]", s);
        return;
    }
    u8 index = find(name);
    if (index == NONE)
    {
        if (m_buses.size() == BUSES)
        {
            Msg("! [sound mix] there are %u buses at most, '%s' is left out", BUSES, name.c_str());
            return;
        }
        index = u8(m_buses.size());
        m_buses.emplace_back().name = name;
    }
    SoundBus& bus = m_buses[index];
    if (const xr_string word = read_word(ini, s, "parent"); index > MUSIC && !word.empty())
    {
        const u8 parent = find(word);
        if (parent < index)
            bus.parent = parent;
        else
            Msg("! [sound mix] [%s]: its parent is not listed before it - it belongs to the effects", s);
    }
    bus.sounds = read_selector(ini, s);
    if (ini.line_exist(s, "volume"))
        bus.volume = decibels_to_gain(std::clamp(ini.r_float(s, "volume"), -60.f, 12.f));
    if (const xr_string word = read_word(ini, s, "slider"); !word.empty())
    {
        const auto slider = std::ranges::find_if(SLIDERS, [&word](const auto& one) { return word == one.first; });
        if (slider != std::end(SLIDERS))
            bus.slider = slider->second;
        else
            Msg("! [sound mix] [%s]: there is no snd_volume_%s", s, word.c_str());
    }
    read_bounded(ini, s, "room", bus.room, 0.f, 1.f);
    read_bounded(ini, s, "flat_room", bus.flat_room, 0.f, 1.f);
    read_bounded(ini, s, "crossfade", bus.crossfade, 0.f, 10.f);
    read_bounded(ini, s, "fade_out", bus.fade_out, 0.f, 10.f);
    read_bounded(ini, s, "vary_pitch", bus.vary_pitch, 0.f, .2f);
    read_bounded(ini, s, "vary_level", bus.vary_level, 0.f, 12.f);
}

void SoundMixTable::read_duck(const CInifile& ini, const xr_string& name)
{
    const xr_string section = "duck_" + name;
    pcstr s = section.c_str();
    if (!ini.section_exist(s))
    {
        Msg("! [sound mix] there is no [%s]", s);
        return;
    }
    SoundDuck duck;
    duck.name = name;
    const auto read_buses = [&](pcstr key, u32& buses) {
        each_listed(ini, s, key, [&](const xr_string& bus) {
            if (const u8 index = find(bus); index != NONE)
                buses |= 1u << index;
            else
                Msg("! [sound mix] [%s]: there is no bus '%s'", s, bus.c_str());
        });
    };
    read_buses("by", duck.by);
    read_buses("of", duck.of);
    read_bounded(ini, s, "from", duck.from, -100.f, 0.f);
    read_bounded(ini, s, "full", duck.full, -100.f, 0.f);
    read_bounded(ini, s, "amount", duck.amount, 0.f, 60.f);
    read_bounded(ini, s, "attack", duck.attack, .001f, 10.f);
    read_bounded(ini, s, "release", duck.release, .001f, 30.f);
    duck.full = std::max(duck.full, duck.from + .1f);
    if (duck.by && duck.of)
        m_ducks.push_back(std::move(duck));
}

void SoundMixTable::read_place(const CInifile& ini, const xr_string& name)
{
    const xr_string section = "place_" + name;
    pcstr s = section.c_str();
    if (!ini.section_exist(s))
    {
        Msg("! [sound mix] there is no [%s]", s);
        return;
    }
    SoundPlace& place = m_places.emplace_back();
    place.name = name;
    place.sounds = read_selector(ini, s);
    place.in_the_head = !ini.line_exist(s, "at");
    if (!place.in_the_head)
        place.at = ini.r_fvector3(s, "at");
    read_bounded(ini, s, "size", place.size, .01f, 10.f);
    place.with_view = read_word(ini, s, "turns_with") == "view";
}

void SoundMixTable::read_range(const CInifile& ini, SoundRanges which, pcstr section)
{
    if (!ini.section_exist(section))
        return;
    SoundRange& range = m_ranges[u32(which)];
    read_bounded(ini, section, "ceiling", range.ceiling, -40.f, 0.f);
    read_bounded(ini, section, "loud", range.loud, -80.f, 0.f);
    read_bounded(ini, section, "loud_ratio", range.loud_ratio, 1.f, 100.f);
    read_bounded(ini, section, "quiet", range.quiet, -120.f, 0.f);
    read_bounded(ini, section, "quiet_ratio", range.quiet_ratio, 1.f, 100.f);
    read_bounded(ini, section, "raise", range.raise, 0.f, 24.f);
    range.quiet = std::min(range.quiet, range.loud);
}

u8 SoundMixTable::named(pcstr sound, pcstr described) const
{
    if (*described)
    {
        if (const u8 bus = find(described); bus != NONE)
            return bus;
        Msg("! SOUND: %s is to be on the bus '%s', which there is not", sound, described);
    }
    u8 best = NONE;
    u32 closest = 0;
    for (u8 i = 0; i < m_buses.size(); ++i)
        if (const u32 close = m_buses[i].sounds.by_name(sound); close > closest)
        {
            closest = close;
            best = i;
        }
    return best;
}

u8 SoundMixTable::route(u8 named, u32 type, bool music) const
{
    if (named != NONE && musical(named) == music)
        return named;
    if (music)
        return MUSIC;
    u8 best = m_rest;
    u32 closest = 0;
    for (u8 i = 0; i < m_buses.size(); ++i)
        if (const u32 close = m_buses[i].sounds.by_type(type); close > closest && !musical(i))
        {
            closest = close;
            best = i;
        }
    return best;
}

const SoundPlace* SoundMixTable::place(pcstr sound, u32 type) const
{
    const SoundPlace* best = nullptr;
    u32 closest = 0;
    const auto offer = [&](const SoundPlace& place, u32 close) {
        if (close > closest)
        {
            closest = close;
            best = &place;
        }
    };
    for (const SoundPlace& place : m_places)
        offer(place, place.sounds.by_name(sound));
    if (!best)
        for (const SoundPlace& place : m_places)
            offer(place, place.sounds.by_type(type));
    return best && !best->in_the_head ? best : nullptr;
}

SoundMixTable::Gains SoundMixTable::volumes() const
{
    Gains gains{};
    for (u8 i = 0; i < m_buses.size(); ++i)
    {
        const SoundBus& bus = m_buses[i];
        const float parents = i == EFFECTS ? psSoundVEffects * psSoundVFactor :
            i == MUSIC                     ? psSoundVMusic :
                                             gains[bus.parent];
        gains[i] = std::max(parents, 0.f) * bus.volume * (bus.slider ? *bus.slider : 1.f);
    }
    return gains;
}
