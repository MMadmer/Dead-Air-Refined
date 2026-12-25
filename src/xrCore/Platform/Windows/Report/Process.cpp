// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "../ProcessMemory.h"
#include "Game.h"

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"

#include <tlhelp32.h>

#include <algorithm>
#include <fstream>

namespace Report
{
namespace
{
struct Handle
{
    explicit Handle(const HANDLE handle) : value(handle) {}
    ~Handle()
    {
        if (*this)
            CloseHandle(value);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return value && value != INVALID_HANDLE_VALUE; }

    HANDLE value;
};

u32 link_time(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE)
        return 0;
    struct
    {
        DWORD signature;
        IMAGE_FILE_HEADER header;
    } image{};
    file.seekg(dos.e_lfanew);
    file.read(reinterpret_cast<char*>(&image), sizeof(image));
    return file && image.signature == IMAGE_NT_SIGNATURE ? image.header.TimeDateStamp : 0;
}

struct SystemVersion
{
    ULONG size;
    ULONG major;
    ULONG minor;
    ULONG build;
    ULONG platform;
    WCHAR service_pack[128];
};

// The version as it is: GetVersionEx tells a program what it was made for.
SystemVersion system_version()
{
    SystemVersion version{sizeof(version)};
    const HMODULE system = GetModuleHandleW(L"ntdll.dll");
    using Get = LONG(WINAPI*)(SystemVersion*);
    if (const auto get = system ? reinterpret_cast<Get>(GetProcAddress(system, "RtlGetVersion")) : nullptr)
        get(&version);
    return version;
}

u32 thread_count(const HANDLE game)
{
    u32 count = 0;
    const DWORD process = GetProcessId(game);
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
    THREADENTRY32 entry{sizeof(entry)};
    for (BOOL found = all && Thread32First(all.value, &entry); found; found = Thread32Next(all.value, &entry))
        count += entry.th32OwnerProcessID == process;
    return count;
}
} // namespace

Modules modules_of(const Game& game)
{
    Modules modules;
    HANDLE all;
    do // (The list may change while the system copies it.)
        all = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetProcessId(game.process));
    while (all == INVALID_HANDLE_VALUE && GetLastError() == ERROR_BAD_LENGTH);
    if (all != INVALID_HANDLE_VALUE)
    {
        MODULEENTRY32W entry{sizeof(entry)};
        for (BOOL found = Module32FirstW(all, &entry); found; found = Module32NextW(all, &entry))
            modules.push_back({utf8_of(entry.szModule), entry.szExePath, reinterpret_cast<u64>(entry.modBaseAddr), entry.modBaseSize});
        CloseHandle(all);
    }
    if (modules.empty())
    {
        // The reporter is the same program.
        std::wstring path(32768, L'\0');
        path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
        const std::filesystem::path program = path;
        modules.push_back({utf8_of(program.filename()), program, 0, Platform::program_image().size()});
    }
    for (Module& module : modules)
        module.timestamp = link_time(module.path);
    return modules;
}

u32 failure_code(const Question& question) { return failure_of(question).exception.ExceptionCode; }
u64 failure_address(const Question& question) { return reinterpret_cast<u64>(failure_of(question).exception.ExceptionAddress); }
pcstr failure_name(const Question& question) { return end_name(failure_code(question)); }

pcstr end_name(const u32 code)
{
    switch (code)
    {
    case EXCEPTION_ACCESS_VIOLATION: return "access_violation";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array_bounds_exceeded";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "datatype_misalignment";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "float_divide_by_zero";
    case EXCEPTION_FLT_INVALID_OPERATION: return "float_invalid_operation";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal_instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "in_page_error";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer_divide_by_zero";
    case EXCEPTION_INT_OVERFLOW: return "integer_overflow";
    case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "noncontinuable_exception";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged_instruction";
    case EXCEPTION_STACK_OVERFLOW: return "stack_overflow";
    // The ones no handler of the process is told of, from ntstatus.h.
    case 0xC0000374: return "heap_corruption";
    case 0xC0000409: return "fast_fail";
    case 0xC0000420: return "assertion_failure";
    case 0xC0000602: return "fail_fast_exception";
    default: return "unknown";
    }
}

SystemFacts system_facts()
{
    const SystemVersion version = system_version();
    MEMORYSTATUSEX memory{sizeof(memory)};
    GlobalMemoryStatusEx(&memory);
    SystemFacts facts;
    facts.name = "Windows";
    facts.major = version.major;
    facts.minor = version.minor;
    facts.build = version.build;
    facts.commit_limit = memory.ullTotalPageFile;
    facts.commit_available = memory.ullAvailPageFile;
    facts.memory = memory.ullTotalPhys;
    facts.memory_available = memory.ullAvailPhys;
    facts.uptime_ms = GetTickCount64();
    return facts;
}

ProcessFacts process_facts(const Game& game)
{
    IO_COUNTERS io{};
    GetProcessIoCounters(game.process, &io);
    DWORD handles = 0;
    GetProcessHandleCount(game.process, &handles);
    return {io.ReadTransferCount, io.WriteTransferCount, io.OtherTransferCount, handles, thread_count(game.process),
        Platform::address_space_of(game.process), Platform::memory_use_of(game.process)};
}

std::filesystem::path home_folder() { return Platform::native_path(Platform::variable("USERPROFILE").c_str()); }

u64 ticks_of(const std::filesystem::file_time_type time) { return static_cast<u64>(time.time_since_epoch().count()); }

std::optional<FileEnd> read_file(const std::filesystem::path& path, const size_t most)
{
    const Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    LARGE_INTEGER size{};
    if (!file || !GetFileSizeEx(file.value, &size))
        return {};

    FileEnd result{{}, static_cast<u64>(size.QuadPart)};
    result.bytes.resize(static_cast<size_t>(std::min<u64>(result.size, most)));
    LARGE_INTEGER from{};
    from.QuadPart = static_cast<LONGLONG>(result.size - result.bytes.size());
    SetFilePointerEx(file.value, from, nullptr, FILE_BEGIN);
    for (size_t at = 0; at < result.bytes.size();)
    {
        DWORD read = 0;
        const DWORD part = static_cast<DWORD>(std::min<size_t>(result.bytes.size() - at, 1 << 26));
        if (!ReadFile(file.value, result.bytes.data() + at, part, &read, nullptr))
            return {};
        if (!read)
            result.bytes.resize(at);
        at += read;
    }
    return result;
}
} // namespace Report
