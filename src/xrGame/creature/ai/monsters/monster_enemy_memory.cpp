#include "pch_script.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "player/Actor.h"
#include "player/actor_memory.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/object_manager.h"
#include "level/vision_client.h"
#include "xrCore/Tuning.h"
#include "xrEngine/ObjectRef.h"

using Perception::Belief;
using Perception::Source;

extern CActor* g_actor;

namespace
{
// configs\engine\beast_senses.ltx
struct Feeling
{
    u32 fresh_hit, fresh_sound; // ms
    float feel_height;

    void Read(const Tuning::Section& in)
    {
        in(fresh_hit, "fresh_hit");
        in(fresh_sound, "fresh_sound");
        in(feel_height, "feel_height");
    }
};
const Tuning::Table<Feeling> g_feeling{"engine_beast_belief"};
} // namespace

void CMonsterEnemyMemory::init_external(CBaseMonster* M, u32 lifetime_ms)
{
    monster = M;
    m_lifetime_ms = lifetime_ms;
}

void CMonsterEnemyMemory::update()
{
    VERIFY(monster->g_Alive());

    const Fvector& own = monster->Position();
    const u32 now = Device.dwTimeGlobal;
    const CEnemyManager& enemies = monster->memory().enemy();
    const CVisualMemoryManager& sight = monster->memory().visual();

    CMonsterHitMemory& hits = monster->HitMemory;
    if (hits.is_hit() && now < hits.get_last_hit_time() + g_feeling->fresh_hit)
    {
        const CEntityAlive* enemy = smart_cast<const CEntityAlive*>(hits.get_last_hit_object());
        if (enemy && monster->CCustomMonster::useful(&enemies, enemy) &&
            own.distance_to(enemy->Position()) < monster->get_feel_enemy_who_just_hit_max_distance())
        {
            learn(*enemy, Source::hit);
            monster->on_enemy_at_hand();
        }
    }

    // An enemy is told by its dangerous sound when it is near and sees the monster.
    if (monster->SoundMemory.IsRememberSound())
    {
        SoundElem sound;
        bool dangerous;
        monster->SoundMemory.GetSound(sound, dangerous);
        const CEntityAlive* enemy =
            dangerous && now < sound.time + g_feeling->fresh_sound ?
            smart_cast<const CEntityAlive*>(sound.who.get()) :
            nullptr;
        const CVisualMemoryManager* const enemy_sight = enemy ? enemy->visual_memory() : nullptr;
        if (enemy_sight && monster->CCustomMonster::useful(&enemies, enemy) &&
            _abs(own.y - enemy->Position().y) < g_feeling->feel_height &&
            own.distance_to_xz(enemy->Position()) < monster->get_feel_enemy_who_made_sound_max_distance() &&
            enemy_sight->visible_now(monster))
        {
            learn(*enemy, Source::heard_shot);
            monster->on_enemy_at_hand();
        }
    }

    const float feel_distance = monster->kind().traits.scent ? monster->get_feel_enemy_max_distance() : 0.f;
    for (const CEntityAlive* enemy : enemies.objects())
    {
        if (sight.visible_now(enemy))
            learn(*enemy, Source::seen);
        else if (own.distance_to(enemy->Position()) < feel_distance)
            learn(*enemy, Source::scent);
    }

    // The player is felt when he looks at the monster from near by.
    if (const CActor* actor = g_actor; actor && own.distance_to_xz(actor->Position()) < feel_distance &&
        _abs(own.y - actor->Position().y) < g_feeling->feel_height && enemies.is_useful(actor) &&
        actor->memory().visual().visible_now(monster))
    {
        learn(*actor, Source::scent);
    }

    m_beliefs.review([&](Belief& belief) {
        const CEntityAlive* enemy = MonsterBeliefs::creature(belief);
        belief.enemy = enemy && enemy->g_Alive() && belief.e.t_observed + m_lifetime_ms >= now &&
            enemy->g_Team() != monster->g_Team() && enemies.is_useful(enemy);
        return belief.enemy;
    });
}

void CMonsterEnemyMemory::learn(const CEntityAlive& enemy, Source source)
{
    learn(enemy, MonsterBeliefs::present(enemy, source));
}

void CMonsterEnemyMemory::learn(const CEntityAlive& enemy, const Perception::Estimate& estimate)
{
    MonsterBeliefs::learn(m_beliefs, enemy, estimate);
}

float CMonsterEnemyMemory::danger(const Belief& belief) const
{
    const CEntityAlive* enemy = belief.enemy ? MonsterBeliefs::creature(belief) : nullptr;
    if (!enemy)
        return 0.f;
    const int relation = u8(monster->tfGetRelationType(enemy));
    return float(1 + relation * relation * relation) / (1.f + monster->Position().distance_to(belief.e.pos));
}

const Belief* CMonsterEnemyMemory::best() const
{
    const Belief* found = nullptr;
    float most = 0.f;
    bool at_home = false;
    for (const Belief& belief : m_beliefs)
    {
        const float value = danger(belief);
        if (value <= 0.f)
            continue;
        const bool home = monster->Home->at_home(belief.e.pos);
        if (!found || (home != at_home ? home : value > most))
        {
            found = &belief;
            most = value;
            at_home = home;
        }
    }
    return found;
}

Fvector CMonsterEnemyMemory::place(const CEntityAlive& enemy) const
{
    const Belief* held = monster->knows_place_of(enemy) ? nullptr : belief(enemy.ID());
    return held ? Perception::place_at(*held, Device.dwTimeGlobal, MonsterBeliefs::usual->foresight) : enemy.Position();
}
