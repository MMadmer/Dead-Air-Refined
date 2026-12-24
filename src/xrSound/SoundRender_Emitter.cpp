#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"

#include "xrServerEntities/ai_sounds.h"

extern float psSoundCull;

namespace
{
constexpr float EVENT_PULSE = .5f; // seconds between two times the world hears a sound that goes on
constexpr float EVENT_PULSE_SPREAD = .03f;
constexpr float FADE_SPEED = 10.f;       // of the whole volume a second
constexpr float OCCLUSION_SPEED = 1.f;
constexpr float OCCLUSION_PERIOD = .05f; // seconds between two looks at the walls
constexpr float VOLUME_SETTLING = .158f; // seconds to 63 % of a change

// What went out of hearing is heard again once it is clearly in it: at the limit it would come and go.
constexpr float BACK_LOUDER = 1.41f;
constexpr float BACK_NEARER = .97f;

constexpr float AHEAD = .1f; // seconds; a sound that is to begin sooner is the mixer's to begin, to the sample
constexpr float HOLD = .15f; // seconds a voice is not taken away for
constexpr float FADING_IMPORTANCE = .5f; // of a short sound at its end, against its beginning
constexpr float SLOWEST = .01f; // of its speed; a slower sound stands still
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

u32 CSoundRender_Emitter::play_time() { return m_state == stPlaying ? u32(std::max(m_played, 0.) * 1000.) : 0; }

bool CSoundRender_Emitter::short_one() const { return !m_looped && m_length <= SoundCache::LONGEST; }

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

    m_delay = std::max(delay, 0.f);
    m_state = stStarting;
}

void CSoundRender_Emitter::attach(CSoundRender_Source* tail)
{
    m_chain.add(tail);
    m_length = m_chain.length();
    m_restart = has_voice();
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
        m_stopping = true;
    else if (owner_data)
        release_owner();
}

void CSoundRender_Emitter::propagate()
{
    m_to_event = ::Random.randF(EVENT_PULSE - EVENT_PULSE_SPREAD, EVENT_PULSE + EVENT_PULSE_SPREAD);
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

float CSoundRender_Emitter::occlusion(float dt)
{
    if (b2D || owner_data->g_type == SOUND_TYPE_WORLD_AMBIENT)
        return 1.f;
    m_to_ray -= dt;
    if (m_to_ray <= 0.f)
    {
        // Sounds that began together do not look together ever after.
        m_to_ray = OCCLUSION_PERIOD * (1.f + .1f * float(m_number % 5));
        m_let_through = scene->get_occlusion(p_source.position, .2f, m_occluder);
    }
    return m_let_through;
}

void CSoundRender_Emitter::update(float real_dt, float stood)
{
    VERIFY2(owner_data || m_state == stStopped, "owner");
    if (m_state == stStopped)
        return;
    if (m_paused || (m_stopping && m_state != stPlaying))
    {
        m_audible = has_voice();
        if (m_stopping)
            stop(false);
        return;
    }

    const float dt = real_dt * time_factor();
    switch (m_state)
    {
    case stDelayed: m_delay = std::max(m_delay - dt, 0.f); [[fallthrough]];
    case stStarting:
        m_state = m_delay <= AHEAD ? stPlaying : stDelayed;
        if (m_state == stPlaying)
            begin();
        break;
    default:
        // Where the sound is, is where its voice is: what the voice waited for its samples is no time of the sound's.
        if (has_voice())
        {
            m_voiced += real_dt;
            const float stand = std::exchange(m_stood, stood) - stood;
            m_place += double(stand * time_factor()) * speed();
            m_played += stand * time_factor();
        }
        m_to_event -= dt;
        if (!advance(dt))
        {
            release_owner();
            return;
        }
        m_audible = listen(real_dt);
        if (m_stopping && (!m_audible || fis_zero(fade_volume)))
        {
            stop(false);
            return;
        }
        m_unheard = !m_audible;
        break;
    }

    if (m_state == stPlaying && m_to_event <= 0.f)
        propagate();
}

void CSoundRender_Emitter::begin()
{
    m_place = m_seek < 0. ? -double(m_delay) * speed() : std::exchange(m_seek, -1.);
    m_played = m_place / speed();
    m_to_event = m_delay;
    m_to_ray = 0.f;
    fade_volume = 1.f;
    occluder_volume = occlusion(0.f);
    smooth_volume = p_source.base_volume * p_source.volume * slider() * occluder_volume;
    m_audible = listen(0.f);
    m_unheard = !m_audible;
}

// False when the sound is over.
bool CSoundRender_Emitter::advance(float dt)
{
    if (m_seek >= 0.)
    {
        m_place = std::exchange(m_seek, -1.);
        m_played = m_place / speed();
        m_to_event = 0.f;
        m_restart = has_voice();
        return true;
    }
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
    const float least = psSoundCull * (m_unheard ? BACK_LOUDER : 1.f);
    bool quiet = muted;
    if (b2D)
        occluder_volume = 1.f;
    else
    {
        const float farthest = p_source.max_distance * (m_unheard ? BACK_NEARER : 1.f);
        if (SoundRender->listener_position().distance_to(p_source.position) > farthest)
        {
            smooth_volume = 0.f;
            return false;
        }
        quiet = quiet || attenuation() * p_source.base_volume * p_source.volume < least;
        if (has_voice())
        {
            const float step = OCCLUSION_SPEED * dt;
            occluder_volume =
                std::clamp(occluder_volume + std::clamp(occlusion(dt) - occluder_volume, -step, step), 0.f, 1.f);
        }
        else if (!quiet)
            occluder_volume = occlusion(dt);
    }
    fade_volume = std::clamp(fade_volume + dt * FADE_SPEED * (m_stopping || quiet ? -1.f : 1.f), 0.f, 1.f);

    const float aim = p_source.base_volume * p_source.volume * volume * occluder_volume * fade_volume;
    smooth_volume += (aim - smooth_volume) * (1.f - std::exp(-dt / VOLUME_SETTLING));
    return !muted && smooth_volume >= least * volume;
}

SoundSelection::Claim CSoundRender_Emitter::claim()
{
    // What is held is silent, and what is nearly over has said what it had to say.
    float importance = m_paused ? 0.f : smooth_volume * attenuation() * priority_scale;
    if (short_one())
        importance *= 1.f - (1.f - FADING_IMPORTANCE) * float(std::clamp(m_place / m_length, 0., 1.));
    return { .importance = importance,
        .number = m_number,
        .kind = SoundSelection::kind_of(u32(owner_data->g_type)),
        .voiced = has_voice(),
        .kept = has_voice() && m_voiced < HOLD && !m_paused,
        .owner = this };
}

void CSoundRender_Emitter::begin_voice(u32 id, double now)
{
    voice.id = id;
    voice.chain = m_chain;
    voice.from = std::max(m_place, 0.);
    voice.begins = now + std::max(-m_place, 0.) / (speed() * std::max(time_factor(), SLOWEST));
    voice.looped = m_looped;
    m_restart = false;
    m_voiced = m_stood = 0.f;
}

void CSoundRender_Emitter::tell_voice()
{
    voice.flat = b2D;
    voice.room = in_room();
    voice.pitch = p_source.freq * time_factor();
    voice.held = m_paused || voice.pitch < SLOWEST;
    voice.position = p_source.position;
    voice.min_distance = p_source.min_distance;
    voice.max_distance = p_source.max_distance;
    voice.gain = smooth_volume;
    // The occluded share of what the walls take of the volume takes the highs as well.
    const float share = (1.f - occluder_volume) / (1.f - psSoundOcclusionScale);
    voice.occlusion = b2D ? 0.f : std::clamp(share, 0.f, 1.f) * psSoundOcclusionHF;
}
