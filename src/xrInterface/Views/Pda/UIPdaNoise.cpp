// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIPdaNoise.h"

#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIShape.h"

#include <algorithm>

namespace
{
struct InterferenceData
{
    int seen_from;
    u32 fault_length;
    float row;
    float density_first, density_added;
    shared_str light_colour, dark_colour;
    float dark_alone, dark_from, dark_rise;
    xr_vector<float> band_rows, dash_widths;
    float bands, dashes;
    Fvector2 thin_light, thick_light, dash_light;
    float bar_height, bar_dark;
    u32 bar_steps;
    void Read(const Tuning::Section& in)
    {
        in(seen_from, "seen_from", 0, 99);
        in(fault_length, "fault_length");
        in(row, "row", EPS);
        in(density_first, "density_first");
        in(density_added, "density_added");
        in(light_colour, "light_colour");
        in(dark_colour, "dark_colour");
        in(dark_alone, "dark_alone", 0.f, 1.f);
        in(dark_from, "dark_from");
        in(dark_rise, "dark_rise");
        in(band_rows, "band_rows");
        in(bands, "bands");
        in(thin_light, "thin_light", 0.f, 1.f);
        in(thick_light, "thick_light", 0.f, 1.f);
        in(dash_widths, "dash_widths");
        in(dashes, "dashes");
        in(dash_light, "dash_light", 0.f, 1.f);
        in(bar_height, "bar_height");
        in(bar_steps, "bar_steps", 1);
        in(bar_dark, "bar_dark", 0.f, 255.f);
    }
};
const Tuning::Table<InterferenceData> g_interference{"engine_pda_interference"};

SUIShapeStyle plain(const u32 color)
{
    SUIShapeStyle style;
    style.fill = color;
    return style;
}
} // namespace

void CUIPdaNoise::Tell(const int torn, const bool alone)
{
    const bool on = torn >= g_interference->seen_from;
    Change(m_torn, torn);
    Change(m_alone, alone);
    Show(on);
    StayAwake(on);
}

void CUIPdaNoise::Update()
{
    inherited::Update();
    if (Device.dwTimeContinual < m_next)
        return;
    m_next = Device.dwTimeContinual + g_interference->fault_length;
    ++m_seed;
    Stale();
}

void CUIPdaNoise::Draw()
{
    const InterferenceData& look = *g_interference;
    const float row = look.row;
    Frect glass;
    GetAbsoluteRect(glass);
    const float torn = float(m_torn - look.seen_from) / float(100 - look.seen_from);
    const float density = m_alone ? 1.f : look.density_first + torn * look.density_added;
    const float lines = floorf(glass.height() / row);
    RandomStream random(m_seed);

    const u32 light = UIShape::ParseColor("$screen_ink", UIShape::ParseColor(look.light_colour.c_str(), 0xFFFFFFFF));
    const auto of_light = [light](const float part) { return subst_alpha(light, u32(clampr(part, 0.f, 1.f) * 255.f)); };
    const u32 dark = UIShape::ParseColor("$screen", UIShape::ParseColor(look.dark_colour.c_str(), 0xFF000000));

    // A part of the way the glass only tears, then it fades.
    const float fade = m_alone ? look.dark_alone : std::max(torn - look.dark_from, 0.f) * look.dark_rise;
    UIShape::Draw(glass, plain(subst_alpha(dark, u32(fade * 255.f))));

    // Bands across the glass, thick and thin.
    for (const float rows : look.band_rows)
    {
        const float height = row * rows;
        const Fvector2 part = height > row ? look.thick_light : look.thin_light;
        xr_vector<Fvector2> places;
        xr_vector<u32> colors;
        for (int i = iFloor(density * look.bands); i > 0; --i)
        {
            places.push_back({(glass.lt.x + glass.rb.x) * 0.5f,
                glass.lt.y + height * 0.5f + row * floorf(random.randF() * (lines - height / row))});
            colors.push_back(of_light(random.randF(part.x, part.y)));
        }
        if (!places.empty())
            UIShape::DrawBatch({glass.width(), height}, places, &colors, plain(light));
    }
    // Dashes of rows.
    for (const float width : look.dash_widths)
    {
        xr_vector<Fvector2> places;
        xr_vector<u32> colors;
        for (int i = iFloor(density * look.dashes); i > 0; --i)
        {
            places.push_back({glass.lt.x + width * 0.5f + random.randF() * (glass.width() - width),
                glass.lt.y + row * (0.5f + floorf(random.randF() * (lines - 1.f)))});
            colors.push_back(of_light(random.randF(look.dash_light.x, look.dash_light.y)));
        }
        if (!places.empty())
            UIShape::DrawBatch({width, row}, places, &colors, plain(light));
    }
    // The dark bar that rolls down the tube.
    const float bar = look.bar_height, at = float(m_seed % look.bar_steps) / float(look.bar_steps);
    UIShape::Draw(Frect().set(glass.lt.x, glass.lt.y + at * (glass.height() - bar), glass.rb.x,
                      glass.lt.y + at * (glass.height() - bar) + bar),
        plain(subst_alpha(dark, u32(density * look.bar_dark))));
}
