// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundOutputs.h"

#include "xrCore/Threading/ScopeLock.hpp"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>

#include <algorithm>

namespace xray::devices
{
bool OutputList::has(const xr_string& name) const { return std::ranges::find(names, name) != names.end(); }

OutputChoice::Move OutputChoice::choose(const xr_string& name, const OutputList& list)
{
    m_chosen = name == list.system ? xr_string() : name;
    m_turn = list.turn;
    return { .chosen = list.has(m_chosen), .system = true };
}

OutputChoice::Move OutputChoice::follow(const OutputList& list, const bool lost)
{
    m_lost |= lost;
    const bool turned = std::exchange(m_turn, list.turn) != list.turn;
    return { .chosen = (m_lost || m_stands_in) && list.has(m_chosen),
        .system = m_lost || (turned && (m_chosen.empty() || m_stands_in)) };
}

void OutputChoice::opened(const bool chosen)
{
    m_stands_in = !chosen && !m_chosen.empty();
    m_lost = false;
}

void SoundOutputs::start()
{
    m_thread = Threading::OwnThread("Sound outputs", [this](const std::stop_token& stop) { run(stop); });
}

void SoundOutputs::stop() { m_thread = {}; }

OutputList SoundOutputs::list() const
{
    m_version.wait(0, std::memory_order_acquire);
    ScopeLock lock(&m_lock);
    return m_list;
}

void SoundOutputs::run(const std::stop_token& stop)
{
    const std::stop_callback wake(stop, [this] { m_notice.raise(); });
    // Before the first list: what comes meanwhile is not missed.
    watch(true);
    do
    {
        look();
        m_notice.wait();
    } while (!stop.stop_requested());
    watch(false);
}

// The library passes on what the system says of its devices, on a thread of the system. Where it cannot, an output that is gone
// is noticed by the mixer.
void SoundOutputs::watch(const bool begin)
{
    if (!alcIsExtensionPresent(nullptr, "ALC_SOFT_system_events"))
        return;
    const auto control = reinterpret_cast<LPALCEVENTCONTROLSOFT>(alcGetProcAddress(nullptr, "alcEventControlSOFT"));
    const auto callback = reinterpret_cast<LPALCEVENTCALLBACKSOFT>(alcGetProcAddress(nullptr, "alcEventCallbackSOFT"));
    if (!control || !callback)
        return;

    const ALCenum events[] = { ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT, ALC_EVENT_TYPE_DEVICE_ADDED_SOFT,
        ALC_EVENT_TYPE_DEVICE_REMOVED_SOFT };
    if (!begin)
    {
        control(ALCsizei(std::size(events)), events, ALC_FALSE);
        callback(nullptr, nullptr);
        return;
    }
    callback(
        [](ALCenum event, ALCenum type, ALCdevice*, ALCsizei, const ALCchar*, void* self) noexcept
        {
            if (type != ALC_PLAYBACK_DEVICE_SOFT)
                return;
            auto& outputs = *static_cast<SoundOutputs*>(self);
            if (event == ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT)
                outputs.m_turned = true;
            outputs.m_notice.raise();
        },
        this);
    control(ALCsizei(std::size(events)), events, ALC_TRUE);
}

void SoundOutputs::look()
{
    const bool turned = m_turned.exchange(false);
    OutputList now;
    // The library keeps one list for the program, which every question makes anew: this thread alone asks.
    pcstr name = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
    while (name && *name)
    {
        now.names.emplace_back(name);
        name += xr_strlen(name) + 1;
    }
    if (pcstr const system = alcGetString(nullptr, ALC_DEFAULT_ALL_DEVICES_SPECIFIER))
        now.system = system;

    {
        ScopeLock lock(&m_lock);
        const bool first = !version();
        const bool same_system = now.system == m_list.system && !turned;
        if (!first && same_system && now.names == m_list.names)
            return;
        now.turn = m_list.turn + (first || same_system ? 0 : 1);
        m_list = std::move(now);
        m_version.fetch_add(1, std::memory_order_release);
    }
    m_version.notify_all();
}

void SoundOutputs::tell_open(pcstr name, xr_string state)
{
    ScopeLock lock(&m_lock);
    m_open = name;
    m_state = std::move(state);
}

void SoundOutputs::tell(xr_vector<Listed>& devices) const
{
    ScopeLock lock(&m_lock);
    for (const xr_string& name : m_list.names)
    {
        const bool open = name == m_open;
        devices.push_back({ .kind = "sound output", .name = name, .state = open ? m_state : xr_string(), .used = open });
    }
}
} // namespace xray::devices
