// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundDevice.h"
#include "SoundVoice.h"

#include "xrCore/XMS/xms_play_order.h"

#include <array>

// A list of music as the player gets it: what does not exist or may not play is left out already.
struct SoundMusicQueue
{
    struct Track
    {
        std::array<CSoundRender_Source*, 2> sounds{}; // one, or a left and a right
        float volume{ 1.f };

        bool operator==(const Track&) const = default;
    };
    xr_vector<Track> tracks;
    xr_vector<XMS::OrderTrack> order; // the same tracks
    xr_string order_key;
    bool next_track{};
    bool in_order{};

    [[nodiscard]] bool same_as(const SoundMusicQueue& other) const
    {
        return tracks == other.tracks && order_key == other.order_key && next_track == other.next_track;
    }
};

// The music of the menu and of the loading screens. It belongs to no scene and no frame of the game: it plays on while
// a level loads. A track begins at the very sample the one before it ends at; one that repeats has no seam. Of the
// mixer's thread alone.
class SoundMusic final : Noncopyable
{
public:
    static constexpr u32 VOICES = 4;
    static constexpr float FADE = .8f; // seconds

    SoundMusic(const SoundDevice& device, SoundCache& cache, SoundEffects& effects)
        : m_device(device), m_cache(cache), m_decks{ { { cache, effects }, { cache, effects } } }
    {
    }

    bool create();
    void destroy();

    // The list that plays already goes on where it is, another takes over from it.
    void play(SoundMusicQueue&& queue);
    void stop();
    // What is on its way out comes back.
    void resume();

    // Once a tick.
    void update(const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Gains& buses, double now);

    template <typename Function>
    void each_voice(Function&& function)
    {
        for (Deck& deck : m_decks)
            for (SoundVoice& voice : deck.voices)
                if (voice.id())
                    function(voice);
    }

private:
    // One track: a voice, or one for each side.
    struct Deck
    {
        std::array<SoundVoice, 2> voices;
        std::array<SoundVoiceState, 2> states;
        float volume{ 1.f };

        Deck(SoundCache& cache, SoundEffects& effects) : voices{ { { cache, effects }, { cache, effects } } } {}

        [[nodiscard]] bool empty() const { return !voices[0].id() && !voices[1].id(); }
        void leave(float seconds);
        void stay();
        void cut();
        void update(const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Gains& buses);
    };

    static constexpr size_t NONE = size_t(-1);

    const SoundDevice& m_device;
    SoundCache& m_cache;
    std::array<Deck, 2> m_decks;
    Deck* m_current{};
    Deck* m_next{}; // waits for the end of the current one
    SoundMusicQueue m_queue;
    size_t m_picked{ NONE }; // the track that is next, once the list's order has given it
    bool m_wanted{};
    double m_next_try{};
    u32 m_last_id{};

    [[nodiscard]] Deck* free_deck();
    // Whose turn it is; none until everything of it is known, so that both its sides begin at the same sample.
    [[nodiscard]] const SoundMusicQueue::Track* next_track();
    void begin(Deck& deck, const SoundMusicQueue::Track& track, double now, ALint64SOFT due);
};
