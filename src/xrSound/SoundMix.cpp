// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundAcoustics.h"
#include "SoundMix.h"

namespace
{
constexpr float VOLUME_SETTLES = .1f; // seconds to 63 % of a change of a volume
constexpr float VOLUME_THERE = 1e-3f;
constexpr float LET_GO = .5f;    // seconds to 63 % of the way back from under the ceiling
constexpr float MOMENT = .4f;    // seconds a meter looks back over (EBU R 128, momentary)

[[nodiscard]] float settled(float dt, float seconds) { return 1.f - std::exp(-dt / seconds); }
} // namespace

const SoundRange& SoundMix::range(SoundRanges which, u8 bus) const
{
    // Music has been given its range where it was made.
    static constexpr SoundRange whole{};
    while (bus > SoundMixTable::MUSIC)
        bus = m_table.buses()[bus].parent;
    return bus == SoundMixTable::MUSIC ? whole : m_table.range(which);
}

void SoundMix::begin(const Gains& volumes, float dt)
{
    m_dt = dt;
    const float share = std::exchange(m_begun, true) ? settled(dt, VOLUME_SETTLES) : 1.f;
    m_gliding = false;
    for (size_t i = 0; i < volumes.size(); ++i)
    {
        const float left = volumes[i] - m_volumes[i];
        const bool there = std::abs(left) < VOLUME_THERE;
        m_volumes[i] = there ? volumes[i] : m_volumes[i] + left * share;
        m_gliding = m_gliding || m_volumes[i] != volumes[i];
    }
    m_energy = {};
    m_highest = m_others = 0.f;
}

void SoundMix::add(u8 bus, const SoundLevel& level, float gain)
{
    gain *= m_volumes[bus];
    m_energy[bus] += level.energy * gain * gain;
    // It steps back as far as it did in the last tick at least; a duck is never as fast as a peak.
    const float peak = level.peak * gain * m_steps_back[bus];
    m_others += _sqr(std::min(peak, m_highest));
    m_highest = std::max(m_highest, peak);
}

void SoundMix::finish(const SoundRange& range)
{
    const xr_vector<SoundBus>& buses = m_table.buses();
    for (size_t i = buses.size(); --i > SoundMixTable::MUSIC;)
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
    m_held_back = aim < m_held_back ? aim : m_held_back + (aim - m_held_back) * settled(m_dt, LET_GO);

    for (size_t i = 0; i < buses.size(); ++i)
    {
        if (i > SoundMixTable::MUSIC)
            lower[i] += lower[buses[i].parent];
        m_steps_back[i] = decibels_to_gain(lower[i]);
        m_gains[i] = m_volumes[i] * m_steps_back[i] * m_held_back;
    }
}

SoundMix::Meters SoundMix::meters() const
{
    Meters meters;
    for (size_t i = 0; i < m_table.buses().size(); ++i)
        meters.buses[i] = { energy_to_loudness(m_heard[i]), gain_to_decibels(m_steps_back[i]) };
    meters.held_back = gain_to_decibels(m_held_back);
    return meters;
}
