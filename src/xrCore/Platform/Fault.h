// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <type_traits>

// A failure the program did not see coming: of the processor, of the runtime library, of the language.
namespace Platform
{
// In the system's own form, for the reports.
struct Fault;       // what failed, with the state of its thread
struct ThreadState; // the registers of a thread

struct Cause
{
    u32 code{};   // the system's number of it
    bool asked{}; // the program stopped itself (DEBUG_BREAK), and has said why before
};
[[nodiscard]] Cause cause_of(const Fault& fault) noexcept;

struct FaultHandlers
{
    // A fault nobody caught, on the thread that made it. The program ends when it returns.
    void (*fault)(Fault& fault);
    // A failure the runtime library tells of: a broken precondition, an abort, a pure virtual call.
    void (*failure)(pcstr reason, pcstr expression, pcstr function, pcstr file, int line);
    // The memory is out. When it returns, the memory is asked for once more.
    void (*out_of_memory)(size_t bytes);
};

// For the whole program. Null takes them away.
void set_fault_handlers(const FaultHandlers* handlers);

// What a thread does before its first work, so that its failures come to the handlers: it keeps a part of its stack for the
// report of an overflow.
void prepare_thread();
// Takes back what prepare_thread did.
void leave_thread();

// Runs foreign code that may fail. A fault of the processor ends it where it is, and the system's number of it comes back;
// zero without one. What the code held at that moment stays held, and an object of its own is not destroyed.
[[nodiscard]] u32 run_guarded(void (*work)(void* context), void* context);
template <typename Work>
[[nodiscard]] u32 run_guarded(Work&& work)
{
    return run_guarded([](void* context) { (*static_cast<std::remove_reference_t<Work>*>(context))(); }, &work);
}

// Shows what another thread is at: it stands still while its registers are copied, `look` is called when it runs again.
// False when it cannot be looked at.
bool look_at_thread(u32 id, void (*look)(const ThreadState& state, u64 instruction, void* context), void* context);
} // namespace Platform
