// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundFrame.h"
#include "SoundMix.h"
#include "SoundStream.h"

#include "xrCore/Tuning.h"

class SoundCache;
class SoundEffects;

// configs\engine\sound_playing.ltx
struct SoundVoicesData
{
    float fade;
    double halfway;
    float loudest, turn, step, foresight, range_settles;
    float world_glide;

    void Read(const Tuning::Section& in)
    {
        in(fade, "fade", .001f);
        read_seconds(in, halfway, "halfway");
        in(loudest, "loudest", 1.f);
        in(turn, "turn");
        in(step, "step");
        in(foresight, "foresight", 0.f);
        in(range_settles, "range_settles", .001f);
        in(world_glide, "world_glide", .001f);
    }
};
inline const Tuning::Table<SoundVoicesData> g_sound_voices{"engine_sound_voices"};

// A voice: one source of OpenAL that plays one sound, from the decoded sample of a short one or from a stream. It
// never begins or ends with a step in the wave: what is cut off fades out, what comes in halfway fades in. Of the
// mixer's thread alone.
class SoundVoice final : Noncopyable
{
public:
    // What is the same for every voice at the moment.
    struct Tick
    {
        float dt{};
        ALint64SOFT clock{}; // of the device
        float volume{ 1.f }; // beside those of the buses
        bool effects{};
    };

    SoundVoice(SoundCache& cache, SoundEffects& effects) : m_cache(cache), m_effects(effects) {}

    bool create();
    void destroy();

    [[nodiscard]] u32 id() const { return m_state.id; }
    [[nodiscard]] ALuint source() const { return m_source; }

    // `due`: when it is to begin by the device's clock, 0 for as soon as its samples are there.
    void start(const SoundVoiceState& state, ALint64SOFT due = 0);
    void tell(const SoundVoiceState& state) { m_state = state; }
    // Fades out and is free then; sounds on for a while before it does.
    void leave(float seconds = g_sound_voices->fade, float lag = 0.f);
    // Fades back in unless it is free already.
    void stay() { m_leaving = false; }
    // The sound is over for the game: what the device has not played of it yet is still heard.
    void finish();
    // Is free at once.
    void cut();

    // Its first samples are there, and all it lacks is to be started.
    [[nodiscard]] bool prepare();
    [[nodiscard]] ALint64SOFT due() const { return m_due; }
    void started(double now);

    // Once a tick, before the mix knows its gains: tells it what the voice is about to sound like.
    void measure(SoundMix& mix, SoundRanges range, const Tick& tick);
    // Once a tick; false when it is free again.
    [[nodiscard]] bool update(const Tick& tick, const SoundMix::Buses& buses);

    [[nodiscard]] bool sounding() const { return m_sounding && !m_silent && !m_paused; }
    // Changes from tick to tick, or waits for its samples.
    [[nodiscard]] bool restless() const { return !m_sounding || (m_fade < 1.f && !m_paused); }
    [[nodiscard]] bool leaving() const { return m_leaving; }
    // How much of it there is still to be heard while it fades, 0 to 1. Two that cross are as loud together as either.
    [[nodiscard]] float fade() const
    {
        return m_fade_time > g_sound_voices->fade ? std::sin(m_fade * PI_DIV_2) : m_fade;
    }
    // For how long the sound has stood still although the game believes it goes on, in seconds since its start.
    [[nodiscard]] float stood() const { return m_stood; }
    // The stream it plays from, none while it plays a sample.
    [[nodiscard]] SoundStream* stream() { return m_streamed ? &m_stream : nullptr; }

private:
    SoundCache& m_cache;
    SoundEffects& m_effects;

    ALuint m_source{};
    SoundStream m_stream;
    SoundVoiceState m_state;
    CSoundRender_Source* m_sampled{}; // whose sample plays
    SoundSample::State m_sample{};    // how far that one is, the same for the whole of a tick
    double m_begins{};
    ALint64SOFT m_due{};
    float m_fade{ 1.f }; // how far it is in,
    float m_fade_time{}; // of so many seconds
    float m_level{}; // what its rule makes of the recording; zero until that is known
    float m_range{ 1.f }; // what the dynamic range makes of it
    float m_lag{};
    float m_stood{};

    bool m_streamed{};
    bool m_sounding{}; // the source runs, or would if there were samples
    bool m_silent{};   // there are none
    bool m_leaving{};
    bool m_finishing{};
    bool m_paused{};
    bool m_pans{}; // the mixer takes one channel as two, balanced between them

    // What the source was told last.
    struct Parameters
    {
        Fvector position{};
        float size{}, gain{}, pitch{}, pan{}, turn{};
        SoundTone direct;
        std::array<SoundEffects::Send, SoundEffects::SENDS> sends;
        bool relative{}, unfiltered{};
    } m_told;

    [[nodiscard]] u32 channels() const { return m_sampled ? m_sampled->header().channels : m_stream.channels(); }
    void find_level();
    void fade_over(float seconds);
    void set_parameters(const Tick& tick, const SoundMix::Buses& buses);
};
