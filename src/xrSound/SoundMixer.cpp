// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundMixer.h"

#include "xrCore/Threading/ScopeLock.hpp"
#include "xrCore/Threading/ThreadUtil.h"

namespace
{
constexpr u32 REST = 10; // milliseconds between two ticks when the game has nothing new to say
constexpr u32 REST_RESTLESS = 4; // while a voice fades or waits for its samples
constexpr double FEEDING = .004; // seconds a tick may spend on the streams

constexpr float VOLUME_GLIDE = .3f; // seconds from silence to the whole volume
constexpr double SOON = .001; // what begins no later than that begins at once

// The device's clock goes from block to block. It is read at any time within one, so where it was farthest ahead of
// ours is where it stands; the two differ by less than CLOCK_DRIFT, and one that falls back farther than CLOCK_BREAK
// has stood still.
constexpr double CLOCK_DRIFT = 2e-4;
constexpr double CLOCK_BREAK = .1;

// The volume of the world is not that of the music and the films.
SoundVoice::Tick music_tick(SoundVoice::Tick tick)
{
    tick.volume = 1.f;
    return tick;
}
} // namespace

bool SoundMixer::open(pcstr device, SoundDevice::Headphones headphones)
{
    if (!m_device.open(device, headphones) || !create())
        return false;
    m_thread = Threading::RunThread("Sound", [this] { run(); });
    return true;
}

bool SoundMixer::open_offline(u32 rate, u32 speakers)
{
    const ALCenum channels = speakers == 8 ? ALC_7POINT1_SOFT :
        speakers == 6                      ? ALC_5POINT1_SOFT :
        speakers == 4                      ? ALC_QUAD_SOFT :
                                             ALC_STEREO_SOFT;
    m_rate = rate;
    m_channels = speakers ? speakers : 2;
    return m_device.open_offline(rate, channels, speakers ? SoundDevice::Headphones::Off : SoundDevice::Headphones::On) &&
        create();
}

bool SoundMixer::create()
{
    // How a sound gets quieter with the distance is the sound engine's to say, not the library's.
    alDistanceModel(AL_NONE);
    if (!m_effects.create() || !m_music.create() || !m_films.create())
    {
        Log("! SOUND: the device has no room effects or no voices");
        m_device.close();
        return false;
    }
    while (m_voices.size() < VOICES + SPARES)
    {
        auto voice = xr_make_unique<SoundVoice>(m_cache, m_effects);
        if (!voice->create())
        {
            Msg("! SOUND: the device gives %zu voices of %u", m_voices.size(), VOICES + SPARES);
            m_device.close();
            return false;
        }
        m_free.push_back(voice.get());
        m_voices.push_back(std::move(voice));
    }
    m_mix.emplace(m_table);
    for (SoundFrame& frame : m_frames)
        frame.volumes = m_table.volumes();
    m_opened = std::chrono::steady_clock::now();
    m_ticked = now();
    return true;
}

void SoundMixer::close()
{
    if (m_thread.joinable())
    {
        m_quit = true;
        m_wake.raise();
        m_thread.join();
    }
    if (!m_device.is_open())
        return;
    for (const auto& voice : m_voices)
        voice->destroy();
    m_music.destroy();
    m_films.destroy();
    m_voices.clear();
    m_cache.clear();
    m_effects.destroy();
    m_device.close();
}

double SoundMixer::now() const
{
    return m_rate ? double(m_rendered) / m_rate :
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - m_opened).count();
}

void SoundMixer::publish()
{
    {
        ScopeLock lock(&m_lock);
        if (m_fresh)
            m_next->parting.insert(m_next->parting.end(), m_pending->parting.begin(), m_pending->parting.end());
        std::swap(m_next, m_pending);
        m_fresh = true;
    }
    m_wake.raise();
}

SoundMixer::Report SoundMixer::report() const
{
    ScopeLock lock(&m_lock);
    return m_report;
}

void SoundMixer::play_music(SoundMusicQueue&& queue)
{
    ScopeLock lock(&m_lock);
    m_music_queue = std::move(queue);
    m_music_order = MusicOrder::Play;
    m_wake.raise();
}

void SoundMixer::stop_music()
{
    ScopeLock lock(&m_lock);
    m_music_order = MusicOrder::Stop;
    m_wake.raise();
}

void SoundMixer::resume_music()
{
    ScopeLock lock(&m_lock);
    // A stop the mixer has not heard of yet never was.
    if (m_music_order != MusicOrder::Play)
        m_music_order = m_music_order == MusicOrder::Stop ? MusicOrder::None : MusicOrder::Resume;
    m_wake.raise();
}

bool SoundMixer::play_film(std::shared_ptr<SoundFeed> feed)
{
    ScopeLock lock(&m_lock);
    if (!m_film_places)
        return false;
    --m_film_places;
    m_new_films.push_back(std::move(feed));
    m_wake.raise();
    return true;
}

void SoundMixer::choose_device(pcstr name, SoundDevice::Headphones headphones)
{
    ScopeLock lock(&m_lock);
    m_device_name = name;
    m_headphones = headphones;
    m_device_chosen = true;
    m_wake.raise();
}

bool SoundMixer::take_device_names(xr_vector<xr_string>& names)
{
    ScopeLock lock(&m_lock);
    if (!std::exchange(m_device_names_changed, false))
        return false;
    names = std::move(m_device_names);
    return true;
}

void SoundMixer::render(float* samples, u32 frames)
{
    while (frames)
    {
        tick();
        const u32 slice = std::min(frames, m_rate * REST / 1000);
        m_device.render(samples, slice);
        samples += size_t(slice) * m_channels;
        frames -= slice;
        m_rendered += slice;
    }
}

void SoundMixer::run()
{
    Platform::set_thread_priority(Platform::ThreadPriority::highest);
    while (!m_quit)
        if (const u32 rest = tick())
            m_wake.wait(rest);
}

template <typename Function>
void SoundMixer::each_voice(Function&& function)
{
    for (SoundVoice* voice : m_playing)
        if (voice)
            function(*voice);
    for (SoundVoice* voice : m_leaving)
        function(*voice);
    m_music.each_voice(function);
    m_films.each_voice(function);
}

u32 SoundMixer::tick()
{
    const double begun = now();
    const float dt = float(begun - std::exchange(m_ticked, begun));

    const bool fresh = take_orders();
    follow_clock(begun, dt);
    if (fresh)
        place_voices(begun);

    const SoundFrame& frame = *m_heard;
    const float glide = dt / VOLUME_GLIDE;
    m_volume += std::clamp(frame.volume - m_volume, -glide, glide);
    const SoundVoice::Tick step{
        .dt = dt, .clock = m_device.clock(), .volume = m_volume, .effects = frame.effects };

    mix_buses(step);
    const SoundMix::Gains& buses = m_mix->gains();

    m_device.begin_changes();
    if (fresh)
    {
        // OpenAL looks along -Z.
        const Fvector &at = frame.position, &ahead = frame.ahead, &up = frame.up;
        const ALfloat orientation[] = { ahead.x, ahead.y, -ahead.z, up.x, up.y, -up.z };
        A_CHK(alListener3f(AL_POSITION, at.x, at.y, -at.z));
        A_CHK(alListenerfv(AL_ORIENTATION, orientation));
        if (frame.effects)
            m_effects.set_rooms(frame.rooms, ahead, up, begun);
        else
            m_effects.no_rooms();
    }
    for (SoundVoice* voice : m_playing)
        if (voice)
            (void)voice->update(step, buses);
    std::erase_if(m_leaving, [this, &step, &buses](SoundVoice* voice) {
        if (voice->update(step, buses))
            return false;
        m_free.push_back(voice);
        return true;
    });
    m_music.update(frame, music_tick(step), buses, begun);
    m_films.update(frame, music_tick(step), buses, begun);
    start_ready(begun);
    m_device.end_changes();

    bool more = false;
    feed(more);
    m_cache.update(frame.cache_budget);

    bool restless = false;
    each_voice([&restless](const SoundVoice& voice) { restless = restless || voice.restless(); });
    tell_report(begun, now() - begun);
    return more ? 0 : restless || m_volume != frame.volume || m_mix->restless() ? REST_RESTLESS : REST;
}

// What every voice is about to sound like, and what the buses make of all of it.
void SoundMixer::mix_buses(const SoundVoice::Tick& tick)
{
    const SoundFrame& frame = *m_heard;
    const SoundRanges range = frame.range != SoundRanges::Auto ? frame.range :
        m_device.on_headphones()                               ? SoundRanges::Headphones :
                                                                 SoundRanges::Speakers;
    m_mix->begin(frame.volumes, tick.dt);
    for (SoundVoice* voice : m_playing)
        if (voice)
            voice->measure(*m_mix, range, tick);
    for (SoundVoice* voice : m_leaving)
        voice->measure(*m_mix, range, tick);
    const auto measure = [&](SoundVoice& voice) { voice.measure(*m_mix, range, music_tick(tick)); };
    m_music.each_voice(measure);
    m_films.each_voice(measure);
    m_mix->finish(m_table.range(range));
}

// What the game and the system have asked for since the last tick; true when there is a new frame.
bool SoundMixer::take_orders()
{
    MusicOrder music;
    SoundMusicQueue queue;
    xr_vector<std::shared_ptr<SoundFeed>> films;
    xr_string device;
    SoundDevice::Headphones headphones;
    bool fresh, chosen;
    {
        ScopeLock lock(&m_lock);
        fresh = std::exchange(m_fresh, false);
        if (fresh)
            std::swap(m_pending, m_heard);
        music = std::exchange(m_music_order, MusicOrder::None);
        if (music == MusicOrder::Play)
            queue = std::move(m_music_queue);
        films.swap(m_new_films);
        chosen = std::exchange(m_device_chosen, false);
        device.swap(m_device_name);
        headphones = m_headphones;
    }
    switch (music)
    {
    case MusicOrder::Play: m_music.play(std::move(queue)); break;
    case MusicOrder::Stop: m_music.stop(); break;
    case MusicOrder::Resume: m_music.resume(); break;
    default: break;
    }
    for (std::shared_ptr<SoundFeed>& film : films)
        m_films.play(std::move(film));

    if (m_device.is_offline())
        return fresh;
    if (chosen)
        m_device.choose(device.c_str(), headphones);
    m_device.update(m_ticked);
    if (xr_vector<xr_string> names; m_device.take_names(names))
    {
        ScopeLock lock(&m_lock);
        m_device_names = std::move(names);
        m_device_names_changed = true;
    }
    return fresh;
}

void SoundMixer::follow_clock(double now, float dt)
{
    const double lead = double(m_device.clock()) * 1e-9 - now;
    m_lead -= CLOCK_DRIFT * dt;
    if (lead > m_lead || lead < m_lead - CLOCK_BREAK)
        m_lead = lead;
}

// Whoever has no place in the frame any more goes first, whoever is new in it takes a free voice then.
void SoundMixer::place_voices(double now)
{
    const SoundFrame& frame = *m_heard;
    const auto wanted = [&frame](size_t place) { return place < frame.voices.size() ? frame.voices[place].id : 0; };
    for (size_t place = 0; place < m_playing.size(); ++place)
    {
        SoundVoice*& voice = m_playing[place];
        if (!voice)
            continue;
        if (voice->id() == wanted(place))
        {
            voice->tell(frame.voices[place]);
            continue;
        }
        const auto parting = std::ranges::find(frame.parting, voice->id(), &SoundFrame::Parting::id);
        if (parting == frame.parting.end())
            voice->leave();
        else if (parting->ended)
            voice->finish();
        else
            voice->leave(std::max(parting->fade, SoundVoice::FADE), parting->lag);
        m_leaving.push_back(std::exchange(voice, nullptr));
    }
    for (size_t place = 0; place < frame.voices.size(); ++place)
    {
        if (!wanted(place) || m_playing[place])
            continue;
        if (m_free.empty())
        {
            const auto quietest = std::ranges::min_element(m_leaving, {}, &SoundVoice::fade);
            (*quietest)->cut();
            m_free.push_back(*quietest);
            m_leaving.erase(quietest);
            ++m_counters.cut;
        }
        SoundVoice* voice = m_free.back();
        m_free.pop_back();
        const SoundVoiceState& state = frame.voices[place];
        voice->start(state, state.begins > now + SOON ? ALint64SOFT((state.begins + m_lead) * 1e9) : 0);
        m_playing[place] = voice;
    }
}

// What begins as soon as it can begins together.
void SoundMixer::start_ready(double now)
{
    m_ready.clear();
    m_sources.clear();
    each_voice([this](SoundVoice& voice) {
        if (!voice.prepare())
            return;
        m_ready.push_back(&voice);
        if (!voice.due())
            m_sources.push_back(voice.source());
    });
    if (!m_sources.empty())
        alSourcePlayv(ALsizei(m_sources.size()), m_sources.data());
    for (SoundVoice* voice : m_ready)
    {
        if (voice->due())
            m_device.play_at(voice->source(), voice->due());
        voice->started(now);
    }
}

// A block for the stream that has the least left, over and over: what is about to run dry never waits for the rest.
void SoundMixer::feed(bool& more)
{
    m_counters.streams = 0;
    each_voice([this](SoundVoice& voice) { m_counters.streams += voice.stream() ? 1 : 0; });

    const double until = now() + FEEDING;
    while (true)
    {
        SoundStream* neediest = nullptr;
        each_voice([&neediest](SoundVoice& voice) {
            SoundStream* stream = voice.sounding() && !voice.leaving() ? voice.stream() : nullptr;
            if (stream && stream->wants() && (!neediest || stream->ahead() < neediest->ahead()))
                neediest = stream;
        });
        more = neediest;
        if (!neediest || (!m_rate && now() >= until))
            return;
        m_counters.dry += neediest->ahead() ? 0 : 1;
        neediest->feed();
    }
}

void SoundMixer::tell_report(double now, double took)
{
    m_counters.voices = 0;
    each_voice([this](const SoundVoice& voice) { m_counters.voices += voice.sounding() ? 1 : 0; });
    m_counters.leaving = u32(m_leaving.size());
    m_counters.busy = float(took * 1000.);
    if (now >= m_longest_until)
    {
        m_longest_until = now + 1.;
        m_counters.longest = 0.f;
    }
    m_counters.longest = std::max(m_counters.longest, m_counters.busy);
    m_counters.cache = m_cache.counters();
    m_counters.mix = m_mix->meters();

    ScopeLock lock(&m_lock);
    for (size_t place = 0; place < m_playing.size(); ++place)
        m_report.stood[place] = m_playing[place] ? Stood{ m_playing[place]->id(), m_playing[place]->stood() } : Stood{};
    m_report.counters = m_counters;
    m_film_places = SoundFilms::VOICES - m_films.count() - u32(m_new_films.size());
}
