// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/vehicles/DriveTrain.h"

#include <cmath>

namespace
{
constexpr float vehicle_stands = 0.05f; // m/s: slower than that it does not roll
constexpr float vehicle_rolls_away = 1.f; // m/s, against the way it is driven
constexpr float clutch_slips_for = 1.f; // s after it has set off, and until the engine keeps its turns
constexpr float idle_kept = 0.99f; // of the idle turns: the engine comes ever closer to them and may never reach them
constexpr float inertia_step = 0.01f; // s, that DriveTrainDef's parts of a way are of

// The part that is gone in so many seconds.
float part_in(const float part, const float seconds)
{
    return 1.f - std::pow(std::max(1.f - part, 0.f), seconds / inertia_step);
}
} // namespace

Pedals::Meant Pedals::step(
    const float throttle, const float brake, const float speed, const bool goes, const float seconds)
{
    const bool first = throttle > 0.f, second = brake > 0.f;
    const Way asked = first == second ? Way::None : first ? Way::Ahead : Way::Back;
    const float against = asked == Way::Back ? speed : -speed;
    // It is braked until it stands before it is driven back, and is braked again only when it rolls away for good.
    const float bears = asked == Way::Back && m_way != Way::Back ? vehicle_stands : vehicle_rolls_away;
    m_way = goes && against <= bears ? asked : Way::None;
    const bool brakes = m_way == Way::None && (second || (first && goes));
    m_braked = brakes ? m_braked + seconds : 0.f;
    const float pedal = second ? brake : throttle;
    return {m_way, pedal, brakes ? pedal * std::min(m_braked / m_takes, 1.f) : 0.f};
}

DriveTrain::DriveTrain(DriveTrainDef def) : m_def(std::move(def)), m_fuel(m_def.tank)
{
    R_ASSERT2(m_def.gears.size() > 1, "a vehicle has a gear that drives it ahead");
    for (const GearDef& gear : m_def.gears)
        R_ASSERT2(gear.ratio != 0.f, "a gear of a vehicle has no ratio");
    R_ASSERT2(m_def.tops > 0.f, "the engine of a vehicle makes no turns");
    // It gets past the turns of its greatest power, and has its greatest torque before them.
    m_def.power_at = std::clamp(m_def.power_at, 0.01f * m_def.tops, 0.99f * m_def.tops);
    m_def.torque_at = std::min(m_def.torque_at, 0.9f * m_def.power_at);
    m_def.holds_back = std::clamp(m_def.holds_back, 0.f, 1.f);
    const float between = m_def.power_at - m_def.torque_at;
    m_peak = std::exp(between / (2.f * m_def.power_at)) * m_def.power / m_def.power_at;
    m_width = std::sqrt(2.f * m_def.power_at * between);
}

float DriveTrain::torque_at(const float turns) const
{
    const float away = (turns - m_def.torque_at) / m_width;
    return m_peak * std::exp(-away * away);
}

float DriveTrain::strongest() const { return torque_at(m_def.torque_at) * std::abs(m_def.gears[1].ratio); }
float DriveTrain::fastest(const u32 gear) const { return m_def.tops / m_def.gears[gear].ratio; }

float DriveTrain::load() const
{
    const float asked = m_way != Pedals::Way::None ? m_pedal : m_def.holds_back;
    const float could = power_at(m_turns) * (m_way != Pedals::Way::None ? 1.f : m_def.holds_back);
    return could > EPS_L ? std::clamp(m_power * asked / could, 0.f, 1.f) : 0.f;
}

bool DriveTrain::start()
{
    if (m_runs || !has_fuel())
        return false;
    m_runs = m_slips = true;
    m_slipped = m_turns = m_power = 0.f;
    return true;
}

void DriveTrain::stop()
{
    m_runs = m_slips = m_shifting = false;
    m_turns = m_power = 0.f;
    m_way = Pedals::Way::None;
}

void DriveTrain::shift(const u32 gear)
{
    if (gear >= m_def.gears.size() || gear == m_gear)
        return;
    m_gear = gear;
    ++m_shifts;
    m_shifting = m_runs;
}

void DriveTrain::shift_by(const int gears)
{
    if (m_gear)
        shift(u32(std::clamp(int(m_gear) + gears, 1, int(m_def.gears.size()) - 1)));
}

void DriveTrain::set_off(const Pedals::Way way)
{
    if (way == Pedals::Way::Back)
        shift(0);
    else if (!m_gear)
        shift(1);
    if (m_gear > 1)
        return;
    m_slips = true;
    m_slipped = 0.f;
}

void DriveTrain::burn(const float seconds)
{
    m_fuel = std::max(m_fuel - double(seconds * std::max(m_turns - m_def.idles, m_def.idles) * m_def.burns), 0.);
    if (!has_fuel())
        stop();
}

void DriveTrain::add_fuel(const float fuel) { m_fuel = std::clamp(m_fuel + fuel, 0., double(m_def.tank)); }

void DriveTrain::turn(const float wheels, const float seconds)
{
    const bool drives = m_way != Pedals::Way::None;
    const float geared = std::abs(wheels * m_def.gears[m_gear].ratio);
    float turns = m_def.tops;
    if (m_shifting)
        m_shifting = m_turns <= m_def.power_at;
    else
        turns = std::min(drives ? geared : std::max(geared, m_def.idles), m_def.tops);
    m_turns += (turns - m_turns) * part_in(turns > m_turns ? m_def.turns_gain : m_def.turns_lose, seconds);

    if (m_slips)
    {
        m_slipped += seconds;
        m_slips = m_turns < idle_kept * m_def.idles || m_slipped < clutch_slips_for;
    }
    const float power = power_at(m_slips ? std::max(m_turns, m_def.idles) : m_turns) * (drives ? 1.f : m_def.holds_back);
    m_power += (power - m_power) * part_in(power > m_power ? m_def.power_gains : m_def.power_loses, seconds);

    // By what the wheels make of it: between two gears the engine turns as it likes.
    if (m_def.shifts_itself && !m_shifting)
    {
        if (geared < m_def.gears[m_gear].down)
            shift_by(-1);
        else if (geared > m_def.gears[m_gear].up)
            shift_by(1);
    }
}

DriveTrain::Work DriveTrain::step(const Pedals::Meant& meant, const float wheels, const float seconds)
{
    if (m_runs)
        burn(seconds);
    if (m_runs)
    {
        if (meant.way != Pedals::Way::None && meant.way != m_way)
            set_off(meant.way);
        m_way = meant.way;
        m_pedal = meant.pedal;
        turn(wheels, seconds);
        // Who gives little gas slips the clutch as he does when he sets off; who gives all of it stalls the engine.
        if (m_way != Pedals::Way::None && !m_slips && !m_shifting && m_turns < idle_kept * m_def.idles)
        {
            if (m_pedal < 1.f)
            {
                m_slips = true;
                m_slipped = 0.f;
            }
            else
                stop();
        }
    }

    const float ratio = m_def.gears[m_gear].ratio, geared = std::abs(ratio);
    if (m_way == Pedals::Way::None)
        return {.drag = torque_at(std::max(std::abs(wheels * ratio), m_def.idles)) * m_def.holds_back * geared};
    // As it sets off the engine gives its power to wheels that hardly turn: their grip is what bounds it.
    const float turns = std::max({m_turns, 0.1f * m_def.idles, 1.f});
    return {true, m_def.tops / ratio, m_shifting ? 0.f : m_power / turns * geared * m_pedal};
}
