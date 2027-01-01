// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Sky.h"

#include "env/Weather.h"
#include "xrCore/Tuning.h"

namespace env
{
namespace
{
struct SkyAhead
{
    // The next sky's pictures are read so many seconds before the sky begins to go over to it: a cube and the clouds come
    // in a second or two, and until then they take no video memory.
    float read_ahead;
    void Read(const Tuning::Section& in) { in(read_ahead, "read_ahead", 0.f); }
};
const Tuning::Table<SkyAhead> g_sky_ahead{"engine_weather_sky"};

SkyPictures pictures_of(const CEnvDescriptor& key)
{
    return {key.sky_texture_name, key.sky_texture_env_name, key.clouds_texture_name};
}
} // namespace

void Sky::Update(const Weather& weather)
{
    const SkyPictures first = pictures_of(*weather.pair[0]);
    const SkyPictures second = pictures_of(*weather.pair[1]);
    bool up;
    if (const CEnvDescriptor* next = weather.PairLeft() < g_sky_ahead->read_ahead ? weather.Next() : nullptr)
    {
        const SkyPictures ahead = pictures_of(*next);
        up = m_render->Show(first, second, &ahead);
    }
    else
        up = m_render->Show(first, second, nullptr);
    const auto painted = up ? weather.now.sky_sun.painted : m_sun.painted;
    m_sun = weather.now.sky_sun;
    m_sun.painted = painted;
    if (up)
        m_weight = weather.now.weight;
}

void Sky::Clear()
{
    m_weight = 0.f;
    m_sun = {};
    m_render->Clear();
}
} // namespace env
