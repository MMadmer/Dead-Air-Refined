// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "StartupProfile.h"

#include <array>
#include <chrono>

namespace
{
using StartupClock = std::chrono::steady_clock;

struct StartupLine
{
    pcstr name;
    double from, to;
    bool beside;
};

struct
{
    StartupClock::time_point start{};
    // Before there is a log only the primary thread runs.
    std::array<StartupLine, 8> kept{};
    size_t kept_count{};
    double mark{};
    bool started{};
    bool log_ready{};
    bool menu_rendered{};
    bool finished{};
} startup_profile;

double startup_ms()
{
    return std::chrono::duration<double, std::milli>(StartupClock::now() - startup_profile.start).count();
}

void write_startup_line(const StartupLine& line)
{
    Msg("* Startup: %8.2f ms, done at %8.2f ms - %s%s", line.to - line.from, line.to, line.name, line.beside ? " (beside)" : "");
}

void tell_startup_line(const StartupLine& line)
{
    if (!startup_profile.started || startup_profile.finished)
        return;
    if (startup_profile.log_ready)
        write_startup_line(line);
    else if (startup_profile.kept_count < startup_profile.kept.size())
        startup_profile.kept[startup_profile.kept_count++] = line;
}
} // namespace

void StartupProfileBegin()
{
    startup_profile = {};
    startup_profile.start = StartupClock::now();
    startup_profile.started = true;
}

void StartupProfileLogReady()
{
    startup_profile.log_ready = true;
    for (size_t i = 0; i < startup_profile.kept_count; ++i)
        write_startup_line(startup_profile.kept[i]);
    startup_profile.kept_count = 0;
}

StartupStage::StartupStage(pcstr name, const bool beside) : m_name(name), m_from(startup_ms()), m_beside(beside)
{
    if (!beside)
        startup_profile.mark = m_from;
}

StartupStage::~StartupStage()
{
    const double now = startup_ms();
    tell_startup_line({m_name, m_from, now, m_beside});
    if (!m_beside)
        startup_profile.mark = now;
}

void StartupProfileCheckpoint(pcstr part)
{
    const double now = startup_ms();
    tell_startup_line({part, startup_profile.mark, now, false});
    startup_profile.mark = now;
}

void StartupProfileMenuRendered() { startup_profile.menu_rendered = true; }

void StartupProfileFinishAfterPresent()
{
    if (!startup_profile.started || !startup_profile.menu_rendered || startup_profile.finished)
        return;

    StartupProfileCheckpoint("the first frame of the menu");
    startup_profile.finished = true;
    Msg("* Startup in all: %.2f ms", startup_ms());
    FlushLog();
}
