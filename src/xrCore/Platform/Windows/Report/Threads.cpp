// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"

#include "xrCore/Platform/System.h"

#include <dbghelp.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <span>
#include <utility>

namespace Report
{
namespace
{
constexpr size_t MOST_FRAMES = 96;
// Of every thread of a frozen game.
constexpr size_t MOST_FRAMES_EACH = 48;
constexpr size_t MOST_STACK = 256 * 1024;

struct Thread
{
    u32 id{};
    xr_string name;
    CONTEXT registers{};
    // A copy of the stack from its top on: the thread goes on while it is read. Without one the thread stands still.
    u64 stack_at{};
    std::vector<std::byte> stack;
};

// Appends formatted text, of any length.
void add(xr_string& text, const pcstr format, ...)
{
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    const int length = std::vsnprintf(nullptr, 0, format, args);
    va_end(args);
    if (length > 0)
    {
        const size_t at = text.size();
        text.resize(at + length + 1);
        std::vsnprintf(text.data() + at, length + 1, format, again);
        text.pop_back();
    }
    va_end(again);
}

// The system's reader of stacks and of symbols, at another process.
class Debugger
{
public:
    explicit Debugger(const HANDLE process) : m_process(process)
    {
        const HMODULE library = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto take = [library]<typename T>(T& function, const pcstr name)
        {
            function = library ? reinterpret_cast<T>(GetProcAddress(library, name)) : nullptr;
            return function != nullptr;
        };
        const bool whole = take(m_initialize, "SymInitializeW") & take(m_clean_up, "SymCleanup") &
            take(m_options, "SymSetOptions") & take(m_step, "StackWalk64") & take(m_function_table, "SymFunctionTableAccess64") &
            take(m_module_base, "SymGetModuleBase64") & take(m_symbol, "SymFromAddr") & take(m_line, "SymGetLineFromAddr64");
        if (!whole)
            return;
        m_options(SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_FAIL_CRITICAL_ERRORS);
        m_open = m_initialize(process, nullptr, TRUE);
    }
    ~Debugger()
    {
        if (m_open)
            m_clean_up(m_process);
    }
    Debugger(const Debugger&) = delete;
    Debugger& operator=(const Debugger&) = delete;

    explicit operator bool() const { return m_open; }

    bool step(const u32 thread, STACKFRAME64& frame, CONTEXT& registers, const PREAD_PROCESS_MEMORY_ROUTINE64 read) const
    {
        return m_step(IMAGE_FILE_MACHINE_AMD64, m_process, reinterpret_cast<HANDLE>(static_cast<u64>(thread)), &frame, &registers,
            read, m_function_table, m_module_base, nullptr);
    }

    // The function's name, empty without one.
    xr_string function(const u64 address, u64& offset) const
    {
        constexpr ULONG longest = 512;
        alignas(SYMBOL_INFO) std::byte place[sizeof(SYMBOL_INFO) + longest]{};
        auto& symbol = *reinterpret_cast<SYMBOL_INFO*>(place);
        symbol.SizeOfStruct = sizeof(symbol);
        symbol.MaxNameLen = longest;
        DWORD64 past = 0;
        if (!m_symbol(m_process, address, &past, &symbol))
            return {};
        offset = past;
        return symbol.Name;
    }

    bool line(const u64 address, IMAGEHLP_LINE64& line, DWORD& offset) const
    {
        line = {sizeof(line)};
        return m_line(m_process, address, &offset, &line);
    }

private:
    HANDLE m_process;
    bool m_open{};
    decltype(&SymInitializeW) m_initialize{};
    decltype(&SymCleanup) m_clean_up{};
    decltype(&SymSetOptions) m_options{};
    decltype(&StackWalk64) m_step{};
    decltype(&SymFunctionTableAccess64) m_function_table{};
    decltype(&SymGetModuleBase64) m_module_base{};
    decltype(&SymFromAddr) m_symbol{};
    decltype(&SymGetLineFromAddr64) m_line{};
};

// Whose stack is read: the system's reader passes nothing of its caller's on.
const Thread* s_read{};

BOOL CALLBACK read_memory(const HANDLE process, const DWORD64 at, const PVOID to, const DWORD size, const LPDWORD read)
{
    if (s_read && at >= s_read->stack_at && at - s_read->stack_at < s_read->stack.size())
    {
        const size_t from = static_cast<size_t>(at - s_read->stack_at);
        *read = static_cast<DWORD>(std::min<size_t>(size, s_read->stack.size() - from));
        std::memcpy(to, s_read->stack.data() + from, *read);
        return *read == size;
    }
    SIZE_T done = 0;
    ReadProcessMemory(process, reinterpret_cast<const void*>(at), to, size, &done);
    *read = static_cast<DWORD>(done);
    return done == size;
}

// A call stands before the place it returns to.
bool returns_to(const HANDLE game, const Modules& modules, const u64 address)
{
    std::array<u8, 7> before;
    DWORD read = 0;
    if (!module_at(modules, address) || !read_memory(game, address - before.size(), before.data(), sizeof(before), &read))
        return false;
    constexpr size_t end = before.size();
    if (before[end - 5] == 0xE8)
        return true;
    for (const size_t length : {2, 3, 4, 6, 7})
        if (before[end - length] == 0xFF && (before[end - length + 1] & 0x38) == 0x10)
            return true;
    return false;
}

// Code of no module says nothing here of how its stack is unwound: a call into nowhere, the scripts' machine code. Its
// caller is the first address above that a call returns to.
bool step_to_caller(const HANDLE game, const Modules& modules, const u64 stack, CONTEXT& registers)
{
    std::array<u64, 512> values;
    for (u64 at = stack & ~7ull; at < stack + MOST_STACK; at += sizeof(values))
    {
        DWORD read = 0;
        const bool whole = read_memory(game, at, values.data(), sizeof(values), &read);
        for (size_t i = 0; i < read / sizeof(u64); ++i)
            if (returns_to(game, modules, values[i]))
            {
                registers.Rip = values[i];
                registers.Rsp = at + (i + 1) * sizeof(u64);
                return true;
            }
        if (!whole)
            break;
    }
    return false;
}

std::vector<u64> walk(const Debugger& debugger, const HANDLE game, const Modules& modules, const Thread& thread, const size_t most)
{
    const auto first_frame = [](const CONTEXT& registers)
    {
        STACKFRAME64 frame{};
        frame.AddrPC = {registers.Rip, 0, AddrModeFlat};
        frame.AddrStack = {registers.Rsp, 0, AddrModeFlat};
        frame.AddrFrame = {registers.Rbp, 0, AddrModeFlat};
        return frame;
    };

    s_read = &thread;
    std::vector<u64> addresses;
    CONTEXT registers = thread.registers;
    STACKFRAME64 frame = first_frame(registers);
    for (u64 at = registers.Rip; addresses.size() < most;)
    {
        if (!module_at(modules, at))
        {
            addresses.push_back(at);
            if (!step_to_caller(game, modules, frame.AddrStack.Offset, registers))
                break;
            frame = first_frame(registers);
        }
        if (!debugger.step(thread.id, frame, registers, read_memory) || !frame.AddrPC.Offset)
            break;
        at = frame.AddrPC.Offset;
        if (module_at(modules, at))
            addresses.push_back(at);
    }
    s_read = nullptr;
    return addresses;
}

void tell(const Debugger& debugger, const Modules& modules, const std::span<const u64> addresses, xr_string& text)
{
    for (const u64 address : addresses)
    {
        if (const Module* module = module_at(modules, address))
            text += ansi_of(module->path);
        add(text, " at %p", reinterpret_cast<const void*>(address));

        u64 offset = 0;
        if (const xr_string name = debugger.function(address, offset); !name.empty())
        {
            add(text, " %s()", name.c_str());
            if (offset)
                add(text, " + %llu byte(s)", offset);
        }

        IMAGEHLP_LINE64 line;
        DWORD line_offset = 0;
        if (debugger.line(address, line, line_offset))
        {
            add(text, " in %s line %u", line.FileName, line.LineNumber);
            if (line_offset)
                add(text, " + %u byte(s)", line_offset);
        }
        text += '\n';
    }
}

std::vector<Frame> frames_of(const Modules& modules, const std::span<const u64> addresses)
{
    std::vector<Frame> frames;
    for (const u64 address : addresses)
        if (const Module* module = module_at(modules, address))
            frames.push_back({module, address - module->base});
    return frames;
}

// The thread stands still while this looks at it.
bool copy_thread(const HANDLE game, const HANDLE handle, Thread& thread)
{
    thread.registers.ContextFlags = CONTEXT_FULL;
    if (!GetThreadContext(handle, &thread.registers))
        return false;

    MEMORY_BASIC_INFORMATION region{};
    const u64 top = thread.registers.Rsp;
    if (!VirtualQueryEx(game, reinterpret_cast<const void*>(top), &region, sizeof(region)) || region.State != MEM_COMMIT)
        return true;
    const u64 end = reinterpret_cast<u64>(region.BaseAddress) + region.RegionSize;
    thread.stack.resize(static_cast<size_t>(std::min<u64>(end - top, MOST_STACK)));
    SIZE_T read = 0;
    ReadProcessMemory(game, reinterpret_cast<const void*>(top), thread.stack.data(), thread.stack.size(), &read);
    thread.stack_at = top;
    thread.stack.resize(read);
    return true;
}

struct Wait
{
    u32 thread;
    u32 owner;
};

std::vector<Wait> copy_waits(const HANDLE game, const LockWait* const table)
{
    std::vector<Wait> waits;
    LockWait copy[LOCK_WAITS]{};
    if (!table || !ReadProcessMemory(game, table, copy, sizeof(copy), nullptr))
        return waits;
    for (const LockWait& wait : copy)
    {
        const u32 thread = wait.thread.load(std::memory_order_relaxed);
        const void* const at = wait.owner.load(std::memory_order_relaxed);
        u32 owner = 0;
        if (thread && at && ReadProcessMemory(game, at, &owner, sizeof(owner), nullptr) && owner && owner != thread)
            waits.push_back({thread, owner});
    }
    return waits;
}

// The threads as they are at one moment, `first` before the others: every one of the game but the one that asks, or that
// one alone.
std::vector<Thread> copy_threads(const HANDLE game, const Question& question, std::vector<Wait>& waits)
{
    struct Open
    {
        u32 id;
        HANDLE handle;
    };
    std::vector<Open> open;
    constexpr DWORD access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION;
    const auto add_thread = [&open](const u32 id)
    {
        if (const HANDLE handle = OpenThread(access, FALSE, id))
            open.push_back({id, handle});
    };

    add_thread(question.thread);
    if (question.kind == Kind::Hang)
    {
        const DWORD process = GetProcessId(game);
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 entry{sizeof(entry)};
        for (BOOL found = all != INVALID_HANDLE_VALUE && Thread32First(all, &entry); found; found = Thread32Next(all, &entry))
            if (entry.th32OwnerProcessID == process && entry.th32ThreadID != question.thread && entry.th32ThreadID != question.asker)
                add_thread(entry.th32ThreadID);
        if (all != INVALID_HANDLE_VALUE)
            CloseHandle(all);
    }

    std::vector<Thread> threads;
    threads.reserve(open.size());
    for (Open& thread : open)
        if (SuspendThread(thread.handle) == static_cast<DWORD>(-1))
        {
            CloseHandle(thread.handle);
            thread.handle = nullptr;
        }
    for (const Open& thread : open)
    {
        if (!thread.handle)
            continue;
        Thread copy;
        copy.id = thread.id;
        if (copy_thread(game, thread.handle, copy))
            threads.push_back(std::move(copy));
    }
    if (question.kind == Kind::Hang)
        waits = copy_waits(game, question.lock_waits);
    for (const Open& thread : open)
        if (thread.handle)
            ResumeThread(thread.handle);

    for (const Open& thread : open)
    {
        if (!thread.handle)
            continue;
        const auto copy = std::ranges::find(threads, thread.id, &Thread::id);
        if (wchar_t* name = nullptr; copy != threads.end() && SUCCEEDED(GetThreadDescription(thread.handle, &name)))
        {
            copy->name = ansi_of(name);
            LocalFree(name);
        }
        CloseHandle(thread.handle);
    }
    return threads;
}

xr_string called(const Thread& thread)
{
    xr_string text;
    add(text, "%u", thread.id);
    if (!thread.name.empty())
        add(text, " \"%s\"", thread.name.c_str());
    return text;
}

// What a thread does, from the function it is in.
pcstr doing(const Debugger& debugger, const Modules& modules, const std::span<const u64> addresses)
{
    constexpr std::pair<std::string_view, pcstr> waits[]{
        {"WaitForAlertByThreadId", "waits for a lock or a signal"},
        {"WaitForKeyedEvent", "waits for a lock or a signal"},
        {"WaitForSingleObject", "waits for an event, a thread or a fence"},
        {"WaitForMultipleObjects", "waits for one of several events"},
        {"WaitForWorkViaWorkerFactory", "waits for work"},
        {"RemoveIoCompletion", "waits for work"},
        {"DelayExecution", "sleeps"},
        {"UserMsgWaitForMultipleObjectsEx", "waits for a message"},
        {"UserGetMessage", "waits for a message"},
        {"ReadFile", "reads a file"},
        {"WriteFile", "writes a file"},
        {"DeviceIoControlFile", "waits for a driver"},
    };
    const Module* const module = addresses.empty() ? nullptr : module_at(modules, addresses.front());
    if (!module)
        return "runs code of no module";
    if (xr_stricmp(module->name.c_str(), "ntdll.dll") != 0 && xr_stricmp(module->name.c_str(), "win32u.dll") != 0)
        return "runs";
    u64 offset = 0;
    const xr_string function = debugger.function(addresses.front(), offset);
    for (const auto& [name, words] : waits)
        if (std::string_view(function).ends_with(name))
            return words;
    return "is in a call of the system";
}

// Threads that stand at the same places are told of once.
struct Group
{
    std::vector<const Thread*> threads;
    std::vector<u64> addresses;
};

void tell_of_freeze(const Debugger& debugger, const Modules& modules, const u32 main, const std::vector<Thread>& threads,
    const std::vector<Wait>& waits, const std::vector<Group>& groups, xr_string& text)
{
    for (const Group& group : groups)
    {
        text += "! [watchdog] ";
        const Thread& one = *group.threads.front();
        text += one.id == main ? "the main thread " : group.threads.size() > 1 ? "threads " : "thread ";
        for (const Thread* thread : group.threads)
        {
            if (thread != &one)
                text += ", ";
            text += called(*thread);
        }

        const auto wait = std::ranges::find(waits, one.id, &Wait::thread);
        if (wait == waits.end())
            add(text, " %s:\n", doing(debugger, modules, group.addresses));
        else
        {
            const auto owner = std::ranges::find(threads, wait->owner, &Thread::id);
            text += " waits for a lock of thread ";
            if (owner != threads.end())
                text += called(*owner);
            else
                add(text, "%u", wait->owner);
            text += ":\n";
        }
        tell(debugger, modules, group.addresses, text);
    }
}
} // namespace

Stacks look_at_stacks(const HANDLE game, const Modules& modules, const Question& question)
{
    Stacks result;
    std::vector<Wait> waits;
    std::vector<Thread> threads;
    if (question.kind == Kind::Crash)
    {
        Thread& failed = threads.emplace_back();
        failed.id = question.thread;
        failed.registers = question.registers;
    }
    else
        threads = copy_threads(game, question, waits);
    if (question.kind == Kind::Hang)
        add(result.told, "! [watchdog] no frame for %llu s: the game has stopped (every thread's stack below, a hang report is written)\n",
            question.silent_ms / 1000);

    const Debugger debugger(game);
    if (!debugger || threads.empty())
        return result;

    const std::vector<u64> first = walk(debugger, game, modules, threads.front(), MOST_FRAMES);
    if (threads.front().id == question.thread)
        result.frames = frames_of(modules, first);
    if (question.kind == Kind::Crash && question.tell_stack)
    {
        result.told = "stack trace:\n\n";
        tell(debugger, modules, first, result.told);
        if (question.last_error)
            add(result.told, "\n[error][%8d]: %s\n", question.last_error, Platform::error_text(question.last_error).c_str());
    }
    else if (question.kind == Kind::Hang)
    {
        std::vector<Group> groups(1);
        groups.front().threads.push_back(&threads.front());
        groups.front().addresses = first;
        for (size_t i = 1; i < threads.size(); ++i)
        {
            std::vector<u64> addresses = walk(debugger, game, modules, threads[i], MOST_FRAMES_EACH);
            // (The first group is the main thread's alone; one before a lock says whose it is.)
            const bool waits_for_lock = std::ranges::find(waits, threads[i].id, &Wait::thread) != waits.end();
            const auto same = std::ranges::find(groups.begin() + 1, groups.end(), addresses, &Group::addresses);
            if (same == groups.end() || waits_for_lock)
                groups.push_back({{&threads[i]}, std::move(addresses)});
            else
                same->threads.push_back(&threads[i]);
        }
        tell_of_freeze(debugger, modules, question.thread, threads, waits, groups, result.told);
    }
    return result;
}
} // namespace Report
