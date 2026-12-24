#pragma once

#include "xrCore/Cpu.h"
#include "xrCore/Platform/Thread.h"

#include <functional>
#include <thread>

namespace Threading
{
template <typename Function, typename... Args>
[[nodiscard]] std::thread RunThread(pcstr name, Function&& function, Args&&... args)
{
    return std::thread(
        [name, function = std::forward<Function>(function), ... args = std::forward<Args>(args)]() mutable
        {
            Platform::set_thread_name(name);
            CPU::InitializeThread();
            std::invoke(std::move(function), std::move(args)...);
        });
}

template <typename... Args>
void SpawnThread(Args&&... args)
{
    RunThread(std::forward<Args>(args)...).detach();
}
} // namespace Threading
