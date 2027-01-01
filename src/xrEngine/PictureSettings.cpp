// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "PictureSettings.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"

namespace
{
constexpr pcstr of_window[] = {"vid_mode", "vid_window_mode", "vid_monitor"};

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

void PictureSettings::Remember(const xr_vector<pcstr>& of_renderer)
{
    m_made_from.clear();
    for (const pcstr name : of_window)
        m_made_from.push_back({name, value_of(name)});
    for (const pcstr name : of_renderer)
        m_made_from.push_back({name, value_of(name)});
}

xr_string PictureSettings::Changed() const
{
    if (m_made_from.empty())
        return "everything";
    xr_string names;
    for (const Setting& setting : m_made_from)
    {
        if (setting.value == value_of(setting.name))
            continue;
        if (!names.empty())
            names += ", ";
        names += setting.name;
    }
    return names;
}
