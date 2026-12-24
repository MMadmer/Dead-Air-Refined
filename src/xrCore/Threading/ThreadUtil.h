#pragma once

#include <thread>

namespace Threading
{
enum class priority_class
{
    idle,
    below_normal,
    normal,
    above_normal,
    high,
    realtime,
};

enum class priority_level
{
    idle,
    lowest,
    below_normal,
    normal,
    above_normal,
    highest,
    time_critical,
};

priority_level GetCurrentThreadPriorityLevel();
priority_class GetCurrentProcessPriorityClass();

void SetCurrentThreadPriorityLevel(priority_level prio);
void SetCurrentProcessPriorityClass(priority_class cls);

void SetCurrentThreadName(cpcstr name);
xr_string GetCurrentThreadName();

template <typename Function, typename... Args>
[[nodiscard]] std::thread RunThread(cpcstr name, Function&& function, Args&&... args)
{
    return std::thread(
        [name, function = std::forward<Function>(function), ... args = std::forward<Args>(args)]() mutable
        {
            SetCurrentThreadName(name);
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
