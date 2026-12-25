// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"

#include "xrCore/Platform/System.h"

#include <algorithm>
#include <span>

// What a report says of the threads. How they are read is the system's: Platform/<system>/Report/Threads.cpp.
namespace Report
{
namespace
{
void tell(StackReader& reader, const std::span<const u64> addresses, xr_string& text)
{
    for (const u64 address : addresses)
    {
        reader.tell(address, text);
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

xr_string called(const ThreadLook& thread)
{
    xr_string text;
    append(text, "%u", thread.id);
    if (!thread.name.empty())
        append(text, " \"%s\"", thread.name.c_str());
    return text;
}

// Threads that stand at the same places are told of once. The main thread is alone, and one before a lock says whose it is.
using Group = std::vector<const ThreadLook*>;

std::vector<Group> groups_of(const std::vector<ThreadLook>& threads)
{
    std::vector<Group> groups;
    for (const ThreadLook& thread : threads)
    {
        const auto same = std::ranges::find_if(groups, [&](const Group& group) {
            return group.front() != &threads.front() && group.front()->addresses == thread.addresses;
        });
        if (same == groups.end() || thread.lock_owner)
            groups.push_back({&thread});
        else
            same->push_back(&thread);
    }
    return groups;
}

void tell_of_freeze(StackReader& reader, const u32 main, const std::vector<ThreadLook>& threads, xr_string& text)
{
    for (const Group& group : groups_of(threads))
    {
        text += "! [watchdog] ";
        const ThreadLook& one = *group.front();
        text += one.id == main ? "the main thread " : group.size() > 1 ? "threads " : "thread ";
        for (const ThreadLook* thread : group)
        {
            if (thread != &one)
                text += ", ";
            text += called(*thread);
        }

        if (!one.lock_owner)
            append(text, " %s:\n", one.doing);
        else
        {
            const auto owner = std::ranges::find(threads, one.lock_owner, &ThreadLook::id);
            text += " waits for a lock of thread ";
            if (owner != threads.end())
                text += called(*owner);
            else
                append(text, "%u", one.lock_owner);
            text += ":\n";
        }
        tell(reader, one.addresses, text);
    }
}
} // namespace

Stacks look_at_stacks(const Game& game, const Modules& modules, const Question& question)
{
    Stacks result;
    if (question.kind == Kind::Hang)
        append(result.told, "! [watchdog] no frame for %llu s: the game has stopped (every thread's stack below, a hang report is written)\n",
            static_cast<unsigned long long>(question.silent_ms / 1000));

    const std::unique_ptr<StackReader> reader = read_stacks(game, modules);
    const std::vector<ThreadLook> threads = reader ? reader->threads(question) : std::vector<ThreadLook>();
    if (threads.empty())
        return result;

    const ThreadLook& first = threads.front();
    if (first.id == question.thread)
        result.frames = frames_of(modules, first.addresses);
    if (question.kind == Kind::Crash && question.tell_stack)
    {
        result.told = "stack trace:\n\n";
        tell(*reader, first.addresses, result.told);
        if (question.last_error)
            append(result.told, "\n[error][%8d]: %s\n", question.last_error, Platform::error_text(question.last_error).c_str());
    }
    else if (question.kind == Kind::Hang)
        tell_of_freeze(*reader, question.thread, threads, result.told);
    return result;
}
} // namespace Report
