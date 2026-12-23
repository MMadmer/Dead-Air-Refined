#pragma once

#include "Common/Noncopyable.hpp"
#include "xr_types.h"
#include "xrCommon/xr_vector.h"
#include "Cpu.h"
#include "log.h"
#include "Threading/ScopeLock.hpp"

#include <atomic>
#include <chrono>

class CTimer_paused;

class pauseMngr : Noncopyable
{
    xr_vector<CTimer_paused*> m_timers;
    bool paused;

public:
    pauseMngr();
    bool Paused() const { return paused; }
    void Pause(const bool b);
    void Register(CTimer_paused& t);
    void UnRegister(CTimer_paused& t);
};

extern pauseMngr& g_pauseMngr();

class CTimerBase
{
public:
    using Clock = std::chrono::high_resolution_clock;
    using Time = std::chrono::time_point<Clock>;
    using Duration = Time::duration;

protected:
    Time startTime;
    Duration pauseDuration;
    Duration pauseAccum;
    bool paused;
    // The device's timers read the frame clock while it runs: a capture steps it by a fixed interval
    // a frame, so game time, animation and physics advance per frame, not per wall second.
    bool followsFrameClock;

    static std::atomic<bool> frameClockActive;
    static std::atomic<Clock::rep> frameClockNow;

public:
    constexpr CTimerBase() noexcept
        : startTime(), pauseDuration(), pauseAccum(), paused(false), followsFrameClock(false) {}

    void FollowFrameClock(const bool follow) noexcept { followsFrameClock = follow; }

    static bool FrameClockActive() noexcept { return frameClockActive.load(std::memory_order_relaxed); }
    static void FrameClockStart() noexcept
    {
        frameClockNow.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
        frameClockActive.store(true, std::memory_order_release);
    }
    static void FrameClockStep(const double seconds) noexcept
    {
        using namespace std::chrono;
        frameClockNow.fetch_add(duration_cast<Duration>(duration<double>(seconds)).count(), std::memory_order_relaxed);
    }
    static void FrameClockStop() noexcept { frameClockActive.store(false, std::memory_order_release); }

    ICF void Start()
    {
        if (paused)
            return;
        startTime = Now() - pauseAccum;
    }

    virtual Duration getElapsedTime() const
    {
        if (paused)
            return pauseDuration;
        return Now() - startTime - pauseAccum;
    }

    u64 GetElapsed_ns() const
    {
        using namespace std::chrono;
        return duration_cast<nanoseconds>(getElapsedTime()).count();
    }

    s64 GetElapsed_us() const
    {
        using namespace std::chrono;
        return duration_cast<microseconds>(getElapsedTime()).count();
    }

    u64 GetElapsed_ms() const
    {
        using namespace std::chrono;
        return duration_cast<milliseconds>(getElapsedTime()).count();
    }

    IC float GetElapsed_sec() const
    {
        using namespace std::chrono;
        return duration_cast<duration<float>>(getElapsedTime()).count();
    }

    Time Now() const
    {
        if (followsFrameClock && frameClockActive.load(std::memory_order_acquire))
            return Time(Duration(frameClockNow.load(std::memory_order_relaxed)));
        return Clock::now();
    }

    IC void Dump() const { Msg("* Elapsed time (sec): %f", GetElapsed_sec()); }
};

class CTimer : public CTimerBase
{
    using inherited = CTimerBase;

    float m_time_factor;
    Duration realTime;
    Duration time;

    inline Duration getElapsedTime(const Duration& current) const
    {
        const auto delta = current - realTime;
        const double deltaD = double(delta.count());
        const double elapsedTime = deltaD * m_time_factor + .5;
        const auto result = u64(elapsedTime);
        return Duration(this->time.count() + result);
    }

public:
    constexpr CTimer() noexcept : m_time_factor(1.f), realTime(0), time(0) {}

    void Start() noexcept
    {
        if (paused)
            return;

        realTime = std::chrono::nanoseconds(0);
        time = std::chrono::nanoseconds(0);
        inherited::Start();
    }

    float time_factor() const noexcept { return m_time_factor; }
    void time_factor(const float time_factor) noexcept
    {
        const Duration current = inherited::getElapsedTime();
        time = getElapsedTime(current);
        realTime = current;
        m_time_factor = time_factor;
    }

    Duration getElapsedTime() const override
    {
        return getElapsedTime(inherited::getElapsedTime());
    }
};

class CTimer_paused_ex : public CTimer
{
    Time save_clock;

public:
    CTimer_paused_ex() noexcept : save_clock() {}
    virtual ~CTimer_paused_ex() = default;
    bool Paused() const noexcept { return paused; }
    void Pause(const bool b) noexcept
    {
        if (paused == b)
            return;

        const auto current = Now();
        if (b)
        {
            save_clock = current;
            pauseDuration = CTimerBase::getElapsedTime();
        }
        else
        {
            pauseAccum += current - save_clock;
        }
        paused = b;
    }
};

class CTimer_paused final : public CTimer_paused_ex
{
public:
    CTimer_paused() { g_pauseMngr().Register(*this); }
    ~CTimer_paused() override { g_pauseMngr().UnRegister(*this); }
};

extern bool g_bEnableStatGather;
class CStatTimer
{
    using Duration = CTimerBase::Duration;

public:
    CTimer T;
    Duration accum;
    float result;
    u32 count;

    CStatTimer() : T(), accum(), result(.0f), count(0) {}
    void FrameStart();
    void FrameEnd();

    ICF void Begin()
    {
        if (!g_bEnableStatGather)
            return;
        count++;
        T.Start();
    }

    ICF void End()
    {
        if (!g_bEnableStatGather)
            return;
        accum += T.getElapsedTime();
    }

    // One more interval, from any thread.
    void Append(Lock& lock, const Duration interval)
    {
        ScopeLock scope(&lock);
        accum += interval;
        ++count;
    }

    Duration getElapsedTime() const { return accum; }

    u64 GetElapsed_ns() const
    {
        using namespace std::chrono;
        return duration_cast<nanoseconds>(getElapsedTime()).count();
    }

    u64 GetElapsed_ms() const
    {
        using namespace std::chrono;
        return duration_cast<milliseconds>(getElapsedTime()).count();
    }

    float GetElapsed_sec() const
    {
        using namespace std::chrono;
        return duration_cast<duration<float>>(getElapsedTime()).count();
    }
};

class ScopeStatTimer : Noncopyable
{
    CStatTimer& timer;
    Lock& lock;
    const bool measured;
    CTimerBase::Clock::time_point start;

public:
    ScopeStatTimer(CStatTimer& timer, Lock& lock) : timer(timer), lock(lock), measured(g_bEnableStatGather)
    {
        if (measured) [[unlikely]]
            start = CTimerBase::Clock::now();
    }

    ~ScopeStatTimer()
    {
        if (measured) [[unlikely]]
            timer.Append(lock, CTimerBase::Clock::now() - start);
    }
};
