#pragma once

#include "OwnThread.h"

#include "xrCore/Cpu.h"

namespace Threading
{
// A thread that computes as the engine does: its faults are reported and its numbers rounded as those of every other.
template <typename Function, typename... Args>
[[nodiscard]] OwnThread RunThread(pcstr name, Function&& function, Args&&... args)
{
    return OwnThread(name,
        [function = std::forward<Function>(function), ... args = std::forward<Args>(args)]() mutable
        {
            CPU::InitializeThread();
            std::invoke(std::move(function), std::move(args)...);
        });
}
} // namespace Threading
