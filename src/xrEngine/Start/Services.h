// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The parts of the program with a lifetime of the whole run, and what each of them needs
// (docs/dead-air/ENGINE_ARCHITECTURE.md, "Start and end"). The engine's table is EngineServices.cpp.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <atomic>
#include <mutex>
#include <span>

namespace xray::start
{
// Primary: on the thread of the frame, in the order of the table. Beside: on a worker, as soon as what it needs is up.
enum class Lane : u8
{
    Primary,
    Beside,
};

struct Service
{
    pcstr name;
    // The services that are up before this one starts and stay up until it has stopped, by their names.
    std::array<pcstr, 4> needs{};
    void (*start)(){};
    // On the primary thread.
    void (*stop)(){};
    Lane lane{Lane::Primary};
};

class Host
{
public:
    struct Entry
    {
        Service service;
        xr_vector<u16> needs;
        enum : u8 { Waiting, Starting, Up } state{Waiting};
    };

    Host() = default;
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    ~Host() { stop(); }

    // Answers why the table cannot be started, or nothing.
    [[nodiscard]] xr_string build(std::span<const Service> services);

    // Returns when all of them are up.
    void start();
    // In the reverse of the order they came up in.
    void stop();

    [[nodiscard]] std::span<const Entry> entries() const { return m_entries; }

private:
    xr_vector<Entry> m_entries;
    xr_vector<u16> m_up; // in the order they came up
    std::mutex m_lock;
    std::atomic<u32> m_count{}; // of m_up, for the primary thread to sleep on

    [[nodiscard]] bool ready(const Entry& entry) const;
    [[nodiscard]] Entry* take(Lane lane);
    void send_beside();
    void run(Entry& entry);
};
} // namespace xray::start
