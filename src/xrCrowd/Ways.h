// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The ways of a crowd. A thousand who go to one place need one search and not a thousand: a field that says of every node
// how far it is to the goal and where to go on from there. It grows from the goal until it has reached all who ask, some
// nodes with every turn, on the threads that are free between two ticks.
#pragma once

#include "xrNav/Floor.h"

#include "xrCore/Threading/Task.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <vector>

namespace crowd
{
struct Lead
{
    Fvector way{}; // level, of the length of one; none where nothing is known
    float left = -1; // metres
};

class Ways
{
public:
    // Somebody in a node wants to know the way to another.
    struct Wish
    {
        u32 goal, node;
    };

    Ways() = default;
    ~Ways() { stand_on(nullptr); }
    Ways(const Ways&) = delete;
    Ways& operator=(const Ways&) = delete;

    // The ground of the level that is up, none when there is none. It has to outlive its time here.
    void stand_on(const Nav::Floor* floor);
    const Nav::Floor* floor() const { return m_floor; }

    // While the crowds think, from any thread. What is not known yet is wished for.
    Lead lead(const Fvector& goal, u32 goal_node, const Fvector& place, u32 node, std::vector<Wish>& wishes) const;
    void wish(std::span<const Wish> wishes) const;

    enum class Traced : u8
    {
        Found,
        Growing, // what is not known yet has been wished for
        NoWay
    };
    // The whole way at once, from corner to corner, for one who is to be found anywhere on it. When lead may be asked.
    Traced trace(const Fvector& goal, u32 goal_node, const Fvector& from, u32 node, std::vector<Fvector>& way) const;

    // Between two ticks: the fields grow, those nobody has asked for in a while go.
    void begin_to_grow();
    void finish_growing();

    size_t fields() const { return m_fields.size(); }
    size_t bytes() const;

private:
    static constexpr u32 rings = 32; // more than the dearest step costs
    static constexpr u16 unknown = 0xffff;

    struct Block
    {
        static constexpr u32 nodes = 64;
        std::array<u16, nodes> far; // from the goal, in tenths of a node's side
        std::array<u8, nodes> to;   // the side one goes on by
    };

    struct Field
    {
        u32 goal;
        Fvector place;
        mutable std::atomic<u32> asked{0}; // the last tick in which somebody did
        std::vector<Block> blocks;
        std::vector<std::pair<u32, u32>> places; // of the blocks, by their number: open addressing
        std::array<std::vector<u32>, rings> frontier; // those to go on from, by how far they are
        u32 reached = 0; // how far
        u32 waiting = 0; // in the frontier
        std::vector<u32> wishes;

        const Block* find(u32 node) const;
        Block& at(u32 node);
        u16 far(u32 node) const;
        bool is_whole() const { return !waiting; }
        size_t bytes() const;
    };

    const Nav::Floor* m_floor = nullptr;
    std::unordered_map<u32, std::unique_ptr<Field>> m_fields;
    mutable std::mutex m_wishing;
    mutable std::vector<Wish> m_wishes;
    TaskHandle m_growing;
    u32 m_turn = 1;

    struct Next
    {
        u32 node;
        Fvector place;
    };

    u32 step(u32 node, u32 side) const;
    // As far on as one gets in a straight line: the ways of the nodes themselves have eight directions only.
    Next ahead(const Field& field, const Fvector& goal, u32 goal_node, const Fvector& place, u32 node) const;
    void grow(Field& field, u32 most_nodes) const;
};
} // namespace crowd
