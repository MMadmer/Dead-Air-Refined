// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "LoadGraph.h"

#include "xrCore/Prof.h"
#include "xrCore/Threading/TaskManager.hpp"

#include <algorithm>
#include <chrono>

namespace xray::load
{
namespace
{
// The loading screen moves about so often while the main line waits.
constexpr std::chrono::milliseconds DRAW_EVERY{33};
// What is worth a line of the report, in microseconds.
constexpr u64 WORTH_TELLING = 10'000;

u64 microseconds_now()
{
    using namespace std::chrono;
    return u64(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
}

xr_string called(pcstr name) { return xr_string("'") + name + "'"; }
} // namespace

void Graph::begin(Screen screen)
{
    VERIFY(!m_active);
    drop();
    m_screen = std::move(screen);
    m_given_up = false;
    m_began = microseconds_now();
}

void Graph::add(Step step) { m_entries.push_back({std::move(step)}); }

void Graph::add_after(pcstr place, Step step)
{
    const u16 at = named(place);
    R_ASSERT3(at != NONE, "A step of the loading follows one that is not there", place);
    m_entries.insert(m_entries.begin() + at + 1, {std::move(step)});
}

u16 Graph::named(pcstr name) const
{
    const auto found = std::ranges::find_if(m_entries, [=](const Entry& entry) { return !xr_strcmp(entry.step.name, name); });
    return found == m_entries.end() ? NONE : u16(found - m_entries.begin());
}

// All that a step comes after: its needs, the step before it on the main line, and for the last of the line whatever is
// done beside it.
xr_vector<u16> Graph::follows(const u16 index) const
{
    xr_vector<u16> those = m_entries[index].needs;
    if (const auto place = std::ranges::find(m_line, index); place != m_line.end())
    {
        if (place != m_line.begin())
            those.push_back(*std::prev(place));
        if (index == m_line.back())
            for (u16 other = 0; other < m_entries.size(); ++other)
                if (m_entries[other].step.lane == Lane::Beside)
                    those.push_back(other);
    }
    return those;
}

// Steps that follow each other in a circle, or nothing.
xr_string Graph::circle() const
{
    xr_vector<u8> stuck(m_entries.size(), 1);
    const auto held_by = [&](const u16 index)
    {
        for (const u16 other : follows(index))
            if (stuck[other])
                return other;
        return NONE;
    };
    for (bool found = true; found;)
    {
        found = false;
        for (u16 i = 0; i < m_entries.size(); ++i)
            if (stuck[i] && held_by(i) == NONE)
            {
                stuck[i] = 0;
                found = true;
            }
    }

    const auto first = std::ranges::find(stuck, 1);
    if (first == stuck.end())
        return {};
    xr_vector<u16> way;
    u16 at = u16(first - stuck.begin());
    for (; std::ranges::find(way, at) == way.end(); at = held_by(at))
        way.push_back(at);
    xr_string text;
    for (auto step = std::ranges::find(way, at); step != way.end(); ++step)
        text += called(m_entries[*step].step.name) + " comes after ";
    return text + called(m_entries[at].step.name);
}

xr_string Graph::start()
{
    for (u16 i = 0; i < m_entries.size(); ++i)
    {
        Entry& entry = m_entries[i];
        if (named(entry.step.name) != i)
            return "two steps are called " + called(entry.step.name);
        if (entry.step.lane == Lane::Main)
            m_line.push_back(i);
        for (pcstr need : entry.step.needs)
        {
            if (!need)
                break;
            const u16 found = named(need);
            if (found == NONE)
                return called(entry.step.name) + " needs " + called(need) + ", which is no step";
            entry.needs.push_back(found);
        }
    }
    if (m_line.empty())
        return "no step is on the main line";
    if (xr_string round = circle(); !round.empty())
        return round;

    xr_vector<u16> next;
    {
        std::lock_guard guard(m_lock);
        m_active = true;
        next = take_ready();
    }
    send(next);
    return {};
}

bool Graph::ready(const u16 index) const
{
    const auto over = [this](const u16 other) { return m_entries[other].stage == Stage::Done; };
    if (!std::ranges::all_of(m_entries[index].needs, over))
        return false;
    return index != m_line.back() ||
        std::ranges::all_of(m_entries, [](const Entry& entry) { return entry.step.lane != Lane::Beside || entry.stage == Stage::Done; });
}

// The steps beside the main line that may begin, under way from now on: send() follows. The lock is the caller's.
xr_vector<u16> Graph::take_ready()
{
    xr_vector<u16> steps;
    // A machine of one processor thread has nobody beside the main line: await() does those steps.
    if (m_given_up || !TaskScheduler || TaskScheduler->GetWorkersCount() < 2)
        return steps;
    for (u16 i = 0; i < m_entries.size(); ++i)
    {
        Entry& entry = m_entries[i];
        if (entry.step.lane != Lane::Beside || entry.stage != Stage::Waiting || !ready(i))
            continue;
        entry.stage = Stage::UnderWay;
        ++m_under_way;
        steps.push_back(i);
    }
    return steps;
}

// Without the lock: a pool whose queue is full does the step right here.
void Graph::send(const xr_vector<u16>& steps)
{
    for (const u16 i : steps)
        TaskScheduler->AddTask([this, i] { perform(i); });
}

// On the thread of its lane. The work may drop the table the step is of: nothing of the step is touched then.
void Graph::perform(const u16 index)
{
    const u32 table = m_table;
    std::function<void()> work;
    pcstr name;
    {
        std::lock_guard guard(m_lock);
        Entry& entry = m_entries[index];
        name = entry.step.name;
        entry.passed = m_given_up && index != m_line.back();
        entry.from = microseconds_now();
        if (!entry.passed)
            work = std::move(entry.step.work);
    }
    if (work)
    {
        const Prof::Zone zone(name);
        work();
        work = nullptr;
    }
    if (table != m_table)
        return;

    xr_vector<u16> next;
    {
        std::lock_guard guard(m_lock);
        Entry& entry = m_entries[index];
        entry.till = microseconds_now();
        entry.stage = Stage::Done;
        if (entry.step.lane == Lane::Beside)
            --m_under_way;
        next = take_ready();
        m_changed.notify_all();
    }
    // (With nothing to send the graph may be gone already.)
    send(next);
}

// Returns when the step of the main line may begin.
void Graph::await(const u16 index)
{
    std::unique_lock lock(m_lock);
    while (!ready(index))
    {
        if (m_under_way)
        {
            m_changed.wait_for(lock, DRAW_EVERY);
            lock.unlock();
            m_screen.draw();
            lock.lock();
            continue;
        }
        u16 next = 0;
        while (next < m_entries.size() &&
            (m_entries[next].step.lane != Lane::Beside || m_entries[next].stage != Stage::Waiting || !ready(next)))
            ++next;
        R_ASSERT3(next < m_entries.size(), "The loading stands: nobody does what a step needs", m_entries[index].step.name);
        m_entries[next].stage = Stage::UnderWay;
        ++m_under_way;
        lock.unlock();
        perform(next);
        m_screen.draw();
        lock.lock();
    }
}

void Graph::advance()
{
    const u32 table = m_table;
    for (bool rest = false; !rest && m_at < m_line.size();)
    {
        const u16 index = m_line[m_at];
        const bool last = m_at + 1 == m_line.size();
        rest = m_entries[index].step.rest;
        if (!m_given_up || last)
        {
            m_entries[index].come = microseconds_now();
            if (m_entries[index].step.title)
                m_screen.title(m_entries[index].step.title);
            await(index);
        }
        perform(index);
        if (table != m_table)
            return;
        ++m_at;
        m_screen.draw();
    }
    m_active = m_at < m_line.size();
}

void Graph::run()
{
    while (m_active)
        advance();
}

void Graph::reach(pcstr mark)
{
    if (!m_active)
        return;
    xr_vector<u16> next;
    {
        std::lock_guard guard(m_lock);
        const u16 index = named(mark);
        if (index == NONE || m_entries[index].stage != Stage::Waiting)
            return;
        Entry& entry = m_entries[index];
        VERIFY(entry.step.lane == Lane::Mark);
        entry.by = m_line[m_at];
        entry.till = microseconds_now();
        entry.stage = Stage::Done;
        next = take_ready();
    }
    send(next);
}

bool Graph::reached(pcstr mark) const
{
    std::lock_guard guard(m_lock);
    const u16 index = m_active ? named(mark) : NONE;
    return index != NONE && m_entries[index].stage == Stage::Done;
}

void Graph::give_up()
{
    std::lock_guard guard(m_lock);
    m_given_up = true;
    for (Entry& entry : m_entries)
    {
        if (entry.step.lane == Lane::Main || entry.stage != Stage::Waiting)
            continue;
        entry.passed = true;
        entry.stage = Stage::Done;
    }
}

void Graph::drop()
{
    std::unique_lock lock(m_lock);
    m_given_up = true;
    m_changed.wait(lock, [this] { return !m_under_way; });
    m_entries.clear();
    m_line.clear();
    m_at = 0;
    m_active = false;
    ++m_table;
}

xr_vector<xr_string> Graph::report() const
{
    std::lock_guard guard(m_lock);
    if (m_line.empty() || m_entries[m_line.back()].stage != Stage::Done)
        return {};

    const auto ms = [](const u64 microseconds) { return u32((microseconds + 500) / 1000); };
    const auto seconds = [this](const u64 at) { return double(at - m_began) / 1e6; };
    const u64 end = m_entries[m_line.back()].till;
    u64 on_line = 0, beside = 0, waited = 0;
    xr_vector<const Entry*> told;
    for (const Entry& entry : m_entries)
    {
        if (entry.passed || entry.step.lane == Lane::Mark)
            continue;
        const u64 took = entry.till - entry.from;
        const u64 stood = entry.come ? entry.from - entry.come : 0;
        (entry.step.lane == Lane::Main ? on_line : beside) += took;
        waited += stood;
        if (std::max(took, stood) >= WORTH_TELLING)
            told.push_back(&entry);
    }
    std::ranges::stable_sort(told, {}, [](const Entry* entry) { return entry->come ? entry->come : entry->from; });

    xr_vector<xr_string> lines;
    string512 line;
    xr_sprintf(line, "* [loading] done in %.2f s: %u ms of work on the main line, which waited %u ms, and %u ms beside it", seconds(end),
        ms(on_line), ms(waited), ms(beside));
    lines.emplace_back(line);
    for (const Entry* entry : told)
    {
        const u64 stood = entry->come ? entry->from - entry->come : 0;
        string64 wait{};
        if (ms(stood))
            xr_sprintf(wait, ", waited for %u ms", ms(stood));
        xr_sprintf(line, "* [loading] %6.2f .. %6.2f s %5u ms %s%s%s", seconds(entry->from), seconds(entry->till), ms(entry->till - entry->from),
            entry->step.lane == Lane::Beside ? "beside: " : "", entry->step.name, wait);
        lines.emplace_back(line);
    }

    // From the end back, always to what was done last of all a step came after: its share is what the end waited for it.
    xr_vector<xr_string> way;
    u64 till = end;
    for (u16 at = m_line.back(); at != NONE;)
    {
        const Entry& entry = m_entries[at];
        if (entry.step.lane == Lane::Mark)
        {
            at = entry.by;
            continue;
        }
        u16 last = NONE;
        for (const u16 other : follows(at))
            if (!m_entries[other].passed && m_entries[other].till <= till && (last == NONE || m_entries[other].till > m_entries[last].till))
                last = other;
        const u64 from = last == NONE ? m_began : m_entries[last].till;
        if (till - from >= WORTH_TELLING)
        {
            xr_sprintf(line, "%s %u ms", entry.step.name, ms(till - from));
            way.emplace_back(line);
        }
        till = from;
        at = last;
    }
    xr_string text = "* [loading] what it waited for: ";
    for (auto step = way.rbegin(); step != way.rend(); ++step)
        text += (step == way.rbegin() ? "" : ", ") + *step;
    lines.push_back(std::move(text));
    return lines;
}
} // namespace xray::load
