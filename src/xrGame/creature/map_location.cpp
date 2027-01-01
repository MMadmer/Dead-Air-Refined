// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/map_location.h"
#include "level/map_spot_style.h"

#include "player/Actor.h"
#include "item/ActorHelmet.h"
#include "player/actor_memory.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "object/relation_registry.h"
#include "object/visual_memory_manager.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

#include "xrAICore/Navigation/game_graph.h"
#include "xrCore/Tuning.h"
#include "alife/alife_simulator_base.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "level/vision_client.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Objects_ALife.h"

namespace
{
constexpr pcstr DisableHint = "disable_hint"; // as a hint: the spot shows none

struct MapMarks
{
    u32 relation_period;
    float dead_body_height;
    shared_str treasure, primary_object;
    xr_vector<shared_str> secondary_tasks, quest_people;

    void Read(const Tuning::Section& in)
    {
        in(relation_period, "relation_period", 1);
        in(dead_body_height, "dead_body_height");
        in(treasure, "treasure");
        in(primary_object, "primary_object");
        in(secondary_tasks, "secondary_tasks");
        in(quest_people, "quest_people");
    }
};
const Tuning::Table<MapMarks> g_map_marks{"engine_map_marks"};

MarkKind KindOf(const shared_str& type)
{
    const pcstr name = type.c_str();
    if (!name)
        return MarkKind::Other;
    const MapMarks& marks = *g_map_marks;
    if (marks.treasure.size() && strstr(name, marks.treasure.c_str()))
        return MarkKind::Treasure;
    if (type == marks.primary_object)
        return MarkKind::PrimaryObject;
    if (std::ranges::contains(marks.secondary_tasks, type))
        return MarkKind::SecondaryTask;
    if (std::ranges::contains(marks.quest_people, type))
        return MarkKind::QuestPerson;
    return MarkKind::Other;
}

// The actor sees him or the helmet does.
bool IsNoticed(const CActor& actor, const IGameObject& enemy)
{
    const CEntityAlive* entity = smart_cast<const CEntityAlive*>(&enemy);
    if (entity && !entity->g_Alive())
        return true;

    const CHelmet* helmet = smart_cast<const CHelmet*>(actor.inventory().ItemFromSlot(HELMET_SLOT));
    if (helmet && actor.Position().distance_to(enemy.Position()) < helmet->m_fShowNearestEnemiesDistance)
        return true;

    return actor.memory().visual().visible_now(smart_cast<const CGameObject*>(&enemy));
}
} // namespace

CMapLocation::CMapLocation(const shared_str& type, const u16 object_id, const u16 relates_to)
    : m_type(type), m_shown_type(type), m_appeared(Device.dwTimeContinual), m_object_id(object_id),
      m_relates_to(relates_to), m_kind(KindOf(type))
{
    m_flags.assign(eHintEnabled | eSpotEnabled);
}

void CMapLocation::Wear(MapSpotStyles& styles, const shared_str& type)
{
    m_shown_type = type;
    m_style = styles.Find(type);
    const MapSpotStyle& style = styles[m_style];

    // The hint of the type is only a default: the one the location was given (a transition's destination) stays.
    if (m_hint.empty() || m_hint_of_style)
    {
        SetHint(style.hint);
        m_hint_of_style = true;
    }

    m_flags.set(style.flags.get(), true);
    RestartTTL(styles);
    if (style.IsBlank())
        DisableSpot();
}

void CMapLocation::Restore(MapSpotStyles& styles)
{
    m_style = styles.Find(m_shown_type);
    const MapSpotStyle& style = styles[m_style];
    // A saved copy of the type's hint stays the type's and follows map_spots.xml.
    m_hint_of_style = m_hint == (style.hint == DisableHint ? "" : style.hint.c_str());
    RestartTTL(styles);
}

void CMapLocation::RestartTTL(const MapSpotStyles& styles)
{
    if (const u32 ttl = styles[m_style].ttl)
        m_expires = Device.dwTimeGlobal + ttl;
}

bool CMapLocation::Refresh(MapSpotStyles& styles, const u32 now)
{
    if (m_flags.test(eTTL) && m_expires < now)
        return false;

    CSE_ALifeDynamicObject* object = ServerObject();
    if (!object)
        return false;

    LevelNameOf(*object);

    if (!IsRelation() || now < m_relation_due)
        return true;
    // Those that were added in one frame are looked at in different ones from then on.
    const u32 period = g_map_marks->relation_period;
    m_relation_due = now + (m_relation_due ? period : 1 + m_number * 37 % period);
    return RefreshRelation(styles, *object);
}

bool CMapLocation::RefreshRelation(MapSpotStyles& styles, CSE_ALifeDynamicObject& object)
{
    CSE_ALifeTraderAbstract* person = smart_cast<CSE_ALifeTraderAbstract*>(&object);
    CSE_ALifeTraderAbstract* other =
        smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(m_relates_to, true));
    if (!person || !other)
        return false;

    ALife::ERelationType relation = RELATION_REGISTRY().GetRelationType(person, other);
    const CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(&object);
    const bool alive = !creature || creature->g_Alive();

    const shared_str& type =
        alive ? RELATION_REGISTRY().GetSpotName(relation) : RELATION_REGISTRY().GetDeadSpotName();
    if (m_shown_type != type)
        Wear(styles, type);

    const IGameObject* body = Level().Objects.net_Find(m_object_id);
    const CActor* actor = smart_cast<const CActor*>(Level().Objects.net_Find(m_relates_to));
    bool visible = true;
    if (!alive)
        visible = body && actor && _abs(body->Position().y - actor->Position().y) < g_map_marks->dead_body_height;
    else if (relation == ALife::eRelationTypeEnemy || relation == ALife::eRelationTypeWorstEnemy)
        visible = body && actor && IsNoticed(*actor, *body);

    if (visible && !m_relation_visible)
        m_appeared = Device.dwTimeContinual;
    m_relation_visible = visible;
    return true;
}

pcstr CMapLocation::GetHint() const { return HintEnabled() ? StringTable().translate(m_hint).c_str() : nullptr; }

void CMapLocation::SetHint(const shared_str& hint)
{
    m_hint_of_style = false;
    if (hint == DisableHint)
    {
        m_flags.set(eHintEnabled, false);
        m_hint = "";
        return;
    }
    m_hint = hint;
}

CSE_ALifeDynamicObject* CMapLocation::ServerObject() const
{
    return ai().get_alife() ? ai().alife().objects().object(m_object_id, true) : nullptr;
}

const shared_str& CMapLocation::GetLevelName()
{
    if (const CSE_ALifeDynamicObject* object = ServerObject())
        return LevelNameOf(*object);
    return m_level_name;
}

const shared_str& CMapLocation::LevelNameOf(const CSE_ALifeDynamicObject& object)
{
    if (m_level_vertex != object.m_tGraphID && ai().get_game_graph() &&
        ai().game_graph().valid_vertex_id(object.m_tGraphID))
    {
        m_level_vertex = object.m_tGraphID;
        m_level_name =
            ai().game_graph().header().level(ai().game_graph().vertex(m_level_vertex)->level_id()).name();
    }
    return m_level_name;
}

Fvector CMapLocation::GetPosition() const
{
    if (m_flags.test(ePosToActor) && Level().CurrentEntity())
        return Level().CurrentEntity()->Position();

    if (const IGameObject* object = Level().Objects.net_Find(m_object_id))
        return object->Position();

    if (const CSE_ALifeDynamicObject* object = ServerObject())
        return object->draw_level_position();

    return Fvector().set(0.f, 0.f, 0.f);
}

Fvector2 CMapLocation::GetDirection() const
{
    const IGameObject* object = Level().Objects.net_Find(m_object_id);
    if (object && m_flags.test(ePosToActor))
    {
        const Fvector& position = object->Position();
        Fvector2 direction{position.x - Device.vCameraPosition.x, position.z - Device.vCameraPosition.z};
        return direction.normalize_safe();
    }

    const IGameObject* viewer = Level().CurrentViewEntity();
    if (viewer && viewer->ID() == m_object_id)
        return {Device.vCameraDirection.x, Device.vCameraDirection.z};

    if (object)
        return {object->Direction().x, object->Direction().z};
    return {0.f, 0.f};
}

void CMapLocation::save(IWriter& stream) const
{
    stream.w_u16(m_object_id);
    stream.w_stringZ(m_type);
    stream.w_u8(0);
    stream.w_stringZ(m_hint);
    stream.w_u32(m_flags.get());
    stream.w_stringZ(m_owner_task);
}

CMapLocation CMapLocation::load(IReader& stream)
{
    const u16 object_id = stream.r_u16();
    shared_str type;
    stream.r_stringZ(type);
    stream.r_u8();

    CMapLocation location(type, object_id);
    stream.r_stringZ(location.m_hint);
    location.m_flags.assign(stream.r_u32());
    stream.r_stringZ(location.m_owner_task);
    return location;
}
