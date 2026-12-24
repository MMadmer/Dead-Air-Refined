// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xr_types.h"

#include <bit>

// PCG32: 64 bits of state, 32 of every number, and a sequence of its own for every stream.
class Pcg32
{
    u64 m_state{};
    u64 m_increment{};

public:
    constexpr Pcg32() noexcept = default;
    constexpr explicit Pcg32(const u64 seed, const u64 stream = 0) noexcept { this->seed(seed, stream); }

    constexpr void seed(const u64 seed, const u64 stream = 0) noexcept
    {
        m_state = 0;
        m_increment = stream << 1 | 1;
        next();
        m_state += seed;
        next();
    }
    constexpr bool seeded() const noexcept { return m_increment; }

    constexpr u32 next() noexcept
    {
        const u64 state = m_state;
        m_state = state * 6364136223846793005ull + m_increment;
        return std::rotr(static_cast<u32>((state >> 18 ^ state) >> 27), static_cast<int>(state >> 59));
    }

    // [0, range), each as likely as any other: the few numbers that would favour some of them are drawn again.
    constexpr u32 below(const u32 range) noexcept
    {
        u64 product = static_cast<u64>(next()) * range;
        if (static_cast<u32>(product) < range) [[unlikely]]
        {
            const u32 threshold = (0u - range) % range;
            while (static_cast<u32>(product) < threshold)
                product = static_cast<u64>(next()) * range;
        }
        return static_cast<u32>(product >> 32);
    }

    // [0, 1) in steps of 2^-24
    constexpr float unit() noexcept { return static_cast<float>(next() >> 8) * 0x1p-24f; }
};

// A stream for each thread, all grown from one seed of the process.
class ThreadPcg32
{
    static constinit thread_local Pcg32 s_stream;

    static void begin() noexcept;
    static Pcg32& stream() noexcept
    {
        if (!s_stream.seeded()) [[unlikely]]
            begin();
        return s_stream;
    }

public:
    // Once, by the main thread, before there are others: its stream is number zero.
    static void start(u64 seed) noexcept;

    // The calling thread draws from here on what this seed gives.
    static void seed(u64 seed) noexcept { s_stream.seed(seed); }

    static u32 next() noexcept { return stream().next(); }
    static u32 below(const u32 range) noexcept { return stream().below(range); }
    static float unit() noexcept { return stream().unit(); }
};

// The numbers of the C library's rand(). What is grown from a seed on purpose - grass, the sway of a shot, the order of
// weathers, tables of noise - has to grow the same for ever.
class RandLcg
{
    u32 m_state{1};

public:
    constexpr RandLcg() noexcept = default;
    constexpr explicit RandLcg(const s32 seed) noexcept : m_state(static_cast<u32>(seed)) {}

    constexpr void seed(const s32 seed) noexcept { m_state = static_cast<u32>(seed); }
    constexpr s32 next() noexcept
    {
        m_state = m_state * 214013u + 2531011u;
        return static_cast<s32>(m_state >> 16 & 0x7fff);
    }
    constexpr u32 below(const u32 range) noexcept { return static_cast<u32>(next()) % range; }
    constexpr float unit() noexcept { return static_cast<float>(next()) / 32767.f; }
};

// A range that is empty or turned round gives its start: ranges come from configs.
template <class Engine>
class RandomNumbers : public Engine
{
public:
    using Engine::Engine;

    s32 randI(const s32 max) noexcept { return max > 0 ? static_cast<s32>(this->below(static_cast<u32>(max))) : 0; }
    s32 randI(const s32 min, const s32 max) noexcept { return min + randI(max - min); }
    // One of a list that is not empty.
    template <typename List>
    [[nodiscard]] auto& pick(List& list) noexcept { return list[static_cast<size_t>(randI(static_cast<s32>(list.size())))]; }
    s32 randIs(const s32 range) noexcept { return randI(-range, range); }
    s32 randIs(const s32 range, const s32 offset) noexcept { return offset + randIs(range); }

    float randF() noexcept { return this->unit(); }
    float randF(const float max) noexcept { return randF() * max; }
    float randF(const float min, const float max) noexcept { return min + randF(max - min); }
    float randFs(const float range) noexcept { return randF(-range, range); }
    float randFs(const float range, const float offset) noexcept { return offset + randFs(range); }
};

using RandomStream = RandomNumbers<Pcg32>;
using ThreadRandom = RandomNumbers<ThreadPcg32>;
using LegacyRandom = RandomNumbers<RandLcg>;

inline ThreadRandom Random;
