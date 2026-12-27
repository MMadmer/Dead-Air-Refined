#pragma once

class CBaseMonster;
class CEntityAlive;

#define HIT_STACK_SIZE 2

class CMeleeChecker
{
private:
    CBaseMonster* m_object;

    // ltx parameters
    float m_min_attack_distance;
    float m_max_attack_distance;
    float m_as_min_dist;
    float m_as_step;

    bool m_hit_stack[HIT_STACK_SIZE];

    float m_current_min_distance;

    // How near its strikes want it, whatever the parameters say; and who it cannot come so near to, on a crate or behind a
    // rail, is struck at from where the parameters let it.
    float m_reach{flt_max};
    float m_touches{flt_max}; // m, from farther off none of them meets him
    float m_nearest{}; // m, how near it has come to him
    u32 m_nearer_time{}; // when it last came nearer
    u32 m_asked_time{};
    u16 m_enemy{u16(-1)};
    bool m_kept_off{};

public:
    void init_external(CBaseMonster* obj) { m_object = obj; }
    IC void load(LPCSTR section);

    // From how far every strike of its attack is sure to land: the table of blows is known, and so is the body.
    void learn_reach();

    // инициализировано состояние атаки
    IC void init_attack();
    void on_hit_attempt(bool hit_success);

    // To be compared with the two distances below.
    float distance_to_enemy(const CEntityAlive* enemy);

    float get_min_distance() const;
    float get_max_distance() const;

    bool can_start_melee(const CEntityAlive* enemy);
    bool should_stop_melee(const CEntityAlive* enemy);
    // As near as the parameters want it, for what is no strike.
    bool is_near(const CEntityAlive* enemy) const;

private:
    void follow(const CEntityAlive& enemy, float distance);
};

#include "creature/ai/monsters/melee_checker_inline.h"
