#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Scene.h"
#include "SoundRender_Source.h"

#include "xrSound/SoundTypes.h"

extern float psSoundCull;

namespace
{
constexpr float EVENT_PULSE = .5f; // seconds between two times the world hears a sound that goes on
constexpr float EVENT_PULSE_SPREAD = .03f;
constexpr float FADE_SPEED = 10.f;       // of the whole volume a second
constexpr float VOLUME_SETTLING = .158f; // seconds to 63 % of a change

// What went out of hearing is heard again once it is clearly in it: at the limit it would come and go.
constexpr float BACK_LOUDER = 1.41f;
constexpr float BACK_NEARER = .97f;

constexpr float AHEAD = .1f; // seconds; a sound that is to begin sooner is the mixer's to begin, to the sample
constexpr float HOLD = .15f; // seconds a voice is not taken away for
constexpr float FADING_IMPORTANCE = .5f; // of a short sound at its end, against its beginning
constexpr float PART_FADE = .1f; // seconds a piece of a recording goes out over at its end
constexpr float SLOWEST = .01f; // of its speed; a slower sound stands still

// Seconds between two looks for the way of a sound: of one at NEAR_BY metres and nearer, and of the farthest.
constexpr float LOOK_PERIOD = .08f, LOOK_PERIOD_FAR = .3f;
constexpr float NEAR_BY = 15.f;

constexpr float EDGE = .1f; // of the distance a sound carries: it goes out over the last of it

constexpr float SIZE_LEAST = .12f; // metres: what goes past the ear does not jump from one to the other

// How far apart two channels are heard: as far as they are, but no wider than so much to either side.
constexpr float WIDEST = PI / 3.f;

// How long a sound is on its way. Nearer than this nobody can tell, and what he does is heard as he does it.
constexpr float AT_ONCE = 10.f;
constexpr float LAG_MOST = 1.5f; // seconds a voice is kept for a sound that has stopped

// The shift of what moves: of a walk there is none, past the second speed there is all of it.
constexpr float SHIFT_FROM = 3.f, SHIFT_FULL = 12.f;
constexpr float SHIFT_SETTLING = .1f;
constexpr float JUMP = 120.f; // metres a second: nobody goes as fast, it was put there

constexpr float WET_THROUGH = .6f; // of what the way takes: a room hears a sound through all that is open
constexpr float ROOM_IMPORTANCE = .02f; // a quieter sound is heard in the listener's room alone

constexpr float NO_SIDE = .01f; // metres from the head: a flat sound nearer to it names no side of its own

// Numbers of a playing's own, from 0 to 1: by its number and which of them it is.
float own_number(u32 number, u32 which)
{
    u32 bits = (number * 4 + which) * 2654435761u;
    bits = (bits ^ bits >> 15) * 0x2c1b3c6du;
    bits = (bits ^ bits >> 12) * 0x297a2d39u;
    return float((bits ^ bits >> 15) >> 8) / float(1u << 24);
}
} // namespace

void CSoundRender_Emitter::set_position(const Fvector& pos)
{
    if (m_placed && _valid(pos))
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
    const bool on_body = m_whose && m_rule->place != SoundMixTable::NONE && source()->channels_num() == 1 &&
        owner_data->s_type == st_Effect;
    m_on_body = on_body ? &SoundRender->mix().place(m_rule->place) : nullptr;
}

void CSoundRender_Emitter::settle(bool two_channels, u32 flags, const Fvector* at)
{
    const bool of_a_place =
        !(flags & sm_2D) && m_known && m_rule->spread >= 0.f && at && at->square_magnitude() > EPS_S;
    m_placed = !two_channels || flags & sm_Point || of_a_place;
    if (flags & sm_2D || !m_placed)
        switch_to_2D();
}

u32 CSoundRender_Emitter::play_time() { return m_state == stPlaying ? u32(std::max(m_played, 0.) * 1000.) : 0; }

bool CSoundRender_Emitter::short_one() const { return !m_looped && m_length <= SoundCache::LONGEST; }

void CSoundRender_Emitter::start(const ref_sound& owner, const CSoundRender_Source& named, u32 flags, float delay)
{
    VERIFY(owner);
    owner_data = owner;
    m_looped = flags & sm_Looped;
    bIgnoringTimeFactor = flags & sm_IgnoreTimeFactor;
    open_air = flags & sm_OpenAir;
    m_whose = owner_data->g_object;

    m_rule = &SoundRender->rules().rules()[named.rule(owner_data->rule, u32(owner_data->g_type))];
    m_known = named.known();
    m_limit = m_rule->limit != SoundMixTable::NONE ? m_rule->limit : SoundRender->mix().limit_of(u32(owner_data->g_type));
    m_bus = SoundRender->mix().route({ owner_data->bus, named.bus(), m_rule->bus }, owner_data->s_type == st_Music);

    const SoundHeader& header = source()->header();
    p_source.min_distance = source()->min_distance(*m_rule);
    p_source.max_distance = source()->max_distance(*m_rule);
    p_source.base_volume = header.base_volume;
    p_source.max_ai_distance = header.max_ai_distance;
    p_source.ai_volume = -1.f;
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

void CSoundRender_Emitter::follow_on(const CSoundRender_Emitter& last)
{
    if (last.b2D)
        switch_to_2D();
    // How loud the recording is differs from playing to playing.
    const float recorded = p_source.base_volume;
    p_source = last.p_source;
    p_source.base_volume = recorded;
    priority_scale = last.priority_scale;
    m_size = last.m_size;
    m_paused = last.m_paused;
}

void CSoundRender_Emitter::set_part(const SoundPart& part)
{
    m_from = std::clamp(double(part.from), 0., m_length);
    const double until = m_from + part.length;
    m_until = part.length > 0.f && until < m_length ? until : 0.;
}

void CSoundRender_Emitter::attach(CSoundRender_Source* tail)
{
    m_chain.add(tail);
    m_length = m_chain.length();
    m_restart = has_voice();
}

bool CSoundRender_Emitter::make_room()
{
    if (m_chain.count < SoundChain::MAX_PARTS)
        return true;
    double& at = m_seek < 0. ? m_place : m_seek;
    const double played = m_chain.parts[0]->seconds();
    if (m_looped || at < played)
        return false;
    m_chain.drop_front();
    m_length -= played;
    at -= played;
    return true;
}

void CSoundRender_Emitter::pause(bool paused, int id)
{
    if (paused && !m_paused)
        m_paused = id;
    else if (!paused && m_paused == id)
        m_paused = 0;
}

// The owner holds no emitter any more, and a sound a replacement of the streamer mode played in the place of is itself
// again.
void CSoundRender_Emitter::give_up_owner()
{
    VERIFY(this == owner_data->feedback);
    owner_data->feedback = nullptr;
    if (owner_data->own_handle)
        owner_data->handle = std::exchange(owner_data->own_handle, nullptr);
    owner_data = nullptr;
}

// For the game it is over, and the world hears no more of it; for the listener it goes on, as a sound of nobody's.
void CSoundRender_Emitter::leave_owner()
{
    ref_sound alone;
    alone._set(xr_new<CSound>(owner_data->handle));
    alone->s_type = owner_data->s_type;
    alone->g_type = owner_data->g_type;
    alone->feedback = this;
    give_up_owner();
    owner_data = alone;
}

void CSoundRender_Emitter::end()
{
    if (!owner_data)
        return;
    m_state = stStopped;
    give_up_owner();
}

void CSoundRender_Emitter::stop(bool isDeffered)
{
    if (!owner_data)
        return;
    // Where the bus has a sound go out slowly its voice does so by itself, and the sound is over at once.
    const bool fades = isDeffered && SoundRender->mix().buses()[m_bus].fade_out <= 0.f;
    if (!fades && !on_its_way())
    {
        end();
        return;
    }
    if (!m_stopping)
    {
        const SoundAir& air = SoundRender->air();
        m_to_fade = on_its_way() ? travel(air) : lag(air);
        m_stopping = true;
    }
    if (!fades)
        leave_owner();
}

bool CSoundRender_Emitter::heard_by_the_world() const { return owner_data->g_type && SoundRender->owned(*owner_data); }

void CSoundRender_Emitter::propagate()
{
    m_to_event = ::Random.randF(EVENT_PULSE - EVENT_PULSE_SPREAD, EVENT_PULSE + EVENT_PULSE_SPREAD);
    if (!heard_by_the_world() || !scene->handler())
        return;

    VERIFY(_valid(p_source.volume));
    const float range = p_source.max_ai_distance * std::min(p_source.heard_volume(), 1.f);
    if (range >= .1f)
        SoundRender->tell_world(*scene->handler(), owner_data, range);
}

float CSoundRender_Emitter::slider() const { return SoundRender->volume(m_bus); }

float CSoundRender_Emitter::size() const
{
    return m_size >= 0.f ? m_size : std::min(p_source.min_distance * m_rule->size_share, m_rule->size_most);
}

float CSoundRender_Emitter::carried() const
{
    if (b2D)
        return 1.f;
    const float full = std::max(p_source.min_distance, EPS_L);
    const float gain = full / (full + m_rule->falloff * (std::max(m_distance, full) - full));
    const float reach = std::max(farthest(), EPS_L);
    return gain * std::clamp((reach - m_distance) / (reach * EDGE), 0.f, 1.f);
}

bool CSoundRender_Emitter::in_the_wind() const
{
    return SoundRender->wind().blows() && m_distance > SoundWind::NEAREST &&
        m_distance < p_source.max_distance * SoundWind::LOUDEST && muffled();
}

// Until a look has told how much of its way is open the wind may bring it as far as it can and changes nothing else:
// nobody would look for a sound that the wind alone carries so far.
void CSoundRender_Emitter::feel_the_wind()
{
    m_wind = {};
    m_brought = 1.f;
    if (!in_the_wind())
        return;
    const Fvector line = Fvector(SoundRender->listener_position()).sub(p_source.position);
    if (m_path.in_the_wind_known())
    {
        m_wind = SoundRender->wind().loss(line, m_path.in_the_wind());
        m_brought = SoundTone(m_wind).gain;
    }
    else
        m_brought = std::max(SoundTone(SoundRender->wind().loss(line, { .share = 1.f })).gain, 1.f);
}

SoundBands CSoundRender_Emitter::lost_on_the_way() const
{
    if (!open_air)
        return m_path.loss() * m_rule->occlusion;
    const SoundSky& sky = SoundRender->sky();
    return b2D ? sky.loss() : sky.loss(way());
}

float CSoundRender_Emitter::loudness() const { return carried() * SoundTone(lost_on_the_way() + m_wind).gain; }

Fvector CSoundRender_Emitter::way() const
{
    Fvector way{ 0.f, 0.f, 0.f };
    if (m_distance > EPS_L)
        way.sub(p_source.position, SoundRender->listener_position()).div(m_distance);
    return way;
}

float CSoundRender_Emitter::travel(const SoundAir& air) const
{
    return b2D ? 0.f : std::max(m_distance - AT_ONCE, 0.f) / air.speed();
}

float CSoundRender_Emitter::lag(const SoundAir& air) const
{
    if (ended() || m_cut || m_paused)
        return 0.f;
    return m_stopping ? std::max(m_to_fade, 0.f) : std::min(travel(air), LAG_MOST);
}

bool CSoundRender_Emitter::arrives() const { return m_place > m_from - AHEAD * speed(); }

// What the world is full of is behind no wall; what the open air is full of the listener's surroundings muffle.
bool CSoundRender_Emitter::muffled() const
{
    return !b2D && !open_air && m_rule->occlusion > 0.f && owner_data->g_type != SOUND_TYPE_WORLD_AMBIENT;
}

bool CSoundRender_Emitter::beyond() const
{
    return !b2D && m_distance > farthest() * (m_unheard ? BACK_NEARER : 1.f);
}

void CSoundRender_Emitter::update(float real_dt, float stood, const SoundAir& air)
{
    VERIFY2(owner_data || m_state == stStopped, "owner");
    m_moving = false;
    if (m_state == stStopped)
        return;
    if (!m_levelled)
        find_level();
    if (m_paused || (m_stopping && m_state != stPlaying))
    {
        m_audible = has_voice();
        if (m_stopping && !on_its_way())
            end();
        return;
    }

    m_dt = real_dt;
    m_since_look += real_dt;
    const float dt = real_dt * time_factor();
    switch (m_state)
    {
    case stDelayed: m_delay = std::max(m_delay - dt, 0.f); [[fallthrough]];
    case stStarting:
        m_state = m_delay <= AHEAD ? stPlaying : stDelayed;
        if (m_state == stPlaying)
            begin(air);
        break;
    default:
        move(dt, air);
        // Where the sound is, is where its voice is: what the voice waited for its samples is no time of the sound's.
        if (has_voice())
        {
            m_voiced += real_dt;
            const float stand = std::exchange(m_stood, stood) - stood;
            m_place += double(stand * time_factor()) * speed();
            m_played += stand * time_factor();
        }
        m_to_event -= dt;
        m_to_fade -= real_dt;
        if (!advance(dt))
        {
            end();
            return;
        }
        break;
    }
    m_moving = m_state == stPlaying;
    feel_the_wind();
}

void CSoundRender_Emitter::find_level()
{
    m_levelled = m_chain.first->findings();
    if (m_levelled)
        m_level = m_chain.first->level(*m_rule);
}

// The same recording played again is not the same sound again, where its bus says so. What goes on and on has nothing to
// be told apart from.
void CSoundRender_Emitter::vary()
{
    const SoundBus& bus = SoundRender->mix().buses()[m_bus];
    if (m_looped)
        return;
    m_detuned = 1.f + bus.vary_pitch * (2.f * own_number(m_number, 0) - 1.f);
    p_source.base_volume *= decibels_to_gain(-bus.vary_level * own_number(m_number, 1));
}

void CSoundRender_Emitter::begin(const SoundAir& air)
{
    vary();
    m_distance = SoundRender->listener_position().distance_to(p_source.position);
    // The world hears it where it is, the listener when it has come to him.
    m_place = m_seek < 0. ? m_from - double(m_delay + travel(air) * time_factor()) * speed() : std::exchange(m_seek, -1.);
    m_played = (m_place - m_from) / speed();
    m_to_event = m_delay;
    m_dt = 0.f;
    fade_volume = 1.f;
    smooth_volume = p_source.base_volume * p_source.volume;
}

// How far it is, and what the way it goes makes of its pitch.
void CSoundRender_Emitter::move(float dt, const SoundAir& air)
{
    const float distance = SoundRender->listener_position().distance_to(p_source.position);
    const float gone = distance - std::exchange(m_distance, distance);
    if (dt <= 0.f || std::abs(gone) > JUMP * dt)
        return;
    m_away += (gone / dt - m_away) * (1.f - std::exp(-dt / SHIFT_SETTLING));
    const float share = std::clamp((std::abs(m_away) - SHIFT_FROM) / (SHIFT_FULL - SHIFT_FROM), 0.f, 1.f);
    pitch_shift = b2D ? 1.f : 1.f - m_away * share * share * (3.f - 2.f * share) / air.speed();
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
    if (m_until > 0. && !m_cut && m_place >= m_until - PART_FADE * speed())
    {
        // For the listener it is over; what the world hears of it goes on for the whole of the recording.
        m_cut = true;
        m_stopping = !heard_by_the_world();
        m_to_fade = 0.f;
    }
    if (m_place < m_length)
        return true;
    if (m_looped)
        m_place = std::fmod(m_place, m_length);
    return m_looped;
}

float CSoundRender_Emitter::lateness() const
{
    if (!m_moving || m_cut || !muffled() || !arrives() || beyond() || slider() < EPS_S ||
        straight_volume() < psSoundCull)
        return 0.f;
    if (!m_path.looked())
        return flt_max;
    return m_since_look / std::clamp(LOOK_PERIOD * m_distance / NEAR_BY, LOOK_PERIOD, LOOK_PERIOD_FAR);
}

SoundPath::Ends CSoundRender_Emitter::ends() const
{
    return { SoundRender->listener_position(), p_source.position, size(), in_the_wind() };
}

void CSoundRender_Emitter::look(const SoundPath::Ends& from, u32 tries)
{
    m_since_look = 0.f;
    if (tries)
        m_path.look(scene->geometry(), SoundRender->routes(*scene), from, tries);
    else
        m_path.glance(scene->geometry(), from);
}

void CSoundRender_Emitter::hear()
{
    // (It may have been stopped while the ways were looked for.)
    if (!m_moving || !isPlaying())
        return;
    m_audible = listen(m_dt);
    if (m_stopping && arrives() && (!m_audible || fis_zero(fade_volume)))
    {
        end();
        return;
    }
    if (m_to_event <= 0.f && !m_stopping)
        propagate();
}

// What reaches the listener; false when it is not worth a voice.
bool CSoundRender_Emitter::listen(float dt)
{
    // It is still on its way to him.
    if (!arrives())
        return false;

    // What is too quiet to be worth a voice is told by the sound itself: the player's volume makes everything quieter
    // alike and must not make sounds disappear.
    const bool muted = slider() < EPS_S;
    if (m_path.looked())
    {
        m_path.follow(dt);
        feel_the_wind();
    }
    if (beyond())
    {
        smooth_volume = 0.f;
        m_path.forget();
        m_unheard = true;
        return false;
    }
    const float least = psSoundCull * (m_unheard ? BACK_LOUDER : 1.f);
    const bool quiet = muted || loudness() * own_volume() < least;
    const bool fades = (m_stopping && m_to_fade <= 0.f) || m_cut || quiet;
    fade_volume = std::clamp(fade_volume + dt * FADE_SPEED * (fades ? -1.f : 1.f), 0.f, 1.f);

    const float aim = p_source.base_volume * p_source.volume * fade_volume;
    smooth_volume += (aim - smooth_volume) * (1.f - std::exp(-dt / VOLUME_SETTLING));
    m_unheard = muted || smooth_volume * m_level < least || (m_cut && fis_zero(fade_volume));
    return !m_unheard;
}

SoundSelection::Claim CSoundRender_Emitter::claim()
{
    // What is held is silent, and what is nearly over has said what it had to say.
    float importance = m_paused ? 0.f : heard_volume() * loudness() * priority_scale * m_rule->priority;
    if (short_one())
        importance *= 1.f - (1.f - FADING_IMPORTANCE) * float(std::clamp(m_place / m_length, 0., 1.));
    return { .importance = importance,
        .number = m_number,
        .limit = m_limit,
        .voiced = has_voice(),
        .kept = has_voice() && m_voiced < HOLD && !m_paused,
        .owner = this };
}

void CSoundRender_Emitter::begin_voice(u32 id, double now, float fade_in)
{
    voice.id = id;
    voice.chain = m_chain;
    voice.rule = m_rule;
    voice.from = std::max(m_place, m_from);
    voice.begins = now + std::max(m_from - m_place, 0.) / (speed() * std::max(time_factor(), SLOWEST));
    voice.fade_in = fade_in;
    voice.looped = m_looped;
    voice.bus = m_bus;
    m_was_heard = true;
    m_restart = false;
    m_voiced = m_stood = 0.f;
}

void CSoundRender_Emitter::tell_voice(SoundRooms& rooms, const SoundAir& air)
{
    // (A part of the player and a side of his own make no sense together.)
    const bool sided = std::hypot(p_source.position.x, p_source.position.z) > NO_SIDE;
    const SoundPlace* on_body = b2D && !sided ? m_on_body : nullptr;
    voice.flat = b2D && !on_body;
    voice.pitch = p_source.freq * m_detuned * pitch_shift * time_factor();
    voice.held = m_paused || voice.pitch < SLOWEST;
    voice.gain = smooth_volume;
    voice.sends = {};
    const SoundBands lost = lost_on_the_way();
    const SoundBus& bus = SoundRender->mix().buses()[m_bus];
    if (b2D)
    {
        voice.position = on_body ? SoundRender->on_listener(*on_body) : p_source.position;
        voice.size = on_body ? on_body->size : 0.f;
        voice.direct = SoundTone(lost);
        // The room is heard on what somebody does in it; the interface and music are in no room.
        if (const float share = m_whose ? bus.flat_room * rooms.listener().share(0.f) : 0.f; share > 0.f)
            voice.sends[0] = { { share * voice.direct.gain, voice.direct.highs }, 0 };
        return;
    }

    const Fvector straight = way();
    const Fvector from = open_air ? SoundRender->sky().direction(straight) : m_path.direction(straight);
    const float left = carried();
    const SoundBands swallowed = air.loss() * m_distance + m_wind;
    voice.position = Fvector(SoundRender->listener_position()).mad(from, m_distance);
    voice.size = std::max(size(), SIZE_LEAST);
    if (m_chain.parts[0]->channels_num() == 2)
        place_channels();
    voice.direct = SoundTone(lost + swallowed);
    // (No wind brings more of it than there is beside it.)
    voice.direct.gain = std::min(voice.direct.gain * left, 1.f);

    // The room of the listener rings with what gets into it, and the sound's own is heard through the same openings.
    const SoundTone wet(lost * WET_THROUGH + swallowed);
    const SoundRoom& here = rooms.listener();
    voice.sends[0] = { { wet.gain * left * bus.room * here.share(m_distance), wet.highs }, 0 };
    const float loud = heard_volume();
    const float importance = loud * left * wet.gain * bus.room;
    if (importance < ROOM_IMPORTANCE || open_air || scene != DefaultSoundScene)
        return;
    const SoundRoom* there = rooms.around(p_source.position, importance);
    if (!there || there->like(here))
        return;
    const float gain = wet.gain * left * bus.room * there->share(m_distance);
    voice.sends[1] = { { gain, wet.highs }, rooms.hear(p_source.position, _sqr(loud * gain), from) };
}

// Two channels stand as far from one another as the thing they were recorded of is wide, across the way to it: the
// voice is told how wide that is for the listener and to which side, and has the mixer open them by as much.
void CSoundRender_Emitter::place_channels()
{
    const float half = std::max(.5f * m_rule->spread, voice.size);
    const float open = std::min(std::atan2(half, std::max(m_distance, SIZE_LEAST)), WIDEST);
    // Of the whole circle: the pair is spread over it by as much as its two sides stand apart from the middle.
    const float share = std::tan(open) / (1.f + std::tan(open));
    // The mixer's own reckoning of a radius, backwards.
    const float distance = std::max(m_distance, EPS_L);
    voice.size = share <= .5f ? distance * std::sin(PI * share) : distance / (2.f * (1.f - share));
    Fvector right;
    right.crossproduct(SoundRender->listener_up(), SoundRender->listener_ahead());
    const Fvector to = Fvector(voice.position).sub(SoundRender->listener_position());
    voice.turn = std::atan2(to.dotproduct(right), to.dotproduct(SoundRender->listener_ahead()));
}
