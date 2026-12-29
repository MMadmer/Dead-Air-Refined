// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundFilms.h"

bool SoundFilms::create()
{
    return std::ranges::all_of(m_films, [](Film& film) { return film.voice.create(); });
}

void SoundFilms::destroy()
{
    for (Film& film : m_films)
    {
        film.voice.destroy();
        film.feed.reset();
    }
}

void SoundFilms::play(std::shared_ptr<SoundFeed>&& feed)
{
    const auto film = std::ranges::find_if(m_films, [](const Film& place) { return !place.feed; });
    if (film != m_films.end())
        film->feed = std::move(feed);
}

void SoundFilms::update(const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Buses& buses, double now)
{
    for (Film& film : m_films)
        if (film.feed && !go_on(film, frame, tick, buses, now))
            film.feed.reset();
}

bool SoundFilms::go_on(
    Film& film, const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Buses& buses, double now)
{
    SoundFeed& feed = *film.feed;
    SoundVoice& voice = film.voice;
    const float leaving = feed.leaving();
    if (!voice.id())
    {
        if (leaving > 0.f)
            return false;
        if (!SoundStream::has_block(feed))
            return true;
        film.state = {
            .id = ++m_last_id, .feed = &feed, .begins = now, .bus = SoundMixTable::MUSIC, .flat = true, .gain = 1.f };
        voice.start(film.state);
    }
    else if (leaving > 0.f && !voice.leaving())
        voice.leave(leaving);
    film.state.held = frame.music_held;
    voice.tell(film.state);
    if (!voice.update(tick, buses))
        return false;
    // Offline nothing is heard between two ticks.
    feed.tell(m_device.until_heard(voice.source(), voice.stream()->queued_seconds()),
        voice.sounding() && !m_device.is_offline());
    return true;
}
