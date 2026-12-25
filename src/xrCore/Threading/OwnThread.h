// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A thread of a subsystem's own, for what waits on a device, the network or the operating system; all other work is given to
// TaskScheduler (docs/dead-air/ENGINE_ARCHITECTURE.md, section 6). It takes the platform's threads and nothing else of the
// engine, so the libraries that know no more than those have it too (xrVoxel).
#pragma once

#include "xrCore/Platform/Thread.h"

#include <functional>
#include <thread>
#include <type_traits>
#include <utility>

namespace Threading
{
// One that still runs when it is destroyed or replaced is told to stop and waited for. A function that takes a
// std::stop_token first is given the thread's own.
class OwnThread
{
    std::jthread m_thread;

public:
    OwnThread() = default;

    // `name` lives as long as the thread.
    template <typename Function, typename... Args>
    explicit OwnThread(pcstr name, Function&& function, Args&&... args)
        : m_thread(
              [name, function = std::forward<Function>(function), ... args = std::forward<Args>(args)]([[maybe_unused]] std::stop_token stop) mutable
              {
                  Platform::set_thread_name(name);
                  if constexpr (std::is_invocable_v<std::decay_t<Function>, std::stop_token, std::decay_t<Args>...>)
                      std::invoke(std::move(function), std::move(stop), std::move(args)...);
                  else
                      std::invoke(std::move(function), std::move(args)...);
              })
    {
    }

    // It has been started and neither waited for nor left to itself.
    [[nodiscard]] bool joinable() const noexcept { return m_thread.joinable(); }
    [[nodiscard]] std::thread::id get_id() const noexcept { return m_thread.get_id(); }
    void join() { m_thread.join(); }
    void detach() { m_thread.detach(); }
};
} // namespace Threading
