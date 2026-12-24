// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundCache.h"
#include "SoundDevice.h"
#include "SoundFilms.h"
#include "SoundMix.h"
#include "SoundMusic.h"
#include "SoundRender_Effects.h"

#include "xrCommon/xr_smart_pointers.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Threading/Lock.hpp"

#include <chrono>
#include <limits>
#include <optional>
#include <thread>

// The mixer's side of the sound engine, on a thread of its own: the device, the voices, their samples and streams, the
// music, the films. The game leaves it what is to sound (SoundFrame) and never waits for it, and it goes on by itself
// however long the next frame takes. Offline there is no thread: it runs between the samples it is asked for, in the
// same steps.
class SoundMixer final : Noncopyable
{
public:
    static constexpr u32 VOICES = 256; // at once, music and films aside

    // For how long the sound of a voice has stood still although the game believed it went on.
    struct Stood
    {
        u32 id{};
        float seconds{};
    };

    struct Counters
    {
        u32 voices{};  // that sound
        u32 leaving{}; // that fade out after the game let them go
        u32 streams{};
        u32 cut{};     // since the start: taken before they had faded
        u32 dry{};     // streams that ran out of samples
        float busy{};  // milliseconds of the last tick
        float longest{}; // of a tick in the last second
        SoundCache::Counters cache;
        SoundMix::Meters mix;
    };

    struct Report
    {
        std::array<Stood, VOICES> stood{};
        Counters counters;
    };

    // The table is read before the opening.
    explicit SoundMixer(const SoundMixTable& table) : m_table(table) {}
    ~SoundMixer() { close(); }

    bool open(pcstr device, SoundDevice::Headphones headphones);
    // `speakers`: 0 is headphones.
    bool open_offline(u32 rate, u32 speakers);
    void close();

    // Seconds since the opening.
    [[nodiscard]] double now() const;

    // The frame to fill before it is published: it holds what an earlier one held.
    [[nodiscard]] SoundFrame& next() { return *m_next; }
    void publish();
    [[nodiscard]] Report report() const;

    void play_music(SoundMusicQueue&& queue);
    void stop_music();
    // What is being stopped goes on.
    void resume_music();

    // From any thread; false when as many are heard already as there are places for.
    [[nodiscard]] bool play_film(std::shared_ptr<SoundFeed> feed);

    void choose_device(pcstr name, SoundDevice::Headphones headphones);
    // The names of the devices, once after a new one has come.
    [[nodiscard]] bool take_device_names(xr_vector<xr_string>& names);

    // Offline: the next `frames` of the mix, interleaved.
    void render(float* samples, u32 frames);

private:
    // More than the sounds that sound at once: those that have to go fade out while others are in their places.
    static constexpr u32 SPARES = 16;
    static_assert(VOICES + SPARES + SoundMusic::VOICES + SoundFilms::VOICES <=
        SoundDevice::MONO_SOURCES + SoundDevice::STEREO_SOURCES);

    enum class MusicOrder : u8
    {
        None,
        Play,
        Stop,
        Resume,
    };

    const SoundMixTable& m_table;
    std::optional<SoundMix> m_mix;
    SoundDevice m_device;
    SoundEffects m_effects;
    Platform::Signal m_wake;
    SoundCache m_cache{ m_wake };
    SoundMusic m_music{ m_device, m_cache, m_effects };
    SoundFilms m_films{ m_device, m_cache, m_effects };
    std::chrono::steady_clock::time_point m_opened;
    std::thread m_thread;
    std::atomic_bool m_quit{};

    // Offline.
    u32 m_rate{}, m_channels{};
    u64 m_rendered{};

    // Between the game and the mixer.
    mutable Lock m_lock;
    std::array<SoundFrame, 3> m_frames;
    SoundFrame* m_next{ &m_frames[0] };    // the game's
    SoundFrame* m_pending{ &m_frames[1] }; // whose is under the lock
    SoundFrame* m_heard{ &m_frames[2] };   // the mixer's
    bool m_fresh{};
    MusicOrder m_music_order{};
    SoundMusicQueue m_music_queue;
    xr_vector<std::shared_ptr<SoundFeed>> m_new_films;
    u32 m_film_places{ SoundFilms::VOICES };
    xr_string m_device_name;
    SoundDevice::Headphones m_headphones{};
    bool m_device_chosen{};
    xr_vector<xr_string> m_device_names;
    bool m_device_names_changed{};
    Report m_report;

    // The mixer's own.
    xr_vector<xr_unique_ptr<SoundVoice>> m_voices;
    xr_vector<SoundVoice*> m_free;
    std::array<SoundVoice*, VOICES> m_playing{}; // by their places in the frame
    xr_vector<SoundVoice*> m_leaving;
    xr_vector<SoundVoice*> m_ready;
    xr_vector<ALuint> m_sources;
    double m_ticked{};
    double m_lead{ -std::numeric_limits<double>::infinity() }; // of the device's clock over ours
    float m_volume{ 1.f };
    Counters m_counters;
    double m_longest_until{};

    bool create();
    void run();
    // Returns how long it may sleep, in milliseconds.
    u32 tick();

    [[nodiscard]] bool take_orders();
    void place_voices(double now);
    void mix_buses(const SoundVoice::Tick& tick);
    void follow_clock(double now, float dt);
    void start_ready(double now);
    void feed(bool& more);
    void tell_report(double now, double took);

    template <typename Function>
    void each_voice(Function&& function);
};
