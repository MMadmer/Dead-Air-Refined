// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Rows.h"

#include <array>

namespace photo
{
namespace
{
constexpr Choice switched[] = {{"st_photo_off", 0.f}, {"st_photo_on", 1.f}};
constexpr Choice apertures[] = {{"st_photo_off", 0.f}, {"f/1", 1.f}, {"f/1.4", 1.4f}, {"f/2", 2.f}, {"f/2.8", 2.8f}, {"f/4", 4.f},
    {"f/5.6", 5.6f}, {"f/8", 8.f}, {"f/11", 11.f}, {"f/16", 16.f}};
constexpr Choice blades[] = {{"st_photo_blades_round", 0.f}, {"st_photo_blades_5", 5.f}, {"st_photo_blades_6", 6.f},
    {"st_photo_blades_8", 8.f}};
constexpr Choice films[] = {{"st_photo_film_usual", 0.f}, {"st_photo_film_mono", 1.f}, {"st_photo_film_sepia", 2.f},
    {"st_photo_film_faded", 3.f}, {"st_photo_film_silver", 4.f}, {"st_photo_film_cold", 5.f}, {"st_photo_film_slide", 6.f}};
constexpr Choice paces[] = {{"st_photo_pace_stands", 0.f}, {"st_photo_pace_tenth", 0.1f}, {"st_photo_pace_quarter", 0.25f},
    {"st_photo_pace_half", 0.5f}, {"st_photo_pace_usual", 1.f}};
constexpr Choice lamps[] = {{"1", 0.f}, {"2", 1.f}, {"3", 2.f}};
constexpr Choice colours[] = {{"st_photo_colour_white", 0.f}, {"st_photo_colour_warm", 1.f}, {"st_photo_colour_fire", 2.f},
    {"st_photo_colour_cold", 3.f}, {"st_photo_colour_moon", 4.f}, {"st_photo_colour_red", 5.f}, {"st_photo_colour_amber", 6.f},
    {"st_photo_colour_green", 7.f}, {"st_photo_colour_cyan", 8.f}, {"st_photo_colour_blue", 9.f}, {"st_photo_colour_violet", 10.f}};
constexpr Choice aspects[] = {{"st_photo_aspect_screen", 0.f}, {"21:9", 21.f / 9.f}, {"2.39:1", 2.39f}, {"16:9", 16.f / 9.f},
    {"3:2", 1.5f}, {"4:3", 4.f / 3.f}, {"1:1", 1.f}, {"4:5", 0.8f}, {"9:16", 9.f / 16.f}};
constexpr Choice guides[] = {{"st_photo_off", 0.f}, {"st_photo_guides_thirds", 1.f}, {"st_photo_guides_golden", 2.f},
    {"st_photo_guides_centre", 3.f}};

constexpr RowInfo scale(Page page, pcstr id, float usual, float least, float most, u16 steps, Unit unit, bool even = true)
{
    return {page, id, Kind::Scale, usual, least, most, steps, even, unit};
}
// -100 to 100 %, as the light and the colours are turned.
constexpr RowInfo turned(Page page, pcstr id) { return scale(page, id, 0.f, -1.f, 1.f, 40, Unit::Percent); }
constexpr RowInfo share(Page page, pcstr id, float usual) { return scale(page, id, usual, 0.f, 1.f, 20, Unit::Percent); }
constexpr RowInfo choice(Page page, pcstr id, std::span<const Choice> choices, float usual = 0.f)
{
    return {page, id, Kind::Choice, usual, 0.f, 0.f, 0, true, Unit::None, choices};
}
constexpr RowInfo toggle(Page page, pcstr id, bool usual)
{
    return {page, id, Kind::Switch, usual ? 1.f : 0.f, 0.f, 1.f, 1, true, Unit::None, switched};
}
constexpr RowInfo act(Page page, pcstr id) { return {page, id, Kind::Act}; }

// As Row has them.
constexpr RowInfo rows[] = {
    scale(Page::Camera, "lens", 24.f, 8.f, 300.f, 72, Unit::Millimetres, false),
    scale(Page::Camera, "roll", 0.f, -180.f, 180.f, 360, Unit::Degrees),
    scale(Page::Camera, "speed", 3.f, 0.1f, 30.f, 40, Unit::MetresASecond, false),
    toggle(Page::Camera, "walls", false),
    act(Page::Camera, "home"),

    choice(Page::Focus, "aperture", apertures),
    scale(Page::Focus, "focus", 0.f, 0.15f, 500.f, 120, Unit::Metres, false),
    choice(Page::Focus, "blades", blades),
    share(Page::Focus, "fringes", 0.f),

    scale(Page::Light, "exposure", 0.f, -4.f, 4.f, 32, Unit::Stops),
    turned(Page::Light, "contrast"),
    turned(Page::Light, "highlights"),
    turned(Page::Light, "shadows"),
    turned(Page::Light, "saturation"),
    turned(Page::Light, "warmth"),
    turned(Page::Light, "tint"),
    scale(Page::Light, "bloom", 1.f, 0.f, 3.f, 30, Unit::Percent),

    choice(Page::Film, "film", films),
    share(Page::Film, "film_share", 1.f),
    share(Page::Film, "vignette", 0.f),
    share(Page::Film, "grain", 0.f),

    choice(Page::World, "pace", paces),
    act(Page::World, "moment"),
    scale(Page::World, "hour", 0.f, 0.f, 24.f, 144, Unit::Clock),
    choice(Page::World, "weather", {}),
    turned(Page::World, "fog"),

    toggle(Page::Scene, "player", true),
    toggle(Page::Scene, "weapon", true),
    choice(Page::Scene, "pose", {}),
    share(Page::Scene, "pose_moment", 0.f),
    scale(Page::Scene, "turn", 0.f, -180.f, 180.f, 72, Unit::Degrees),
    act(Page::Scene, "place"),
    toggle(Page::Scene, "people", true),
    toggle(Page::Scene, "monsters", true),

    choice(Page::Lamps, "lamp", lamps),
    toggle(Page::Lamps, "lamp_on", false),
    scale(Page::Lamps, "lamp_brightness", 1.f, 0.1f, 10.f, 40, Unit::Percent, false),
    choice(Page::Lamps, "lamp_colour", colours),
    scale(Page::Lamps, "lamp_range", 12.f, 1.f, 60.f, 40, Unit::Metres, false),
    scale(Page::Lamps, "lamp_angle", 70.f, 10.f, 160.f, 30, Unit::Degrees),
    toggle(Page::Lamps, "lamp_shadow", true),
    act(Page::Lamps, "lamp_place"),

    choice(Page::Frame, "aspect", aspects),
    choice(Page::Frame, "guides", guides),
    act(Page::Frame, "reset"),
};
static_assert(std::size(rows) == size_t(Row::Count));

constexpr pcstr pages[] = {"camera", "focus", "light", "film", "world", "scene", "lamps", "frame"};
static_assert(std::size(pages) == size_t(Page::Count));

constexpr pcstr units[] = {nullptr, nullptr, "st_photo_unit_stops", "st_photo_unit_degrees", "st_photo_unit_millimetres",
    "st_photo_unit_metres", "st_photo_unit_metres_a_second", nullptr};
} // namespace

const RowInfo& info(Row row) { return rows[size_t(row)]; }
pcstr page_id(Page page) { return pages[size_t(page)]; }
pcstr unit_words(Unit unit) { return units[size_t(unit)]; }

float RowInfo::At(float share) const
{
    share = std::clamp(share, 0.f, 1.f);
    return even ? least + (most - least) * share : least * std::pow(most / least, share);
}

float RowInfo::ShareOf(float value) const
{
    value = std::clamp(value, least, most);
    return even ? (value - least) / (most - least) : std::log(value / least) / std::log(most / least);
}

float RowInfo::Stepped(float value, int by) const
{
    const float mark = ShareOf(value) * float(steps);
    // From between two marks the first step is to the nearest of them that way.
    const float from = std::abs(mark - std::round(mark)) < 0.02f ? std::round(mark) : by > 0 ? std::floor(mark) : std::ceil(mark);
    return At((from + float(by)) / float(steps));
}

xr_string written(float value, Unit unit)
{
    string32 text;
    switch (unit)
    {
    case Unit::Percent: xr_sprintf(text, "%d %%", int(std::lround(value * 100.f))); break;
    case Unit::Stops: xr_sprintf(text, "%+.2f", value); break;
    case Unit::Degrees: xr_sprintf(text, "%d", int(std::lround(value))); break;
    case Unit::Clock:
    {
        const int minutes = int(std::lround(value * 60.f)) % (24 * 60);
        xr_sprintf(text, "%02d:%02d", minutes / 60, minutes % 60);
        break;
    }
    case Unit::Metres:
    case Unit::MetresASecond: xr_sprintf(text, value < 10.f ? "%.2f" : value < 100.f ? "%.1f" : "%.0f", value); break;
    default: xr_sprintf(text, "%d", int(std::lround(value))); break;
    }
    return text;
}
} // namespace photo
