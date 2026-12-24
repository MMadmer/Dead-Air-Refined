// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Thread.h"

#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace Platform
{
namespace
{
long futex(const std::atomic<u32>& word, const int operation, const u32 value, const timespec* time) noexcept
{
    static_assert(sizeof(std::atomic<u32>) == sizeof(u32));
    return syscall(SYS_futex, &word, operation, value, time, nullptr, 0);
}

// A number the system says of a processor, or -1.
long told(const int processor, pcstr what)
{
    char name[128];
    std::snprintf(name, sizeof(name), "/sys/devices/system/cpu/cpu%d/%s", processor, what);
    long value = -1;
    if (std::FILE* const file = std::fopen(name, "r"))
    {
        if (std::fscanf(file, "%ld", &value) != 1)
            value = -1;
        std::fclose(file);
    }
    return value;
}
} // namespace

namespace
{
thread_local char t_name[64]{};
}

void set_thread_name(pcstr name)
{
    strncpy(t_name, name, sizeof(t_name) - 1);
    // The first thread's name is the program's own to every other program.
    if (gettid() == getpid())
        return;
    char kept[16]{};
    strncpy(kept, name, sizeof(kept) - 1);
    pthread_setname_np(pthread_self(), kept);
}

std::string thread_name()
{
    if (*t_name)
        return t_name;
    char name[16]{};
    pthread_getname_np(pthread_self(), name, sizeof(name));
    return name;
}

pcstr given_thread_name() noexcept { return t_name; }

void set_thread_priority(const ThreadPriority priority)
{
    // The system's levels go to a thread here, whatever POSIX says of a process. One above the usual needs a right the
    // player seldom has; without it the thread stays where it is.
    constexpr int levels[] = {10, 5, 0, -5, -10, -15};
    (void)setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), levels[static_cast<int>(priority)]);
}

// The scheduler judges a thread by its load and its level, and takes no other word for it.
void set_thread_pace(ThreadPace) {}

u32 thread_id() noexcept
{
    static thread_local const u32 id = static_cast<u32>(gettid());
    return id;
}

bool yield() noexcept { return sched_yield() == 0; }

void sleep_finely(const std::chrono::nanoseconds time) noexcept
{
    timespec left{static_cast<time_t>(time.count() / 1'000'000'000), static_cast<long>(time.count() % 1'000'000'000)};
    while (time.count() > 0 && clock_nanosleep(CLOCK_MONOTONIC, 0, &left, &left) == EINTR)
        ;
}

void wait(const std::atomic<u32>& word, const u32 value, const u32 milliseconds) noexcept
{
    const timespec time{milliseconds / 1000, static_cast<long>(milliseconds % 1000) * 1'000'000};
    futex(word, FUTEX_WAIT_PRIVATE, value, milliseconds == kForever ? nullptr : &time);
}

void wake_one(const std::atomic<u32>& word) noexcept { futex(word, FUTEX_WAKE_PRIVATE, 1, nullptr); }
void wake_all(const std::atomic<u32>& word) noexcept { futex(word, FUTEX_WAKE_PRIVATE, INT_MAX, nullptr); }

namespace
{
// Free, held, or held while others sleep for it: only then does a release cost a system call.
enum : u32 { Free, Held, Awaited };

std::atomic<u32>& state_of(void*& word) { return reinterpret_cast<std::atomic<u32>&>(word); }
} // namespace

void Mutex::lock() noexcept
{
    std::atomic<u32>& state = state_of(m_word);
    for (u32 look = 0; look < 64; ++look)
    {
        u32 seen = Free;
        if (state.compare_exchange_weak(seen, Held, std::memory_order_acquire, std::memory_order_relaxed))
            return;
        if (seen == Awaited)
            break;
        __builtin_ia32_pause();
    }
    while (state.exchange(Awaited, std::memory_order_acquire) != Free)
        wait(state, Awaited);
}

bool Mutex::try_lock() noexcept
{
    u32 seen = Free;
    return state_of(m_word).compare_exchange_strong(seen, Held, std::memory_order_acquire, std::memory_order_relaxed);
}

void Mutex::unlock() noexcept
{
    std::atomic<u32>& state = state_of(m_word);
    if (state.exchange(Free, std::memory_order_release) == Awaited)
        wake_one(state);
}

void run_with_helpers(const u32 helpers, void (*const work)(void*), void* const context)
{
    std::vector<std::jthread> threads;
    threads.reserve(helpers);
    for (u32 i = 0; i < helpers; ++i)
        threads.emplace_back(work, context);
    work(context);
}

Processors processors()
{
    cpu_set_t ours;
    CPU_ZERO(&ours);
    if (sched_getaffinity(0, sizeof(ours), &ours) != 0)
        return {1, 1, 1};
    std::set<std::pair<long, long>> cores, fast;
    long fastest = -1;
    Processors result;
    for (int i = 0; i < CPU_SETSIZE; ++i)
    {
        if (!CPU_ISSET(i, &ours))
            continue;
        ++result.threads;
        std::pair core(told(i, "topology/physical_package_id"), told(i, "topology/core_id"));
        if (core.second < 0)
            core = {-1, i};
        cores.insert(core);
        const long clock = told(i, "cpufreq/cpuinfo_max_freq");
        // (The cores of one kind differ by a step or two of their best clocks.)
        if (clock > fastest + fastest / 10)
        {
            fastest = clock;
            fast.clear();
        }
        if (clock >= fastest - fastest / 10)
            fast.insert(core);
    }
    result.cores = static_cast<u32>(cores.size());
    result.fast_cores = fastest > 0 ? static_cast<u32>(fast.size()) : result.cores;
    return result;
}
} // namespace Platform
