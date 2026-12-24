// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Fault.h"

#include "ThreadState.h"

#include <new.h>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <iterator>
#include <utility>

namespace Platform
{
namespace
{
FaultHandlers s_handlers;
LPTOP_LEVEL_EXCEPTION_FILTER s_previous_filter;
void* s_heap_handler;

LONG WINAPI unhandled(EXCEPTION_POINTERS* exception)
{
    s_handlers.fault(reinterpret_cast<Fault&>(*exception));
    return EXCEPTION_EXECUTE_HANDLER;
}

// The system's heap that finds itself broken ends the process: only a handler before all the others hears of it.
LONG WINAPI broken_heap(EXCEPTION_POINTERS* exception)
{
    constexpr DWORD heap_corruption = 0xC0000374;
    static std::atomic_flag told;
    if (exception->ExceptionRecord->ExceptionCode == heap_corruption && !told.test_and_set())
        s_handlers.fault(reinterpret_cast<Fault&>(*exception));
    return EXCEPTION_CONTINUE_SEARCH;
}

template <int Signal>
void told_by_signal(int)
{
    constexpr pcstr reason = Signal == SIGILL ? "illegal instruction" :
        Signal == SIGFPE                      ? "floating point error" :
        Signal == SIGSEGV                     ? "segmentation fault" :
        Signal == SIGTERM                     ? "termination with exit code 3" :
                                                "application is aborting";
    if (s_handlers.failure)
        s_handlers.failure(reason, nullptr, __FUNCTION__, __FILE__, __LINE__);
}

void invalid_parameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file, const unsigned line, uintptr_t)
{
    if (!s_handlers.failure)
        return;
    char texts[3][1024]{};
    const wchar_t* const wide[] = {expression, function, file};
    for (size_t i = 0; i < std::size(wide); ++i)
        if (wide[i])
            WideCharToMultiByte(CP_ACP, 0, wide[i], -1, texts[i], static_cast<int>(std::size(texts[i]) - 1), nullptr, nullptr);
    s_handlers.failure("invalid parameter", texts[0], function ? texts[1] : __FUNCTION__, file ? texts[2] : __FILE__,
        file ? static_cast<int>(line) : __LINE__);
}

int out_of_memory(const size_t bytes)
{
    if (s_handlers.out_of_memory)
        s_handlers.out_of_memory(bytes);
    return 1;
}

void pure_call()
{
    if (s_handlers.failure)
        s_handlers.failure("pure virtual function call", nullptr, __FUNCTION__, __FILE__, __LINE__);
}

[[noreturn]] void terminated()
{
    RaiseException(EXCEPTION_NONCONTINUABLE_EXCEPTION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    TerminateProcess(GetCurrentProcess(), EXCEPTION_NONCONTINUABLE_EXCEPTION);
    std::abort();
}
} // namespace

Cause cause_of(const Fault& fault) noexcept
{
    const DWORD code = exception_of(fault).ExceptionRecord->ExceptionCode;
    return {code, code == EXCEPTION_BREAKPOINT};
}

void set_fault_handlers(const FaultHandlers* handlers)
{
    if (handlers)
    {
        s_handlers = *handlers;
        // The system asks nobody: a disk that is not there and a library that lacks one are answers like any other.
        SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
        s_previous_filter = SetUnhandledExceptionFilter(unhandled);
        if (!s_heap_handler)
            s_heap_handler = AddVectoredExceptionHandler(TRUE, broken_heap);
    }
    else
    {
        if (s_heap_handler)
            RemoveVectoredExceptionHandler(std::exchange(s_heap_handler, nullptr));
        SetUnhandledExceptionFilter(s_previous_filter);
        s_previous_filter = nullptr;
        s_handlers = {};
    }
}

void prepare_thread()
{
    // What a thread that ran out of its stack has left to write its report on.
    ULONG report_stack = 128 * 1024;
    SetThreadStackGuarantee(&report_stack);

#ifndef __SANITIZE_ADDRESS__
    std::signal(SIGINT, SIG_DFL);
    std::signal(SIGILL, told_by_signal<SIGILL>);
    std::signal(SIGFPE, told_by_signal<SIGFPE>);
#ifdef _DEBUG
    std::signal(SIGSEGV, told_by_signal<SIGSEGV>);
#endif
    std::signal(SIGABRT, told_by_signal<SIGABRT>);
    std::signal(SIGABRT_COMPAT, told_by_signal<SIGABRT>);
    std::signal(SIGTERM, told_by_signal<SIGTERM>);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_invalid_parameter_handler(invalid_parameter);
    _set_new_mode(1);
    _set_new_handler(out_of_memory);
    _set_purecall_handler(pure_call);
    std::set_terminate(terminated);
#endif
}

void leave_thread()
{
#ifndef __SANITIZE_ADDRESS__
    for (const int signal : {SIGINT, SIGILL, SIGFPE, SIGSEGV, SIGABRT, SIGABRT_COMPAT, SIGTERM})
        std::signal(signal, SIG_DFL);
    std::set_terminate(nullptr);
    _set_abort_behavior(0, 0);
    _set_invalid_parameter_handler(nullptr);
    _set_new_mode(1);
    _set_new_handler(nullptr);
    _set_purecall_handler(nullptr);
#endif
}

u32 run_guarded(void (*const work)(void*), void* const context)
{
    // The faults of the processor and the memory, not a breakpoint and not an exception of C++.
    const auto fault = [](const DWORD code) { return code >> 28 == 0xC ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH; };
    __try
    {
        work(context);
        return 0;
    }
    __except (fault(GetExceptionCode()))
    {
        const DWORD code = GetExceptionCode();
        if (code == EXCEPTION_STACK_OVERFLOW)
            _resetstkoflw();
        return code;
    }
}

bool look_at_thread(const u32 id, void (*look)(const ThreadState&, u64, void*), void* context)
{
    const HANDLE thread = id != GetCurrentThreadId() ? OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id) : nullptr;
    if (!thread)
        return false;
    CONTEXT registers;
    registers.ContextFlags = CONTEXT_FULL;
    bool known = false;
    // (Nothing here may wait for a lock: the thread that stands still may hold it.)
    if (SuspendThread(thread) != DWORD(-1))
    {
        known = GetThreadContext(thread, &registers) != FALSE;
        ResumeThread(thread);
    }
    CloseHandle(thread);
    if (known)
        look(state_of(registers), registers.Rip, context);
    return known;
}
} // namespace Platform
