// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundDevice.h"
#include "SoundFeed.h"
#include "SoundVoice.h"

#include <algorithm>
#include <array>
#include <memory>

// The films that are heard, each through a voice of its own on the bus of the music: they have no place in the world, stand
// still when the music does and play on while a level loads. Of the mixer's thread alone.
class SoundFilms final : Noncopyable
{
public:
    static constexpr u32 VOICES = 4;

    SoundFilms(const SoundDevice& device, SoundCache& cache, SoundEffects& effects)
        : m_device(device),
          m_films{ { { cache, effects }, { cache, effects }, { cache, effects }, { cache, effects } } }
    {
    }

    bool create();
    void destroy();

    // Those that play or fade out: there is a place for VOICES of them.
    [[nodiscard]] u32 count() const
    {
        return u32(std::ranges::count_if(m_films, [](const Film& film) { return bool(film.feed); }));
    }
    void play(std::shared_ptr<SoundFeed>&& feed);

    // Once a tick.
    void update(const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Buses& buses, double now);

    template <typename Function>
    void each_voice(Function&& function)
    {
        for (Film& film : m_films)
            if (film.voice.id())
                function(film.voice);
    }

private:
    struct Film
    {
        SoundVoice voice; // begins with the first samples
        SoundVoiceState state;
        std::shared_ptr<SoundFeed> feed;

        Film(SoundCache& cache, SoundEffects& effects) : voice(cache, effects) {}
    };

    const SoundDevice& m_device;
    std::array<Film, VOICES> m_films;
    u32 m_last_id{};

    // False when it is over.
    [[nodiscard]] bool go_on(
        Film& film, const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Buses& buses, double now);
};
