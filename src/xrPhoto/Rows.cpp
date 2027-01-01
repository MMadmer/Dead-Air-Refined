// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Rows.h"

#include "xrCore/Tuning.h"

#include <array>

namespace photo
{
namespace
{
constexpr Choice switched[] = {{"st_photo_off", 0.f}, {"st_photo_on", 1.f}};
constexpr Choice films[] = {{"st_photo_film_usual", 0.f}, {"st_photo_film_mono", 1.f}, {"st_photo_film_sepia", 2.f},
    {"st_photo_film_faded", 3.f}, {"st_photo_film_silver", 4.f}, {"st_photo_film_cold", 5.f}, {"st_photo_film_slide", 6.f}};
constexpr Choice lamps[] = {{"1", 0.f}, {"2", 1.f}, {"3", 2.f}};
constexpr Choice guides[] = {{"st_photo_off", 0.f}, {"st_photo_guides_thirds", 1.f}, {"st_photo_guides_golden", 2.f},
    {"st_photo_guides_centre", 3.f}};

// Without ends of its own it has them, and its usual value, in the data.
constexpr RowInfo scale(Page page, pcstr id, Unit unit, bool even = true, float usual = 0.f, float least = 0.f, float most = 0.f)
{
    return {page, id, Kind::Scale, usual, least, most, 0, even, unit};
}
// -100 to 100 %, as the light and the colours are turned.
constexpr RowInfo turned(Page page, pcstr id) { return scale(page, id, Unit::Percent, true, 0.f, -1.f, 1.f); }
constexpr RowInfo share(Page page, pcstr id, float usual) { return scale(page, id, Unit::Percent, true, usual, 0.f, 1.f); }
constexpr RowInfo choice(Page page, pcstr id, std::span<const Choice> choices = {})
{
    return {page, id, Kind::Choice, 0.f, 0.f, 0.f, 0, true, Unit::None, choices};
}
constexpr RowInfo toggle(Page page, pcstr id, bool usual)
{
    return {page, id, Kind::Switch, usual ? 1.f : 0.f, 0.f, 1.f, 1, true, Unit::None, switched};
}
constexpr RowInfo act(Page page, pcstr id) { return {page, id, Kind::Act}; }

// As Row has them; the steps, and the choices that are not here, come from the data.
constexpr RowInfo plan[] = {
    scale(Page::Camera, "lens", Unit::Millimetres, false),
    scale(Page::Camera, "roll", Unit::Degrees, true, 0.f, -180.f, 180.f),
    scale(Page::Camera, "speed", Unit::MetresASecond, false),
    toggle(Page::Camera, "walls", false),
    act(Page::Camera, "home"),

    choice(Page::Focus, "aperture"),
    scale(Page::Focus, "focus", Unit::Metres, false),
    choice(Page::Focus, "blades"),
    share(Page::Focus, "fringes", 0.f),

    scale(Page::Light, "exposure", Unit::Stops),
    turned(Page::Light, "contrast"),
    turned(Page::Light, "highlights"),
    turned(Page::Light, "shadows"),
    turned(Page::Light, "saturation"),
    turned(Page::Light, "warmth"),
    turned(Page::Light, "tint"),
    scale(Page::Light, "bloom", Unit::Percent),

    choice(Page::Film, "film", films),
    share(Page::Film, "film_share", 1.f),
    share(Page::Film, "vignette", 0.f),
    share(Page::Film, "grain", 0.f),

    choice(Page::World, "pace"),
    act(Page::World, "moment"),
    scale(Page::World, "hour", Unit::Clock, true, 0.f, 0.f, 24.f),
    choice(Page::World, "weather"),
    turned(Page::World, "fog"),

    toggle(Page::Scene, "player", true),
    toggle(Page::Scene, "weapon", true),
    choice(Page::Scene, "pose"),
    share(Page::Scene, "pose_moment", 0.f),
    scale(Page::Scene, "turn", Unit::Degrees, true, 0.f, -180.f, 180.f),
    act(Page::Scene, "place"),
    toggle(Page::Scene, "people", true),
    toggle(Page::Scene, "monsters", true),

    choice(Page::Lamps, "lamp", lamps),
    toggle(Page::Lamps, "lamp_on", false),
    scale(Page::Lamps, "lamp_brightness", Unit::Percent, false),
    choice(Page::Lamps, "lamp_colour"),
    scale(Page::Lamps, "lamp_range", Unit::Metres, false),
    scale(Page::Lamps, "lamp_angle", Unit::Degrees),
    toggle(Page::Lamps, "lamp_shadow", true),
    act(Page::Lamps, "lamp_place"),

    choice(Page::Frame, "aspect"),
    choice(Page::Frame, "guides", guides),
    act(Page::Frame, "reset"),
};
static_assert(std::size(plan) == size_t(Row::Count));

constexpr pcstr pages[] = {"camera", "focus", "light", "film", "world", "scene", "lamps", "frame"};
static_assert(std::size(pages) == size_t(Page::Count));

constexpr pcstr units[] = {nullptr, nullptr, "st_photo_unit_stops", "st_photo_unit_degrees", "st_photo_unit_millimetres",
    "st_photo_unit_metres", "st_photo_unit_metres_a_second", nullptr};

// The choices a row has in the data. The words of a Choice are those kept here.
struct Listed
{
    xr_vector<shared_str> words;
    xr_vector<Choice> choices;

    void Add(const shared_str& text, float value)
    {
        words.push_back(text);
        choices.push_back({text.c_str(), value});
    }
    void Read(const Tuning::Section& in, pcstr row)
    {
        string64 key;
        xr_vector<float> values;
        xr_vector<shared_str> texts;
        in(values, strconcat(key, row, "_values"));
        in(texts, strconcat(key, row, "_words"));
        for (size_t i = 0; i < std::min(values.size(), texts.size()); ++i)
            Add(texts[i], values[i]);
    }
};

struct Panel
{
    std::array<RowInfo, std::size(plan)> rows{};
    Listed apertures, blades, paces, aspects, colours;
    xr_vector<Fvector> lights; // of the colours

    void Read(const Tuning::Section& in)
    {
        std::ranges::copy(plan, rows.begin());
        u16 turned_steps{1}, share_steps{1};
        in(turned_steps, "turned_steps", 1);
        in(share_steps, "share_steps", 1);
        for (RowInfo& row : rows)
        {
            if (row.kind != Kind::Scale)
                continue;
            string64 key;
            if (row.least == row.most)
            {
                in(row.usual, row.id);
                Fvector2 ends{};
                in(ends, strconcat(key, row.id, "_range"), row.even ? -flt_max : EPS, flt_max);
                row.least = ends.x;
                row.most = std::max(ends.y, ends.x + EPS_L);
            }
            else if (row.unit == Unit::Percent)
            {
                row.steps = row.least < 0.f ? turned_steps : share_steps;
                continue;
            }
            in(row.steps, strconcat(key, row.id, "_steps"), 1);
        }

        apertures.Read(in, "aperture");
        blades.Read(in, "blades");
        paces.Read(in, "pace");
        aspects.Read(in, "aspect");
        xr_vector<shared_str> names;
        in(names, "lamp_colours");
        const Tuning::Section of_lamps = in.beside("engine_photo_lamp_colours");
        for (const shared_str& name : names)
        {
            string128 words;
            colours.Add(strconcat(words, "st_photo_colour_", name.c_str()), float(lights.size()));
            of_lamps(lights.emplace_back(), name.c_str());
        }
        const auto offer = [this](Row row, const Listed& listed) { rows[size_t(row)].choices = listed.choices; };
        offer(Row::Aperture, apertures);
        offer(Row::Blades, blades);
        offer(Row::Pace, paces);
        offer(Row::Aspect, aspects);
        offer(Row::LampColour, colours);
    }
};
const Tuning::Table<Panel> g_panel{"engine_photo_rows"};
} // namespace

const RowInfo& info(Row row) { return g_panel->rows[size_t(row)]; }
Fvector lamp_colour(float value)
{
    const xr_vector<Fvector>& lights = g_panel->lights;
    return size_t(value) < lights.size() ? lights[size_t(value)] : Fvector{1.f, 1.f, 1.f};
}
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
