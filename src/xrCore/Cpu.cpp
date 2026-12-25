// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Cpu.h"

#include "Platform/Thread.h"

#include <chrono>
#include <cstring>
#include <immintrin.h>
#include <string_view>

#ifdef _MSC_VER
#include <intrin.h>
#else
#include <cpuid.h>
#endif

namespace
{
void ask(int (&leaf)[4], const int number, const int part = 0)
{
#ifdef _MSC_VER
    __cpuidex(leaf, number, part);
#else
    __cpuid_count(number, part, leaf[0], leaf[1], leaf[2], leaf[3]);
#endif
}

// The registers the system keeps over a switch of threads.
u64 saved_registers()
{
#ifdef _MSC_VER
    return _xgetbv(0);
#else
    u32 low, high;
    asm volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return u64{high} << 32 | low;
#endif
}

struct Features
{
    bool sse42{};
    bool clmul{};
    bool avx{};
    bool avx2{};
    bool avx512f{};

    Features()
    {
        enum { EAX, EBX, ECX, EDX };
        const auto bit = [](const int value, const int index) { return (value >> index & 1) != 0; };

        int leaf[4]{};
        ask(leaf, 0);
        const int last = leaf[EAX];

        ask(leaf, 1);
        const int ecx1 = leaf[ECX];
        sse42 = bit(ecx1, 20) && bit(ecx1, 23);
        clmul = bit(ecx1, 1);
        const u64 saved = bit(ecx1, 27) ? saved_registers() : 0;
        avx = bit(ecx1, 28) && (saved & 0x06) == 0x06;
        if (!avx || last < 7)
            return;

        ask(leaf, 7);
        const bool fma = bit(ecx1, 12), f16c = bit(ecx1, 29);
        avx2 = bit(leaf[EBX], 5) && bit(leaf[EBX], 3) && bit(leaf[EBX], 8) && fma && f16c;
        avx512f = bit(leaf[EBX], 16) && (saved & 0xe6) == 0xe6;
    }
};

const Features features;
} // namespace

namespace CPU
{
const bool HasSSE42 = features.sse42;
const bool HasClmul = features.clmul;
const bool HasAVX = features.avx;
const bool HasAVX2 = features.avx2;
const bool HasAVX512F = features.avx512f;

u64 QPC() noexcept
{
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

static const u64 started = QPC();

u32 GetTicks() noexcept { return static_cast<u32>((QPC() - started) * 1000 / qpc_freq); }

std::string Name()
{
    int part[4];
    ask(part, 0x80000000);
    if (static_cast<u32>(part[0]) < 0x80000004)
        return {};
    char brand[3 * sizeof(part) + 1]{};
    for (int i = 0; i < 3; ++i)
    {
        ask(part, 0x80000002 + i);
        std::memcpy(brand + i * sizeof(part), part, sizeof(part));
    }
    const std::string_view name = brand;
    const size_t first = name.find_first_not_of(' ');
    return first == name.npos ? "" : std::string(name.substr(first, name.find_last_not_of(' ') - first + 1));
}

void LogFeatures()
{
    Msg("* CPU features: SSE2%s%s%s%s", HasSSE42 ? ", SSE4.2" : "", HasAVX ? ", AVX" : "", HasAVX2 ? ", AVX2" : "", HasAVX512F ? ", AVX512F" : "");
    const Platform::Processors processors = Platform::processors();
    Msg("* CPU threads: %u, cores: %u, fast ones: %u", processors.threads, processors.cores, processors.fast_cores);
}

void InitializeThread()
{
    xrDebug::OnThreadSpawn();
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
}
} // namespace CPU
