// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Cpu.h"

#include <intrin.h>
#include <thread>

namespace
{
struct Features
{
    bool sse42{};
    bool avx{};
    bool avx2{};
    bool avx512f{};

    Features()
    {
        enum { EAX, EBX, ECX, EDX };
        const auto bit = [](const int value, const int index) { return (value >> index & 1) != 0; };

        int leaf[4]{};
        __cpuid(leaf, 0);
        const int last = leaf[EAX];

        __cpuid(leaf, 1);
        const int ecx1 = leaf[ECX];
        sse42 = bit(ecx1, 20) && bit(ecx1, 23);
        // The registers count only when the system keeps them over a switch of threads.
        const u64 saved = bit(ecx1, 27) ? _xgetbv(0) : 0;
        avx = bit(ecx1, 28) && (saved & 0x06) == 0x06;
        if (!avx || last < 7)
            return;

        __cpuidex(leaf, 7, 0);
        const bool fma = bit(ecx1, 12), f16c = bit(ecx1, 29);
        avx2 = bit(leaf[EBX], 5) && bit(leaf[EBX], 3) && bit(leaf[EBX], 8) && fma && f16c;
        avx512f = bit(leaf[EBX], 16) && (saved & 0xe6) == 0xe6;
    }
};

const Features features;

u64 counter_frequency()
{
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    return frequency.QuadPart;
}
} // namespace

namespace CPU
{
const bool HasSSE42 = features.sse42;
const bool HasAVX = features.avx;
const bool HasAVX2 = features.avx2;
const bool HasAVX512F = features.avx512f;

const u64 qpc_freq = counter_frequency();

u64 QPC() noexcept
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

static const u64 started = QPC();

u32 GetTicks() noexcept { return static_cast<u32>((QPC() - started) * 1000 / qpc_freq); }

void LogFeatures()
{
    Msg("* CPU features: SSE2%s%s%s%s", HasSSE42 ? ", SSE4.2" : "", HasAVX ? ", AVX" : "", HasAVX2 ? ", AVX2" : "", HasAVX512F ? ", AVX512F" : "");
    Msg("* CPU threads: %u", std::thread::hardware_concurrency());
}

void InitializeThread()
{
    xrDebug::OnThreadSpawn();
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
}
} // namespace CPU
