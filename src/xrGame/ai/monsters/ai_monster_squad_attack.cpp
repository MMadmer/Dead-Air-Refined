#include "StdAfx.h"
#include "ai_monster_squad.h"
#include "Entity.h"
#include "entity_alive.h"
#include "basemonster/base_monster.h"
#include "monster_home.h"

namespace
{
// The pack goes by the freshest word any of it has of the enemy.
Fvector place_for_pack(const xr_vector<CEntity*>& members, const CEntity* enemy)
{
    const CBaseMonster* informed = nullptr;
    for (CEntity* member : members)
    {
        const CBaseMonster* monster = member->cast_base_monster();
        if (monster && monster->EnemyMan.get_enemy() == enemy &&
            (!informed ||
                monster->EnemyMan.get_enemy_time_last_seen() > informed->EnemyMan.get_enemy_time_last_seen()))
        {
            informed = monster;
        }
    }
    return informed ? informed->EnemyMan.known_position() : enemy->Position();
}
} // namespace

void CMonsterSquad::ProcessAttack()
{
    m_attackers.clear();
    for (const auto& [member, goal] : m_goals)
    {
        if (goal.type != MG_AttackEnemy)
            continue;
        VERIFY(goal.entity && !goal.entity->getDestroy());
        m_attackers.push_back({goal.entity, member});
    }
    std::sort(m_attackers.begin(), m_attackers.end(), [](const Attacker& left, const Attacker& right) {
        return left.enemy != right.enemy ? left.enemy->ID() < right.enemy->ID() : left.member->ID() < right.member->ID();
    });

    // The ones that attack one enemy share the directions around it.
    for (auto it = m_attackers.begin(); it != m_attackers.end();)
    {
        const CEntity* const enemy = it->enemy;
        m_temp_entities.clear();
        for (; it != m_attackers.end() && it->enemy == enemy; ++it)
            m_temp_entities.push_back(it->member);
        Attack_AssignTargetDir(m_temp_entities, enemy);
    }
}

const CMonsterSquad::ENTITY_VEC& CMonsterSquad::index_by_distance(const Fvector& place)
{
    m_temp_entities.clear();
    for (const auto& [member, goal] : m_goals)
    {
        if (member->g_Alive())
            m_temp_entities.push_back(member);
    }
    std::sort(m_temp_entities.begin(), m_temp_entities.end(), [&](const CEntity* left, const CEntity* right) {
        return left->Position().distance_to(place) < right->Position().distance_to(place);
    });
    u8 index = 0;
    for (CEntity* member : m_temp_entities)
        member->cast_entity_alive()->m_squad_index = ++index;
    return m_temp_entities;
}

void CMonsterSquad::set_rat_squad_index(const CEntity* m_enemy) { index_by_distance(m_enemy->Position()); }

void CMonsterSquad::set_squad_index(const CEntity* enemy, const Fvector& place)
{
    for (CEntity* member : index_by_distance(place))
        smart_cast<CBaseMonster&>(*member).SetEnemy(smart_cast<const CEntityAlive*>(enemy));
}

void CMonsterSquad::Attack_AssignTargetDir(ENTITY_VEC& members, const CEntity* enemy)
{
    _elem first;
    _elem last;

    lines.clear();

    // сортировать по убыванию расстояния от npc до врага
    const Fvector target_pos = place_for_pack(members, enemy);
    std::sort(members.begin(), members.end(), [&](const CEntity* left, const CEntity* right) {
        return left->Position().distance_to(target_pos) > right->Position().distance_to(target_pos);
    });
    if (members.empty())
        return;

    float delta_yaw = PI_MUL_2 / members.size();

    // обработать ближний элемент
    first.pE = members.back();
    first.p_from = first.pE->Position();
    first.yaw = 0;
    members.pop_back();

    lines.push_back(first);

    // обработать дальний элемент
    if (!members.empty())
    {
        last.pE = members[0];
        last.p_from = last.pE->Position();
        last.yaw = PI;
        members.erase(members.begin());

        lines.push_back(last);
    }

    float next_right_yaw = delta_yaw;
    float next_left_yaw = delta_yaw;

    // проходим с конца members в начало (начиная с наименьшего расстояния)
    while (!members.empty())
    {
        CEntity* pCur;

        pCur = members.back();
        members.pop_back();

        _elem cur_line;
        cur_line.p_from = pCur->Position();
        cur_line.pE = pCur;

        // определить cur_line.yaw

        float h1, p1, h2, p2;
        Fvector dir;
        dir.sub(target_pos, first.p_from);
        dir.getHP(h1, p1);
        dir.sub(target_pos, cur_line.p_from);
        dir.getHP(h2, p2);

        bool b_add_left = false;

        if (angle_normalize_signed(h2 - h1) > 0)
        { // right
            if ((next_right_yaw < PI) && !fsimilar(next_right_yaw, PI, PI / 60.f))
                b_add_left = false;
            else
                b_add_left = true;
        }
        else
        { // left
            if ((next_left_yaw < PI) && !fsimilar(next_left_yaw, PI, PI / 60.f))
                b_add_left = true;
            else
                b_add_left = false;
        }

        if (b_add_left)
        {
            cur_line.yaw = -next_left_yaw;
            next_left_yaw += delta_yaw;
        }
        else
        {
            cur_line.yaw = next_right_yaw;
            next_right_yaw += delta_yaw;
        }

        lines.push_back(cur_line);
    }

    // Пройти по всем линиям и заполнить таргеты у npc
    float first_h, first_p;
    Fvector d;
    d.sub(target_pos, first.p_from);
    d.getHP(first_h, first_p);

    for (u32 i = 0; i < lines.size(); i++)
    {
        SSquadCommand command;
        command.type = SC_ATTACK;
        command.entity = enemy;
        command.direction.setHP(first_h + lines[i].yaw, first_p);
        UpdateCommand(lines[i].pE, command);
    }
}

Fvector CMonsterSquad::calc_monster_target_dir(CBaseMonster* monster, const CEntity* enemy)
{
    VERIFY(monster);
    VERIFY(enemy);

    const bool own_enemy = monster->EnemyMan.get_enemy() == enemy;
    const Fvector enemy_pos = own_enemy ? monster->EnemyMan.known_position() : enemy->Position();
    Fvector home2enemy = enemy_pos;
    home2enemy.sub(monster->Home->get_home_point());

    const float home2enemy_mag = home2enemy.magnitude();

    // enemy pos == home pos?
    const float near_zero = 0.00001f;
    if (home2enemy_mag < near_zero)
    {
        Fvector enemy2monster = monster->Position();
        enemy2monster.sub(enemy_pos);
        const float enemy2monster_mag = enemy2monster.magnitude();
        // monster pos == enemy pos?
        if (enemy2monster_mag < near_zero)
        {
            VERIFY2(false, "Enemy and Monster should not have same pos!");
            Fvector dir = {1.f, 0.f, 0.f}; // happy with random dir then :)
            return dir;
        }

        enemy2monster.normalize();
        return enemy2monster;
    }

    const u8 squad_size = squad_alife_count();
    VERIFY(squad_size);

    u8 squad_index = get_index(monster);
    if (squad_index == u8(-1))
    {
        squad_index = 0; // XXX: is it correct?
    }

    float heading, pitch;
    home2enemy.getHP(heading, pitch);

    // 2pi * index/num - encircle
    heading += M_PI * 2.f * squad_index / squad_size;
    heading = angle_normalize(heading);

    Fvector dir;
    dir.setHP(heading, pitch);
    dir.normalize();

    return dir;
}

void CMonsterSquad::assign_monsters_target_dirs(ENTITY_VEC& members, const CEntity* enemy)
{
    for (auto i = members.begin(), e = members.end(); i != e; ++i)
    {
        CBaseMonster* monster = smart_cast<CBaseMonster*>(*i);
        SSquadCommand command;
        command.type = SC_ATTACK;
        command.entity = enemy;
        command.direction = calc_monster_target_dir(monster, enemy);
        UpdateCommand(monster, command);
    }
}
