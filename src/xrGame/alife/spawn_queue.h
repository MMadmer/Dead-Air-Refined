// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "base/message_queue.h"
#include "xrAssets/Lane.h"
#include "xrCore/Tuning.h"

#include <span>

// configs\engine\coming_online.ltx
struct SpawnPace
{
    u32 patience;
    float haste;

    void Read(const Tuning::Section& in)
    {
        in(patience, "patience");
        in(haste, "haste");
    }
};
inline const Tuning::Table<SpawnPace> g_spawn_pace{"engine_spawn_queue"};

// The objects the level is still to make, and whose turn it is. An object with everything it holds is one unit and is
// made whole. The nearest unit goes first, a squad is as near as its nearest member, and waiting brings one nearer. A
// unit that has asked for assets is passed over until they come, for a while.
class SpawnQueue
{
public:
    static constexpr u16 Nobody = 0xffff;

    struct Asked
    {
        Assets::Ticket model;
        Assets::Ticket sounds;
    };

    // What is known of an awaited entity now.
    struct Entity
    {
        Fvector position;
        u16 holder;
        u16 squad;
        bool ready; // what it has asked for is there
    };

    [[nodiscard]] bool Empty() const { return m_waiting.empty(); }
    [[nodiscard]] bool Awaits(u16 id) const;
    // In place of whoever is awaited by that id. `now` in ms.
    void Add(const SpawnNotice& spawn, const Asked& asked, u32 now);

    // Puts those who wait into the order of their turns. `look(spawn, asked, entity)` fills in what is known of one and
    // answers false for one that is awaited no more.
    template <typename Look>
    void Arrange(Look&& look, const Fvector& eye, u32 now)
    {
        std::erase_if(m_waiting, [&](Waiting& it) { return !look(it.spawn, it.asked, it.entity); });
        Order(eye, now);
    }

    // As they were arranged last, the holder first; valid until the next call. The unit whose turn it is, or nobody.
    std::span<const SpawnNotice> Next();
    // The one that `id` belongs to, before its turn.
    std::span<const SpawnNotice> UnitOf(u16 id);

private:
    struct Waiting
    {
        SpawnNotice spawn;
        Asked asked;
        u32 since;
        u32 place; // in the order they were announced
        Entity entity;
        u32 unit;
        u32 depth;
    };

    struct Unit
    {
        u32 root;
        u32 place;
        u32 since;
        bool due;
        // Of its squad:
        float distance;
        u32 first;
    };

    xr_vector<Waiting> m_waiting;
    xr_vector<Unit> m_units;
    xr_vector<SpawnNotice> m_taken;
    u32 m_places{};

    void Order(const Fvector& eye, u32 now);
    std::span<const SpawnNotice> Take(u32 unit);
};
