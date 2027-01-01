////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_manager.cpp
//	Created 	: 11.02.2005
//  Modified 	: 11.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger manager
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/danger_manager.h"
#include "creature/CustomMonster.h"
#include "base/memory_space.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "player/Actor.h"
#include "Common/object_broker.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/da_ai_knowledge.h"
#include "alife/ai_trace.h"
#include "creature/danger_object.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"
#include "xrCore/Tuning.h"

namespace
{
struct DangerWeights
{
    float ricochet, shot_heard, other_hit, other_died, corpse, hit, grenade, enemy_heard, freshness;

    void Read(const Tuning::Section& in)
    {
        in(ricochet, "ricochet");
        in(shot_heard, "shot_heard");
        in(other_hit, "other_hit");
        in(other_died, "other_died");
        in(corpse, "corpse");
        in(hit, "hit");
        in(grenade, "grenade");
        in(enemy_heard, "enemy_heard");
        in(freshness, "freshness");
    }
};
const Tuning::Table<DangerWeights> g_danger_weights{"engine_dangers"};
} // namespace

struct CRemoveByTimePredicate
{
    u32 m_time_line;
    CDangerManager* m_manager;

    IC CRemoveByTimePredicate(u32 time_line, CDangerManager* manager)
    {
        m_time_line = time_line;
        VERIFY(manager);
        m_manager = manager;
    }

    IC bool operator()(const CDangerObject& object) const
    {
        if (object.time() < m_time_line)
        {
            if (object.object() && (object.type() == CDangerObject::eDangerTypeFreshEntityCorpse))
                m_manager->ignore(object.object());

            return (true);
        }

        if (!object.object())
            return (false);

        if (!m_manager->useful(object))
        {
            if ((object.type() == CDangerObject::eDangerTypeFreshEntityCorpse))
                m_manager->ignore(object.object());

            return (true);
        }

        return (false);
    }
};

CDangerManager::~CDangerManager() {}
void CDangerManager::Load(LPCSTR section) {}
void CDangerManager::reinit()
{
    m_objects.clear();
    m_ignored.clear();
    m_time_line = 0;
    m_selected = nullptr;
}

void CDangerManager::reload(LPCSTR section) {}
void CDangerManager::update()
{
    forget_lost();

    m_objects.erase(
        std::remove_if(m_objects.begin(), m_objects.end(), CRemoveByTimePredicate(time_line(), this)), m_objects.end());

    float result = flt_max;
    m_selected = nullptr;
    OBJECTS::const_iterator I = m_objects.begin();
    OBJECTS::const_iterator E = m_objects.end();
    for (; I != E; ++I)
    {
        float value = do_evaluate(*I);
        if (result > value)
        {
            result = value;
            m_selected = &*I;
        }
    }
    if (m_selected && AiTrace::tracing())
    {
        const CGameObject* source = m_selected->object();
        AiTrace::put(AiTrace::Event::Danger, m_object->ID(), m_selected->type(),
            source ? source->ID() : AiTrace::none, m_selected->time());
    }
}

void CDangerManager::remove(const CDangerObject& object)
{
    // The selected one points into the list; the one to remove may be of the list too.
    m_selected = nullptr;
    std::erase_if(m_objects, [removed = object](const CDangerObject& danger) { return danger == removed; });
    update();
}

void CDangerManager::forget_lost()
{
    std::erase_if(m_ignored, [](const ObjectHandle object) { return !g_objects.holds(object); });

    const auto lost = [](const CDangerObject& danger) { return danger.lost(); };
    if (m_selected)
    {
        const auto place = m_objects.begin() + (m_selected - m_objects.data());
        m_selected = lost(*place) ? nullptr : m_selected - std::count_if(m_objects.begin(), place, lost);
    }
    std::erase_if(m_objects, lost);
}

bool CDangerManager::useful(const CDangerObject& object) const
{
    // The sound outlives the one who made it.
    if (object.type() == CDangerObject::eDangerTypeEnemySound && object.object() && !object.object()->g_Alive())
        return (false);

    if (object.object() && !object.dependent_object())
    {
        IGNORED::const_iterator I = std::find(m_ignored.begin(), m_ignored.end(), handle_of(object.object()));
        if (I != m_ignored.end())
            return (false);
    }

    if (object.time() >= time_line())
        return (true);

    return (false);
}

bool CDangerManager::is_useful(const CDangerObject& object) const { return (m_object->useful(this, object)); }
float CDangerManager::evaluate(const CDangerObject& object) const { return (m_object->evaluate(this, object)); }
float CDangerManager::do_evaluate(const CDangerObject& object) const
{
    float result = 0.f;
    switch (object.type())
    {
    case CDangerObject::eDangerTypeBulletRicochet:
    { // I perceived bullet(knife) ricochet
        result += g_danger_weights->ricochet;
        break;
    }
    case CDangerObject::eDangerTypeAttackSound:
    { // someone is shooting
        result += g_danger_weights->shot_heard;
        break;
    }
    case CDangerObject::eDangerTypeEntityAttacked:
    { // someone is hit
        result += g_danger_weights->other_hit;
        break;
    }
    case CDangerObject::eDangerTypeEntityDeath:
    { // someone becomes dead
        result += g_danger_weights->other_died;
        break;
    }
    case CDangerObject::eDangerTypeFreshEntityCorpse:
    { // I see a corpse
        result += g_danger_weights->corpse;
        break;
    }
    case CDangerObject::eDangerTypeAttacked:
    { // someone is attacked
        result += g_danger_weights->hit;
        break;
    }
    case CDangerObject::eDangerTypeGrenade:
    { // grenade to explode nearby
        result += g_danger_weights->grenade;
        break;
    }
    case CDangerObject::eDangerTypeEnemySound:
    { // grenade to explode nearby
        result += g_danger_weights->enemy_heard;
        break;
    }
    default: NODEFAULT;
    }

    result *= g_danger_weights->freshness;
    result += float(Device.dwTimeGlobal - object.time());

    return (result);
}

void CDangerManager::add(const CVisibleObject& object)
{
    // Destroyed-but-not-yet-released objects still flow through memory managers for a few frames.
    if (!object.m_object || !object.m_enabled || object.m_object->getDestroy())
        return;

    const CEntityAlive* obj = smart_cast<const CEntityAlive*>(object.m_object.get());
    if (obj && !obj->g_Alive() && (obj->killer_id() != ALife::_OBJECT_ID(-1)))
    {
        add(CDangerObject(obj, obj->Position(), object.m_level_time, CDangerObject::eDangerTypeFreshEntityCorpse,
            CDangerObject::eDangerPerceiveTypeVisual));
        return;
    }
}

void CDangerManager::add(const CSoundObject& object)
{
    // m_object is legitimately null for sourceless sounds (the INJURING branch handles that), so
    // only a destroyed source is rejected here.
    if (!object.m_enabled || (object.m_object && object.m_object->getDestroy()))
        return;

    const CEntityAlive* obj = smart_cast<const CEntityAlive*>(object.m_object.get());

    if ((object.m_sound_type & SOUND_TYPE_BULLET_HIT) == SOUND_TYPE_BULLET_HIT)
    {
        add(CDangerObject(obj, object.m_object_params.m_position, object.m_level_time,
            CDangerObject::eDangerTypeBulletRicochet, CDangerObject::eDangerPerceiveTypeSound));
        return;
    }

    if ((object.m_sound_type & SOUND_TYPE_WEAPON_SHOOTING) == SOUND_TYPE_WEAPON_SHOOTING)
    {
        add(CDangerObject(obj, object.m_object_params.m_position, object.m_level_time,
            CDangerObject::eDangerTypeAttackSound, CDangerObject::eDangerPerceiveTypeSound));
        return;
    }

    if ((object.m_sound_type & SOUND_TYPE_INJURING) == SOUND_TYPE_INJURING)
    {
        bool do_add = true;
        if (object.m_object)
        {
            const CActor* actor = smart_cast<const CActor*>(object.m_object.get());
            if (actor && !m_object->is_relation_enemy(actor))
                do_add = false;
        }
        if (do_add)
            add(CDangerObject(obj, object.m_object_params.m_position, object.m_level_time,
                CDangerObject::eDangerTypeEntityAttacked, CDangerObject::eDangerPerceiveTypeSound));
        return;
    }

    if ((object.m_sound_type & SOUND_TYPE_DYING) == SOUND_TYPE_DYING)
    {
        add(CDangerObject(obj, object.m_object_params.m_position, object.m_level_time,
            CDangerObject::eDangerTypeEntityDeath, CDangerObject::eDangerPerceiveTypeSound));
        return;
    }

    if (obj && m_object->is_relation_enemy(obj) && !HeldFire::between(*m_object, *obj))
    {
        add(CDangerObject(obj, object.m_object_params.m_position, object.m_level_time,
            CDangerObject::eDangerTypeEnemySound, CDangerObject::eDangerPerceiveTypeSound));
        return;
    }
}

void CDangerManager::add(const CHitObject& object)
{
    if (!object.m_object || !object.m_enabled || object.m_object->getDestroy())
        return;

    if (fis_zero(object.m_amount))
        return;

    if (object.m_object->ID() == m_object->ID())
        return;

    const CEntityAlive* obj = smart_cast<const CEntityAlive*>(object.m_object.get());
    // A non-CEntityAlive hitter (physics debris) fails the cast, and obj is dereferenced right away.
    if (!obj)
        return;
    // A stalker's attacked danger stays where the hit placed it (the entry holds its estimate); the stock read
    // followed the attacker's live position on every memory update.
    const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(m_object);
    const Fvector& position =
        stalker && DaAi::Know::active(*stalker) ? object.m_object_params.m_position : obj->Position();
    add(CDangerObject(obj, position, object.m_level_time, CDangerObject::eDangerTypeAttacked,
        CDangerObject::eDangerPerceiveTypeHit));
}

void CDangerManager::add(const CDangerObject& object)
{
    if (m_object->memory().enemy().selected() && object.object()) // && !object.object()->g_Alive())
        ignore(object.object());

    if (!is_useful(object))
        return;

    OBJECTS::iterator I = std::find(m_objects.begin(), m_objects.end(), object);
    if (I != m_objects.end())
    {
        *I = object;
        return;
    }

    // A stalker's own estimates add dangers between two updates (after the selection was made): the push may move the
    // storage, so the selection is re-pointed at the same entry instead of dangling until the next update.
    const std::ptrdiff_t selected = m_selected ? m_selected - m_objects.data() : -1;
    m_objects.push_back(object);
    if (selected >= 0)
        m_selected = &m_objects[selected];
}

void CDangerManager::ignore(const CGameObject* object)
{
    VERIFY(object);
    const ObjectHandle handle = handle_of(object);
    IGNORED::const_iterator I = std::find(m_ignored.begin(), m_ignored.end(), handle);
    if (I != m_ignored.end())
        return;

    m_ignored.push_back(handle);
}

void CDangerManager::save(NET_Packet& packet) const
{
    xr_vector<ALife::_OBJECT_ID> ids;
    ids.reserve(m_ignored.size());
    for (const ObjectHandle object : m_ignored)
        ids.push_back(object.id);
    save_data(ids, packet);
}

void CDangerManager::load(IReader& packet)
{
    xr_vector<ALife::_OBJECT_ID> ids;
    load_data(ids, packet);
    m_ignored.clear();
    for (const ALife::_OBJECT_ID id : ids)
        m_ignored.push_back(g_objects.expected(id));
}
