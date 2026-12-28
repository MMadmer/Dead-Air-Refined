// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"

namespace
{
// Of AL_SOFT_hold_on_disconnect, which the library's headers leave out.
constexpr ALenum STOP_SOURCES_ON_DISCONNECT = 0x19AB;

template <typename Function>
bool load(ALCdevice* device, Function& function, pcstr name)
{
    function = reinterpret_cast<Function>(alcGetProcAddress(device, name));
    return function;
}

pcstr channels_name(ALCenum mode)
{
    switch (mode)
    {
    case ALC_MONO_SOFT: return "mono";
    case ALC_STEREO_SOFT:
    case ALC_STEREO_BASIC_SOFT:
    case ALC_STEREO_UHJ_SOFT: return "stereo";
    case ALC_STEREO_HRTF_SOFT: return "headphones (HRTF)";
    case ALC_QUAD_SOFT: return "quadraphonic";
    case ALC_SURROUND_5_1_SOFT: return "5.1";
    case ALC_SURROUND_6_1_SOFT: return "6.1";
    case ALC_SURROUND_7_1_SOFT: return "7.1";
    default: return "surround";
    }
}
} // namespace

xr_vector<xr_string> SoundDevice::names()
{
    xr_vector<xr_string> result;
    pcstr name = alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
    while (name && *name)
    {
        result.emplace_back(name);
        name += xr_strlen(name) + 1;
    }
    return result;
}

xr_string SoundDevice::system_name()
{
    pcstr name = alcGetString(nullptr, ALC_DEFAULT_ALL_DEVICES_SPECIFIER);
    return name ? name : "";
}

SoundDevice::Attributes SoundDevice::attributes() const
{
    const ALCint hrtf = m_headphones == Headphones::Auto ? ALC_DONT_CARE_SOFT :
        m_headphones == Headphones::On                   ? ALC_TRUE :
                                                           ALC_FALSE;
    Attributes list = {
        ALC_HRTF_SOFT, hrtf,
        ALC_OUTPUT_LIMITER_SOFT, ALC_TRUE,
        ALC_MONO_SOURCES, MONO_SOURCES,
        ALC_STEREO_SOURCES, STEREO_SOURCES,
        ALC_MAX_AUXILIARY_SENDS, SENDS,
    };
    if (m_headphones == Headphones::Mono)
    {
        list[10] = ALC_OUTPUT_MODE_SOFT;
        list[11] = ALC_MONO_SOFT;
    }
    if (is_offline())
    {
        const ALCint output[] = {
            ALC_FREQUENCY, ALCint(m_offline_rate),
            ALC_FORMAT_CHANNELS_SOFT, m_offline_channels,
            ALC_FORMAT_TYPE_SOFT, ALC_FLOAT_SOFT,
        };
        std::ranges::copy(output, list.begin() + 10);
    }
    return list;
}

bool SoundDevice::open(pcstr name, Headphones headphones)
{
    close();
    // Who plays on the system's own device goes on doing so when the system gets another one.
    m_name = system_name() == name ? "" : name;
    m_headphones = headphones;

    m_device = alcOpenDevice(m_name.empty() ? nullptr : m_name.c_str());
    if (!m_device && !m_name.empty())
    {
        Msg("! SOUND: '%s' cannot be opened, the system's device plays instead", m_name.c_str());
        m_device = alcOpenDevice(nullptr);
        m_substitute = m_device;
    }
    if (!m_device)
    {
        Log("! SOUND: no device to play on");
        return false;
    }
    if (!open_context())
        return false;
    watch();
    return true;
}

bool SoundDevice::open_offline(u32 rate, ALCenum channels, Headphones headphones)
{
    close();
    m_headphones = headphones;
    m_offline_rate = rate;
    m_offline_channels = channels;

    LPALCLOOPBACKOPENDEVICESOFT open_loopback{};
    if (!load(nullptr, open_loopback, "alcLoopbackOpenDeviceSOFT") ||
        !load(nullptr, m_render, "alcRenderSamplesSOFT"))
        return false;
    m_device = open_loopback(nullptr);
    return m_device && open_context();
}

bool SoundDevice::open_context()
{
    m_context = alcCreateContext(m_device, attributes().data());
    if (!m_context || !alcMakeContextCurrent(m_context))
    {
        Msg("! SOUND: the device takes no context: %s", alcGetString(m_device, alcGetError(m_device)));
        close();
        return false;
    }

    const bool complete = load(m_device, m_defer, "alDeferUpdatesSOFT") &&
        load(m_device, m_process, "alProcessUpdatesSOFT") && load(m_device, m_reopen, "alcReopenDeviceSOFT") &&
        load(m_device, m_get_clock, "alcGetInteger64vSOFT") && load(m_device, m_play_at, "alSourcePlayAtTimeSOFT") &&
        load(m_device, m_get_offset, "alGetSourcedvSOFT") && alcIsExtensionPresent(m_device, "ALC_EXT_EFX") &&
        alIsExtensionPresent("AL_EXT_FLOAT32") && alIsExtensionPresent("AL_SOFT_direct_channels_remix");
    if (!complete)
    {
        Msg("! SOUND: %s %s is no OpenAL Soft 1.23 or later", alGetString(AL_RENDERER), alGetString(AL_VERSION));
        close();
        return false;
    }

    // What plays goes on where it was when a lost device is back.
    if (alIsExtensionPresent("AL_SOFT_hold_on_disconnect"))
        alDisable(STOP_SOURCES_ON_DISCONNECT);
    alGetError();
    alcGetError(m_device);
    look_at_output();
    return true;
}

void SoundDevice::close()
{
    if (m_event_callback)
        m_event_callback(nullptr, nullptr);
    m_event_callback = nullptr;

    if (m_context)
    {
        alcMakeContextCurrent(nullptr);
        alcDestroyContext(m_context);
    }
    m_context = nullptr;
    if (m_device)
        alcCloseDevice(m_device);
    m_device = nullptr;
    m_render = nullptr;
    m_substitute = m_lost = m_reports_loss = false;
}

void SoundDevice::watch()
{
    m_lost = false;
    m_default_changed = m_device_added = false;
    m_reports_loss = alcIsExtensionPresent(m_device, "ALC_EXT_disconnect");

    LPALCEVENTCONTROLSOFT control{};
    if (!alcIsExtensionPresent(nullptr, "ALC_SOFT_system_events") || !load(nullptr, control, "alcEventControlSOFT") ||
        !load(nullptr, m_event_callback, "alcEventCallbackSOFT"))
        return;
    m_event_callback(
        [](ALCenum event, ALCenum type, ALCdevice*, ALCsizei, const ALCchar*, void* self) noexcept {
            if (type != ALC_PLAYBACK_DEVICE_SOFT)
                return;
            auto& device = *static_cast<SoundDevice*>(self);
            (event == ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT ? device.m_default_changed : device.m_device_added) =
                true;
        },
        this);
    const ALCenum events[] = { ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT, ALC_EVENT_TYPE_DEVICE_ADDED_SOFT };
    control(ALCsizei(std::size(events)), events, ALC_TRUE);
}

void SoundDevice::look_at_output()
{
    ALCint rate{}, mode{}, refresh{};
    alcGetIntegerv(m_device, ALC_FREQUENCY, 1, &rate);
    alcGetIntegerv(m_device, ALC_REFRESH, 1, &refresh);
    alcGetIntegerv(m_device, ALC_OUTPUT_MODE_SOFT, 1, &mode);
    m_on_headphones = mode == ALC_STEREO_HRTF_SOFT;
    if (is_offline())
        return;
    Msg("* SOUND: %s, %s, %d Hz, %d blocks a second", alcGetString(m_device, ALC_ALL_DEVICES_SPECIFIER),
        channels_name(mode), rate, refresh);
}

bool SoundDevice::reopen(pcstr name, pcstr what)
{
    if (!m_reopen(m_device, name, attributes().data()))
        return false;
    m_lost = false;
    m_substitute = !name && !m_name.empty();
    Msg("* SOUND: %s", what);
    look_at_output();
    return true;
}

void SoundDevice::choose(pcstr name, Headphones headphones)
{
    m_headphones = headphones;
    m_name = system_name() == name ? "" : name;
    if (m_name.empty() || !reopen(m_name.c_str(), "the output has changed"))
        reopen(nullptr, m_name.empty() ? "the output has changed" : "the chosen device cannot be opened");
}

bool SoundDevice::take_names(xr_vector<xr_string>& names)
{
    if (!m_names_changed)
        return false;
    m_names_changed = false;
    names = std::move(m_names);
    return true;
}

// What has happened to the devices of the system since the last time.
void SoundDevice::follow(bool lost)
{
    const bool added = m_device_added.exchange(false);
    const bool default_changed = m_default_changed.exchange(false);
    if (lost && !m_lost)
    {
        Log("! SOUND: the output device is gone");
        m_lost = true;
    }
    if (added)
    {
        m_names = names();
        m_names_changed = true;
    }
    // A chosen device that is back takes over from the one that stood in for it.
    if (!m_name.empty() && (m_lost || (added && m_substitute)) && reopen(m_name.c_str(), "the chosen device is back"))
        return;
    if (m_lost)
        reopen(nullptr, "the output device was lost, the system's plays");
    else if (default_changed && (m_name.empty() || m_substitute))
        reopen(nullptr, "the system's device has changed");
}

void SoundDevice::update(double now)
{
    bool lost = false;
    if (m_reports_loss && now >= m_next_check)
    {
        m_next_check = now + 1.;
        ALCint connected = ALC_TRUE;
        alcGetIntegerv(m_device, ALC_CONNECTED, 1, &connected);
        lost = !connected;
    }
    if (lost || m_device_added || m_default_changed)
        follow(lost);
}

void SoundDevice::render(float* samples, u32 frames) { m_render(m_device, samples, ALCsizei(frames)); }

ALint64SOFT SoundDevice::clock() const
{
    ALCint64SOFT time = 0;
    m_get_clock(m_device, ALC_DEVICE_CLOCK_SOFT, 1, &time);
    return time;
}

ALint64SOFT SoundDevice::end_of(ALuint source, double seconds) const
{
    ALdouble offset[2]{}; // in the queue, and when
    m_get_offset(source, AL_SEC_OFFSET_CLOCK_SOFT, offset);
    return ALint64SOFT((offset[1] + seconds - offset[0]) * 1e9);
}

double SoundDevice::until_heard(ALuint source, double seconds) const
{
    ALdouble offset[2]{}; // in the queue, and how long the device takes to play what it was given
    m_get_offset(source, AL_SEC_OFFSET_LATENCY_SOFT, offset);
    return seconds - offset[0] + offset[1];
}
