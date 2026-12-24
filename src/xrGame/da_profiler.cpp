// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "da_profiler.h"

#include "xrCore/Platform/Sampler.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"

#include <algorithm>
#include <unordered_map>

namespace
{
struct ProfiledFunction
{
    xr_string name;
    xr_string module;
    bool waits; // innermost, it is a thread that does nothing
};

// The names of the addresses of one report: each is asked for once.
class ReportNames
{
    Platform::CodeNames m_code;
    std::unordered_map<u64, ProfiledFunction> m_functions;
    std::unordered_map<u64, xr_string> m_lines;

public:
    const ProfiledFunction& function(u64 address)
    {
        if (const auto known = m_functions.find(address); known != m_functions.end())
            return known->second;
        const Platform::CodePlace place = m_code.place(address);
        ProfiledFunction found{place.function.c_str(), place.module.c_str(), Platform::is_wait(place)};
        if (found.name.empty())
        {
            string64 number;
            xr_sprintf(number, "0x%llx", address);
            found.name = number;
        }
        if (found.module.empty())
            found.module = "?";
        return m_functions.emplace(address, std::move(found)).first->second;
    }

    // Where the frame stands in the source. What a caller's frame holds is the address after its call: one byte back is
    // the call's own line.
    const xr_string& line(const Platform::StackSample& sample, u16 frame)
    {
        const u64 address = frame ? sample.frames[frame] - 1 : sample.frames[frame];
        if (const auto known = m_lines.find(address); known != m_lines.end())
            return known->second;
        const Platform::SourceLine place = m_code.line(address);
        string256 text = "?";
        if (place.line)
            xr_sprintf(text, "%s:%u%s", place.file.c_str(), place.line, frame ? "" : " (self)");
        return m_lines.emplace(address, text).first->second;
    }

    // With every thread looked at, one that is blocked in the system is idle time and no work.
    bool idle(const Platform::StackSamples& taken, const Platform::StackSample& sample)
    {
        return taken.every_thread && function(sample.frames[0]).waits;
    }
};

struct entry
{
    xr_string key;
    u64 self{};
    u64 inclusive{};
};

void report(u32 topSelf, u32 topInclusive)
{
    const Platform::StackSamples taken = Platform::stack_samples();
    const u32 sampleCount = static_cast<u32>(taken.samples.size());
    if (!sampleCount)
    {
        Msg("! [profiler] no samples - was the game thread running?");
        return;
    }

    ReportNames names;
    std::unordered_map<xr_string, entry> table;

    const bool all = taken.every_thread;
    u32 busy = 0;
    if (all)
    {
        // Per thread: the share of the rounds it was running (100 % = a whole core).
        xr_vector<std::pair<u32, u32>> perThread(taken.threads.size(), {0u, 0u});
        for (const Platform::StackSample& sample : taken.samples)
            if (sample.thread < perThread.size() && !names.idle(taken, sample))
                perThread[sample.thread].first++;
        for (u32 t = 0; t < perThread.size(); ++t)
            perThread[t].second = t;
        std::sort(perThread.begin(), perThread.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        const double rounds = double(std::max(taken.rounds, 1u));
        double cores = 0.0;
        for (const auto& [n, t] : perThread)
            cores += double(n) / rounds;
        Msg("~ [profiler] all threads: %u round(s), %u thread(s), %.2f core(s) busy on average", taken.rounds,
            u32(taken.threads.size()), cores);
        for (u32 k = 0; k < perThread.size() && k < 24; ++k)
        {
            if (!perThread[k].first)
                break;
            const Platform::SampledThread& thread = taken.threads[perThread[k].second];
            Msg("~ [profiler] thread %6u %-40s busy %6.2f%%", thread.id, thread.name[0] ? thread.name : "-",
                100.0 * double(perThread[k].first) / rounds);
        }
    }

    xr_vector<xr_string> seen;
    for (const Platform::StackSample& sample : taken.samples)
    {
        if (names.idle(taken, sample))
            continue;
        ++busy;
        seen.clear();
        for (u16 f = 0; f < sample.depth; ++f)
        {
            const ProfiledFunction& at = names.function(sample.frames[f]);
            xr_string key = at.module + "!" + at.name;

            if (f == 0)
            {
                auto& e = table[key];
                e.key = key;
                e.self++;
            }
            // A recursive function must not count its own frames twice towards inclusive time.
            if (std::find(seen.begin(), seen.end(), key) == seen.end())
            {
                auto& e = table[key];
                e.key = key;
                e.inclusive++;
                seen.emplace_back(std::move(key));
            }
        }
    }

    xr_vector<entry> rows;
    rows.reserve(table.size());
    for (auto& kv : table)
        rows.emplace_back(kv.second);

    // All threads: the shares are of the busy samples, so a row reads "this much of the work".
    const double total = double(std::max(all ? busy : sampleCount, 1u));

    Msg("~ [profiler] %u sample(s), %u busy, %u distinct symbol(s), %llu suspend failure(s)", sampleCount, busy,
        u32(rows.size()), taken.refused);

    std::sort(rows.begin(), rows.end(), [](const entry& a, const entry& b) { return a.self > b.self; });
    Msg(all ? "~ [profiler] --- self time (the work of every thread) ---" :
              "~ [profiler] --- self time (where the game thread actually was) ---");
    for (u32 i = 0; i < topSelf && i < rows.size(); ++i)
    {
        if (!rows[i].self)
            break;
        Msg("~ [profiler] self %6.2f%%  %6llu  %s", 100.0 * double(rows[i].self) / total, rows[i].self,
            rows[i].key.c_str());
    }

    std::sort(rows.begin(), rows.end(), [](const entry& a, const entry& b) { return a.inclusive > b.inclusive; });
    Msg("~ [profiler] --- inclusive time (function or anything it called) ---");
    for (u32 i = 0; i < topInclusive && i < rows.size(); ++i)
    {
        if (!rows[i].inclusive)
            break;
        Msg("~ [profiler] incl %6.2f%%  %6llu  %s", 100.0 * double(rows[i].inclusive) / total, rows[i].inclusive,
            rows[i].key.c_str());
    }
    Msg("~ [profiler] done");
}

// "Who calls this?" - the question that turns a guess about a hot symbol into a measurement.
// The samples already hold whole stacks, so this only has to read them again.
void report_callers(pcstr needle, u32 top)
{
    const Platform::StackSamples taken = Platform::stack_samples();
    const u32 sampleCount = static_cast<u32>(taken.samples.size());
    if (!sampleCount)
    {
        Msg("! [profiler] no samples to search - run a profile first");
        return;
    }

    ReportNames names;
    std::unordered_map<xr_string, u64> callers;
    u64 matched = 0;

    for (const Platform::StackSample& sample : taken.samples)
    {
        if (names.idle(taken, sample))
            continue;
        for (u16 f = 0; f < sample.depth; ++f)
        {
            if (!names.function(sample.frames[f]).name.contains(needle))
                continue;

            matched++;
            // Three frames of context, not one. A single caller is often just the
            // constructor or the inline wrapper of the thing you asked about, and the
            // question you actually had is who called THAT.
            xr_string chain;
            for (u16 up = 1; up <= 3 && f + up < sample.depth; ++up)
            {
                if (!chain.empty())
                    chain += " <- ";
                chain += names.function(sample.frames[f + up]).name;
            }
            callers[chain.empty() ? xr_string("<stack bottom>") : chain]++;
            break;
        }
    }

    if (!matched)
    {
        Msg("~ [profiler] no sample contains a symbol matching \"%s\"", needle);
        return;
    }

    xr_vector<std::pair<xr_string, u64>> rows(callers.begin(), callers.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second > b.second; });

    Msg("~ [profiler] \"%s\" appears in %llu of %u sample(s) - %.2f%% of the thread", needle, matched, sampleCount,
        100.0 * double(matched) / double(sampleCount));
    for (u32 i = 0; i < top && i < rows.size(); ++i)
        Msg("~ [profiler] from %6.2f%%  %6llu  %s", 100.0 * double(rows[i].second) / double(matched),
            rows[i].second, rows[i].first.c_str());
    Msg("~ [profiler] callers done");
}

// "Where inside this function?" - the samples whose stack passes through the symbol, by the source line of
// that frame (for a caller frame the line of the call it made), so a hot callee inlined or called through
// a pointer - a driver entry point - shows where it is called from.
void report_lines(pcstr needle, u32 top)
{
    const Platform::StackSamples taken = Platform::stack_samples();
    const u32 sampleCount = static_cast<u32>(taken.samples.size());
    if (!sampleCount)
    {
        Msg("! [profiler] no samples to search - run a profile first");
        return;
    }

    ReportNames names;
    std::unordered_map<xr_string, u64> hits;
    u64 matched = 0;

    for (const Platform::StackSample& sample : taken.samples)
    {
        if (names.idle(taken, sample))
            continue;
        for (u16 f = 0; f < sample.depth; ++f)
        {
            if (!names.function(sample.frames[f]).name.contains(needle))
                continue;
            matched++;
            hits[names.line(sample, f)]++;
            break;
        }
    }

    if (!matched)
    {
        Msg("~ [profiler] no sample contains a symbol matching \"%s\"", needle);
        return;
    }
    xr_vector<std::pair<xr_string, u64>> rows(hits.begin(), hits.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    Msg("~ [profiler] \"%s\" by line: %llu of %u sample(s)", needle, matched, sampleCount);
    for (u32 i = 0; i < top && i < rows.size(); ++i)
        Msg("~ [profiler] line %6.2f%%  %6llu  %s", 100.0 * double(rows[i].second) / double(matched), rows[i].second,
            rows[i].first.c_str());
    Msg("~ [profiler] lines done");
}

class CCC_ProfileLines : public IConsole_Command
{
public:
    CCC_ProfileLines(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = false; }

    void Execute(pcstr args) override
    {
        if (!args || !xr_strlen(args))
        {
            Msg("! [profiler] usage: dar_profile_lines <part of a symbol name>");
            return;
        }
        string256 needle;
        xr_strcpy(needle, args);
        report_lines(needle, 30);
    }
};

class CCC_ProfileCallers : public IConsole_Command
{
public:
    CCC_ProfileCallers(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = false; }

    void Execute(pcstr args) override
    {
        if (!args || !xr_strlen(args))
        {
            Msg("! [profiler] usage: dar_profile_callers <part of a symbol name>");
            return;
        }
        string256 needle;
        xr_strcpy(needle, args);
        report_callers(needle, 14);
    }
};

class CCC_ProfileStart : public IConsole_Command
{
public:
    CCC_ProfileStart(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        // "<Hz> [all]": all samples every thread of the process (rounds up to 250 Hz).
        u32 hz = 1000;
        char mode[16]{};
        if (args && xr_strlen(args))
            sscanf(args, "%u %15s", &hz, mode);
        const bool all = !xr_stricmp(mode, "all");
        if (hz < 50)
            hz = 50;
        if (hz > 4000)
            hz = 4000;

        if (Platform::sampling())
        {
            Msg("! [profiler] already running");
            return;
        }
        if (!Platform::start_sampling(hz, all))
        {
            Msg("! [profiler] could not start");
            return;
        }
        Msg(all ? "~ [profiler] sampling every thread at up to %u Hz" : "~ [profiler] sampling the game thread at %u Hz", hz);
    }
};

class CCC_ProfileStop : public IConsole_Command
{
public:
    CCC_ProfileStop(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        if (!Platform::sampling())
        {
            Msg("! [profiler] not running");
            return;
        }
        u32 top = 45;
        if (args && xr_strlen(args))
            sscanf(args, "%u", &top);
        Platform::stop_sampling();
        report(top, top / 2);
        Msg("~ [profiler] samples kept - dar_profile_callers <symbol> to ask who called what");
    }
};
} // namespace

void da_profiler_register()
{
    CMD1(CCC_ProfileStart, "dar_profile_start");
    CMD1(CCC_ProfileStop, "dar_profile_stop");
    CMD1(CCC_ProfileCallers, "dar_profile_callers");
    CMD1(CCC_ProfileLines, "dar_profile_lines");
}

