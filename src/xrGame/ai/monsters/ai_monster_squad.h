// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A pack: what its members are after and what the one that leads them tells them to do.
#pragma once

#include "pack.h"
#include "steering_behaviour.h"
#include "xrEngine/ObjectRef.h"

#include <utility>
#include "xrEngine/Feel_Touch.h"

class CEntity;
class CEntityAlive;

// What a member is about.
enum EMemberGoalType
{
    MG_AttackEnemy,
    MG_WalkGraph,
    MG_Rest,
    MG_None,
};

struct SMemberGoal
{
    EMemberGoalType type{MG_None};
    ObjectRef<CEntity> entity;
};

// What the leader has it do; the numbers stand in recorded traces.
enum ESquadCommandType
{
    SC_ATTACK = 1, // entity: the enemy, direction: the way to come at it
    SC_FOLLOW = 4, // entity: the leader, position: the place beside it
    SC_REST = 7, // position: the leader's
    SC_NONE = 8,
};

struct SSquadCommand
{
    ESquadCommandType type{SC_NONE};
    ObjectRef<const CEntity> entity;
    Fvector position{};
    Fvector direction{};
    shared_str role; // in an attack (pack.h)

    // An order about somebody stands for as long as they are there.
    bool is(ESquadCommandType asked) const { return type == asked && (entity || type == SC_REST); }
};

class CMonsterSquad
{
public:
    // A member leaves the squad before it is gone.
    struct Member
    {
        CEntity* entity;
        u16 id;
        u8 number{}; // its place in the pack: 1, 2, ... from the nearest to what the pack was last numbered by; 0: none
        SMemberGoal goal;
        SSquadCommand command;
        u32 cover{u32(-1)};
        ObjectRef<const CEntityAlive> corpse;
    };

    void RegisterMember(CEntity* entity);
    void RemoveMember(const CEntity* entity);
    // By their ids.
    std::span<const Member> members() const { return m_members; }
    bool has(const CEntity* entity) const { return find(entity); }

    // The one that asked to lead while it lives, else the living member with the lowest id.
    CEntity* GetLeader() const;
    void SetLeader(const CEntity* entity);

    u8 alive_count() const;
    // Two of it live: there is somebody to lead.
    bool SquadActive() const { return alive_count() > 1; }
    // The live members within the radius of the object, itself aside.
    u8 get_count(const CEntity* object, float radius) const;

    // A stranger to the squad is after nothing and told nothing.
    const SMemberGoal& GetGoal(const CEntity* entity) const;
    const SSquadCommand& GetCommand(const CEntity* entity) const;
    void UpdateGoal(const CEntity* entity, const SMemberGoal& goal);
    // Tells every member what to do; by the leader, once in its think.
    void UpdateSquadCommands();

    // Its place in the pack, 0 for one that has none yet. The places close up when a member leaves.
    u8 number_of(const CEntity* entity) const;
    void number_by_distance(const Fvector& place);
    // Every living member takes the enemy for its own.
    void share_enemy(const CEntityAlive* enemy);

    // A member holds one cover and one corpse at a time and lets go of them as it leaves the squad.
    void hold_cover(const CEntity* entity, u32 node);
    void leave_cover(const CEntity* entity) { hold_cover(entity, u32(-1)); }
    bool is_cover_held(u32 node) const;
    void hold_corpse(const CEntity* entity, const CEntityAlive* corpse);
    void leave_corpse(const CEntity* entity) { hold_corpse(entity, nullptr); }
    bool is_corpse_held(const CEntityAlive* corpse) const;

    // The home is in danger for a while after a hit or a dangerous sound.
    bool home_in_danger() const { return Device.dwTimeGlobal < m_home_danger_end; }
    void set_home_in_danger() { m_home_danger_end = Device.dwTimeGlobal + home_danger_time; }

private:
    static constexpr u32 home_danger_time = 8000;

    xr_vector<Member> m_members;
    u16 m_named{Pack::no_id}; // who asked to lead
    u32 m_home_danger_end{};

    // of one update
    xr_vector<Pack::Body> m_bodies;
    xr_vector<Pack::Approach> m_approaches;
    xr_vector<const CEntity*> m_enemies;

    const Member* find(const CEntity* entity) const;
    Member* find(const CEntity* entity) { return const_cast<Member*>(std::as_const(*this).find(entity)); }
    Member& member(u16 id);
    // The bodies of those the test is true for, in m_bodies.
    template <class Test>
    void gather(Test&& test);

    Fvector known_place(const CEntity& enemy);
    void order_attack(CEntity& leader);
    void order_idle(const CEntity& leader);
    void order(Member& member, const SSquadCommand& command);
};

// The rest of the pack as something to keep clear of on the move, once the monster was told to.
class squad_grouping_behaviour : public steering_behaviour::grouping::params
{
public:
    squad_grouping_behaviour(CEntity* self, Fvector cohesion_factor, Fvector separate_factor, float max_separate_range);

    void first_nearest(Fvector& v) override;
    bool nomore_nearest() override { return m_others.empty(); }
    void next_nearest(Fvector& v) override;

    bool update() override;

    void keep_clear() { m_keeps_clear = true; }

private:
    CEntity* m_self;
    bool m_keeps_clear{};
    std::span<const CMonsterSquad::Member> m_others; // that are still to be told of

    void tell(Fvector& v);
};
