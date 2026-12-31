// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Event.h"

#include "Common/Noncopyable.hpp"
#include "xrCommon/xr_vector.h"

#include <array>
#include <atomic>
#include <memory>

namespace xray::devices
{
// What the devices say on its way to the game: a ring without locks that any thread writes into and one reads from. No act is
// lost, however long nobody reads. Of motions MOTIONS wait one by one, and what comes beyond them is added up.
class EventQueue final : Noncopyable
{
public:
    static constexpr u32 SIZE = 4096;
    static constexpr u32 MOTIONS = SIZE / 4;

    EventQueue();
    ~EventQueue();

    void put(const Event& event);
    // What has come goes to the end of `events`, and all of them stand in the order of their time. Those of one time stay in
    // the order they were put in.
    void take(xr_vector<Event>& events);

private:
    // `turn` says whose the cell is: of the writer whose number it is, or of the reader when it is one more.
    struct Cell
    {
        std::atomic<u64> turn;
        Event event;
    };

    // The motions of one kind the ring had no place for: their sum, or the last of them where one stands for all.
    struct Heap
    {
        std::atomic<u64> at; // the two numbers of the event, together
        std::atomic<u64> time;
        std::atomic<u32> device;
        std::atomic_bool any;
    };

    // An act that came when even the part of the ring kept for acts was full.
    struct Late
    {
        Event event;
        Late* next;
    };

    static constexpr size_t HEAPS = 8;

    std::unique_ptr<Cell[]> m_ring;
    std::atomic<u64> m_end{};
    std::atomic<u32> m_motions{}; // of them in the ring
    std::array<Heap, HEAPS> m_heaps{};
    std::atomic_bool m_heaped{};
    std::atomic<Late*> m_late{};
    u64 m_begin{}; // the reader's

    [[nodiscard]] bool place(const Event& event);
    void add_up(const Event& event);
    template <typename Function>
    void take_heaps(Function&& give);
};
} // namespace xray::devices
