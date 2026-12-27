// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The small animals of the level (docs/dead-air/MODDING.md, "Small animals"): crows over a carcass, rats of the night. They
// are crowds of the effects and no creatures. Where they are follows from the night, the place and the bodies that lie about,
// so nothing of them is kept in a save. All of it on the game's thread.
#pragma once

#include "base/alife_space.h"
#include "level/small_animals_rules.h"

#include "xrEffects/Play/Handle.h"

#include <span>

class IGameObject;
struct BulletPiece;

class SmallAnimals : private Noncopyable
{
    static constexpr u16 no_body = u16(-1);

    struct Living // a kind that lives on this level
    {
        Animals::Kind kind;
        u32 hash; // of its name
        std::string effect;
        bool may{}; // at this hour, in this weather
    };
    struct Flock
    {
        u32 kind;
        u32 key;
        effects::Handle effect;
        u32 emitter;
        Fvector place;
        u16 body; // that it is over
        bool leaves;
        bool disturbed;
    };
    struct Quiet // a place where nobody comes for a while
    {
        u32 key;
        ALife::_TIME_ID until;
    };
    struct Look // a cell to be looked at
    {
        u32 kind;
        s32 x, z;
    };

    u32 m_level{}; // the hash of its name
    xr_vector<Living> m_kinds;
    xr_vector<Flock> m_flocks;
    xr_vector<Quiet> m_quiets;
    xr_vector<Look> m_looks;
    xr_vector<IGameObject*> m_near;
    Fvector m_looked_from{};
    u32 m_wake{}, m_next_second{}, m_next_fright{}; // Device.dwTimeGlobal

    const Animals::Kind& kind_of(const Flock& flock) const { return m_kinds[flock.kind].kind; }
    bool HasRoom(u32 kind) const;
    bool IsTaken(u32 key) const;

    bool Weigh(); // whose time it is; whether that has changed
    void Tend();
    void Gather();
    void Scout();
    void LookInto(const Look& look);
    void Frighten();
    bool Suits(const Animals::Kind& kind, u32 node, const Fvector& place) const;
    bool IsHidden(const Fvector& place) const;
    bool IsDeserted(const Fvector& place);
    void Begin(u32 kind, u32 key, const Fvector& place, u16 body);

public:
    SmallAnimals();
    ~SmallAnimals();

    void Update();
    bool HasFlocks() const { return !m_flocks.empty(); }

    // A sound of the game, by its type, and how far it is heard.
    void Hear(u32 type, const Fvector& place, float range);
    void Blast(const Fvector& place);
    // Where the bullets have flown.
    void Strike(std::span<const BulletPiece> pieces);
};
