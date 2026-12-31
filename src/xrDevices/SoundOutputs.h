// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Listed.h"

#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCore/Threading/OwnThread.h"

#include <atomic>

namespace xray::devices
{
// The outputs of sound as the system has them.
struct OutputList
{
    xr_vector<xr_string> names; // in UTF-8
    xr_string system; // the one the system plays on, "" when it names none
    u32 turn{}; // another number whenever the system has chosen anew

    [[nodiscard]] bool has(const xr_string& name) const;
};

// Which output is played on: the player's own while the computer has it, else the system's, whichever that is at the moment.
class OutputChoice
{
public:
    // What to open now, the first that can be; neither: all stays as it is.
    struct Move
    {
        bool chosen{}, system{};

        explicit operator bool() const { return chosen || system; }
    };

    // By the player, "" for the system's. Who takes the one the system plays on goes with the system from there on.
    [[nodiscard]] Move choose(const xr_string& name, const OutputList& list);
    // `lost`: the one that plays has fallen silent.
    [[nodiscard]] Move follow(const OutputList& list, bool lost);
    // One is open: the chosen one, or the system's.
    void opened(bool chosen);

    [[nodiscard]] const xr_string& chosen() const { return m_chosen; }
    // The one that is open.
    [[nodiscard]] const xr_string& plays(const OutputList& list) const { return m_chosen.empty() || m_stands_in ? list.system : m_chosen; }

private:
    xr_string m_chosen;
    u32 m_turn{}; // of the list, as it was last seen
    bool m_stands_in{}; // the system's plays because the chosen one could not
    bool m_lost{};
};

// Watches the outputs on a thread of its own, by the system's own notice, and opens none of them: the mixer is told of a change
// and never looks for a device by itself.
class SoundOutputs final : Noncopyable
{
public:
    ~SoundOutputs() { stop(); }

    void start();
    void stop();

    // Waits for the first list, which the start begins with.
    [[nodiscard]] OutputList list() const;
    // Another number whenever the list is another one.
    [[nodiscard]] u32 version() const { return m_version.load(std::memory_order_acquire); }
    // The one that plays is gone, whether or not the system has said so.
    void look_again() { m_notice.raise(); }

    // What the mixer has opened, "" when it has closed it.
    void tell_open(pcstr name, xr_string state);
    void tell(xr_vector<Listed>& devices) const;

private:
    Platform::Signal m_notice;
    std::atomic_bool m_turned{}; // the system has chosen another one
    std::atomic<u32> m_version{};

    mutable Lock m_lock;
    OutputList m_list;
    xr_string m_open, m_state;

    Threading::OwnThread m_thread;

    void run(const std::stop_token& stop);
    void watch(bool begin);
    void look();
};
} // namespace xray::devices
