// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/RainField.h"

#include "env/Weather.h"
#include "xrCore/Tuning.h"

// The clouds' cells and the rain's law, one arithmetic with the shaders.
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_rain_field.h"

namespace env
{
namespace
{
struct Showers
{
    float country_comes, eye_comes, clouds_from, dry, dry_by_rain;
    void Read(const Tuning::Section& in)
    {
        in(country_comes, "country_comes", 0.001f);
        in(eye_comes, "eye_comes", 0.001f);
        in(clouds_from, "clouds_from", 0.001f);
        in(dry, "dry", -1.f, 0.8f);
        in(dry_by_rain, "dry_by_rain", 0.f);
    }
};
const Tuning::Table<Showers> g_showers{"engine_showers"};

float share_of_sky(float x, float z) { return da_rain_quantile(da_cloud_noise(x / DA_CLOUD_CELL, z / DA_CLOUD_CELL)); }
} // namespace

// ---- The map --------------------------------------------------------------------------------

Fvector2 RainMap::CornerAbout(const Fvector2& eye, const Fvector2& drift)
{
    constexpr float half = 0.5f * side;
    return {(std::floor((eye.x - drift.x) / texel + 0.5f) - half) * texel, (std::floor((eye.y - drift.y) / texel + 0.5f) - half) * texel};
}

void RainMap::Fill(const Fvector2& from)
{
    corner = from;
    for (u32 row = 0; row < side; ++row)
        for (u32 column = 0; column < side; ++column)
        {
            const float share = share_of_sky(corner.x + (float(column) + 0.5f) * texel, corner.y + (float(row) + 0.5f) * texel);
            cells[size_t(row) * side + column] = u16(share * 65535.f + 0.5f);
        }
}

float RainMap::At(float x, float z) const
{
    const float column = clampr((x - corner.x) / texel - 0.5f, 0.f, float(side - 1));
    const float row = clampr((z - corner.y) / texel - 0.5f, 0.f, float(side - 1));
    const u32 left = std::min(u32(column), side - 2), top = std::min(u32(row), side - 2);
    const float across = column - float(left), down = row - float(top);
    const u16* first = &cells[size_t(top) * side + left];
    const u16* second = first + side;
    const float above = float(first[0]) + (float(first[1]) - float(first[0])) * across;
    const float below = float(second[0]) + (float(second[1]) - float(second[0])) * across;
    return (above + (below - above) * down) * (1.f / 65535.f);
}

// ---- The rain of a place --------------------------------------------------------------------

void RainFrame::Ask(float mean)
{
    asked = mean;
    // The lighter it is, the more of the country stays dry. The top makes the mean of all places the one that was asked for:
    // it is divided by the mean of the law over the shares.
    dry = g_showers->dry - g_showers->dry_by_rain * std::min(mean / everywhere, 1.f);
    float share = 1.f;
    if (dry >= 0.f)
        share = 1.f - dry - 0.5f * DA_RAIN_EDGE;
    else if (dry > -DA_RAIN_EDGE)
    {
        const float t = -dry / DA_RAIN_EDGE;
        share = 1.f - (dry + DA_RAIN_EDGE) + DA_RAIN_EDGE * (0.5f - t * t * t + 0.5f * t * t * t * t);
    }
    top = mean / share;
}

float RainFrame::FromClouds(float share) const
{
    return asked + (da_rain_share(share, dry, top) - asked) * clouds;
}

float RainFrame::FromStorm(float x, float z) const
{
    constexpr float half = 0.5f * float(FrontFrame::rain_places - 1);
    const float along = ((x - eye.x) * front.way.x + (z - eye.y) * front.way.y) / FrontFrame::Reach();
    const float at = clampr((along + 1.f) * half, 0.f, 2.f * half);
    const u32 i = std::min(u32(at), FrontFrame::rain_places - 2);
    return front.rain[i] + (front.rain[i + 1] - front.rain[i]) * (at - float(i));
}

float RainFrame::At(const Fvector& pos) const
{
    const float clouds_rain = HasGaps() ? FromClouds(share_of_sky(pos.x - drift.x, pos.z - drift.y)) : asked;
    return std::max(clouds_rain, FromStorm(pos.x, pos.z));
}

float RainFrame::At(float x, float z, const RainMap& map) const
{
    const float clouds_rain = HasGaps() ? FromClouds(map.At(x - drift.x, z - drift.y)) : asked;
    return std::max(clouds_rain, FromStorm(x, z));
}

// ---- The frame ------------------------------------------------------------------------------

void RainField::Update(const CEnvDescriptorMixer& weather, const Fvector2& drift, const Fvector& eye, bool open, float delta, bool at_once)
{
    const auto ease = [at_once, delta](float from, float to, float seconds)
    {
        const float most = delta / seconds;
        return at_once ? to : from + clampr(to - from, -most, most);
    };

    m_now.Ask(ease(m_now.asked, clampr(weather.own_rain, 0.f, 1.f), g_showers->country_comes));
    const float opaque = clampr(weather.clouds_color.w / g_showers->clouds_from, 0.f, 1.f);
    m_now.clouds = open ? opaque * opaque * (3.f - 2.f * opaque) : 0.f;
    m_now.drift = drift;
    m_now.eye.set(eye.x, eye.z);
    m_now.front = weather.front;
    // (The front of a storm is as sharp as its timeline says.)
    m_now.here = std::max(ease(m_now.here, m_now.At(eye), g_showers->eye_comes), m_now.FromStorm(eye.x, eye.z));
}

void RainField::Reset() { m_now = {}; }
} // namespace env
