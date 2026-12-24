// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Timeline.h"
#include "env/Weather.h"

namespace
{
constexpr pcstr track_section = "track_";
constexpr pcstr engine_tracks[env::Timeline::track_count] = {"wind", "clouds", "rain", "lightning", "haze", "shade"};

// The time of a key: hours, minutes and seconds.
bool read_time(pcstr text, float& seconds)
{
    int h, m, s;
    if (sscanf(text, "%d:%d:%d", &h, &m, &s) != 3)
        return false;
    seconds = float(h * 3600 + m * 60 + s);
    return true;
}
} // namespace

namespace env
{
float Timeline::Curve::At(float time) const
{
    if (points.empty())
        return 0.f;
    // (Of two points of one moment the later one holds from it on.)
    const auto next = std::upper_bound(points.begin(), points.end(), time, [](float value, const Point& p) { return value < p.time; });
    if (next == points.begin())
        return next->value;
    const Point& before = *std::prev(next);
    if (next == points.end())
        return before.value;
    return before.value + (next->value - before.value) * (time - before.time) / (next->time - before.time);
}

void Timeline::Load(const CInifile& config, Weather& weather, pcstr effect, float length)
{
    if (!config.section_exist("phases"))
        return;

    for (const auto& [name, value] : config.r_section("phases").Data)
    {
        pcstr line = value.size() ? value.c_str() : "";
        Phase phase;
        phase.name = name;
        if (!read_time(line, phase.begin))
        {
            Msg("! [weather] %s: the phase [%s] has no time: %s", effect, name.c_str(), line);
            continue;
        }
        string256 ambient;
        if (_GetItemCount(line) > 1 && *_GetItem(line, 1, ambient))
            phase.ambient = weather.Ambient(ambient);
        m_phases.push_back(phase);
    }
    std::stable_sort(m_phases.begin(), m_phases.end(), [](const Phase& x, const Phase& y) { return x.begin < y.begin; });

    if (config.section_exist("timeline"))
    {
        if (config.line_exist("timeline", "length"))
            read_time(config.r_string("timeline", "length"), length);
        const float from = deg2rad(READ_IF_EXISTS((&config), r_float, "timeline", "from", 0.f));
        const float speed = READ_IF_EXISTS((&config), r_float, "timeline", "speed", 0.f);
        // (North is +z and east +x: what comes from a side goes to the opposite one.)
        m_way.set(-_sin(from), -_cos(from));
        m_seconds_a_metre = speed > EPS ? 1.f / speed : 0.f;
        if (pcstr bolts = READ_IF_EXISTS((&config), r_string, "timeline", "bolts", nullptr); bolts && *bolts)
            m_bolts = weather.Bolts(bolts);
    }
    for (size_t i = 0; i < m_phases.size(); ++i)
        m_phases[i].end = i + 1 < m_phases.size() ? m_phases[i + 1].begin : std::max(length, m_phases[i].begin);

    const auto keep = [&](pcstr section)
    {
        if (config.section_exist(section))
            for (const auto& [key, value] : config.r_section(section).Data)
                m_text.push_back({section, key, value});
    };
    keep("timeline");
    keep("phases");
    for (const auto& section : config.sections())
    {
        pcstr name = section->Name.c_str();
        if (strncmp(name, track_section, xr_strlen(track_section)) != 0)
            continue;
        keep(name);
        pcstr track = name + xr_strlen(track_section);
        const auto known = std::find_if(std::begin(engine_tracks), std::end(engine_tracks), [&](pcstr t) { return !xr_strcmp(t, track); });
        Curve& curve = known != std::end(engine_tracks) ? m_engine[known - std::begin(engine_tracks)] : m_own.emplace_back();
        curve.name = track;
        LoadTrack(config, name, effect, curve);
    }
}

// A line of a track is a phase and its values: one is held through it, several are spread evenly over it, and `0.3:value`
// says itself where in the phase it stands; to either side of what is said the nearest value holds. A phase the track does
// not name has 0.
void Timeline::LoadTrack(const CInifile& config, pcstr section, pcstr effect, Curve& curve) const
{
    for (const Phase& phase : m_phases)
    {
        pcstr values = config.line_exist(section, phase.name.c_str()) ? config.r_string(section, phase.name.c_str()) : "0";
        const int count = _GetItemCount(values);
        xr_vector<Point> points;
        for (int i = 0; i < count; ++i)
        {
            string64 item;
            _GetItem(values, i, item);
            float place = count > 1 ? float(i) / float(count - 1) : 0.f;
            pcstr value = item;
            if (pcstr colon = strchr(item, ':'))
            {
                place = clampr(float(atof(item)), 0.f, 1.f);
                value = colon + 1;
            }
            points.push_back({phase.begin + place * (phase.end - phase.begin), float(atof(value))});
        }
        if (points.empty())
            points.push_back({phase.begin, 0.f});
        std::stable_sort(points.begin(), points.end(), [](const Point& x, const Point& y) { return x.time < y.time; });
        curve.points.push_back({phase.begin, points.front().value});
        curve.points.insert(curve.points.end(), points.begin(), points.end());
        curve.points.push_back({phase.end, points.back().value});
    }

    for (const auto& [key, value] : config.r_section(section).Data)
        if (!Find(key.c_str()))
            Msg("! [weather] %s: [%s] names a phase there is none of: %s", effect, section, key.c_str());
}

void Timeline::Save(CInifile& config) const
{
    for (const Line& line : m_text)
        config.w_string(line.section.c_str(), line.key.c_str(), line.value.c_str());
}

const Timeline::Phase* Timeline::At(float time) const
{
    if (m_phases.empty() || time >= m_phases.back().end)
        return nullptr;
    const auto next = std::upper_bound(m_phases.begin(), m_phases.end(), time, [](float value, const Phase& p) { return value < p.begin; });
    return next == m_phases.begin() ? nullptr : &*std::prev(next);
}

const Timeline::Phase* Timeline::Find(pcstr phase) const
{
    const auto it = std::find_if(m_phases.begin(), m_phases.end(), [&](const Phase& p) { return !xr_strcmp(p.name, phase); });
    return it == m_phases.end() ? nullptr : &*it;
}

float Timeline::Value(pcstr track, float time) const
{
    for (u32 i = 0; i < track_count; ++i)
        if (!xr_strcmp(engine_tracks[i], track))
            return m_engine[i].At(time);
    const auto it = std::find_if(m_own.begin(), m_own.end(), [&](const Curve& c) { return !xr_strcmp(c.name, track); });
    return it == m_own.end() ? 0.f : it->At(time);
}
} // namespace env
