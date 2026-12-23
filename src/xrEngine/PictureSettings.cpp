// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "PictureSettings.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"

#include <algorithm>
#include <string_view>

namespace
{
// Focus, the visor, sunlight and colour of the weather, the season a level's loading takes over, and the card's
// abilities, which are no setting.
constexpr std::string_view not_made_from[] = {
    "r2_aberration", "r2_aberration_val", "r2_dof", "r2_dof_diff_far", "r2_dof_diff_near", "r2_dof_far", "r2_dof_focus",
    "r2_dof_kernel", "r2_dof_near", "r2_dof_pickable", "r2_dof_sky", "r2_dof_time", "r2_lensdirt_val",
    "r2_lenswater_val", "r2_sun_lumscale", "r2_sun_lumscale_amb", "r2_sun_lumscale_hemi", "r2_vibrance_val", "r__caps",
    "r__clear_models_on_unload", "r__season", "r__season_day", "r__season_daylight", "r__season_weather",
};

bool counts(std::string_view name)
{
    const bool renderer = name.size() > 2 && name[0] == 'r' && (name[1] == '_' || (name[1] >= '0' && name[1] <= '9'));
    if (!renderer && !name.starts_with("rs_") && !name.starts_with("vid_"))
        return false;
    return std::ranges::find(not_made_from, name) == std::end(not_made_from);
}

template <typename Take>
void each_setting(const Take& take)
{
    for (const auto& [name, command] : Console->Commands)
    {
        if (!counts(name))
            continue;
        IConsole_Command::TStatus value;
        command->GetStatus(value);
        if (value[0])
            take(name, value);
    }
}
} // namespace

void PictureSettings::Remember()
{
    m_values.clear();
    each_setting([this](pcstr name, pcstr value) { m_values.emplace_back(name, value); });
}

xr_string PictureSettings::Changed() const
{
    xr_string names;
    auto kept = m_values.begin();
    each_setting([&](pcstr name, pcstr value)
    {
        kept = std::find_if(kept, m_values.end(), [name](const auto& one) { return one.first >= name; });
        if (kept != m_values.end() && kept->first == name && kept->second == value)
            return;
        if (!names.empty())
            names += ", ";
        names += name;
    });
    return names;
}
