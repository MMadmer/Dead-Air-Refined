// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundMixTable.h"
#include "SoundRender_Effects.h"
#include "SoundRender_Source.h"

class SoundFeed;

// How one sound is to be heard. The game gives it out anew every frame for as long as the sound has a voice.
struct SoundVoiceState
{
    u32 id{}; // of this playing: 0 is no sound, another number is another playing

    // Looked at when the voice starts.
    SoundChain chain;
    SoundFeed* feed{}; // what plays instead of a chain: whoever gives it keeps it for as long as the voice plays
    const SoundRule* rule{};             // says how loud its first part is to be; as it was recorded without one
    const CSoundRender_Source* beside{}; // that part is one side of a recording, and this is the other
    double from{};   // in seconds of the sound
    double begins{}; // when, by the mixer's clock
    float fade_in{}; // seconds it comes in over, when it takes over from another
    bool looped{};
    bool streamed{}; // is decoded as it plays, however short it is

    u8 bus{};
    bool flat{}; // no place in the world: the position is only a side
    bool held{}; // stands still in silence
    Fvector position{}; // where it is heard from: how loud it is there is in its ways
    float size{};       // its radius, in metres
    float turn{};       // of two channels in the world: how far to the right of where the listener looks, in radians
    float gain{}, pitch{ 1.f };
    SoundTone direct;
    std::array<SoundEffects::Send, SoundEffects::SENDS> sends;
};

// All the mixer hears of the game: what is to sound from now on. The latest one counts, and until there is another the
// sound goes on as it says.
struct SoundFrame
{
    Fvector position{};
    Fvector ahead{ 0.f, 0.f, 1.f };
    Fvector up{ 0.f, 1.f, 0.f };
    float volume{ 1.f }; // of the voices, not of the music
    SoundMixTable::Gains volumes{}; // of the buses
    SoundMixTable::Shares states{}; // as far as the game wants each of them
    SoundRanges range{};
    bool music_held{};
    bool effects{};
    std::array<SoundRoom, SoundRooms::HEARD> rooms;
    u64 cache_budget{};

    // What left the list by itself or by the game's word, and is heard for a while yet.
    struct Parting
    {
        u32 id{};
        bool ended{}; // is over: the last of it is still to be heard
        float lag{};  // seconds until the listener hears that it stopped
        float fade{}; // seconds it goes out over then, 0 is at once
    };

    xr_vector<SoundVoiceState> voices; // a voice keeps its place in the list
    xr_vector<Parting> parting;
};
