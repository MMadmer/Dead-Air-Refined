// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_brain.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "alife/ai_trace.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\monster_squad.ltx
struct SquadUsual
{
    float group_distance;
    Fvector2 group_spread;
    u32 home_danger; // ms

    void Read(const Tuning::Section& in)
    {
        in(group_distance, "group_distance");
        in(group_spread, "group_spread");
        in(home_danger, "home_danger");
    }
};
const Tuning::Table<SquadUsual> g_squad_usual{"engine_beast_squad"};

Pack::Body body_of(const CMonsterSquad::Member& member)
{
    return {member.id, bool(member.entity->g_Alive()), member.entity->Position()};
}

bool is_idle(const CMonsterSquad::Member& member)
{
    return member.goal.type == MG_Rest || member.goal.type == MG_WalkGraph;
}
} // namespace

const CMonsterSquad::Member* CMonsterSquad::find(const CEntity* entity) const
{
    const auto found = std::ranges::find(m_members, entity, &Member::entity);
    return found == m_members.end() ? nullptr : &*found;
}

CMonsterSquad::Member& CMonsterSquad::member(u16 id)
{
    const auto found = std::ranges::lower_bound(m_members, id, {}, &Member::id);
    VERIFY(found != m_members.end() && found->id == id);
    return *found;
}

void CMonsterSquad::set_home_in_danger() { m_home_danger_end = Device.dwTimeGlobal + g_squad_usual->home_danger; }

template <class Test>
void CMonsterSquad::gather(Test&& test)
{
    m_bodies.clear();
    for (const Member& member : m_members)
        if (test(member))
            m_bodies.push_back(body_of(member));
}

void CMonsterSquad::RegisterMember(CEntity* entity)
{
    if (!find(entity))
        m_members.insert(std::ranges::lower_bound(m_members, entity->ID(), {}, &Member::id), Member{entity, entity->ID()});
}

void CMonsterSquad::RemoveMember(const CEntity* entity)
{
    const auto leaving = std::ranges::find(m_members, entity, &Member::entity);
    if (leaving == m_members.end())
        return;

    const u8 number = leaving->number;
    if (leaving->id == m_named)
        m_named = Pack::no_id;
    m_members.erase(leaving);

    if (!number)
        return;
    for (Member& member : m_members)
        if (member.number > number)
            --member.number;
}

CEntity* CMonsterSquad::GetLeader() const
{
    CEntity* leader = nullptr;
    for (const Member& member : m_members)
    {
        if (!member.entity->g_Alive())
            continue;
        if (member.id == m_named)
            return member.entity;
        if (!leader)
            leader = member.entity;
    }
    return leader;
}

void CMonsterSquad::SetLeader(const CEntity* entity)
{
    if (const Member* const member = find(entity))
        m_named = member->id;
}

u8 CMonsterSquad::alive_count() const
{
    return u8(std::ranges::count_if(m_members, [](const Member& member) { return member.entity->g_Alive(); }));
}

u8 CMonsterSquad::get_count(const CEntity* object, float radius) const
{
    return u8(std::ranges::count_if(m_members, [object, radius](const Member& member) {
        return member.entity != object && member.entity->g_Alive() &&
            member.entity->Position().distance_to(object->Position()) < radius;
    }));
}

const SMemberGoal& CMonsterSquad::GetGoal(const CEntity* entity) const
{
    static const SMemberGoal nothing;
    const Member* const member = find(entity);
    return member ? member->goal : nothing;
}

const SSquadCommand& CMonsterSquad::GetCommand(const CEntity* entity) const
{
    static const SSquadCommand nothing;
    const Member* const member = find(entity);
    return member ? member->command : nothing;
}

void CMonsterSquad::UpdateGoal(const CEntity* entity, const SMemberGoal& goal)
{
    if (Member* const member = find(entity))
        member->goal = goal;
}

u8 CMonsterSquad::number_of(const CEntity* entity) const
{
    const Member* const member = find(entity);
    return member ? member->number : 0;
}

void CMonsterSquad::number_by_distance(const Fvector& place)
{
    gather([](const Member& member) { return member.entity->g_Alive(); });
    Pack::order_by_distance(m_bodies, place);
    u8 number = 0;
    for (const Pack::Body& body : m_bodies)
        member(body.id).number = ++number;
}

void CMonsterSquad::share_enemy(const CEntityAlive* enemy)
{
    for (const Member& member : m_members)
        if (CBaseMonster* const monster = member.entity->cast_base_monster(); monster && monster->g_Alive())
            monster->SetEnemy(enemy);
}

void CMonsterSquad::hold_cover(const CEntity* entity, u32 node)
{
    if (Member* const member = find(entity))
        member->cover = node;
}

bool CMonsterSquad::is_cover_held(u32 node) const
{
    return node != u32(-1) && std::ranges::find(m_members, node, &Member::cover) != m_members.end();
}

void CMonsterSquad::hold_corpse(const CEntity* entity, const CEntityAlive* corpse)
{
    if (Member* const member = find(entity))
        member->corpse = corpse;
}

bool CMonsterSquad::is_corpse_held(const CEntityAlive* corpse) const
{
    return corpse && std::ranges::any_of(m_members, [corpse](const Member& member) { return member.corpse == corpse; });
}

void CMonsterSquad::UpdateSquadCommands()
{
    for (Member& member : m_members)
    {
        member.command.type = SC_NONE;
        member.command.role = nullptr;

        const CEntity* const entity = member.goal.entity;
        if (!entity || entity->getDestroy())
            member.goal.type = MG_None;
    }

    if (CEntity* const leader = GetLeader())
    {
        order_attack(*leader);
        order_idle(*leader);
    }
}

void CMonsterSquad::order(Member& member, const SSquadCommand& command)
{
    if (AiTrace::tracing())
    {
        const CEntity* const entity = command.entity;
        AiTrace::put(AiTrace::Event::SquadCommand, member.id, command.type, entity ? entity->ID() : AiTrace::none,
            AiTrace::hash(command.type == SC_ATTACK ? command.direction : command.position));
    }
    member.command = command;
}

// The pack goes by the freshest word any of the attackers has of the enemy.
Fvector CMonsterSquad::known_place(const CEntity& enemy)
{
    const CBaseMonster* informed = nullptr;
    for (const Pack::Body& body : m_bodies)
    {
        const CBaseMonster* const monster = member(body.id).entity->cast_base_monster();
        if (monster && monster->EnemyMan.get_enemy() == &enemy &&
            (!informed ||
                monster->EnemyMan.get_enemy_time_last_seen() > informed->EnemyMan.get_enemy_time_last_seen()))
        {
            informed = monster;
        }
    }
    return informed ? informed->EnemyMan.known_position() : enemy.Position();
}

// Those that attack one enemy share the ways to it by the roles of the leader's species.
void CMonsterSquad::order_attack(CEntity& leader)
{
    const CBaseMonster* const monster = leader.cast_base_monster();
    if (!monster)
        return;

    m_enemies.clear();
    for (const Member& member : m_members)
        if (member.goal.type == MG_AttackEnemy)
            m_enemies.push_back(member.goal.entity);
    std::ranges::sort(m_enemies, {}, &CEntity::ID);
    const auto rest = std::ranges::unique(m_enemies);
    m_enemies.erase(rest.begin(), rest.end());

    for (const CEntity* const enemy : m_enemies)
    {
        gather([enemy](const Member& member) {
            return member.goal.type == MG_AttackEnemy && member.goal.entity == enemy;
        });
        Pack::share_approaches(m_bodies, known_place(*enemy), monster->Brain->pack_roles(), m_approaches);
        for (const Pack::Approach& approach : m_approaches)
        {
            SSquadCommand command;
            command.type = SC_ATTACK;
            command.entity = enemy;
            command.direction = approach.direction;
            command.role = approach.role->name;
            order(member(approach.id), command);
        }
    }
}

void CMonsterSquad::order_idle(const CEntity& leader)
{
    const EMemberGoalType goal = GetGoal(&leader).type;
    const auto follows = [&leader](const Member& member) { return is_idle(member) && member.entity != &leader; };

    SSquadCommand command;
    if (goal == MG_Rest)
    {
        command.type = SC_REST;
        command.position = leader.Position();
        for (Member& member : m_members)
            if (follows(member))
                order(member, command);
    }
    if (goal != MG_WalkGraph)
        return;

    // Each group in its turn takes the one that is nearest to its middle.
    const Fvector place = leader.Position();
    const Fvector ahead = leader.Direction();
    const Fvector right = leader.XFORM().i;
    // In four groups round its leader.
    const float group_distance = g_squad_usual->group_distance;
    const Fvector middles[] = {
        Fvector().mad(place, ahead, group_distance),
        Fvector().mad(place, ahead, -group_distance),
        Fvector().mad(place, right, -group_distance),
        Fvector().mad(place, right, group_distance),
    };

    command.type = SC_FOLLOW;
    command.entity = &leader;
    gather(follows);
    for (size_t turn = 0; !m_bodies.empty(); turn = (turn + 1) % std::size(middles))
    {
        const Fvector& middle = middles[turn];
        const auto nearest = std::ranges::min_element(m_bodies, {}, [&middle](const Pack::Body& body) {
            return std::pair(body.position.distance_to_sqr(middle), body.id);
        });

        const Fvector aside = Fvector().random_dir();
        command.position.mad(middle, aside, Random.randF(g_squad_usual->group_spread.x, g_squad_usual->group_spread.y));
        order(member(nearest->id), command);
        m_bodies.erase(nearest);
    }
}

squad_grouping_behaviour::squad_grouping_behaviour(
    CEntity* self, Fvector cohesion_factor, Fvector separate_factor, float max_separate_range)
    : steering_behaviour::grouping::params(cohesion_factor, separate_factor, max_separate_range), m_self(self)
{
    VERIFY(self);
}

void squad_grouping_behaviour::first_nearest(Fvector& v)
{
    m_others = {};
    const CMonsterSquad* const squad = m_keeps_clear ? monster_squad().get_squad(m_self) : nullptr;
    if (squad && squad->has(m_self))
        m_others = squad->members();
    tell(v);
}

void squad_grouping_behaviour::next_nearest(Fvector& v)
{
    m_others = m_others.subspan(1);
    tell(v);
}

void squad_grouping_behaviour::tell(Fvector& v)
{
    if (!m_others.empty() && m_others.front().entity == m_self)
        m_others = m_others.subspan(1);
    if (!m_others.empty())
        v = m_others.front().entity->Position();
}

bool squad_grouping_behaviour::update()
{
    pos = m_self->Position();
    return true;
}
