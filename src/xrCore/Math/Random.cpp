// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrCore/_random.h"

#include <atomic>

constinit thread_local Pcg32 ThreadPcg32::s_stream;

namespace
{
constinit u64 s_process_seed{};
constinit std::atomic<u64> s_next_stream{1};
} // namespace

void ThreadPcg32::start(const u64 seed) noexcept
{
    s_process_seed = seed;
    s_stream.seed(seed);
}

void ThreadPcg32::begin() noexcept
{
    s_stream.seed(s_process_seed, s_next_stream.fetch_add(1, std::memory_order_relaxed));
}
