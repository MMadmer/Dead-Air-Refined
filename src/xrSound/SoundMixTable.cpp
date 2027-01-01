// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundAcoustics.h"
#include "SoundMixTable.h"
#include "SoundNames.h"
#include "SoundTable.h"

#include "xrCore/Tuning.h"
#include "xrXms/xms_assets.h"

float psSoundVVoices = 1.f;
float psSoundVAmbience = 1.f;
float psSoundVInterface = 1.f;
float psSoundVRadio = 1.f;
float psSoundVMenu = 1.f;

namespace
{
// What a row that leaves the word out has (configs\engine\sound_mixing.ltx).
struct SoundMixRowsData
{
    float duck_from, duck_full, duck_attack, duck_release;
    float state_enter, state_leave;
    float place_size, ceiling;

    void Read(const Tuning::Section& in)
    {
        in(duck_from, "duck_from");
        in(duck_full, "duck_full", duck_from + .1f);
        in(duck_attack, "duck_attack", .001f);
        in(duck_release, "duck_release", .001f);
        in(state_enter, "state_enter");
        in(state_leave, "state_leave");
        in(place_size, "place_size", .01f);
        in(ceiling, "ceiling");
    }
};
const Tuning::Table<SoundMixRowsData> g_sound_mix_rows{"engine_sound_mix_rows"};

constexpr pcstr MIX_SECTION = "mix";
constexpr pcstr ROOT_NAMES[] = { "effects", "music", "menu" };
static_assert(std::size(ROOT_NAMES) == SoundMixTable::ROOTS);
constexpr std::string_view OF_BUS = "bus_"; // a line of a state: bus_<name> = volume, highs

// The player's volumes a bus may have, by the last word of their console commands (snd_volume_<word>).
constexpr std::pair<pcstr, const float*> SLIDERS[] = {
    { "voices", &psSoundVVoices },
    { "ambience", &psSoundVAmbience },
    { "interface", &psSoundVInterface },
    { "radio", &psSoundVRadio },
};

// Whatever case a script or a file writes it in.
template <typename Row>
u8 named(const xr_vector<Row>& rows, const xr_string& name)
{
    const auto it = std::ranges::find_if(rows, [&name](const Row& row) { return !xr_stricmp(row.name.c_str(), name.c_str()); });
    return it != rows.end() ? u8(it - rows.begin()) : SoundMixTable::NONE;
}
} // namespace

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
    for (const pcstr name : ROOT_NAMES)
        m_buses.emplace_back().name = name;
    m_buses[EFFECTS].flat_room = 1.f;
    for (SoundRange& range : m_ranges)
        range.ceiling = g_sound_mix_rows->ceiling;
}

SoundMixTable::SoundMixTable(const CInifile& ini) : SoundMixTable()
{
    const auto each = [this, &ini](pcstr key, void (SoundMixTable::*read)(const CInifile&, const xr_string&)) {
        SoundTable::each_listed(
            ini, MIX_SECTION, key, [this, &ini, read](const xr_string& name) { (this->*read)(ini, name); });
    };
    // Those that are always there may have a row too.
    for (const pcstr root : ROOT_NAMES)
        if (ini.section_exist((xr_string("bus_") + root).c_str()))
            read_bus(ini, root);
    each("buses", &SoundMixTable::read_bus);
    each("ducking", &SoundMixTable::read_duck);
    each("places", &SoundMixTable::read_place);
    each("states", &SoundMixTable::read_state);
    each("limits", &SoundMixTable::read_limit);
    read_range(ini, SoundRanges::Headphones, "range_headphones");
    read_range(ini, SoundRanges::Speakers, "range_speakers");
    read_range(ini, SoundRanges::Night, "range_night");
}

void SoundMixTable::lay_over(CInifile& ini, const XMS::Assets::SoundMix& mix)
{
    for (const XMS::Assets::SoundMix::Row& row : mix.rows)
    {
        const pcstr section = row.section.c_str();
        if (!ini.section_exist(section))
            ini.xms_create_section(section, nullptr);
        for (const auto& [key, value] : row.lines)
            ini.xms_set_line(section, key.c_str(), value.c_str());

        bool listed = false;
        xr_string all;
        SoundTable::each_listed(ini, MIX_SECTION, row.list.c_str(), [&](const xr_string& name) {
            listed |= !xr_stricmp(name.c_str(), row.name.c_str());
            all += name + ", ";
        });
        if (!listed)
            ini.xms_set_line(MIX_SECTION, row.list.c_str(), (all + row.name).c_str());
    }
}

u8 SoundMixTable::find(const xr_string& bus) const { return named(m_buses, bus); }

u8 SoundMixTable::find_state(const xr_string& state) const { return named(m_states, state); }

u8 SoundMixTable::find_limit(const xr_string& limit) const { return named(m_limits, limit); }

u8 SoundMixTable::root(u8 bus) const
{
    while (bus >= ROOTS)
        bus = m_buses[bus].parent;
    return bus;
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
    if (const xr_string word = SoundTable::read_word(ini, s, "parent"); index >= ROOTS && !word.empty())
    {
        const u8 parent = find(word);
        if (parent < index)
            bus.parent = parent;
        else
            Msg("! [sound mix] [%s]: its parent is not listed before it - it belongs to the effects", s);
    }
    if (const auto decibels = SoundTable::read_number(ini, s, "volume"))
        bus.volume = decibels_to_gain(std::clamp(*decibels, -60.f, 12.f));
    if (const xr_string word = SoundTable::read_word(ini, s, "slider"); !word.empty())
    {
        const auto slider = std::ranges::find_if(SLIDERS, [&word](const auto& one) { return word == one.first; });
        if (slider != std::end(SLIDERS))
            bus.slider = slider->second;
        else
            Msg("! [sound mix] [%s]: there is no snd_volume_%s", s, word.c_str());
    }
    SoundTable::read_bounded(ini, s, "room", bus.room, 0.f, 1.f);
    SoundTable::read_bounded(ini, s, "flat_room", bus.flat_room, 0.f, 1.f);
    SoundTable::read_bounded(ini, s, "crossfade", bus.crossfade, 0.f, 10.f);
    SoundTable::read_bounded(ini, s, "fade_out", bus.fade_out, 0.f, 10.f);
    SoundTable::read_bounded(ini, s, "vary_pitch", bus.vary_pitch, 0.f, .2f);
    SoundTable::read_bounded(ini, s, "vary_level", bus.vary_level, 0.f, 12.f);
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
    const SoundMixRowsData& usual = *g_sound_mix_rows;
    SoundDuck duck;
    duck.name = name;
    duck.from = usual.duck_from;
    duck.full = usual.duck_full;
    duck.attack = usual.duck_attack;
    duck.release = usual.duck_release;
    const auto read_buses = [&](pcstr key, u32& buses) {
        SoundTable::each_listed(ini, s, key, [&](const xr_string& bus) {
            if (const u8 index = find(bus); index != NONE)
                buses |= 1u << index;
            else
                Msg("! [sound mix] [%s]: there is no bus '%s'", s, bus.c_str());
        });
    };
    read_buses("by", duck.by);
    read_buses("of", duck.of);
    SoundTable::read_bounded(ini, s, "from", duck.from, -100.f, 0.f);
    SoundTable::read_bounded(ini, s, "full", duck.full, -100.f, 0.f);
    SoundTable::read_bounded(ini, s, "amount", duck.amount, 0.f, 60.f);
    SoundTable::read_bounded(ini, s, "attack", duck.attack, .001f, 10.f);
    SoundTable::read_bounded(ini, s, "release", duck.release, .001f, 30.f);
    duck.full = std::max(duck.full, duck.from + .1f);
    if (duck.by && duck.of)
        m_ducks.push_back(std::move(duck));
}

void SoundMixTable::read_state(const CInifile& ini, const xr_string& name)
{
    const xr_string section = "state_" + name;
    pcstr s = section.c_str();
    if (!ini.section_exist(s))
    {
        Msg("! [sound mix] there is no [%s]", s);
        return;
    }
    if (m_states.size() == STATES)
    {
        Msg("! [sound mix] there are %u states at most, '%s' is left out", STATES, name.c_str());
        return;
    }
    SoundState state;
    state.name = name;
    state.enter = g_sound_mix_rows->state_enter;
    state.leave = g_sound_mix_rows->state_leave;
    SoundTable::read_bounded(ini, s, "enter", state.enter, 0.f, 60.f);
    SoundTable::read_bounded(ini, s, "leave", state.leave, 0.f, 60.f);
    const auto read_change = [&](pcstr key, SoundState::Change& change) {
        SoundTable::read_two(ini, s, key, change.volume, change.highs);
        change.volume = std::clamp(change.volume, 0.f, 4.f);
        change.highs = std::clamp(change.highs, 0.f, 1.f);
    };
    SoundTable::each_line(ini, s, [&](pcstr key, pcstr) {
        if (!std::string_view(key).starts_with(OF_BUS))
            return;
        SoundState::Change change;
        change.bus = find(key + OF_BUS.size());
        if (change.bus == NONE)
        {
            Msg("! [sound mix] [%s]: there is no bus '%s'", s, key + OF_BUS.size());
            return;
        }
        read_change(key, change);
        state.changes.push_back(change);
    });
    // Whatever sounds in the world and is not spoken of, the buses of modules too.
    if (ini.line_exist(s, "others"))
    {
        SoundState::Change others;
        read_change("others", others);
        for (others.bus = ROOTS; others.bus < m_buses.size(); ++others.bus)
            if (m_buses[others.bus].parent == EFFECTS && !std::ranges::contains(state.changes, others.bus, &SoundState::Change::bus))
                state.changes.push_back(others);
    }
    m_states.push_back(std::move(state));
}

void SoundMixTable::read_limit(const CInifile& ini, const xr_string& name)
{
    const xr_string section = "limit_" + name;
    pcstr s = section.c_str();
    const auto at_once = SoundTable::read_number(ini, s, "at_once");
    if (!at_once)
    {
        Msg("! [sound mix] there is no at_once of [%s]", s);
        return;
    }
    SoundLimit& limit = m_limits.emplace_back();
    limit.name = name;
    limit.at_once = u32(std::clamp(*at_once, 1.f, 1024.f));
    SoundTable::each_listed(ini, s, "types", [&](const xr_string& word) {
        if (u32 type; SoundNames::type_of(word.c_str(), type) && type)
            limit.types.push_back(type);
        else
            Msg("! [sound mix] [%s]: there is no type '%s'", s, word.c_str());
    });
}

u8 SoundMixTable::limit_of(u32 type) const
{
    // A module's stands after the game's, and goes over it.
    for (size_t i = m_limits.size(); i--;)
        if (std::ranges::any_of(m_limits[i].types, [type](u32 one) { return (type & one) == one; }))
            return u8(i);
    return NONE;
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
    place.size = g_sound_mix_rows->place_size;
    if (ini.line_exist(s, "at"))
        place.at = ini.r_fvector3(s, "at");
    SoundTable::read_bounded(ini, s, "size", place.size, .01f, 10.f);
    place.with_view = SoundTable::read_word(ini, s, "turns_with") == "view";
}

void SoundMixTable::read_range(const CInifile& ini, SoundRanges which, pcstr section)
{
    if (!ini.section_exist(section))
        return;
    SoundRange& range = m_ranges[u32(which)];
    SoundTable::read_bounded(ini, section, "ceiling", range.ceiling, -40.f, 0.f);
    SoundTable::read_bounded(ini, section, "loud", range.loud, -80.f, 0.f);
    SoundTable::read_bounded(ini, section, "loud_ratio", range.loud_ratio, 1.f, 100.f);
    SoundTable::read_bounded(ini, section, "quiet", range.quiet, -120.f, 0.f);
    SoundTable::read_bounded(ini, section, "quiet_ratio", range.quiet_ratio, 1.f, 100.f);
    SoundTable::read_bounded(ini, section, "raise", range.raise, 0.f, 24.f);
    range.quiet = std::min(range.quiet, range.loud);
}

u8 SoundMixTable::route(std::initializer_list<u8> asked, bool music) const
{
    for (const u8 bus : asked)
        if (bus != NONE && (root(bus) != EFFECTS) == music)
            return bus;
    return music ? MUSIC : EFFECTS;
}

u8 SoundMixTable::find_place(const xr_string& place) const { return named(m_places, place); }

SoundMixTable::Gains SoundMixTable::volumes() const
{
    const float effects = psSoundVEffects * psSoundVFactor * psSoundHeldEffects.share() * psSoundVShock;
    Gains gains{};
    for (u8 i = 0; i < m_buses.size(); ++i)
    {
        const SoundBus& bus = m_buses[i];
        const float parents = i == EFFECTS ? effects :
            i == MUSIC                     ? psSoundVMusic * psSoundHeldMusic.share() :
            i == MENU                      ? psSoundVMenu :
                                             gains[bus.parent];
        gains[i] = std::max(parents, 0.f) * bus.volume * (bus.slider ? *bus.slider : 1.f);
    }
    return gains;
}
