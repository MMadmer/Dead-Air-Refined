#include "stdafx.h"

#include "SoundAcoustics.h"
#include "SoundNames.h"
#include "SoundRender_Core.h"
#include "SoundRender_Source.h"

#include "xrCore/Hitches.h"
#include "xrXms/xms_assets.h"

// A module's description of a sound wins over what its .ogg states. A distance or a volume that only repeats the
// recording is no word of the author: the rule holds it like that of a sound nobody describes.
void CSoundRender_Source::describe(const XMS::Assets::Sound& s)
{
    const auto said = [](bool has, float value, float recorded) { return has && !fsimilar(value, recorded, EPS_L); };
    m_own_min = said(s.has_min, s.min_distance, m_header.recorded_min);
    m_own_max = said(s.has_max, s.max_distance, m_header.recorded_max);
    if (s.has_min)
        m_header.min_distance = s.min_distance;
    if (s.has_max)
        m_header.max_distance = s.max_distance;
    if (said(s.has_volume, s.volume, m_header.recorded_volume))
    {
        m_header.base_volume = s.volume;
        m_own_volume = 1.f;
    }
    if (s.has_ai)
        m_header.max_ai_distance = s.ai_distance;
    if (!s.bus.empty())
        m_bus = SoundRender->mix().find(s.bus);
    if (!s.rule.empty())
        m_own_rule = SoundRender->rules().find(s.rule);
    if (!s.rule.empty() && m_own_rule == SoundRules::NONE)
        Msg("! %s: there is no rule '%s' for a sound - its name and type tell", s.file.c_str(), s.rule.c_str());
    if (!s.has_type)
        return;

    u32 type = 0;
    for (const xr_string& word : s.type)
    {
        if (u32 one; SoundNames::type_of(word, one))
            type |= one;
        else
            Msg("! %s: '%s' is no sound type - left out", s.file.c_str(), word.c_str());
    }
    m_header.game_type = type;
}

bool CSoundRender_Source::load(pcstr name, SoundCatalog& catalog)
{
    const Hitches::Scope work(Hitches::Work::Sound, name);
    m_name = name;
    m_catalog = &catalog;

    const SoundRules& rules = SoundRender->rules();
    string_path path;
    if (!SoundRender->file_of(name, path))
    {
        Msg("~ SOUND: there is no '%s'", name);
        return false;
    }
    m_path = path;
    std::optional<SoundFindings> findings;
    if (!catalog.describe(path, m_header, &findings))
        return false;

    m_own_volume = m_header.base_volume;
    // A sound a module describes keeps its encoder's tags: its parameters are the description's.
    const XMS::Assets::Sound* described = XMS::Assets::FindSound(name);
    if (described)
        describe(*described);
    else if (!m_header.stated)
        Msg("! SOUND: %s states no parameters", path);
    if (m_own_rule == SoundRules::NONE)
        m_own_rule = rules.own(name);
    m_rule = rules.named(name);
    m_other_rule = rules.otherwise(name);

    const SoundRules::Cut cut = rules.cut(name);
    const auto frames = [this](float seconds) { return u16(std::min(seconds * float(m_header.rate), 65535.f)); };
    m_asked = { frames(cut.head), frames(cut.tail) };
    if (findings && findings->asked == m_asked)
    {
        m_findings = *findings;
        m_examined.store(Yes, std::memory_order_release);
    }

    if (m_header.max_ai_distance >= g_sound_reach->least && m_header.max_distance >= g_sound_reach->least)
        return true;
    Msg("! SOUND: %s cannot be played: it is heard no farther than %.2f m", path, m_header.max_distance);
    return false;
}

u8 CSoundRender_Source::rule(u8 used, u32 type) const
{
    for (const u8 known : { m_own_rule, used, m_rule, SoundRender->rules().typed(type) })
        if (known != SoundRules::NONE)
            return known;
    return m_other_rule;
}

void CSoundRender_Source::learn(const SoundFindings& findings)
{
    u8 unknown = No;
    if (!m_examined.compare_exchange_strong(unknown, Writing, std::memory_order_relaxed))
        return;
    m_findings = findings;
    m_examined.store(Yes, std::memory_order_release);
    m_catalog->learn(path(), findings);
}

float CSoundRender_Source::level(const SoundRule& rule, const CSoundRender_Source* beside) const
{
    float loudness = m_findings.loudness, peak = m_findings.peak;
    if (beside)
    {
        const SoundFindings& other = beside->m_findings;
        loudness = 10.f * std::log10(decibels_to_energy(loudness) + decibels_to_energy(other.loudness));
        peak = std::max(peak, other.peak);
    }
    return decibels_to_gain(rule.change(loudness + gain_to_decibels(m_own_volume), peak * m_own_volume));
}
