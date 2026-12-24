#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"
#include "SoundRender_Target.h"

#include "xrCore/Threading/ScopeLock.hpp"
#include "xrServerEntities/ai_sounds.h"

extern float psSoundCull;

namespace
{
constexpr float EVENT_PULSE = .5f; // seconds between two times the world hears a sound that goes on
constexpr float EVENT_PULSE_SPREAD = .03f;
constexpr float FADE_SPEED = 10.f;       // of the whole volume a second
constexpr float OCCLUSION_SPEED = 1.f;
constexpr float VOLUME_SETTLING = .158f; // seconds to 63 % of a change
} // namespace

void CSoundRender_Emitter::set_position(const Fvector& pos)
{
    if (source()->channels_num() == 1 && _valid(pos))
        p_source.position = pos;
    else
        p_source.position.set(0, 0, 0);
}

void CSoundRender_Emitter::set_frequency(float scale)
{
    VERIFY(_valid(scale));
    if (_valid(scale))
        p_source.freq = scale;
}

void CSoundRender_Emitter::set_range(float min, float max)
{
    VERIFY(_valid(min) && _valid(max));
    p_source.min_distance = min;
    p_source.max_distance = max;
}

void CSoundRender_Emitter::set_volume(float vol) { p_source.volume = _valid(vol) ? vol : 0.f; }

void CSoundRender_Emitter::set_time(float t)
{
    VERIFY2(t <= m_length, "set_time: time is bigger than length of sound");
    m_seek = std::clamp(double(t), 0., m_length);
}

void CSoundRender_Emitter::switch_to_2D()
{
    b2D = true;
    set_priority(100.f);
}

u32 CSoundRender_Emitter::play_time() { return m_state == stPlaying ? u32(m_played * 1000.) : 0; }

void CSoundRender_Emitter::start(const ref_sound& owner, u32 flags, float delay)
{
    VERIFY(owner);
    owner_data = owner;
    m_looped = flags & sm_Looped;
    bIgnoringTimeFactor = flags & sm_IgnoreTimeFactor;

    const SoundHeader& header = source()->header();
    p_source.min_distance = header.min_distance;
    p_source.max_distance = header.max_distance;
    p_source.base_volume = header.base_volume;
    p_source.max_ai_distance = header.max_ai_distance;
    p_source.volume = 1.f;
    p_source.freq = 1.f;

    m_chain.add(source());
    // What stands in for a copyrighted sound plays for the whole of it.
    if (!owner_data->own_handle)
        for (CSound_source* tail : owner_data->tails)
            if (tail)
                m_chain.add(SoundRender->streamer_choice(static_cast<CSoundRender_Source*>(tail)));
    m_length = m_chain.length();

    m_delay = delay;
    m_state = delay > EPS_L ? stDelayed : stStarting;
}

void CSoundRender_Emitter::attach(CSoundRender_Source* tail)
{
    release_voice();
    m_chain.add(tail);
    m_length = m_chain.length();
}

void CSoundRender_Emitter::rewind()
{
    m_stopping = false;
    m_seek = 0.;
}

void CSoundRender_Emitter::pause(bool paused, int id)
{
    if (paused && !m_paused)
        m_paused = id;
    else if (!paused && m_paused == id)
        m_paused = 0;
}

void CSoundRender_Emitter::release_voice()
{
    ScopeLock lock(&SoundRender->voices_lock);
    if (target)
        target->stop();
    target = nullptr;
}

// The sound no longer plays: its owner holds no emitter, and a sound a replacement of the streamer mode played in
// the place of is itself again.
void CSoundRender_Emitter::release_owner()
{
    VERIFY(this == owner_data->feedback);
    m_state = stStopped;
    owner_data->feedback = nullptr;
    if (owner_data->own_handle)
        owner_data->handle = std::exchange(owner_data->own_handle, nullptr);
    owner_data = nullptr;
}

void CSoundRender_Emitter::stop(bool isDeffered)
{
    if (isDeffered)
    {
        m_stopping = true;
        return;
    }
    release_voice();
    if (!owner_data)
        return;
    forget_events();
    release_owner();
}

void CSoundRender_Emitter::forget_events()
{
    if (owner_data)
        std::erase_if(scene->get_events(), [this](const auto& event) { return event.first == owner_data; });
}

void CSoundRender_Emitter::propagate()
{
    m_to_event += ::Random.randF(EVENT_PULSE - EVENT_PULSE_SPREAD, EVENT_PULSE + EVENT_PULSE_SPREAD);
    if (!owner_data->g_type || !owner_data->g_object || !scene->get_events_handler())
        return;

    VERIFY(_valid(p_source.volume));
    const float range = p_source.max_ai_distance * std::min(p_source.volume, 1.f);
    if (range >= .1f)
        scene->get_events().emplace_back(owner_data, range);
}

float CSoundRender_Emitter::slider() const
{
    return owner_data->s_type == st_Effect ? psSoundVEffects * psSoundVFactor : psSoundVMusic;
}

float CSoundRender_Emitter::attenuation() const
{
    if (b2D)
        return 1.f;
    const float dist = std::max(SoundRender->listener_position().distance_to(p_source.position), EPS_S);
    return std::clamp(p_source.min_distance / (psSoundRolloff * dist), 0.f, 1.f);
}

float CSoundRender_Emitter::occlusion()
{
    return b2D || owner_data->g_type == SOUND_TYPE_WORLD_AMBIENT ? 1.f :
                                                                   scene->get_occlusion(p_source.position, .2f, m_occluder);
}

float CSoundRender_Emitter::priority() const { return smooth_volume * attenuation() * priority_scale; }

void CSoundRender_Emitter::update(float dt, float real_dt)
{
    VERIFY2(owner_data || m_state == stStopped, "owner");
    m_audible = false;
    if (m_state == stStopped)
        return;
    if (m_paused || (m_stopping && m_state != stPlaying))
    {
        release_voice();
        if (m_stopping)
            stop(false);
        return;
    }

    m_to_event -= dt;
    switch (m_state)
    {
    case stDelayed:
        m_delay -= dt;
        if (m_delay <= 0.f)
            m_state = stStarting;
        break;
    case stStarting:
        m_state = stPlaying;
        m_place = m_played = 0.;
        m_to_event = 0.f;
        fade_volume = 1.f;
        occluder_volume = occlusion();
        smooth_volume = p_source.base_volume * p_source.volume * slider() * occluder_volume;
        m_audible = listen(real_dt);
        break;
    default:
        if (!advance(dt))
        {
            ScopeLock lock(&SoundRender->voices_lock);
            if (target)
                target->finish();
            target = nullptr;
            release_owner();
            return;
        }
        m_audible = listen(real_dt);
        if (m_stopping && (!m_audible || fis_zero(fade_volume)))
        {
            stop(false);
            return;
        }
        if (!m_audible)
            release_voice();
        else if (target)
            target->set_priority(priority());
        break;
    }

    if (m_to_event <= 0.f)
        propagate();
}

// False when the sound is over.
bool CSoundRender_Emitter::advance(float dt)
{
    if (m_seek >= 0.)
    {
        m_place = std::exchange(m_seek, -1.);
        m_played = m_place / speed();
        m_to_event = 0.f;
        if (target)
            target->restart();
        return true;
    }
    // A voice that waits for its first samples holds the sound where it is.
    if (target && !target->sounding())
        return true;
    m_played += dt;
    m_place += dt * speed();
    if (m_place < m_length)
        return true;
    if (m_looped)
        m_place = std::fmod(m_place, m_length);
    return m_looped;
}

// What reaches the listener; false when it is not worth a voice.
bool CSoundRender_Emitter::listen(float dt)
{
    // What is too quiet to be worth a voice is told by the sound itself: the player's volume makes everything quieter
    // alike and must not make sounds disappear.
    const float volume = slider();
    const bool muted = volume < EPS_S;
    bool quiet = muted;
    if (b2D)
        occluder_volume = 1.f;
    else
    {
        if (SoundRender->listener_position().distance_to(p_source.position) > p_source.max_distance)
        {
            smooth_volume = 0.f;
            return false;
        }
        quiet = quiet || attenuation() * p_source.base_volume * p_source.volume < psSoundCull;
        const float step = OCCLUSION_SPEED * dt;
        occluder_volume = std::clamp(occluder_volume + std::clamp(occlusion() - occluder_volume, -step, step), 0.f, 1.f);
    }
    fade_volume = std::clamp(fade_volume + dt * FADE_SPEED * (m_stopping || quiet ? -1.f : 1.f), 0.f, 1.f);

    const float aim = p_source.base_volume * p_source.volume * volume * occluder_volume * fade_volume;
    smooth_volume += (aim - smooth_volume) * (1.f - std::exp(-dt / VOLUME_SETTLING));
    return !muted && smooth_volume >= psSoundCull * volume;
}
