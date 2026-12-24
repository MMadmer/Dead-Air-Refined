// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <span>
#include <string>

// Where the threads of this program are, looked at from outside many times a second, and the names of those places: what a
// sampling profiler counts. There is one such look at a time.
namespace Platform
{
struct StackSample
{
    static constexpr u32 kFrames = 20;

    u16 depth;  // of `frames`, one at least
    u16 thread; // its place in StackSamples::threads
    u64 frames[kFrames]; // addresses of the code, the innermost first
};

struct SampledThread
{
    u32 id;
    char name[48]; // "": it has none
};

struct StackSamples
{
    std::span<const StackSample> samples;
    std::span<const SampledThread> threads; // one that has ended keeps its place
    bool every_thread{};
    u32 rounds{};  // how many times the threads were looked at
    u64 refused{}; // how often the system did not let a thread be looked at
};

// Looks at the calling thread, or at every thread of the program but its own, `hertz` times a second: 1000 at most, and 250
// for every thread. Forgets what the last look found. It ends by itself when 120000 samples are taken. False: it runs
// already, or the system does not allow it.
bool start_sampling(u32 hertz, bool every_thread);
void stop_sampling();
// Started and not stopped yet.
[[nodiscard]] bool sampling() noexcept;
// What was found so far. It stays until the next start.
[[nodiscard]] StackSamples stack_samples() noexcept;

struct CodePlace
{
    std::string module;   // without its folder and extension
    std::string function; // both are empty where nobody knows
};
struct SourceLine
{
    std::string file; // without its folder
    u32 line{};       // 0: nobody knows
};

// Says what stands at an address of the program's code. Slow, the first time above all: for a report. Other threads that
// want the names of a stack wait while an object of this lives.
class CodeNames
{
public:
    CodeNames();
    ~CodeNames();
    CodeNames(const CodeNames&) = delete;
    CodeNames& operator=(const CodeNames&) = delete;

    [[nodiscard]] CodePlace place(u64 address) const;
    [[nodiscard]] SourceLine line(u64 address) const;
};

// A thread whose innermost frame is there does no work: it sleeps in the system until something happens.
[[nodiscard]] bool is_wait(const CodePlace& innermost);
} // namespace Platform
