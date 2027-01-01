// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundMusic.h"
#include "SoundRender_Core.h"
#include "SoundTypes.h"

#include "xrCore/Tuning.h"

namespace
{
// configs\engine\sound_playing.ltx
struct SoundMusicData
{
    float fade, aside, ahead;

    void Read(const Tuning::Section& in)
    {
        in(fade, "fade", .001f);
        in(aside, "aside");
        in(ahead, "ahead");
    }
};
const Tuning::Table<SoundMusicData> g_sound_music{"engine_sound_music"};

constexpr double RETRY = 1.; // seconds after a track that could not be played
} // namespace

void SoundMusic::Deck::leave(float seconds)
{
    for (SoundVoice& voice : voices)
        if (voice.id())
            voice.leave(seconds);
}

void SoundMusic::Deck::stay()
{
    for (SoundVoice& voice : voices)
        voice.stay();
}

void SoundMusic::Deck::cut()
{
    for (SoundVoice& voice : voices)
        if (voice.id())
            voice.cut();
}

void SoundMusic::Deck::update(const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Buses& buses)
{
    for (u32 i = 0; i < voices.size(); ++i)
    {
        if (!voices[i].id())
            continue;
        const CSoundRender_Source& sound = *states[i].chain.parts[0];
        states[i].gain = volume * sound.header().base_volume;
        states[i].held = frame.music_held;
        voices[i].tell(states[i]);
        (void)voices[i].update(tick, buses);
    }
}

bool SoundMusic::create()
{
    for (Deck& deck : m_decks)
        for (SoundVoice& voice : deck.voices)
            if (!voice.create())
                return false;
    return true;
}

void SoundMusic::destroy()
{
    for (Deck& deck : m_decks)
        for (SoundVoice& voice : deck.voices)
            voice.destroy();
}

void SoundMusic::play(SoundMusicQueue&& queue)
{
    if (m_current && m_queue.same_as(queue))
    {
        resume();
        return;
    }
    for (Deck& deck : m_decks)
        deck.leave(g_sound_music->fade);
    // Whoever fades out for another list already makes room at once.
    if (!free_deck())
        std::ranges::min_element(m_decks, {}, [](const Deck& deck) { return deck.voices[0].fade(); })
            ->leave(g_sound_voices->fade);
    m_current = m_next = nullptr;
    m_queue = std::move(queue);
    m_picked = NONE;
    m_wanted = true;
    m_next_try = 0.;
}

void SoundMusic::stop()
{
    m_wanted = false;
    for (Deck& deck : m_decks)
        deck.leave(g_sound_music->fade);
}

void SoundMusic::resume()
{
    m_wanted = m_current;
    for (Deck* deck : { m_current, m_next })
        if (deck)
            deck->stay();
}

SoundMusic::Deck* SoundMusic::free_deck()
{
    const auto deck = std::ranges::find_if(m_decks, &Deck::empty);
    return deck != m_decks.end() ? &*deck : nullptr;
}

void SoundMusic::update(const SoundFrame& frame, const SoundVoice::Tick& tick, const SoundMix::Buses& buses, double now)
{
    // When the next track begins is known anew once the current one goes on.
    if (m_next && frame.music_held && tick.clock < m_next->voices[0].due())
    {
        m_next->cut();
        m_next = nullptr;
    }
    for (Deck& deck : m_decks)
        deck.update(frame, tick, buses);
    // Stopped before it had begun.
    if (m_next && m_next->empty())
        m_next = nullptr;
    if (m_current && m_current->empty() && (m_current = std::exchange(m_next, nullptr)))
        m_picked = NONE;
    if (!m_wanted || m_queue.tracks.empty())
        return;

    if (!m_current)
    {
        Deck* deck = now >= m_next_try ? free_deck() : nullptr;
        const SoundMusicQueue::Track* track = deck ? next_track() : nullptr;
        if (!track)
            return;
        m_next_try = now + RETRY;
        begin(*deck, *track, now, 0);
        deck->update(frame, tick, buses);
        m_current = deck;
        m_picked = NONE;
        return;
    }
    // Once the last of the track is decoded it is known when it ends, and the next one is ready by then.
    SoundVoice& playing = m_current->voices[0];
    if (m_next || !m_queue.next_track || m_queue.tracks.size() < 2 || !playing.sounding() || playing.leaving() ||
        !playing.stream()->over() || tick.clock < playing.due())
        return;
    Deck* deck = free_deck();
    const SoundMusicQueue::Track* track = deck ? next_track() : nullptr;
    if (track)
    {
        begin(*deck, *track, now, m_device.end_of(playing.source(), playing.stream()->queued_seconds()));
        deck->update(frame, tick, buses);
        m_next = deck;
    }
}

const SoundMusicQueue::Track* SoundMusic::next_track()
{
    if (m_picked == NONE)
        m_picked = XMS::NextInOrder(m_queue.order_key.c_str(), m_queue.order, m_queue.in_order);
    const SoundMusicQueue::Track& track = m_queue.tracks[m_picked < m_queue.tracks.size() ? m_picked : 0];
    bool known = true;
    for (CSoundRender_Source* sound : track.sounds)
        known = (!sound || m_cache.examine(*sound)) && known;
    return known ? &track : nullptr;
}

void SoundMusic::begin(Deck& deck, const SoundMusicQueue::Track& track, double now, ALint64SOFT due)
{
    const bool looped = !m_queue.next_track || m_queue.tracks.size() == 1;
    Msg("* [screens] music: %s", track.sounds[0]->file_name());
    deck.volume = track.volume;
    for (u32 i = 0; i < track.sounds.size() && track.sounds[i]; ++i)
    {
        SoundVoiceState& state = deck.states[i];
        state = { .id = ++m_last_id,
            .begins = now,
            .looped = looped,
            .streamed = true,
            .bus = SoundMixTable::MENU,
            .flat = true };
        state.chain.add(track.sounds[i]);
        state.rule = &SoundRender->rules().rules()[track.sounds[i]->rule(SoundRules::NONE, SOUND_TYPE_NO_SOUND)];
        if (track.sounds[1])
        {
            state.beside = track.sounds[1 - i];
            state.position = { i ? g_sound_music->aside : -g_sound_music->aside, 0.f, g_sound_music->ahead };
        }
        deck.voices[i].start(state, due);
        // It ends by itself.
        if (!looped)
            deck.voices[i].finish();
    }
}
