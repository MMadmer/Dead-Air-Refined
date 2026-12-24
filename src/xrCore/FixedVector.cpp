// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "FixedVector.h"

void report_full_list(const size_t wanted, const size_t capacity)
{
    constexpr u32 most = 16;
    static std::atomic<u32> s_reports;
    if (s_reports.fetch_add(1, std::memory_order_relaxed) < most)
        Msg("! A list of %zu elements is asked to hold %zu: the rest is left out", capacity, wanted);
}
