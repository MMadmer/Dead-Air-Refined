#pragma once
#include "ai_monster_defs.h"
#include "monster_beliefs.h"

class CBaseMonster;

class CMonsterEnemyManager
{
    CBaseMonster* monster{};

    const CEntityAlive* enemy{};
    const CEntityAlive* prev_enemy{};

    // The last word of the enemy and, for a mutant that goes by what it knows, where that word leads now.
    Perception::Belief m_belief;
    Fvector m_place{};
    u32 m_place_vertex{};
    Fvector prev_enemy_position;

    Flags16 flags;
    bool forced{};

    EDangerType danger_type{ eNone };

    // node, where monster saw enemy last time
    u32 my_vertex_enemy_last_seen{ u32(-1) };
    // node, of enemy (its always valid unlike vertex)
    u32 enemy_vertex_enemy_last_seen{ u32(-1) };

    u32 m_time_updated{};
    u32 m_time_start_see_enemy{};

public:
    CMonsterEnemyManager();

    void init_external(CBaseMonster* m);
    void reinit();

    void update();

    void force_enemy(const CEntityAlive* enemy);
    void unforce_enemy();

    [[nodiscard]] const CEntityAlive* get_enemy() const { return enemy; }

    [[nodiscard]] EDangerType get_danger_type() const { return danger_type; }

    // Where the monster takes the enemy to be now: whatever goes for him goes there. What touches him asks him.
    [[nodiscard]] Fvector known_position() const;
    [[nodiscard]] u32 known_vertex() const;
    // What the monster tells its kin of the enemy.
    [[nodiscard]] Perception::Estimate word() const;

    // Where he was at the last word of him; the vertex is none when he was only heard.
    [[nodiscard]] const Fvector& get_enemy_position() const { return m_belief.e.pos; }

    [[nodiscard]] u32 get_enemy_vertex() const { return m_belief.e.vertex; }

    [[nodiscard]] TTime get_enemy_time_last_seen() const { return m_belief.e.t_observed; }

    [[nodiscard]] Flags16& get_flags() { return flags; }

    [[nodiscard]] const Flags16& get_flags() const { return flags; }

    [[nodiscard]] bool see_enemy_now() const;
    [[nodiscard]] bool see_enemy_now(const CEntityAlive* enemy) const;
    [[nodiscard]] bool see_enemy_recently() const;
    [[nodiscard]] bool see_enemy_recently(const CEntityAlive* enemy) const;
    [[nodiscard]] bool enemy_see_me_now() const;

    // вернуть количество врагов
    [[nodiscard]] size_t get_enemies_count() const;

    [[nodiscard]] bool is_faced(const CEntityAlive* object0, const CEntityAlive* object1);

    [[nodiscard]] bool is_enemy(const CEntityAlive* obj) const;

    // обновить врага в соответствии с врагом у monster
    void transfer_enemy(CBaseMonster* friend_monster);

    [[nodiscard]] u32 get_my_vertex_enemy_last_seen() const { return my_vertex_enemy_last_seen; }
    [[nodiscard]] u32 get_enemy_vertex_enemy_last_seen() const { return enemy_vertex_enemy_last_seen; }
    [[nodiscard]] u32 see_enemy_duration() const;

private:
    const CEntityAlive* m_script_enemy{};

public:
    const CEntityAlive* get_script_enemy() const { return m_script_enemy; }
    void script_enemy();
    void script_enemy(const CEntityAlive& enemy);

    void remove_links(const IGameObject* O);

private:
    void recall();
    void foresee();
};
