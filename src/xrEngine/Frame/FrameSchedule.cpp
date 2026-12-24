// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "FrameSchedule.h"

#include "xrCore/Cpu.h"
#include "xrCore/Prof.h"

#include <algorithm>

namespace xray::frame
{
namespace
{
constexpr std::array<pcstr, size_t(Phase::Count)> phase_names{"Input", "Time", "Schedule", "PrePhysics", "Physics",
    "PostPhysics", "Objects", "Camera", "Interface", "Pose", "Render", "Beside", "End"};

constexpr std::array data_names{"Clock", "Devices", "Weather", "Scripts", "Offline", "Objects", "Carried", "Poses", "Minds",
    "Bodies", "Bullets", "Tracers", "Map", "Sounds", "Windows", "View", "Picture"};
static_assert(Data::Picture == 1u << (data_names.size() - 1));

bool same_name(pcstr a, pcstr b) { return xr_strcmp(a, b) == 0; }

xr_string quoted(pcstr name) { return xr_string("'") + name + "'"; }

xr_string named(const u32 data)
{
    xr_string text;
    for (size_t i = 0; i < data_names.size(); ++i)
    {
        if (data & (1u << i))
            text += (text.empty() ? xr_string() : xr_string(", ")) + data_names[i];
    }
    return text;
}

u32 shared(const System& a, const System& b)
{
    return (a.writes & (b.reads | b.writes)) | (a.reads & b.writes);
}
} // namespace

pcstr phase_name(const Phase phase) { return phase_names[size_t(phase)]; }

xr_string Schedule::build(const std::span<const Table> tables)
{
    m_entries.clear();

    xr_vector<const System*> waiting;
    for (const Table& table : tables)
    {
        for (const System& system : table.systems)
        {
            if (std::any_of(waiting.begin(), waiting.end(), [&](const System* other) { return same_name(other->name, system.name); }))
                return "two systems are called " + quoted(system.name);
            waiting.push_back(&system);
        }
    }

    for (size_t phase = 0; phase < size_t(Phase::Count); ++phase)
    {
        m_first[phase] = m_entries.size();
        const auto placed = [&](pcstr name)
        {
            return std::any_of(m_entries.begin() + m_first[phase], m_entries.end(),
                [=](const Entry& entry) { return same_name(entry.system.name, name); });
        };
        const auto of_phase = [&](const System* system) { return size_t(system->phase) == phase; };
        const auto due = [&](const System* system) { return of_phase(system) && (!system->after || placed(system->after)); };

        for (auto next = waiting.begin(); (next = std::find_if(waiting.begin(), waiting.end(), due)) != waiting.end();)
        {
            m_entries.push_back({**next});
            waiting.erase(next);
        }
        if (const auto left = std::find_if(waiting.begin(), waiting.end(), of_phase); left != waiting.end())
            return quoted((*left)->name) + " waits in " + phase_names[phase] + " for " + quoted((*left)->after) +
                ", which never comes before it there";
    }
    m_first.back() = m_entries.size();

    return clash(tables);
}

std::span<const Schedule::Entry> Schedule::of(const Phase phase) const
{
    const size_t first = m_first[size_t(phase)];
    return std::span(m_entries).subspan(first, m_first[size_t(phase) + 1] - first);
}

// The systems of one line follow one another; those of Render and of Beside may meet at any moment.
xr_string Schedule::clash(const std::span<const Table> tables) const
{
    const auto known = [this](const Phase phase, pcstr name)
    {
        const std::span<const Entry> entries = of(phase);
        return std::any_of(entries.begin(), entries.end(), [=](const Entry& entry) { return same_name(entry.system.name, name); });
    };
    for (const Table& table : tables)
        for (const Overlap& overlap : table.overlaps)
            if (!known(Phase::Render, overlap.drawn) || !known(Phase::Beside, overlap.beside))
                return quoted(overlap.drawn) + " and " + quoted(overlap.beside) + " are allowed to overlap and never do";

    const auto allowed = [&](const System& drawn, const System& beside)
    {
        u32 data = 0;
        for (const Table& table : tables)
            for (const Overlap& overlap : table.overlaps)
                if (same_name(overlap.drawn, drawn.name) && same_name(overlap.beside, beside.name))
                    data |= overlap.data;
        return data;
    };

    for (const Entry& drawn : of(Phase::Render))
    {
        for (const Entry& beside : of(Phase::Beside))
        {
            const u32 common = shared(drawn.system, beside.system);
            const u32 allowance = allowed(drawn.system, beside.system);
            const xr_string pair = quoted(drawn.system.name) + " and " + quoted(beside.system.name);
            if (common & ~allowance)
                return pair + " run at the same time over " + named(common & ~allowance);
            if (allowance & ~common)
                return pair + " are allowed to share " + named(allowance & ~common) + ", which they do not";
        }
    }
    return {};
}

void Schedule::run(const Phase first, const Phase last)
{
    for (size_t i = m_first[size_t(first)]; i < m_first[size_t(last) + 1]; ++i)
    {
        Entry& entry = m_entries[i];
        const Prof::Zone zone(entry.system.name);
        const u64 start = CPU::QPC();
        entry.system.run();
        const float ms = float(double(CPU::QPC() - start) * 1000.0 / double(CPU::qpc_freq));
        entry.ms += (ms - entry.ms) * 0.05f;
    }
}
} // namespace xray::frame
