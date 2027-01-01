// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Session.h"

#include "Look.h"

#include "xrCore/Tuning.h"

namespace photo
{
namespace
{
constexpr float day = 24.f;

struct PictureData
{
    u32 frames_before, frames_after;
    float moment, longest_frame, first_aperture, fog_power, body_radius, floor_from;
    void Read(const Tuning::Section& in)
    {
        in(frames_before, "frames_before");
        in(frames_after, "frames_after");
        in(moment, "moment");
        in(first_aperture, "first_aperture");
        in(fog_power, "fog_power");
        in(body_radius, "body_radius");
        in(floor_from, "floor_from");
        in.beside("engine_photo_flight")(longest_frame, "longest_frame");
    }
};
const Tuning::Table<PictureData> g_picture{"engine_photo_picture"};

float fov_of(float millimetres) { return rad2deg(2.f * std::atan(12.f / millimetres)); }
float lens_of(float fov) { return 12.f / std::tan(deg2rad(fov) * 0.5f); }

bool of_lamp(Row row) { return row >= Row::LampOn && row <= Row::LampShadow; }

Eye at_start(const World& world)
{
    Eye eye = world.Start();
    const RowInfo& lens = info(Row::Lens);
    eye.fov = fov_of(std::clamp(lens_of(eye.fov), lens.least, lens.most));
    return eye;
}
} // namespace

Session::Session(World& world) : m_world(world), m_start(at_start(world)), m_eye(m_start), m_hour(world.Hour())
{
    usual_values();
    g_look = {};
    g_look.on = true;
    apply_look();
    m_world.SetPace(0.f);
}

Session::~Session() { g_look = {}; }

void Session::usual_values()
{
    for (size_t i = 0; i < m_values.size(); ++i)
        m_values[i] = info(Row(i)).usual;
    for (Light& light : m_lamps)
    {
        light = {};
        for (size_t i = 0; i < light.values.size(); ++i)
            light.values[i] = info(Row(size_t(Row::LampOn) + i)).usual;
    }
    value(Row::Lens) = lens_of(m_eye.fov);
}

bool Session::Frame(const Hands& hands, float seconds)
{
    if (!m_world.Holds())
        return false;
    if (m_moment > 0.f)
    {
        m_moment -= seconds;
        if (m_moment <= 0.f)
            m_world.SetPace(Pace());
    }

    // The camera stands while the picture gathers.
    if (!m_shot)
    {
        const Fvector flown = m_flight.Fly(m_eye, hands, ValueOf(Row::Speed), std::min(seconds, g_picture->longest_frame));
        const Fvector way = within_reach(m_eye.place, flown, m_start.place, m_world.Reach());
        value(Row::Roll) = rad2deg(m_eye.roll);
        if (way.square_magnitude() > 0.f)
            m_eye.place = m_world.Go(m_eye, way, ValueOf(Row::Walls) != 0.f);
    }
    else if (m_shot++ == g_picture->frames_before)
    {
        m_world.Shoot();
        ++m_shots;
    }
    else if (m_shot > g_picture->frames_before + g_picture->frames_after)
    {
        m_shot = 0;
        g_look.fine = false;
    }
    m_world.Show(m_eye);
    return true;
}

// ---- the panel

float& Session::value(Row row)
{
    return of_lamp(row) ? m_lamps[size_t(m_values[size_t(Row::Lamp)])].values[size_t(row) - size_t(Row::LampOn)] : m_values[size_t(row)];
}

float Session::ValueOf(Row row) const
{
    return row == Row::Hour ? m_world.Hour() : const_cast<Session*>(this)->value(row);
}

float Session::ShareOf(Row row) const
{
    const RowInfo& about = info(row);
    const float now = ValueOf(row);
    return about.kind == Kind::Scale && now >= about.least ? about.ShareOf(now) : 0.f;
}

u32 Session::choices(Row row) const
{
    switch (row)
    {
    case Row::Weather: return u32(m_world.Weathers().size());
    case Row::Pose: return u32(m_world.Poses().size());
    default: return u32(info(row).choices.size());
    }
}

Session::Words Session::WordsOf(Row row) const
{
    const RowInfo& about = info(row);
    const float now = ValueOf(row);
    if (about.kind == Kind::Act)
        return {};
    if (about.kind == Kind::Scale)
    {
        if (row == Row::Focus && now <= 0.f)
            return {"st_photo_focus_auto"};
        return {written(now, about.unit), unit_words(about.unit)};
    }
    if (about.choices.empty())
    {
        const std::span<const shared_str> names = row == Row::Weather ? m_world.Weathers() : m_world.Poses();
        return {size_t(now) < names.size() ? names[size_t(now)].c_str() : ""};
    }
    for (const Choice& one : about.choices)
    {
        if (fsimilar(one.value, now))
            return {one.words};
    }
    return {};
}

bool Session::Serves(Row row) const
{
    const auto on = [this](Row other) { return ValueOf(other) != 0.f; };
    switch (row)
    {
    case Row::Focus:
    case Row::Blades: return on(Row::Aperture);
    case Row::FilmShare: return on(Row::Film);
    case Row::Moment: return !on(Row::Pace);
    case Row::Weather: return choices(row) > 1;
    case Row::Weapon: return on(Row::Player);
    case Row::Pose: return on(Row::Player) && m_world.CanPose() && choices(row) > 1;
    case Row::PoseMoment: return Serves(Row::Pose) && on(Row::Pose);
    case Row::Turn:
    case Row::Place: return on(Row::Player) && m_world.CanPose();
    case Row::LampBrightness:
    case Row::LampColour:
    case Row::LampRange:
    case Row::LampAngle:
    case Row::LampShadow:
    case Row::LampPlace: return on(Row::LampOn);
    default: return true;
    }
}

void Session::Step(Row row, int by)
{
    const RowInfo& about = info(row);
    const float now = ValueOf(row);
    if (!by || about.kind == Kind::Act)
        return;
    if (about.kind == Kind::Switch)
        return set(row, now != 0.f ? 0.f : 1.f);
    if (about.kind == Kind::Choice)
    {
        const int count = int(choices(row));
        if (!count)
            return;
        int at = int(now);
        if (!about.choices.empty())
            at = int(std::ranges::find_if(about.choices, [&](const Choice& one) { return fsimilar(one.value, now); }) - about.choices.begin());
        at = ((at + by) % count + count) % count;
        return set(row, about.choices.empty() ? float(at) : about.choices[at].value);
    }
    if (row == Row::Focus)
    {
        // Below the nearest it finds the distance by itself, and from there it goes on from what it has found.
        if (now <= 0.f)
            return by > 0 ? FocusAt(g_look.focus_at) : void();
        if (by < 0 && now <= about.least * 1.01f)
            return set(row, 0.f);
    }
    if (row == Row::Hour)
    {
        const float step = day / float(about.steps);
        return set(row, std::fmod((std::round(now / step) + float(by)) * step + day, day));
    }
    set(row, about.Stepped(now, by));
}

void Session::SetShare(Row row, float share)
{
    const RowInfo& about = info(row);
    if (about.kind == Kind::Scale)
        set(row, about.At(std::round(std::clamp(share, 0.f, 1.f) * float(about.steps)) / float(about.steps)));
}

void Session::set(Row row, float to)
{
    value(row) = to;
    apply(row);
}

void Session::apply(Row row)
{
    const float now = ValueOf(row);
    switch (row)
    {
    case Row::Lens: m_eye.fov = fov_of(now); break;
    case Row::Roll: m_eye.roll = deg2rad(now); break;
    case Row::Pace:
        if (now > 0.f)
            m_last_pace = now;
        m_moment = 0.f;
        m_world.SetPace(now);
        break;
    case Row::Hour: m_world.SetHour(m_values[size_t(row)]); break;
    case Row::Weather: m_world.SetWeather(u32(now)); break;
    case Row::Player: m_world.SetShown(Cast::Player, now != 0.f); break;
    case Row::Weapon: m_world.SetShown(Cast::Weapon, now != 0.f); break;
    case Row::People: m_world.SetShown(Cast::People, now != 0.f); break;
    case Row::Monsters: m_world.SetShown(Cast::Monsters, now != 0.f); break;
    case Row::Pose:
    case Row::PoseMoment:
    case Row::Turn: apply_stand(); break;
    default:
        if (of_lamp(row))
            apply_lamp(u32(ValueOf(Row::Lamp)));
        else
            apply_look();
    }
}

void Session::apply_look() const
{
    Look& look = g_look;
    look.aperture = ValueOf(Row::Aperture);
    look.focus = ValueOf(Row::Focus);
    look.blades = u32(ValueOf(Row::Blades));
    look.fringes = ValueOf(Row::Fringes);
    look.exposure = ValueOf(Row::Exposure);
    look.contrast = ValueOf(Row::Contrast);
    look.highlights = ValueOf(Row::Highlights);
    look.shadows = ValueOf(Row::Shadows);
    look.saturation = ValueOf(Row::Saturation);
    look.warmth = ValueOf(Row::Warmth);
    look.tint = ValueOf(Row::Tint);
    look.bloom = ValueOf(Row::Bloom);
    look.vignette = ValueOf(Row::Vignette);
    look.grain = ValueOf(Row::Grain);
    look.film = Look::Film(u32(ValueOf(Row::Film)));
    look.film_share = ValueOf(Row::FilmShare);
    look.fog = std::exp2(-g_picture->fog_power * ValueOf(Row::Fog));
    look.aspect = ValueOf(Row::Aspect);
}

void Session::apply_lamp(u32 lamp)
{
    Light& light = m_lamps[lamp];
    const auto of = [&](Row row) { return light.values[size_t(row) - size_t(Row::LampOn)]; };
    if (of(Row::LampOn) == 0.f)
        return m_world.SetLamp(lamp, nullptr);
    if (!light.placed)
    {
        light.from = m_eye;
        light.placed = true;
    }
    const float angle = of(Row::LampAngle);
    const Lamp burning{
        .place = light.from.place,
        .heading = light.from.heading,
        .pitch = light.from.pitch,
        .colour = lamp_colour(of(Row::LampColour)).mul(of(Row::LampBrightness)),
        .range = of(Row::LampRange),
        .angle = angle >= info(Row::LampAngle).most ? PI_MUL_2 : deg2rad(angle),
        .shadow = of(Row::LampShadow) != 0.f,
    };
    m_world.SetLamp(lamp, &burning);
}

void Session::apply_stand()
{
    m_world.SetStand({u32(ValueOf(Row::Pose)), ValueOf(Row::PoseMoment), deg2rad(ValueOf(Row::Turn)), m_player_at});
}

void Session::Act(Row row)
{
    switch (row)
    {
    case Row::Home:
        m_eye = m_start;
        m_flight.Stop();
        value(Row::Lens) = lens_of(m_eye.fov);
        value(Row::Roll) = rad2deg(m_eye.roll);
        break;
    case Row::Moment:
        m_moment = g_picture->moment;
        m_world.SetPace(1.f);
        break;
    case Row::Place:
    {
        const Fvector ray = m_eye.Ray(g_look.focus_at, m_world.Wide());
        if (auto at = m_world.Meet(m_eye.place, ray))
        {
            // Before the wall, and with his feet on the floor.
            at->mad(ray, -g_picture->body_radius);
            const Fvector above{at->x, at->y + g_picture->floor_from, at->z};
            m_player_at = m_world.Meet(above, {0.f, -1.f, 0.f}).value_or(*at);
            apply_stand();
        }
        break;
    }
    case Row::LampPlace:
    {
        const u32 lamp = u32(ValueOf(Row::Lamp));
        m_lamps[lamp].from = m_eye;
        m_lamps[lamp].placed = true;
        apply_lamp(lamp);
        break;
    }
    case Row::Reset: Reset(); break;
    default:
        if (info(row).kind != Kind::Scale)
            Step(row, 1);
    }
}

void Session::Reset()
{
    const float pace = Pace();
    m_eye.fov = m_start.fov;
    m_eye.roll = m_start.roll;
    usual_values();
    value(Row::Roll) = rad2deg(m_eye.roll);
    value(Row::Hour) = m_hour;
    m_player_at.reset();
    g_look.focus_at.set(0.5f, 0.5f);
    for (const Row row : {Row::Hour, Row::Weather, Row::Player, Row::Weapon, Row::People, Row::Monsters, Row::Pose, Row::Exposure})
        apply(row);
    for (u32 lamp = 0; lamp < LampCount; ++lamp)
        apply_lamp(lamp);
    // The world goes on as it went.
    value(Row::Pace) = pace;
}

// ---- the keys

void Session::RunOrStop() { set(Row::Pace, Pace() > 0.f ? 0.f : m_last_pace); }

void Session::Hasten(int by)
{
    const std::span<const Choice> paces = info(Row::Pace).choices;
    if (paces.empty())
        return;
    const auto at = std::ranges::find_if(paces, [now = Pace()](const Choice& one) { return fsimilar(one.value, now); }) - paces.begin();
    set(Row::Pace, paces[std::clamp<ptrdiff_t>(at + by, 0, std::ssize(paces) - 1)].value);
}

void Session::NextPace()
{
    const std::span<const Choice> paces = info(Row::Pace).choices;
    if (paces.size() > 1)
        Pace() >= paces.back().value ? set(Row::Pace, paces[1].value) : Hasten(1);
}

void Session::FocusAt(const Fvector2& point)
{
    g_look.focus_at = point;
    const auto met = m_world.Meet(m_eye.place, m_eye.Ray(point, m_world.Wide()));
    const RowInfo& about = info(Row::Focus);
    // The lens counts along its own way, not along the ray.
    const float distance = met ? Fvector().sub(*met, m_eye.place).dotproduct(m_eye.Frame().k) : about.most;
    if (ValueOf(Row::Aperture) == 0.f)
        value(Row::Aperture) = g_picture->first_aperture;
    set(Row::Focus, std::clamp(distance, about.least, about.most));
}

void Session::Shoot()
{
    if (m_shot)
        return;
    m_shot = 1;
    m_flight.Stop();
    g_look.fine = true;
}
} // namespace photo
