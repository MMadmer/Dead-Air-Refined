#include "StdAfx.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrEngine/ObjectRef.h"

void CMonsterHitMemory::init_external(CBaseMonster* M, TTime mem_time)
{
    monster = M;
    time_memory = mem_time;
}

void CMonsterHitMemory::update()
{
    // удалить устаревшие hits
    remove_non_actual();
}

bool CMonsterHitMemory::is_hit(const IGameObject* pO)
{
    return std::find(m_hits.begin(), m_hits.end(), pO) != m_hits.end();
}

void CMonsterHitMemory::add_hit(IGameObject* who, EHitSide side)
{
    forget_lost();

    SMonsterHit new_hit_info
    {
        .object = who,
        .position = monster->Position(),
        .time = Device.dwTimeGlobal,
        .side = side,
    };

    if (const auto it = std::find(m_hits.begin(), m_hits.end(), who); it == m_hits.end())
        m_hits.emplace_back(new_hit_info);
    else
        *it = new_hit_info;
}

struct predicate_old_hit
{
    TTime cur_time;
    TTime mem_time;

    predicate_old_hit(TTime mem_time, TTime cur_time)
    {
        this->cur_time = cur_time;
        this->mem_time = mem_time;
    }

    IC bool operator()(const SMonsterHit& hit_info) const
    {
        if (hit_info.object.lost() || (mem_time + hit_info.time) < cur_time)
            return true;
        if (hit_info.object)
        {
            CEntityAlive* entity = smart_cast<CEntityAlive*>(hit_info.object.get());
            if (entity && !entity->g_Alive())
                return true;
        }
        return false;
    }
};

void CMonsterHitMemory::remove_non_actual()
{
    m_hits.erase(std::remove_if(m_hits.begin(), m_hits.end(), predicate_old_hit(time_memory, Device.dwTimeGlobal)),
        m_hits.end());
}

Fvector CMonsterHitMemory::get_last_hit_dir()
{
    const CreatureDrive& drive = monster->drive();
    Fvector dir = drive.to_level(monster->Direction());

    // найти последний по времени хит
    SMonsterHit last_hit;
    last_hit.time = 0;
    last_hit.side = eSideFront;

    for (u32 i = 0; i < m_hits.size(); i++)
    {
        if (m_hits[i].time > last_hit.time)
            last_hit = m_hits[i];
    }

    // если есть хит, вычислить направление
    if (last_hit.time != 0)
    {
        float h, p;
        dir.getHP(h, p);

        switch (last_hit.side)
        {
        case eSideBack: h += PI; break;
        case eSideLeft: h += PI_DIV_2; break;
        case eSideRight: h -= PI_DIV_2; break;
        default: break;
        }

        dir.setHP(h, p);
        dir.normalize();
    }

    return drive.from_level(dir);
}

TTime CMonsterHitMemory::get_last_hit_time() const
{
    SMonsterHit last_hit;
    last_hit.time = 0;

    for (u32 i = 0; i < m_hits.size(); i++)
    {
        if (m_hits[i].time > last_hit.time)
            last_hit = m_hits[i];
    }

    return last_hit.time;
}

IGameObject* CMonsterHitMemory::get_last_hit_object() const
{
    SMonsterHit last_hit;
    last_hit.time = 0;

    for (u32 i = 0; i < m_hits.size(); i++)
    {
        if (m_hits[i].time > last_hit.time)
            last_hit = m_hits[i];
    }

    return last_hit.object;
}

Fvector CMonsterHitMemory::get_last_hit_position() const
{
    SMonsterHit last_hit;
    last_hit.time = 0;
    last_hit.position.set(0.f, 0.f, 0.f);

    for (u32 i = 0; i < m_hits.size(); i++)
    {
        if (m_hits[i].time > last_hit.time)
            last_hit = m_hits[i];
    }

    return last_hit.position;
}

struct predicate_old_info
{
    const IGameObject* object;

    predicate_old_info(const IGameObject* obj) : object(obj) {}
    IC bool operator()(const SMonsterHit& hit_info) const { return (object == hit_info.object); }
};

void CMonsterHitMemory::remove_hit_info(const IGameObject* obj)
{
    m_hits.erase(std::remove_if(m_hits.begin(), m_hits.end(), predicate_old_info(obj)), m_hits.end());
}

void CMonsterHitMemory::forget_lost() { erase_lost(m_hits, &SMonsterHit::object); }
