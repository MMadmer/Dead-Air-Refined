// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_vector.h"

#include <mutex>
#include <optional>
#include <typeinfo>

namespace xray::frame
{
// Work the frame asks for and one system does: whoever owns the queue runs it, in the phase of that system. Any thread
// adds and cancels; what is added while the queue runs waits for the next frame.
class WorkQueue
{
public:
    enum class Order : u8
    {
        OneByOne, // in the order it was asked for
        ByKey // of one key in the order it was asked for, of different keys at the same time
    };

    explicit WorkQueue(const Order order) : m_order(order) {}

    template <auto Method, typename T>
    void add(T* object, const void* key = nullptr)
    {
        add({&invoke<Method, T>, object, key, &typeid(T)});
    }

    template <auto Method, typename T>
    void cancel(T* object)
    {
        cancel({&invoke<Method, T>, object, nullptr});
    }

    template <auto Method, typename T>
    [[nodiscard]] bool holds(T* object) const
    {
        return holds({&invoke<Method, T>, object, nullptr});
    }

    // Alone the queue shares nothing: all of its work is done on this thread, one after another.
    void run(bool alone = false);

    // Calls `run` for every index below `count` out of a work: beside one another, or in their order on this thread when
    // its queue runs alone. `name` is what the profiler shows.
    template <typename Function>
    static void ForEachPart(const pcstr name, const size_t count, const Function& run)
    {
        ForEachPart(name, count, &run, [](const void* context, const size_t index) {
            (*static_cast<const Function*>(context))(index);
        });
    }

    // The key's place in the queue whose work this thread does now, of a queue that runs its keys at the same time: the
    // same on every machine, however the threads share the work.
    [[nodiscard]] static std::optional<u32> CurrentGroup();

private:
    struct Work
    {
        void (*run)(void*);
        void* object;
        const void* key;
        const std::type_info* type{}; // names the work for the profiler

        [[nodiscard]] bool same(const Work& other) const { return run == other.run && object == other.object; }
    };

    struct Group
    {
        u32 first, last; // places in m_places
    };

    const Order m_order;
    mutable std::mutex m_lock;
    xr_vector<Work> m_waiting;
    // of the thread that runs the queue, kept for their storage
    xr_vector<Work> m_running;
    xr_vector<u32> m_places;
    xr_vector<Group> m_groups;

    template <auto Method, typename T>
    static void invoke(void* object)
    {
        (static_cast<T*>(object)->*Method)();
    }

    static void ForEachPart(pcstr name, size_t count, const void* context, void (*run)(const void* context, size_t index));
    void add(const Work& work);
    void cancel(const Work& work);
    [[nodiscard]] bool holds(const Work& work) const;
    void run_groups();
};
} // namespace xray::frame
