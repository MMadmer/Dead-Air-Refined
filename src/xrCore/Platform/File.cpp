// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/File.h"

#include "xrCore/Platform/Thread.h"

#include <mutex>
#include <thread>

namespace Platform
{
void flush_behind(pcstr path)
{
    struct State
    {
        std::mutex lock;
        std::vector<std::string> waiting;
        bool running{};
    };
    // Never destroyed: the thread may outlive the statics of a program that ends.
    static State& s_state = *new State;

    std::lock_guard asking(s_state.lock);
    if (std::ranges::find(s_state.waiting, path) == s_state.waiting.end())
        s_state.waiting.emplace_back(path);
    if (std::exchange(s_state.running, true))
        return;
    std::thread([] {
        set_thread_name("File flush");
        for (;;)
        {
            std::string name;
            {
                std::lock_guard taking(s_state.lock);
                if (s_state.waiting.empty())
                {
                    s_state.running = false;
                    return;
                }
                name = std::move(s_state.waiting.back());
                s_state.waiting.pop_back();
            }
            flush_to_disk(name.c_str());
        }
    }).detach();
}
} // namespace Platform
