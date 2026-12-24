// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Thread.h"
#include "xrCore/Platform/WideText.h"

#include <windows.h>
#include <algorithm>
#include <cstring>
#include <memory>

#pragma comment(lib, "Synchronization.lib")

namespace Platform
{
namespace
{
thread_local char t_name[64]{};
}

void set_thread_name(pcstr name)
{
    strncpy_s(t_name, name, _TRUNCATE);
    wchar_t wide[64];
    if (MultiByteToWideChar(CP_UTF8, 0, name, -1, wide, static_cast<int>(std::size(wide))))
        SetThreadDescription(GetCurrentThread(), wide);
}

std::string thread_name()
{
    std::string name;
    wchar_t* wide = nullptr;
    if (FAILED(GetThreadDescription(GetCurrentThread(), &wide)))
        return name;
    name = Narrow(wide);
    LocalFree(wide);
    return name;
}

pcstr given_thread_name() noexcept { return t_name; }

void set_thread_priority(const ThreadPriority priority)
{
    constexpr int levels[] = {THREAD_PRIORITY_LOWEST, THREAD_PRIORITY_BELOW_NORMAL, THREAD_PRIORITY_NORMAL,
        THREAD_PRIORITY_ABOVE_NORMAL, THREAD_PRIORITY_HIGHEST, THREAD_PRIORITY_TIME_CRITICAL};
    SetThreadPriority(GetCurrentThread(), levels[static_cast<int>(priority)]);
}

void set_thread_pace(const ThreadPace pace)
{
    THREAD_POWER_THROTTLING_STATE throttling{};
    throttling.Version = THREAD_POWER_THROTTLING_CURRENT_VERSION;
    throttling.ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED;
    throttling.StateMask = pace == ThreadPace::economical ? THREAD_POWER_THROTTLING_EXECUTION_SPEED : 0;
    SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &throttling, sizeof(throttling));
}

u32 thread_id() noexcept { return GetCurrentThreadId(); }

bool yield() noexcept { return SwitchToThread() != FALSE; }

void sleep_finely(const std::chrono::nanoseconds time) noexcept
{
    struct Timer
    {
        const HANDLE handle{CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)};
        ~Timer()
        {
            if (handle)
                CloseHandle(handle);
        }
    };
    thread_local const Timer t_timer;
    LARGE_INTEGER due;
    due.QuadPart = -(time.count() / 100); // from now, in units of 100 ns
    if (due.QuadPart < 0 && t_timer.handle && SetWaitableTimerEx(t_timer.handle, &due, 0, nullptr, nullptr, nullptr, 0))
        WaitForSingleObject(t_timer.handle, INFINITE);
}

void wait(const std::atomic<u32>& word, u32 value, const u32 milliseconds) noexcept
{
    static_assert(kForever == INFINITE);
    WaitOnAddress(const_cast<std::atomic<u32>*>(&word), &value, sizeof(value), milliseconds);
}

void wake_one(const std::atomic<u32>& word) noexcept { WakeByAddressSingle(const_cast<std::atomic<u32>*>(&word)); }
void wake_all(const std::atomic<u32>& word) noexcept { WakeByAddressAll(const_cast<std::atomic<u32>*>(&word)); }

void Mutex::lock() noexcept { AcquireSRWLockExclusive(reinterpret_cast<SRWLOCK*>(&m_word)); }
bool Mutex::try_lock() noexcept { return TryAcquireSRWLockExclusive(reinterpret_cast<SRWLOCK*>(&m_word)) != FALSE; }
void Mutex::unlock() noexcept { ReleaseSRWLockExclusive(reinterpret_cast<SRWLOCK*>(&m_word)); }
static_assert(sizeof(SRWLOCK) == sizeof(Mutex));

void run_with_helpers(const u32 helpers, void (*const work)(void*), void* const context)
{
    struct Call
    {
        void (*work)(void*);
        void* context;
    } call{work, context};
    const PTP_WORK pool = helpers ?
        CreateThreadpoolWork([](PTP_CALLBACK_INSTANCE, void* c, PTP_WORK) { static_cast<Call*>(c)->work(static_cast<Call*>(c)->context); }, &call, nullptr) :
        nullptr;
    for (u32 i = 0; pool && i < helpers; ++i)
        SubmitThreadpoolWork(pool);
    work(context);
    if (pool)
    {
        WaitForThreadpoolWorkCallbacks(pool, TRUE);
        CloseThreadpoolWork(pool);
    }
}

Processors processors()
{
    Processors result{GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)};
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    const auto storage = std::make_unique<u64[]>(size / sizeof(u64) + 1);
    const auto* const bytes = reinterpret_cast<const u8*>(storage.get());
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(storage.get()), &size))
        return {result.threads, result.threads, result.threads};
    BYTE fastest = 0;
    for (DWORD at = 0; at < size;)
    {
        const auto& core = *reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(bytes + at);
        if (core.Processor.EfficiencyClass > fastest)
        {
            fastest = core.Processor.EfficiencyClass;
            result.fast_cores = 0;
        }
        result.fast_cores += core.Processor.EfficiencyClass == fastest;
        ++result.cores;
        at += core.Size;
    }
    return result;
}
} // namespace Platform
