// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundLevels.h"
#include "SoundMixTable.h"

// What the buses do to the sounds on them from moment to moment: the player's volumes, who steps back for whom, and as
// much less of everything as keeps the wave of the mix under its ceiling. It is told what every voice is about to
// sound like before it is heard, so it is down when a shot begins, not after it. Of the mixer's thread alone.
class SoundMix final
{
public:
    using Gains = SoundMixTable::Gains;

    // How it stands, for whoever asks.
    struct Meters
    {
        struct Bus
        {
            float loudness{}; // LUFS of the last moment, before anything steps back
            float ducked{};   // decibels it steps back by, zero or below
        };
        std::array<Bus, SoundMixTable::BUSES> buses{};
        float held_back{}; // decibels the whole mix is lowered by for its ceiling, zero or below
    };

    explicit SoundMix(const SoundMixTable& table) : m_table(table), m_ducked(table.ducks().size())
    {
        m_steps_back.fill(1.f);
    }

    // Once a tick: the volumes the game wants, every voice as it is about to sound, and then what comes of it.
    void begin(const Gains& volumes, float dt);
    // `gain` is what the voice itself makes of the sound, its bus aside.
    void add(u8 bus, const SoundLevel& level, float gain);
    void finish(const SoundRange& range);

    [[nodiscard]] const Gains& gains() const { return m_gains; }
    [[nodiscard]] const SoundRange& range(SoundRanges which, u8 bus) const;
    // Some volume is still on its way.
    [[nodiscard]] bool restless() const { return m_gliding; }
    [[nodiscard]] Meters meters() const;

private:
    const SoundMixTable& m_table;
    float m_dt{};
    bool m_begun{}, m_gliding{};
    Gains m_volumes{}, m_steps_back{}, m_gains{};
    Gains m_energy{};          // of the voices of this tick, then with those of the buses below
    Gains m_heard{};           // the same over the last moment
    xr_vector<float> m_ducked; // decibels, by the rows of the table
    float m_highest{}, m_others{}; // peaks: the highest, and the squares of the rest together
    float m_held_back{ 1.f };
};
