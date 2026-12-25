// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "ElfFile.h"
#include "Game.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <span>

#include <sys/syscall.h>

// The threads have told of themselves: their failure, or what `put_threads` had from each. What is left is to name the places.
namespace Report
{
namespace
{
std::vector<u64> addresses_of(const std::span<void* const> frames)
{
    std::vector<u64> addresses;
    for (const void* const frame : frames)
        addresses.push_back(reinterpret_cast<u64>(frame));
    return addresses;
}

pcstr doing(const int call)
{
    switch (call)
    {
    case ToldThread::RUNS: return "runs";
    case ToldThread::UNKNOWN: return "lets nobody look at it";
    case SYS_futex: return "waits for a lock or a signal";
    case SYS_poll:
    case SYS_ppoll:
    case SYS_select:
    case SYS_pselect6:
    case SYS_epoll_wait:
    case SYS_epoll_pwait:
    case SYS_recvmsg: return "waits for one of several events";
    case SYS_wait4:
    case SYS_waitid: return "waits for another process";
    case SYS_nanosleep:
    case SYS_clock_nanosleep:
    case SYS_sched_yield: return "sleeps";
    case SYS_read:
    case SYS_pread64:
    case SYS_readv: return "reads a file";
    case SYS_write:
    case SYS_pwrite64:
    case SYS_writev:
    case SYS_fsync:
    case SYS_fdatasync: return "writes a file";
    case SYS_ioctl: return "waits for a driver";
    default: return "is in a call of the system";
    }
}

class Reader final : public StackReader
{
public:
    Reader(const Game& game, const Modules& modules) : m_game(game), m_modules(modules) {}

    std::vector<ThreadLook> threads(const Question& question) override
    {
        std::vector<ThreadLook> looks;
        if (question.kind == Kind::Crash)
        {
            const Failure& failure = failure_of(question);
            std::vector<u64> addresses = addresses_of({failure.frames, static_cast<size_t>(std::clamp(failure.count, 0, 128))});
            // The handler's own calls come before the place that failed. A call into nowhere has no place of its own there.
            const u64 failed = instruction_of(failure.registers);
            if (const auto first = std::ranges::find(addresses, failed); first != addresses.end())
                addresses.erase(addresses.begin(), first);
            else
                addresses.insert(addresses.begin(), failed);
            looks.push_back({question.thread, {}, std::move(addresses)});
            return looks;
        }

        const ToldThreads& told = told_threads(m_game.threads);
        for (const ToldThread& thread : std::span(told.thread).first(std::min<size_t>(told.count, std::size(told.thread))))
            looks.push_back({thread.id, thread.name,
                addresses_of({thread.frames, static_cast<size_t>(std::clamp(thread.count, 0, 48))}), thread.lock_owner,
                doing(thread.call)});
        return looks;
    }

    void tell(const u64 address, xr_string& text) override
    {
        const Module* const module = module_at(m_modules, address);
        if (!module)
        {
            append(text, "at %p", reinterpret_cast<const void*>(address));
            return;
        }
        const u64 place = address - module->base;
        append(text, "%s at +0x%llx", module->path.c_str(), static_cast<unsigned long long>(place));
        u64 offset = 0;
        const auto file = m_files.try_emplace(module, module->path).first;
        if (const std::string name = file->second.function_at(place, offset); !name.empty())
            append(text, " %s + %llu byte(s)", name.c_str(), static_cast<unsigned long long>(offset));
    }

private:
    const Game& m_game;
    const Modules& m_modules;
    std::map<const Module*, Elf> m_files;
};
} // namespace

std::unique_ptr<StackReader> read_stacks(const Game& game, const Modules& modules)
{
    return std::make_unique<Reader>(game, modules);
}
} // namespace Report
