// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "../ProcessMemory.h"
#include "ElfFile.h"
#include "Game.h"

#include "xrCore/Platform/System.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/utsname.h>

namespace Report
{
namespace
{
// A program that was replaced while it ran has this after its name.
std::filesystem::path without_mark(std::string name)
{
    constexpr std::string_view mark = " (deleted)";
    if (name.ends_with(mark))
        name.resize(name.size() - mark.size());
    return name;
}

std::filesystem::path program_of(const std::string& link)
{
    std::error_code error;
    return without_mark(std::filesystem::read_symlink(link, error).native());
}

u32 count_entries(const std::string& folder)
{
    std::error_code error;
    u32 count = 0;
    for (std::filesystem::directory_iterator at(folder, error), end; !error && at != end; at.increment(error))
        ++count;
    return count;
}

// A line `<name> <number>` of a file of the kernel's.
template <typename Take>
void read_figures(const std::string& path, Take&& take)
{
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line))
        if (const size_t colon = line.find(':'); colon != line.npos)
            take(std::string_view(line).substr(0, colon), std::strtoull(line.c_str() + colon + 1, nullptr, 10));
}
} // namespace

Modules modules_of(const Game& game)
{
    struct Found
    {
        Module module;
        bool runs;
    };
    std::vector<Found> found;
    Platform::visit_ranges(game.file("").c_str(), [&](const Platform::MappedRange& range) {
        if (!range.node || *range.name != '/')
            return;
        std::filesystem::path path = without_mark(range.name);
        auto module = std::ranges::find(found, path, [](const Found& it) -> const std::filesystem::path& { return it.module.path; });
        if (module == found.end())
        {
            if (range.offset)
                return;
            found.push_back({{utf8_of(path.filename()), std::move(path), range.from}, false});
            module = found.end() - 1;
        }
        module->module.size = range.to - module->module.base;
        module->runs |= range.executable;
    });

    Modules modules;
    for (Found& it : found)
        if (it.runs)
            modules.push_back(std::move(it.module));
    // The program comes first. The reporter is the same one.
    const std::filesystem::path program = program_of("/proc/self/exe");
    const auto own = std::ranges::find(modules, program, &Module::path);
    if (own == modules.end())
        modules.insert(modules.begin(), {utf8_of(program.filename()), program, 0, Platform::program_image().size()});
    else
        std::rotate(modules.begin(), own, own + 1);
    for (Module& module : modules)
        module.build_id = Elf(module.path).build_id();
    return modules;
}

u32 failure_code(const Question& question) { return static_cast<u32>(failure_of(question).info.si_signo); }
u64 failure_address(const Question& question) { return instruction_of(failure_of(question).registers); }

pcstr failure_name(const Question& question)
{
    const Failure& failure = failure_of(question);
    switch (failure.info.si_signo)
    {
    case SIGSEGV:
    {
        // A thread out of its stack fails right below the place its stack has come to.
        constexpr u64 near = 64 * 1024;
        const auto stack = static_cast<u64>(failure.registers[REG_RSP]);
        const auto at = reinterpret_cast<u64>(failure.info.si_addr);
        return at && at + near > stack && at < stack + near ? "stack_overflow" : "access_violation";
    }
    case SIGFPE:
        return failure.info.si_code == FPE_INTDIV ? "integer_divide_by_zero" :
            failure.info.si_code == FPE_FLTDIV    ? "float_divide_by_zero" :
                                                    "float_invalid_operation";
    default: return end_name(static_cast<u32>(failure.info.si_signo));
    }
}

pcstr end_name(const u32 code)
{
    switch (code)
    {
    case SIGSEGV: return "access_violation";
    case SIGBUS: return "in_page_error";
    case SIGILL: return "illegal_instruction";
    case SIGFPE: return "float_invalid_operation";
    case SIGTRAP: return "breakpoint";
    case SIGABRT: return "abort";
    case SIGSYS: return "bad_system_call";
    default: return "unknown";
    }
}

SystemFacts system_facts()
{
    SystemFacts facts;
    facts.name = "Linux";
    utsname system{};
    if (!uname(&system))
        std::sscanf(system.release, "%u.%u.%u", &facts.major, &facts.minor, &facts.build);

    std::ifstream release("/etc/os-release");
    for (std::string line; std::getline(release, line);)
        if (constexpr std::string_view key = "PRETTY_NAME="; line.starts_with(key))
        {
            std::erase(line, '"');
            facts.distribution = std::string_view(line).substr(key.size());
        }

    u64 promised = 0;
    read_figures("/proc/meminfo", [&](const std::string_view name, const u64 kilobytes) {
        const u64 bytes = kilobytes * 1024;
        if (name == "MemTotal")
            facts.memory = bytes;
        else if (name == "MemAvailable")
            facts.memory_available = bytes;
        else if (name == "CommitLimit")
            facts.commit_limit = bytes;
        else if (name == "Committed_AS")
            promised = bytes;
    });
    facts.commit_available = facts.commit_limit - std::min(promised, facts.commit_limit);

    timespec up{};
    clock_gettime(CLOCK_BOOTTIME, &up);
    facts.uptime_ms = static_cast<u64>(up.tv_sec) * 1000 + static_cast<u64>(up.tv_nsec) / 1'000'000;
    return facts;
}

ProcessFacts process_facts(const Game& game)
{
    ProcessFacts facts;
    read_figures(game.file("io"), [&](const std::string_view name, const u64 bytes) {
        if (name == "rchar")
            facts.read_bytes = bytes;
        else if (name == "wchar")
            facts.written_bytes = bytes;
    });
    facts.handles = count_entries(game.file("fd"));
    facts.threads = count_entries(game.file("task"));
    facts.space = Platform::address_space_of(game.file("").c_str());
    facts.memory = Platform::memory_use_of(game.file("").c_str());
    return facts;
}

std::filesystem::path home_folder() { return Platform::variable("HOME"); }

u64 ticks_of(const std::filesystem::file_time_type time)
{
    using Ticks = std::chrono::duration<s64, std::ratio<1, 10'000'000>>;
    constexpr s64 from_1601_to_1970 = 116'444'736'000'000'000;
    const auto since_1970 = std::chrono::file_clock::to_sys(time).time_since_epoch();
    return static_cast<u64>(std::chrono::duration_cast<Ticks>(since_1970).count() + from_1601_to_1970);
}

std::optional<FileEnd> read_file(const std::filesystem::path& path, const size_t most)
{
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return {};
    struct stat about{};
    if (fstat(file, &about) || !S_ISREG(about.st_mode))
    {
        close(file);
        return {};
    }
    FileEnd result{{}, static_cast<u64>(about.st_size)};
    result.bytes.resize(static_cast<size_t>(std::min<u64>(result.size, most)));
    const u64 from = result.size - result.bytes.size();
    for (size_t at = 0; at < result.bytes.size();)
    {
        const ssize_t read = pread(file, result.bytes.data() + at, result.bytes.size() - at, static_cast<off_t>(from + at));
        if (read < 0)
        {
            close(file);
            return {};
        }
        if (!read)
            result.bytes.resize(at);
        at += static_cast<size_t>(read);
    }
    close(file);
    return result;
}
} // namespace Report
