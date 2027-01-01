// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Mirrors.h"

#include "xrCore/Threading/OwnThread.h"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>

std::optional<size_t> Mirrors::First(const size_t count, const Ask& ask, const std::stop_token& cancel, const Pace& pace)
{
    using Clock = std::chrono::steady_clock;
    struct Runner
    {
        std::stop_source stop;
        Clock::time_point heard;
        bool left{}; // it was silent for too long, and is on its way out
        bool done{};
        Threading::OwnThread thread;
    };

    std::mutex lock;
    std::condition_variable_any changed;
    std::optional<size_t> winner;
    size_t ended = 0;

    const auto run = [&](Runner& runner, const size_t index)
    {
        const auto heard = [&]
        {
            std::lock_guard guard(lock);
            runner.heard = Clock::now();
        };
        bool given = false;
        // A failed allocation ends the one address, not the process.
        try
        {
            given = ask(index, heard, runner.stop.get_token());
        }
        catch (const std::exception& reason)
        {
            Msg("! [mirrors] an address was given up: %s", reason.what());
        }
        std::lock_guard guard(lock);
        runner.done = true;
        ++ended;
        if (given && !winner)
            winner = index;
        changed.notify_all();
    };

    std::deque<Runner> runners;
    std::unique_lock guard(lock);
    while (!winner && !cancel.stop_requested())
    {
        const Clock::time_point now = Clock::now();
        // When the last of them will have been silent for the head start, and when the first of them for too long.
        Clock::time_point quiet = Clock::time_point::min();
        Clock::time_point lost = Clock::time_point::max();
        for (Runner& runner : runners)
        {
            if (runner.done || runner.left)
                continue;
            if (now - runner.heard >= pace.patience)
            {
                runner.left = true;
                runner.stop.request_stop();
                continue;
            }
            quiet = std::max(quiet, runner.heard + pace.head);
            lost = std::min(lost, runner.heard + pace.patience);
        }
        if (quiet <= now && runners.size() < count)
        {
            const size_t index = runners.size();
            Runner& runner = runners.emplace_back();
            runner.heard = now;
            runner.thread = Threading::OwnThread("Mirror", [&run, &runner, index] { run(runner, index); });
            continue;
        }
        if (ended == runners.size())
            break;
        const auto news = [&, seen = ended] { return winner || ended != seen; };
        if (lost == Clock::time_point::max())
            changed.wait(guard, cancel, news);
        else
            changed.wait_until(guard, cancel, runners.size() < count ? std::min(quiet, lost) : lost, news);
    }
    guard.unlock();
    for (Runner& runner : runners)
        runner.stop.request_stop();
    runners.clear();
    return winner;
}
