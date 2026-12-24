// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Sampler.h"

#include "xrCore/Platform/WatchedThread.h"

#include "ThreadState.h"

#include <cxxabi.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace Platform
{
std::vector<u32> threads_of_program()
{
    std::vector<u32> found;
    std::error_code error;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", error))
        found.push_back(static_cast<u32>(std::strtoul(task.path().filename().c_str(), nullptr, 10)));
    return found;
}

WatchedThread::WatchedThread(const u32 id) : m_id(id) {}
WatchedThread::~WatchedThread() = default;

std::string WatchedThread::name() const
{
    std::string name;
    std::getline(std::ifstream("/proc/self/task/" + std::to_string(m_id) + "/comm"), name);
    return name;
}

// The thread walks its stack itself, in the handler of a signal: the frames of the handler stand before the work the signal
// came into.
bool WatchedThread::walk(StackSample& sample) const
{
    return look_at_thread(m_id, [](const ThreadState& state, const u64 instruction, void* const context)
    {
        StackSample& found = *static_cast<StackSample*>(context);
        found.frames[found.depth++] = instruction;
        void* const* const end = state.frames + state.count;
        void* const* frame = std::find(state.frames + 0, end, reinterpret_cast<void*>(instruction));
        while (frame != end && ++frame != end && found.depth < StackSample::kFrames)
            found.frames[found.depth++] = reinterpret_cast<u64>(*frame);
    }, &sample);
}

Pace::Pace(const u32 microseconds) : m_period(microseconds), m_next(std::chrono::steady_clock::now()) {}
Pace::~Pace() = default;
Pace::operator bool() const { return true; }

void Pace::wait()
{
    // A round that took longer than its time is not made up for.
    m_next = std::max(m_next + m_period, std::chrono::steady_clock::now());
    std::this_thread::sleep_until(m_next);
}

CodeNames::CodeNames() = default;
CodeNames::~CodeNames() = default;

CodePlace CodeNames::place(const u64 address) const
{
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(address), &info))
        return {};
    CodePlace found;
    if (info.dli_fname)
        found.module = std::filesystem::path(info.dli_fname).stem().string();
    if (info.dli_sname)
    {
        char* const plain = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, nullptr);
        found.function = plain ? plain : info.dli_sname;
        std::free(plain);
    }
    return found;
}

// The lines are in the debugging information, which addr2line reads and the program does not.
SourceLine CodeNames::line(u64) const { return {}; }

bool is_wait(const CodePlace& innermost)
{
    if (!innermost.module.starts_with("libc"))
        return false;
    constexpr pcstr calls[] = {"wait", "sleep", "poll", "select", "syscall"};
    return std::ranges::any_of(calls, [&](pcstr call) { return innermost.function.contains(call); });
}
} // namespace Platform
