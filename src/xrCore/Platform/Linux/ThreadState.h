// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Platform/Fault.h"

#include <execinfo.h>
#include <signal.h>
#include <ucontext.h>

#include <utility>

namespace Platform
{
// The addresses are the thread's own work: nothing else walks its stack.
struct ThreadState
{
    ucontext_t registers;
    void* frames[128];
    int count;
};

struct Fault
{
    siginfo_t info;
    ThreadState thread;
};

// Of the calling thread, in the handler of a signal: what it was at when the signal came.
inline void describe_thread(ThreadState& state, const void* registers)
{
    state.registers = *static_cast<const ucontext_t*>(registers);
    state.count = backtrace(state.frames, static_cast<int>(std::size(state.frames)));
}
inline u64 instruction_of(const ThreadState& state) { return static_cast<u64>(state.registers.uc_mcontext.gregs[REG_RIP]); }

// Shows what another thread is at: it stands still while its registers are copied, `look` is called when it runs again.
bool look_at_thread(u32 id, void (*look)(const ThreadState& state, u64 instruction, void* context), void* context);
} // namespace Platform
