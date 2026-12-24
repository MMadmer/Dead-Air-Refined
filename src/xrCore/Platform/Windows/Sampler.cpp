// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Sampler.h"

#include "xrCore/Platform/Library.h"
#include "xrCore/Platform/WatchedThread.h"
#include "xrCore/Platform/WideText.h"

#include "Symbols.h"

#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstring>

namespace Platform
{
namespace
{
// The unwinder reads the stack of the suspended thread itself, and one that was caught between two instructions of a
// prologue may lead anywhere: a walk that faults ends there, and what it has found is good. (No object with a destructor
// stands beside a __try.)
u16 walk_stack(CONTEXT& context, u64* const frames)
{
    u16 count = 0;
    __try
    {
        while (count < StackSample::kFrames && context.Rip)
        {
            frames[count++] = context.Rip;

            DWORD64 image = 0;
            const PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(context.Rip, &image, nullptr);
            if (!entry)
            {
                // A function that calls none keeps no record: its return address is where the stack ends.
                const DWORD64 caller = *reinterpret_cast<const DWORD64*>(context.Rsp);
                if (!caller)
                    break;
                context.Rip = caller;
                context.Rsp += sizeof(DWORD64);
                continue;
            }
            PVOID handler = nullptr;
            DWORD64 establisher = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, entry, &context, &handler, &establisher, nullptr);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    return count;
}

// What is asked of dbghelp.dll. It is loaded with the first question.
struct Symbols
{
    Library library{"dbghelp.dll"};
    decltype(&SymInitialize) initialize = library.find<decltype(&SymInitialize)>("SymInitialize");
    decltype(&SymGetOptions) options = library.find<decltype(&SymGetOptions)>("SymGetOptions");
    decltype(&SymSetOptions) set_options = library.find<decltype(&SymSetOptions)>("SymSetOptions");
    decltype(&SymRefreshModuleList) refresh = library.find<decltype(&SymRefreshModuleList)>("SymRefreshModuleList");
    decltype(&SymFromAddr) function = library.find<decltype(&SymFromAddr)>("SymFromAddr");
    decltype(&SymGetModuleInfo64) module = library.find<decltype(&SymGetModuleInfo64)>("SymGetModuleInfo64");
    decltype(&SymGetLineFromAddr64) line = library.find<decltype(&SymGetLineFromAddr64)>("SymGetLineFromAddr64");

    explicit operator bool() const
    {
        return initialize && options && set_options && refresh && function && module && line;
    }
};
const Symbols& symbols()
{
    static const Symbols s_symbols;
    return s_symbols;
}
} // namespace

std::vector<u32> threads_of_program()
{
    std::vector<u32> found;
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (all == INVALID_HANDLE_VALUE)
        return found;
    const DWORD process = GetCurrentProcessId();
    THREADENTRY32 entry{sizeof(entry)};
    for (BOOL more = Thread32First(all, &entry); more; more = Thread32Next(all, &entry))
        if (entry.th32OwnerProcessID == process)
            found.push_back(entry.th32ThreadID);
    CloseHandle(all);
    return found;
}

WatchedThread::WatchedThread(const u32 id)
    : m_handle(OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, id))
{
    m_id = m_handle ? id : 0;
}

WatchedThread::~WatchedThread()
{
    if (m_handle)
        CloseHandle(m_handle);
}

std::string WatchedThread::name() const
{
    wchar_t* wide = nullptr;
    if (FAILED(GetThreadDescription(m_handle, &wide)))
        return {};
    std::string name = Narrow(wide);
    LocalFree(wide);
    return name;
}

bool WatchedThread::walk(StackSample& sample) const
{
    if (SuspendThread(m_handle) == static_cast<DWORD>(-1))
        return false;
    CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    if (GetThreadContext(m_handle, &context))
        sample.depth = walk_stack(context, sample.frames);
    ResumeThread(m_handle);
    return true;
}

// A timer of the system, which counts its period in whole milliseconds.
Pace::Pace(const u32 microseconds) : m_period(microseconds), m_handle(CreateWaitableTimerW(nullptr, FALSE, nullptr))
{
    LARGE_INTEGER first;
    first.QuadPart = -static_cast<LONGLONG>(microseconds) * 10;
    if (m_handle && !SetWaitableTimer(m_handle, &first, std::max(microseconds / 1000, 1u), nullptr, nullptr, FALSE))
    {
        CloseHandle(m_handle);
        m_handle = nullptr;
    }
}

Pace::~Pace()
{
    if (m_handle)
        CloseHandle(m_handle);
}

Pace::operator bool() const { return m_handle; }

void Pace::wait() { WaitForSingleObject(m_handle, INFINITE); }

CodeNames::CodeNames()
{
    symbols_lock().Enter();
    const Symbols& ask = symbols();
    if (!ask)
        return;
    ask.set_options(ask.options() | SYMOPT_DEFERRED_LOADS | SYMOPT_UNDNAME | SYMOPT_LOAD_LINES);
    // The session stays open, so the next report finds the symbols read; one that is open already is as good.
    ask.initialize(GetCurrentProcess(), nullptr, TRUE);
    ask.refresh(GetCurrentProcess());
}

CodeNames::~CodeNames() { symbols_lock().Leave(); }

CodePlace CodeNames::place(const u64 address) const
{
    CodePlace found;
    const Symbols& ask = symbols();
    if (!ask)
        return found;
    alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
    auto& symbol = *reinterpret_cast<SYMBOL_INFO*>(buffer);
    symbol.SizeOfStruct = sizeof(symbol);
    symbol.MaxNameLen = MAX_SYM_NAME;
    DWORD64 offset = 0;
    if (ask.function(GetCurrentProcess(), address, &offset, &symbol))
        found.function = symbol.Name;
    IMAGEHLP_MODULE64 module{sizeof(module)};
    if (ask.module(GetCurrentProcess(), address, &module))
        found.module = module.ModuleName;
    return found;
}

SourceLine CodeNames::line(const u64 address) const
{
    const Symbols& ask = symbols();
    IMAGEHLP_LINE64 line{sizeof(line)};
    DWORD offset = 0;
    if (!ask || !ask.line(GetCurrentProcess(), address, &offset, &line))
        return {};
    const char* const folder = strrchr(line.FileName, '\\');
    return {folder ? folder + 1 : line.FileName, line.LineNumber};
}

bool is_wait(const CodePlace& innermost)
{
    if (innermost.module != "ntdll" && innermost.module != "win32u")
        return false;
    constexpr pcstr calls[] = {"Wait", "Delay", "RemoveIoCompletion", "GetMessage"};
    return std::ranges::any_of(calls, [&](pcstr call) { return innermost.function.contains(call); });
}
} // namespace Platform
