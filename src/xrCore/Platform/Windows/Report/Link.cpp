// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Debug/Report/Link.h"

#include "../ThreadState.h"
#include "Game.h"

#include <cstdlib>
#include <iterator>
#include <string_view>

// The memory is a mapping of the page file, the signs are two events, and each process holds the other's handle.
namespace Report
{
namespace
{
HANDLE s_mapping{};
HANDLE s_question{};
HANDLE s_answer{};
std::atomic<HANDLE> s_reporter{};
HANDLE s_game{}; // in the reporter

u64 value_of(const FILETIME& time) { return u64{time.dwHighDateTime} << 32 | time.dwLowDateTime; }

Sign wait_for(const HANDLE sign, const HANDLE process, const u32 milliseconds)
{
    const HANDLE signs[]{sign, process};
    switch (WaitForMultipleObjects(2, signs, FALSE, milliseconds))
    {
    case WAIT_OBJECT_0: return Sign::given;
    case WAIT_TIMEOUT: return Sign::late;
    default: return Sign::ended;
    }
}
} // namespace

Block* share_block()
{
    s_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Block), nullptr);
    return s_mapping ? static_cast<Block*>(MapViewOfFile(s_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Block))) : nullptr;
}

bool reporter_runs()
{
    const HANDLE reporter = s_reporter.load(std::memory_order_acquire);
    return reporter && WaitForSingleObject(reporter, 0) == WAIT_TIMEOUT;
}

bool start_reporter()
{
    if (const HANDLE ended = s_reporter.exchange(nullptr, std::memory_order_acq_rel))
        CloseHandle(ended);

    if (!s_question)
        s_question = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!s_answer)
        s_answer = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!s_mapping || !s_question || !s_answer)
        return false;
    ResetEvent(s_question);

    static wchar_t program[32768];
    const DWORD length = GetModuleFileNameW(nullptr, program, static_cast<DWORD>(std::size(program)));
    if (!length || length >= std::size(program))
        return false;

    // It inherits these and nothing else of the game's.
    const HANDLE self = GetCurrentProcess();
    const HANDLE own[]{s_mapping, s_question, s_answer, self};
    HANDLE passed[std::size(own)]{};
    bool ready = true;
    for (size_t i = 0; i < std::size(own); ++i)
        ready = DuplicateHandle(self, own[i], self, &passed[i], 0, TRUE, DUPLICATE_SAME_ACCESS) && ready;

    alignas(16) std::byte list[256];
    SIZE_T list_size = sizeof(list);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list);
    if (ready && InitializeProcThreadAttributeList(attributes, 1, 0, &list_size))
    {
        static wchar_t command[std::size(program) + 128];
        swprintf_s(command, L"\"%s\" %hs %llx %llx %llx %llx", program, REPORTER_KEY, reinterpret_cast<u64>(passed[0]),
            reinterpret_cast<u64>(passed[1]), reinterpret_cast<u64>(passed[2]), reinterpret_cast<u64>(passed[3]));

        STARTUPINFOEXW info{};
        info.StartupInfo.cb = sizeof(info);
        info.StartupInfo.dwFlags = STARTF_FORCEOFFFEEDBACK;
        info.lpAttributeList = attributes;
        PROCESS_INFORMATION process{};
        if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, passed, sizeof(passed), nullptr, nullptr) &&
            CreateProcessW(program, command, nullptr, nullptr, TRUE,
                EXTENDED_STARTUPINFO_PRESENT | BELOW_NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &info.StartupInfo, &process))
        {
            CloseHandle(process.hThread);
            s_reporter.store(process.hProcess, std::memory_order_release);
        }
        DeleteProcThreadAttributeList(attributes);
    }
    for (const HANDLE handle : passed)
        if (handle)
            CloseHandle(handle);
    return s_reporter.load(std::memory_order_acquire);
}

void sign_to_reporter() { SetEvent(s_question); }

Sign wait_for_reporter(const u32 milliseconds)
{
    const HANDLE reporter = s_reporter.load(std::memory_order_acquire);
    return reporter ? wait_for(s_answer, reporter, milliseconds) : Sign::ended;
}

void part_with_reporter(const u32 milliseconds)
{
    const HANDLE reporter = s_reporter.load(std::memory_order_acquire);
    if (!reporter)
        return;
    WaitForSingleObject(reporter, milliseconds);
    s_reporter.store(nullptr, std::memory_order_release);
    CloseHandle(reporter);
}

void put_failure(Question& question, Platform::Fault& fault)
{
    const EXCEPTION_POINTERS& exception = Platform::exception_of(fault);
    failure_of(question) = {*exception.ExceptionRecord, *exception.ContextRecord};
}

// The reporter reads them itself.
void put_threads(Question&) {}

bool count_work(Work& work)
{
    FILETIME idle{}, kernel{}, user{}, created{}, ended{}, own_kernel{}, own_user{};
    IO_COUNTERS io{};
    const HANDLE self = GetCurrentProcess();
    if (!GetSystemTimes(&idle, &kernel, &user) || !GetProcessTimes(self, &created, &ended, &own_kernel, &own_user) ||
        !GetProcessIoCounters(self, &io))
        return false;
    // (The time of the kernel has the idle time in it.)
    work = {value_of(kernel) + value_of(user), value_of(idle), value_of(own_kernel) + value_of(own_user), io.ReadTransferCount,
        io.WriteTransferCount};
    return true;
}

std::optional<Post> take_post()
{
    HANDLE inherited[4]{};
    if (__argc != static_cast<int>(std::size(inherited)) + 2 || std::string_view(__argv[1]) != REPORTER_KEY)
        return {};
    for (size_t i = 0; i < std::size(inherited); ++i)
        inherited[i] = reinterpret_cast<HANDLE>(std::strtoull(__argv[i + 2], nullptr, 16));
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    auto* const block = static_cast<Block*>(MapViewOfFile(inherited[0], FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Block)));
    if (!block)
        std::exit(EXIT_FAILURE);
    s_question = inherited[1];
    s_answer = inherited[2];
    s_game = inherited[3];
    return Post{block, std::make_shared<const Game>(s_game)};
}

Sign wait_for_game() { return wait_for(s_question, s_game, INFINITE); }
void sign_to_game() { SetEvent(s_answer); }

void give_way(const bool give)
{
    SetPriorityClass(GetCurrentProcess(), give ? BELOW_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
}

std::optional<u32> fatal_end_of(const Game& game)
{
    constexpr u32 by_console = 0xC000013A, at_shutdown = 0xC000026B, by_shutdown = 0xC0000142;
    DWORD end = 0;
    if (WaitForSingleObject(game.process, 0) != WAIT_OBJECT_0 || !GetExitCodeProcess(game.process, &end) || end < 0xC0000000 ||
        end >= 0xC0010000 || end == by_console || end == at_shutdown || end == by_shutdown)
        return {};
    return end;
}
} // namespace Report
