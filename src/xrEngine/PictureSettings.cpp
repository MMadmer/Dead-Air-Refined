// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "PictureSettings.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"

#include <iterator>

namespace
{
// A setting that starts to size or to choose a target, or to pick a shader of the renderer's own, belongs here.
constexpr pcstr made_from[] = {
    // the window and the swap chain
    "vid_mode", "vid_window_mode", "vid_monitor", "r__hdr_output", "r__framegen",
    // the render size
    "r__dlss", "r__dlss_model", "r__fsr", "r__xess",
    // the traced effects
    "r__rtao", "r__rt_gi", "r__rt_quality", "r__rt_reflections", "r__rt_shadows",
    // the other targets
    "r2_lenswater", "r2_ssao_mode", "r2_sun_quality", "r2_smap_size", "r3_dynamic_wet_surfaces_sm_res", "r__visor_drops",
    "r__water_ripple",
    // what the renderer's own shaders are compiled with (CRender::shader_settings)
    "r2_dof_enable", "r2_filmgrain", "r2_soft_particles", "r2_soft_water", "r2_sss_enable", "r2_steep_parallax",
    "r2_sun_shafts", "r2_technicolor", "r2_vignette", "r3_water_refl", "r3_water_refl_jitter",
};

xr_string value_of(pcstr name)
{
    IConsole_Command* const command = Console->GetCommand(name);
    if (!command)
        return {};
    IConsole_Command::TStatus value{};
    command->GetStatus(value);
    return value;
}
} // namespace

void PictureSettings::Remember()
{
    m_values.clear();
    for (pcstr name : made_from)
        m_values.push_back(value_of(name));
}

xr_string PictureSettings::Changed() const
{
    xr_string names;
    for (size_t i = 0; i < std::size(made_from); ++i)
    {
        if (i < m_values.size() && m_values[i] == value_of(made_from[i]))
            continue;
        if (!names.empty())
            names += ", ";
        names += made_from[i];
    }
    return names;
}
