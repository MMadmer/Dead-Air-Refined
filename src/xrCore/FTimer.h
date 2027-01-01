#pragma once

#include "Common/Noncopyable.hpp"
#include "xr_types.h"
#include "xrCommon/xr_vector.h"
#include "Cpu.h"
#include "log.h"
#include "Threading/ScopeLock.hpp"

#include <atomic>
#include <chrono>
#include <string_view>

class CTimer_paused;

// Who holds the clock of the game and its sounds still, or lets them go over whoever holds them, each under a name of his
// own. Of the clock the last one who has a word about it has the say. Of the sounds those are held that began before
// somebody took hold of them: what begins later is heard. The main thread alone changes it; anybody may ask.
class pauseMngr : Noncopyable
{
public:
    enum class Word : u8
    {
        None,
        Stop,
        Run,
    };

private:
    struct Claim
    {
        std::string_view who;
        const void* of;
        Word clock, sounds;
        u32 since; // the hold of the sounds, by their count
    };

    xr_vector<CTimer_paused*> m_timers;
    xr_vector<Claim> m_claims; // the last word is the last one
    // What the claims come to.
    std::atomic<Word> m_clock{ Word::None };
    std::atomic<u32> m_holds{}, m_held_before{};
    std::atomic<bool> m_world_held{};

    void Settle();

public:
    pauseMngr();
    // `who` is a literal, and `of` tells one of a kind from another. None takes back what he has said.
    void Say(Word word, bool clock, bool sounds, std::string_view who, const void* of = nullptr);
    // The clock goes on, whoever has stopped it, and with it the sounds he has held.
    void Resume();

    bool Paused() const { return m_clock == Word::Stop; }
    bool HoldsSounds() const { return m_held_before != 0; }
    // Somebody holds the sounds, and nobody has let the clock go on since.
    bool HoldsWorld() const { return m_world_held; }
    // A sound keeps the count it began at and asks by it.
    u32 SoundBegins() const { return m_holds; }
    bool Holds(u32 begun) const { return begun < m_held_before; }

    void Register(CTimer_paused& t);
    void UnRegister(CTimer_paused& t);
};

extern pauseMngr& g_pauseMngr();

class CTimerBase
{
public:
    using Clock = std::chrono::steady_clock;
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

