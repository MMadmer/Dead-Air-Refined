#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_CoreA.h"
#include "SoundRender_TargetA.h"
#include "OpenALDeviceList.h"
#include "SoundRender_EffectsA_EFX.h"

CSoundRender_CoreA::CSoundRender_CoreA(CSoundManager& p)
    : CSoundRender_Core(p)
{
    pDevice = nullptr;
    pDeviceList = nullptr;
    pContext = nullptr;
}

void CSoundRender_CoreA::_restart() { inherited::_restart(); }

void CSoundRender_CoreA::_initialize_devices_list()
{
    pDeviceList = xr_new<ALDeviceList>();

    if (0 == pDeviceList->GetNumDevices())
    {
        Log("! SOUND: OpenAL: No sound devices found.");
        bPresent = false;
        xr_delete(pDeviceList);
        return;
    }
    bPresent = true;
}

void CSoundRender_CoreA::_initialize()
{
    if (!pDeviceList)
    {
        VERIFY2(pDeviceList, "Probably incorrect initialization order. Make sure to call _initialize_devices_list() first.");
        bPresent = false;
        return;
    }

    pDeviceList->SelectBestDevice();
    R_ASSERT(snd_device_id >= 0 && snd_device_id < pDeviceList->GetNumDevices());
    const ALDeviceDesc& deviceDesc = pDeviceList->GetDeviceDesc(snd_device_id);

    // OpenAL device
    // Who plays on the system's own device goes on doing so when the system gets another one.
    m_device_name = xr_strcmp(deviceDesc.name, pDeviceList->GetDefaultDeviceName()) ? deviceDesc.name : "";
    pDevice = alcOpenDevice(m_device_name.empty() ? nullptr : m_device_name.c_str());
    m_substitute = !pDevice && !m_device_name.empty();
    if (m_substitute)
    {
        Msg("! SOUND: OpenAL: '%s' cannot be opened, the system's device plays instead", m_device_name.c_str());
        pDevice = alcOpenDevice(nullptr);
    }
    if (!pDevice)
    {
        Log("! SOUND: OpenAL: Failed to create device.");
        bPresent = false;
        return;
    }

    // Get the device specifier.
    //const ALCchar* deviceSpecifier = alcGetString(pDevice, ALC_DEVICE_SPECIFIER);

    // Create context
    pContext = alcCreateContext(pDevice, nullptr);
    if (!pContext)
    {
        Log("! SOUND: OpenAL: Failed to create context.");
        bPresent = FALSE;
        alcCloseDevice(pDevice);
        pDevice = nullptr;
        return;
    }

    // clear errors
    alGetError();
    alcGetError(pDevice);

    // Set active context
    AC_CHK(alcMakeContextCurrent(pContext));

    watch_device();

    // initialize listener
    A_CHK(alListener3f(AL_POSITION, 0.f, 0.f, 0.f));
    A_CHK(alListener3f(AL_VELOCITY, 0.f, 0.f, 0.f));
    Fvector orient[2] = {{0.f, 0.f, 1.f}, {0.f, 1.f, 0.f}};
    A_CHK(alListenerfv(AL_ORIENTATION, (const ALfloat*)&orient[0].x));
    A_CHK(alListenerf(AL_GAIN, 1.f));

    supports_float_pcm = alIsExtensionPresent("AL_EXT_FLOAT32")  // first is OpenAL Soft,
                      || alIsExtensionPresent("AL_EXT_float32"); // second is macOS

    supports_float_pcm &= psSoundFlags.test(ss_UseFloat32);

    if (!m_effects)
    {
        m_effects = xr_new<CSoundRender_EffectsA_EFX>(pDevice);
        if (!m_effects->initialized())
        {
            Log("! SOUND: OpenAL: The effects extension (EFX) is not available.");
            xr_delete(m_effects);
        }
    }

    inherited::_initialize();

    // Pre-create targets
    CSoundRender_Target* T = nullptr;
    for (u32 tit = 0; tit < u32(psSoundTargets); tit++)
    {
        T = xr_new<CSoundRender_TargetA>();
        if (T->_initialize())
        {
            s_targets.emplace_back(T);
        }
        else
        {
            Log("! SOUND: OpenAL: Max targets - ", tit);
            T->_destroy();
            xr_delete(T);
            break;
        }
    }
}

void CSoundRender_CoreA::set_master_volume(float f)
{
    if (bPresent)
        A_CHK(alListenerf(AL_GAIN, f));
}

void CSoundRender_CoreA::_clear()
{
    inherited::_clear();
    // remove targets
    for (auto& T : s_targets)
    {
        T->_destroy();
        xr_delete(T);
    }
    s_targets.clear();
    // The effect slot is freed once no source is sent to it.
    xr_delete(m_effects);
    if (m_event_callback)
        m_event_callback(nullptr, nullptr);
    m_event_callback = nullptr;
    m_reopen = nullptr;
    // Reset the current context to NULL.
    alcMakeContextCurrent(nullptr);
    // Release the context and the device.
    alcDestroyContext(pContext);
    pContext = nullptr;
    alcCloseDevice(pDevice);
    pDevice = nullptr;
    xr_delete(pDeviceList);
}

void CSoundRender_CoreA::watch_device()
{
    m_lost = false;
    m_default_changed = m_device_added = false;
    m_reports_loss = alcIsExtensionPresent(pDevice, "ALC_EXT_disconnect");
    if (!alcIsExtensionPresent(pDevice, "ALC_SOFT_reopen_device"))
        return;
    m_reopen = reinterpret_cast<LPALCREOPENDEVICESOFT>(alcGetProcAddress(pDevice, "alcReopenDeviceSOFT"));

    if (!alcIsExtensionPresent(nullptr, "ALC_SOFT_system_events"))
        return;
    const auto control = reinterpret_cast<LPALCEVENTCONTROLSOFT>(alcGetProcAddress(nullptr, "alcEventControlSOFT"));
    m_event_callback = reinterpret_cast<LPALCEVENTCALLBACKSOFT>(alcGetProcAddress(nullptr, "alcEventCallbackSOFT"));
    if (!control || !m_event_callback)
        return;
    m_event_callback(
        [](ALCenum event, ALCenum device_type, ALCdevice*, ALCsizei, const ALCchar*, void* self) noexcept
        {
            if (device_type != ALC_PLAYBACK_DEVICE_SOFT)
                return;
            auto& core = *static_cast<CSoundRender_CoreA*>(self);
            (event == ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT ? core.m_default_changed : core.m_device_added) = true;
        },
        this);
    const ALCenum events[] = {ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT, ALC_EVENT_TYPE_DEVICE_ADDED_SOFT};
    control(ALCsizei(std::size(events)), events, ALC_TRUE);
}

void CSoundRender_CoreA::reopen_device(pcstr name, pcstr what)
{
    if (!m_reopen(pDevice, name, nullptr))
        return;
    m_lost = false;
    m_substitute = !name && !m_device_name.empty();
    Msg("SOUND: OpenAL: %s, playing on %s", what, name ? name : "the system's device");
}

void CSoundRender_CoreA::check_device()
{
    if (!m_reopen)
        return;

    // A chosen device that is back takes over from the one that stood in for it.
    if (m_device_added.exchange(false) && m_substitute)
        reopen_device(m_device_name.c_str(), "the chosen device is back");
    if (m_default_changed.exchange(false) && (m_device_name.empty() || m_substitute))
        reopen_device(nullptr, "the system's device changed");

    const float now = TimerPersistent.GetElapsed_sec();
    if (!m_reports_loss || now < m_next_device_check)
        return;
    m_next_device_check = now + 1.f;

    ALCint connected = ALC_TRUE;
    alcGetIntegerv(pDevice, ALC_CONNECTED, 1, &connected);
    if (connected)
        return;
    if (!m_lost)
        Log("! SOUND: OpenAL: the output device is gone");
    m_lost = true;
    if (!m_device_name.empty())
        reopen_device(m_device_name.c_str(), "the chosen device is back");
    if (m_lost)
        reopen_device(nullptr, "the output device was lost");
}

void CSoundRender_CoreA::update(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R)
{
    if (bPresent && pDevice)
        check_device();
    inherited::update(P, D, N, R);
}

void CSoundRender_CoreA::update_listener(const Fvector& P, const Fvector& D, const Fvector& N, const Fvector& R, float dt)
{
    inherited::update_listener(P, D, N, R, dt);

    const auto listener = Listener.ToRHS();

    A_CHK(alListener3f(AL_POSITION, listener.position.x, listener.position.y, listener.position.z));
    A_CHK(alListener3f(AL_VELOCITY, 0.f, 0.f, 0.f));
    A_CHK(alListenerfv(AL_ORIENTATION, &listener.orientation[0].x));
}
