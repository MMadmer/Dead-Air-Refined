// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "da_scene_light.h"

#include "xrEngine/env/EnvironmentFrame.h"

namespace xray::render
{
Fvector4 da_scene_env()
{
    const Fvector4& color = env::frame().weather.env_color;
    const float k = 2.f * ps_r2_sun_lumscale_hemi;
    return {color.x * k, color.y * k, color.z * k, color.w};
}

Fvector4 da_scene_ambient()
{
    const auto& color = env::frame().weather.ambient;
    const auto part = [](float value) { return std::max(value * 2.f, 0.001f) * ps_r2_sun_lumscale_amb; };
    return {part(color.x), part(color.y), part(color.z), 0.f};
}

Fvector4 da_scene_fog_params()
{
    float n = 0.f, f = 1.f;
    da_fog_bounds(n, f);
    const float r = 1.f / std::max(f - n, 0.001f);
    return {-n * r, n, f, r};
}

// The value goes RAW: the shader branches on a 0.001 threshold and applies its own scale inside, so dividing here would put the
// whole working range under the branch's own cutoff. The master multiplies both halves; zero means "do nothing", which is the
// invariant every haze branch is written around - gating them with a define would double the shader cache instead.
Fvector4 da_scene_fog()
{
    return {ps_r__fog_sky * ps_r__fog, ps_r__fog_sky_mip, ps_r__fog_height * ps_r__fog, ps_r__fog_height_falloff};
}

// The density's ceiling, the height layer's reference altitude, the flattening of the horizon.
Fvector4 da_scene_fog2() { return {ps_r__fog_max, ps_r__fog_height_base, ps_r__fog_sky_flat, 0.f}; }

// The dome is painted with the weather's sky_color, not with env_color: fog that converges to the sky must use the same tint,
// or silhouettes converge to a colour the visible sky never had. The deck's pass then darkens a fogged overcast sky by w
// (da_clouds.ps), so the tint carries that too.
Fvector4 da_scene_sky_tint()
{
    const auto& color = env::frame().weather.sky_color;
    const float overcast = da_sky_overcast(), k = 1.f - overcast;
    return {color.x * k, color.y * k, color.z * k, overcast};
}
} // namespace xray::render
