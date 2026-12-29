// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "alife/spawn_queue.h"

#include "xrCommon/xr_hash_map.h"

class CSE_Abstract;
struct SpawnNotice;
namespace Assets { struct Ticket; }

class CLevel;

// Makes the level's objects of the entities the server announces (docs/dead-air/ENGINE_ARCHITECTURE.md, section 3): in
// the order of their announcement what somebody has asked for and what a level begins with, in its turn what comes online
// by itself, a little every frame. The model and the sounds of whoever has others to wait for are asked of the asset
// lane when he is announced.
class Spawner
{
public:
    explicit Spawner(CLevel& level) : m_level(level) {}
    ~Spawner();

    void Announced(const SpawnNotice& spawn);
    // Something is about to be said to this one: who was announced before that is there to hear it.
    void Before(u16 id);
    // Whom somebody has asked for.
    void MakeArrivals();
    // They and what else is due in this frame.
    void Update();

private:
    CLevel& m_level;
    xr_vector<SpawnNotice> m_arrivals;
    SpawnQueue m_queue;
    xr_flat_hash_map<u64, Assets::Ticket> m_sounds; // by the section and the voice

    [[nodiscard]] CSE_Abstract* EntityOf(const SpawnNotice& spawn) const;
    SpawnQueue::Asked Ask(CSE_Abstract& entity, float need);
    void Arrange();
    void MakeUnitOf(u16 id);
    void Make(std::span<const SpawnNotice> unit);
};
