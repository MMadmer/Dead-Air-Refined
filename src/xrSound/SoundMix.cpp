// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundAcoustics.h"
#include "SoundMix.h"

#include "xrCore/Tuning.h"

namespace
{
// configs\engine\sound_mixing.ltx
struct SoundMixingData
{
    float volume_settles, let_go, faintest;

    void Read(const Tuning::Section& in)
    {
        in(volume_settles, "volume_settles", .001f);
        in(let_go, "let_go", .001f);
        in(faintest, "faintest", 1e-6f);
    }
};
const Tuning::Table<SoundMixingData> g_sound_mixing{"engine_sound_mixing"};

constexpr float VOLUME_THERE = 1e-3f;
constexpr float MOMENT = .4f; // seconds a meter looks back over (EBU R 128, momentary)

[[nodiscard]] float settled(float dt, float seconds) { return 1.f - std::exp(-dt / seconds); }

// Even steps for the ear: decibels, not shares of the wave.
[[nodiscard]] float part_of(float change, float share)
{
    return share >= 1.f ? change : std::pow(std::max(change, g_sound_mixing->faintest), share);
}
} // namespace

const SoundRange& SoundMix::range(SoundRanges which, u8 bus) const
{
    // Music has been given its range where it was made.
    static constexpr SoundRange whole{};
    return m_table.root(bus) != SoundMixTable::EFFECTS ? whole : m_table.range(which);
}

void SoundMix::follow_states(const Shares& wanted)
{
    const xr_vector<SoundState>& states = m_table.states();
    m_levels.fill(1.f);
    m_out.highs.fill(1.f);
    for (size_t i = 0; i < states.size(); ++i)
    {
        const SoundState& state = states[i];
        float& now = m_states[i];
        const float seconds = wanted[i] > now ? state.enter : state.leave;
        const float step = seconds > 0.f ? m_dt / seconds : 1.f;
        now += std::clamp(wanted[i] - now, -step, step);
        m_gliding = m_gliding || now != wanted[i];
        if (now <= 0.f)
            continue;
        for (const SoundState::Change& change : state.changes)
        {
            m_levels[change.bus] *= part_of(change.volume, now);
            m_out.highs[change.bus] *= part_of(change.highs, now);
        }
    }
    const xr_vector<SoundBus>& buses = m_table.buses();
    for (size_t i = SoundMixTable::ROOTS; i < buses.size(); ++i)
    {
        m_levels[i] *= m_levels[buses[i].parent];
        m_out.highs[i] *= m_out.highs[buses[i].parent];
    }
}

void SoundMix::begin(const Gains& volumes, const Shares& states, float dt)
{
    m_dt = dt;
    const float share = std::exchange(m_begun, true) ? settled(dt, g_sound_mixing->volume_settles) : 1.f;
    m_gliding = false;
    for (size_t i = 0; i < volumes.size(); ++i)
    {
        const float left = volumes[i] - m_volumes[i];
        const bool there = std::abs(left) < VOLUME_THERE;
        m_volumes[i] = there ? volumes[i] : m_volumes[i] + left * share;
        m_gliding = m_gliding || m_volumes[i] != volumes[i];
    }
    follow_states(states);
    m_energy = {};
    m_highest = m_others = 0.f;
}

void SoundMix::add(u8 bus, const SoundLevel& level, float gain)
{
    gain *= m_volumes[bus] * m_levels[bus];
    m_energy[bus] += level.energy * gain * gain;
    // It steps back as far as it did in the last tick at least; a duck is never as fast as a peak.
    const float peak = level.peak * gain * m_steps_back[bus];
    m_others += _sqr(std::min(peak, m_highest));
    m_highest = std::max(m_highest, peak);
}

void SoundMix::finish(const SoundRange& range)
{
    const xr_vector<SoundBus>& buses = m_table.buses();
    for (size_t i = buses.size(); --i >= SoundMixTable::ROOTS;)
        m_energy[buses[i].parent] += m_energy[i];
    for (size_t i = 0; i < buses.size(); ++i)
        m_heard[i] += (m_energy[i] - m_heard[i]) * settled(m_dt, MOMENT);

    Gains lower{}; // decibels
    for (size_t row = 0; row < m_ducked.size(); ++row)
    {
        const SoundDuck& duck = m_table.ducks()[row];
        float energy = 0.f;
        for (size_t i = 0; i < buses.size(); ++i)
            energy += duck.by & 1u << i ? m_energy[i] : 0.f;
        const float share = (energy_to_loudness(energy) - duck.from) / (duck.full - duck.from);
        const float aim = -duck.amount * std::clamp(share, 0.f, 1.f);
        float& now = m_ducked[row];
        now += (aim - now) * settled(m_dt, aim < now ? duck.attack : duck.release);
        for (size_t i = 0; i < buses.size(); ++i)
            lower[i] += duck.of & 1u << i ? now : 0.f;
    }

    // Peaks that have nothing to do with each other add up like noise; the highest of them counts whole.
    const float peak = m_highest + std::sqrt(m_others);
    const float ceiling = decibels_to_gain(range.ceiling);
    const float aim = peak > ceiling ? ceiling / peak : 1.f;
    m_held_back =
        aim < m_held_back ? aim : m_held_back + (aim - m_held_back) * settled(m_dt, g_sound_mixing->let_go);

    for (size_t i = 0; i < buses.size(); ++i)
    {
        if (i >= SoundMixTable::ROOTS)
            lower[i] += lower[buses[i].parent];
        m_steps_back[i] = decibels_to_gain(lower[i]);
        m_out.gains[i] = m_volumes[i] * m_levels[i] * m_steps_back[i] * m_held_back;
    }
}

SoundMix::Meters SoundMix::meters() const
{
    Meters meters;
    for (size_t i = 0; i < m_table.buses().size(); ++i)
        meters.buses[i] = { energy_to_loudness(m_heard[i]), gain_to_decibels(m_steps_back[i]) };
    meters.states = m_states;
    meters.held_back = gain_to_decibels(m_held_back);
    return meters;
}
