// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Fault.h"

#include "ThreadState.h"
#include "xrCore/Platform/Thread.h"

#include <cerrno>
#include <chrono>
#include <csetjmp>
#include <memory>
#include <mutex>
#include <new>

#include <sys/syscall.h>
#include <unistd.h>

namespace Platform
{
namespace
{
constexpr int kFaults[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP};

FaultHandlers s_handlers;
// Where the thread goes on when the code it runs guarded fails.
thread_local sigjmp_buf* s_way_out;

// The handlers run on a stack of their own: the thread's may be what ran out.
constexpr size_t kReportStack = 256 * 1024;
thread_local std::unique_ptr<u8[]> s_report_stack;

void listen(const int signal, void (*const handler)(int, siginfo_t*, void*), void (*const simple)(int), const int flags)
{
    struct sigaction action{};
    if (handler)
        action.sa_sigaction = handler;
    else
        action.sa_handler = simple;
    action.sa_flags = flags | (handler ? SA_SIGINFO : 0);
    sigaction(signal, &action, nullptr);
}

// The thread whose failure is told of. There is one: another that fails meanwhile waits for the end of the program.
std::atomic<u32> s_failed;

// When the handler returns, the instruction fails again and the system ends the program as it would have. A trap is the one that
// has been executed: its signal is sent once more.
void faulted(const int signal, siginfo_t* const info, void* const registers)
{
    if (s_way_out)
        siglongjmp(*s_way_out, signal);
    u32 failed = 0;
    const bool first = s_failed.compare_exchange_strong(failed, thread_id());
    while (!first && failed != thread_id())
        pause();
    listen(signal, nullptr, SIG_DFL, 0);
    if (!first) // the telling of its failure has failed
        return;
    static Fault fault;
    fault.info = *info;
    describe_thread(fault.thread, registers);
    if (s_handlers.fault)
        s_handlers.fault(fault);
    if (signal == SIGTRAP)
        raise(signal);
}

void aborted(int)
{
    if (s_handlers.failure)
        s_handlers.failure("application is aborting", nullptr, __FUNCTION__, __FILE__, __LINE__);
}

void out_of_memory()
{
    if (!s_handlers.out_of_memory)
        throw std::bad_alloc();
    s_handlers.out_of_memory(0);
}

// The thread that is looked at describes itself in the handler of a signal of its own.
struct Look
{
    u32 thread;
    ThreadState state;
    std::atomic<u32> done;
};
std::atomic<Look*> s_look;

void looked_at(int, siginfo_t*, void* const registers)
{
    const int error = errno;
    // (A signal may come after its asker has given up, and find the next one's question.)
    Look* look = s_look;
    if (look && look->thread == thread_id() && s_look.compare_exchange_strong(look, nullptr))
    {
        describe_thread(look->state, registers);
        look->done = 1;
        wake_all(look->done);
    }
    errno = error;
}
} // namespace

Cause cause_of(const Fault& fault) noexcept
{
    return {static_cast<u32>(fault.info.si_signo), fault.info.si_signo == SIGTRAP};
}

void set_fault_handlers(const FaultHandlers* handlers)
{
    s_handlers = handlers ? *handlers : FaultHandlers{};
    // The first walk of a stack loads a library, which a handler must not.
    void* frame;
    backtrace(&frame, 1);
    for (const int signal : kFaults)
        listen(signal, handlers ? faulted : nullptr, SIG_DFL, SA_ONSTACK);
    listen(SIGABRT, nullptr, handlers ? aborted : SIG_DFL, SA_ONSTACK | SA_RESETHAND);
    std::set_new_handler(handlers ? out_of_memory : nullptr);
}

void prepare_thread()
{
    s_report_stack = std::make_unique<u8[]>(kReportStack);
    const stack_t stack{s_report_stack.get(), 0, kReportStack};
    sigaltstack(&stack, nullptr);
}

void leave_thread()
{
    const stack_t none{nullptr, SS_DISABLE, 0};
    sigaltstack(&none, nullptr);
    s_report_stack.reset();
}

u32 run_guarded(void (*const work)(void*), void* const context)
{
    for (const int signal : kFaults)
        listen(signal, faulted, nullptr, SA_ONSTACK);
    sigjmp_buf here;
    sigjmp_buf* const outer = s_way_out;
    const int fault = sigsetjmp(here, true);
    if (!fault)
    {
        s_way_out = &here;
        work(context);
    }
    s_way_out = outer;
    return static_cast<u32>(fault);
}

bool look_at_thread(const u32 id, void (*look)(const ThreadState&, u64, void*), void* context)
{
    if (id == thread_id())
        return false;
    static std::mutex one_at_a_time;
    static Look looked;
    std::lock_guard lock(one_at_a_time);
    const int signal = SIGRTMIN + 1;
    listen(signal, looked_at, nullptr, SA_ONSTACK | SA_RESTART);
    looked.thread = id;
    looked.done = 0;
    s_look = &looked;
    if (syscall(SYS_tgkill, getpid(), id, signal))
    {
        s_look = nullptr;
        return false;
    }
    // A thread that lets no signal in for a second is taken for one that cannot be looked at.
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (!looked.done && std::chrono::steady_clock::now() < until)
        wait(looked.done, 0, 100);
    if (!looked.done && s_look.exchange(nullptr))
        return false;
    while (!looked.done)
        wait(looked.done, 0);
    look(looked.state, instruction_of(looked.state), context);
    return true;
}
} // namespace Platform
