// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundRender_Environment.h"
#include "SoundRender_Source.h"

// How one sound is to be heard. The game gives it out anew every frame for as long as the sound has a voice.
struct SoundVoiceState
{
    u32 id{}; // of this playing: 0 is no sound, another number is another playing

    // Looked at when the voice starts.
    SoundChain chain;
    double from{};   // in seconds of the sound
    double begins{}; // when, by the mixer's clock
    bool looped{};
    bool streamed{}; // is decoded as it plays, however short it is

    bool flat{}; // no place in the world: the position is only a side
    bool room{}; // is heard in the room of the listener
    bool held{}; // stands still in silence
    Fvector position{};
    float min_distance{}, max_distance{};
    float gain{}, pitch{ 1.f };
    float occlusion{}; // the highs the walls take, in hundredths of a decibel
};

// All the mixer hears of the game: what is to sound from now on. The latest one counts, and until there is another the
// sound goes on as it says.
struct SoundFrame
{
    Fvector position{};
    Fvector ahead{ 0.f, 0.f, 1.f };
    Fvector up{ 0.f, 1.f, 0.f };
    float rolloff{ 1.f };
    float volume{ 1.f }; // of the voices; the music has its own
    float music_volume{ 1.f };
    bool music_held{};
    bool effects{};
    CSoundRender_Environment room;
    u64 cache_budget{};

    xr_vector<SoundVoiceState> voices; // a voice keeps its place in the list
    xr_vector<u32> ended; // left the list because they are over: the last of them is still to be heard
};
