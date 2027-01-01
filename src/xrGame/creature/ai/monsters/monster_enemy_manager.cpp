#include "StdAfx.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/ai_monsters_misc.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "object/visual_memory_manager.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "alife/ai_trace.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/monster_beliefs.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "base/ai_space.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "level/vision_client.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_senses.ltx
struct Weighing
{
    float standing_speed, fast_speed;
    float weighed_within;

    void Read(const Tuning::Section& in)
    {
        in(standing_speed, "standing_speed");
        in(fast_speed, "fast_speed");
        in(weighed_within, "weighed_within");
    }
};
const Tuning::Table<Weighing> g_weighing{"engine_beast_belief"};

constexpr u16 movement_flags = FLAG_ENEMY_STANDING | FLAG_ENEMY_GO_CLOSER | FLAG_ENEMY_GO_FARTHER |
    FLAG_ENEMY_GO_CLOSER_FAST | FLAG_ENEMY_GO_FARTHER_FAST;
} // namespace

CMonsterEnemyManager::CMonsterEnemyManager()
{
    flags.zero();

}

void CMonsterEnemyManager::init_external(CBaseMonster* m)
{
    monster = m;
}

void CMonsterEnemyManager::update()
{
    if (m_script_enemy && (m_script_enemy->getDestroy() || !m_script_enemy->g_Alive()))
    {
        script_enemy();
    }
    if (forced)
    {
        // проверить валидность force-объекта
        if (!enemy || enemy->getDestroy() || !enemy->g_Alive())
        {
            enemy = nullptr;
            return;
        }
    }
    else
    {
        if (m_script_enemy)
        {
            enemy = m_script_enemy;
        }
        else
        {
            const Perception::Belief* best = monster->EnemyMemory.best();
            enemy = best ? MonsterBeliefs::creature(*best) : nullptr;
        }
        recall();
    }

    if (!enemy)
    {
        return;
    }

    // обновить информацию о враге в соответствии со звуковой информацией
    if (monster->SoundMemory.IsRememberSound())
    {
        SoundElem sound_elem;
        if (monster->SoundMemory.get_sound_from_object(enemy, sound_elem))
        {
            if (sound_elem.time > m_belief.e.t_observed)
            {
                m_belief.e.pos = sound_elem.position;
                m_belief.e.vertex = u32(-1);
                m_belief.e.t_observed = sound_elem.time;
                const bool shot = sound_elem.type == WEAPON_SHOOTING;
                m_belief.e.source = shot ? Perception::Source::heard_shot : Perception::Source::heard_step;
            }
        }
    }

    // проверить видимость
    const bool enemy_see_me = is_faced(enemy, monster);

    // обновить опасность врага
    danger_type = eNone;

    switch (dwfChooseAction(0, monster->panic_threshold(), 0.f, 0.f, 0.f, monster->g_Team(), monster->g_Squad(),
        monster->g_Group(), 0, 1, 2, 3, 4, monster, g_weighing->weighed_within))
    {
    case 4:
    case 3:
    case 2:
    case 1: danger_type = eStrong; break;
    case 0: danger_type = eWeak; break;
    }

    // обновить флаги
    const u16 last_movement = flags.get() & movement_flags;
    flags.zero();

    if ((prev_enemy == enemy) && (m_belief.e.t_observed != Device.dwTimeGlobal))
        flags._or (FLAG_ENEMY_LOST_SIGHT);
    if (prev_enemy && !prev_enemy->g_Alive())
        flags._or (FLAG_ENEMY_DIE);
    if (!enemy_see_me)
        flags._or (FLAG_ENEMY_DOESNT_SEE_ME);

    if (prev_enemy == enemy)
    {
        const u32 elapsed = time() - m_time_updated;
        if (!elapsed) // asked again at the same moment
            flags._or (last_movement);
        else
        {
            const Fvector monster_position = monster->Position();
            const float dist_now = m_belief.e.pos.distance_to(monster_position);
            const float dist_prev = prev_enemy_position.distance_to(monster_position);
            const float speed = _abs(dist_now - dist_prev) * 1000.f / float(elapsed);

            if (speed < g_weighing->standing_speed)
                flags._or (FLAG_ENEMY_STANDING);
            else
            {
                flags._or (dist_now < dist_prev ? FLAG_ENEMY_GO_CLOSER : FLAG_ENEMY_GO_FARTHER);
                if (speed > g_weighing->fast_speed)
                    flags._or (dist_now < dist_prev ? FLAG_ENEMY_GO_CLOSER_FAST : FLAG_ENEMY_GO_FARTHER_FAST);
            }
        }

        if (flags.is(FLAG_ENEMY_STANDING) && flags.is(FLAG_ENEMY_DOESNT_SEE_ME))
            flags._or (FLAG_ENEMY_DOESNT_KNOW_ABOUT_ME);
    }
    else
        flags._or (FLAG_ENEMY_STATS_NOT_READY);

    // сохранить текущего врага
    if (prev_enemy != enemy && AiTrace::tracing())
        AiTrace::put(AiTrace::Event::Enemy, monster->ID(), enemy->ID(), prev_enemy ? prev_enemy->ID() : AiTrace::none);
    prev_enemy = enemy;
    prev_enemy_position = m_belief.e.pos;

    if (enemy && see_enemy_now())
    {
        my_vertex_enemy_last_seen = monster->ai_location().level_vertex_id();

        if (m_time_start_see_enemy == 0)
            m_time_start_see_enemy = time();
    }
    else
        m_time_start_see_enemy = 0;

    m_time_updated = time();
    foresee();
}

void CMonsterEnemyManager::recall()
{
    if (!enemy)
        return;
    if (const Perception::Belief* held = monster->EnemyMemory.belief(enemy->ID()))
        m_belief = *held;
    else
    {
        // An enemy a script names and the monster has never met.
        m_belief = {};
        m_belief.e = MonsterBeliefs::present(*enemy, Perception::Source::script);
        m_belief.e.t_observed = 0;
    }
}

void CMonsterEnemyManager::foresee()
{
    if (monster->omniscient())
        return;
    if (see_enemy_now())
    {
        m_place = enemy->Position();
        m_place_vertex = enemy->ai_location().level_vertex_id();
        return;
    }
    m_place = Perception::place_at(m_belief, Device.dwTimeGlobal, MonsterBeliefs::usual->foresight);
    m_place_vertex = m_belief.e.vertex;
    const CLevelGraph& graph = ai().level_graph();
    if (!graph.valid_vertex_id(m_place_vertex) || !graph.inside(m_place_vertex, m_place))
        m_place_vertex = graph.vertex(m_place_vertex, m_place);
}

Fvector CMonsterEnemyManager::known_position() const
{
    return monster->knows_place_of(*enemy) ? enemy->Position() : m_place;
}

u32 CMonsterEnemyManager::known_vertex() const
{
    return monster->knows_place_of(*enemy) ? enemy->ai_location().level_vertex_id() : m_place_vertex;
}

Perception::Estimate CMonsterEnemyManager::word() const
{
    Perception::Estimate word = m_belief.e;
    word.source = Perception::Source::kin;
    word.reporter = monster->ID();
    return word;
}

void CMonsterEnemyManager::force_enemy(const CEntityAlive* enemy)
{
    this->enemy = enemy;
    m_belief = {};
    m_belief.e = MonsterBeliefs::present(*enemy, Perception::Source::script);

    forced = true;

    update();
}

void CMonsterEnemyManager::unforce_enemy()
{
    forced = false;

    update();
}

size_t CMonsterEnemyManager::get_enemies_count() const
{
    return monster->EnemyMemory.count();
}

void CMonsterEnemyManager::reinit()
{
    enemy = nullptr;
    m_belief = {};
    flags.zero();
    forced = false;
    prev_enemy = nullptr;
    danger_type = eNone;

    my_vertex_enemy_last_seen = monster->ai_location().level_vertex_id();

    m_time_updated = 0;
    m_time_start_see_enemy = 0;

    script_enemy();
}

bool CMonsterEnemyManager::see_enemy_now() const
{
    return monster->memory().visual().visible_right_now(enemy);
}

bool CMonsterEnemyManager::see_enemy_now(const CEntityAlive* enemy) const
{
    return monster->memory().visual().visible_right_now(enemy);
}

bool CMonsterEnemyManager::enemy_see_me_now() const
{
    if (Actor() == enemy)
    {
        return Actor()->memory().visual().visible_right_now(monster);
    }

    if (const CCustomMonster* cm = const_cast<CEntityAlive*>(enemy.get())->cast_custom_monster())
    {
        return cm->memory().visual().visible_right_now(monster);
    }

    return false;
}

bool CMonsterEnemyManager::is_faced(const CEntityAlive* object0, const CEntityAlive* object1)
{
    if (object0->Position().distance_to(object1->Position()) > object0->ffGetRange())
    {
        return false;
    }

    Fvector tPosition = object0->Position();

    float yaw1 = object0->Orientation().yaw;
    float pitch1 = object0->Orientation().pitch;
    float fYawFov = angle_normalize_signed(object0->ffGetFov() * PI / 180.f);
    fYawFov = angle_normalize_signed((_abs(fYawFov) + _abs(atanf(1.f / tPosition.distance_to(object1->Position())))) / 2.f);
    float fPitchFov = angle_normalize_signed(fYawFov * 1.f);
    tPosition.sub(object1->Position());
    tPosition.mul(-1);
    if (const CCustomMonster* const creature = smart_cast<const CCustomMonster*>(object0))
        tPosition = creature->drive().to_level(tPosition);
    float yaw2, pitch2;
    tPosition.getHP(yaw2, pitch2);
    yaw1 = angle_normalize_signed(yaw1);
    pitch1 = angle_normalize_signed(pitch1);
    yaw2 = angle_normalize_signed(yaw2);
    pitch2 = angle_normalize_signed(pitch2);

    return angle_difference(yaw1, yaw2) <= fYawFov && angle_difference(pitch1, pitch2) <= fPitchFov;
}

bool CMonsterEnemyManager::is_enemy(const CEntityAlive* obj) const
{
    return monster->g_Team() != obj->g_Team() && monster->is_relation_enemy(obj) && obj->g_Alive() &&
        !HeldFire::between(*monster, *obj);
}

void CMonsterEnemyManager::transfer_enemy(CBaseMonster* friend_monster)
{
    // если у friend_monster нет врага
    if (!friend_monster->EnemyMan.get_enemy())
        return;

    monster->EnemyMemory.learn(*friend_monster->EnemyMan.get_enemy(), friend_monster->EnemyMan.word());
}

u32 CMonsterEnemyManager::see_enemy_duration() const
{
    return ((m_time_start_see_enemy == 0) ? 0 : (time() - m_time_start_see_enemy));
}

void CMonsterEnemyManager::script_enemy()
{
    m_script_enemy = nullptr;
}

void CMonsterEnemyManager::script_enemy(const CEntityAlive& enemy)
{
    m_script_enemy = &enemy;
}
