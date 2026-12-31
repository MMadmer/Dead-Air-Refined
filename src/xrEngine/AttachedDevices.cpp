// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "AttachedDevices.h"

#include "Engine.h"
#include "device.h"
#include "xr_input.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrDevices/Listed.h"

namespace xray::devices
{
namespace
{
xr_vector<Listed> all_attached()
{
    xr_vector<Listed> list;
    if (pInput)
        pInput->TellDevices(list);
    Engine.Sound.TellDevices(list);
    return list;
}
} // namespace

void tell_attached()
{
    for (const Listed& it : all_attached())
    {
        Msg("%s %-12s %s%s%s", it.used ? "*" : "-", it.kind, it.name.empty() ? "without a name" : it.name.c_str(),
            it.state.empty() ? "" : ": ", it.state.c_str());
        if (it.rate > 0.f)
            Msg("    read %.0f times a second", it.rate);
        if (it.events)
            Msg("    %u events of the last seconds, heard after %.1f ms, at most %.1f", it.events, it.age, it.oldest);
    }
}

void report_attached()
{
    static u32 told = 0;
    if (told && Device.dwTimeContinual < told + 1000)
        return;
    told = std::max(Device.dwTimeContinual, 1u);

    const xr_vector<Listed> list = all_attached();
    xr_vector<CrashDevice> devices;
    for (const Listed& it : list)
        devices.push_back({ it.kind, it.state.c_str(), it.used, it.rate, it.events, it.age, it.oldest });
    CrashReporter::SetDevices(devices);
}
} // namespace xray::devices
