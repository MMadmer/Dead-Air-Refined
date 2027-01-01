#include "StdAfx.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/cover_evaluators.h"
#include "creature/cover_point.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "object/Level.h"
#include "creature/cover_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include <functional>
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_manager.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"
#include "creature/smart_cover.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_cover.ltx
struct CoverChoice
{
    float searched_within, cut_off;

    void Read(const Tuning::Section& in)
    {
        in(searched_within, "searched_within");
        in(cut_off, "cut_off");
    }
};
const Tuning::Table<CoverChoice> g_cover_choice{"engine_beast_cover"};

struct OpenSide
{
    float directions_every, to_side, traced_every; // degrees
    float wall_within;

    void Read(const Tuning::Section& in)
    {
        in(directions_every, "directions_every", 1.f);
        in(to_side, "to_side");
        in(traced_every, "traced_every", 1.f);
        in(wall_within, "wall_within");
    }
};
const Tuning::Table<OpenSide> g_open_side{"engine_beast_open_side"};
} // namespace

//////////////////////////////////////////////////////////////////////////
// CControllerCoverEvaluator
class CCoverEvaluator : public CCoverEvaluatorBase
{
    using inherited = CCoverEvaluatorBase;

    Fvector m_dest_position;
    float m_min_distance;
    float m_max_distance;
    float m_current_distance;
    float m_deviation;
    float m_best_distance;

    CBaseMonster* m_object;

public:
    CCoverEvaluator(CRestrictedObject* object);
    ~CCoverEvaluator() override = default;

    // setup by cover_manager
    void initialize(const Fvector& start_position);

    // manual setup
    void setup(CBaseMonster* object, const Fvector& position, float min_pos_distance, float max_pos_distance,
        float deviation = 0.f);

    void evaluate_cover(const CCoverPoint* cover_point, float weight) override;
    void evaluate_smart_cover(smart_cover::cover const* smart_cover, float const& weight) override;
};

//////////////////////////////////////////////////////////////////////////

//////////////////////////////////////////////////////////////////////////
// CCoverEvaluator Implementation
//////////////////////////////////////////////////////////////////////////

CCoverEvaluator::CCoverEvaluator(CRestrictedObject* object) : inherited(object), m_object(nullptr)
{
    m_dest_position.set(flt_max, flt_max, flt_max);
    m_deviation = flt_max;
    m_min_distance = flt_max;
    m_max_distance = flt_max;
    m_best_distance = flt_max;
    m_current_distance = flt_max;
}

void CCoverEvaluator::setup(
    CBaseMonster* object, const Fvector& position, float min_pos_distance, float max_pos_distance, float deviation)
{
    inherited::setup();

    m_object = object;

    m_dest_position = position;

    m_actuality = m_actuality && fsimilar(m_deviation, deviation);
    m_deviation = deviation;

    m_actuality = m_actuality && fsimilar(m_min_distance, min_pos_distance);
    m_min_distance = min_pos_distance;

    m_actuality = m_actuality && fsimilar(m_max_distance, max_pos_distance);
    m_max_distance = max_pos_distance;
}

void CCoverEvaluator::initialize(const Fvector& start_position)
{
    inherited::initialize(start_position);
    m_current_distance = m_start_position.distance_to(m_dest_position);
}

void CCoverEvaluator::evaluate_cover(const CCoverPoint* cover_point, float weight)
{
    CMonsterSquad* squad = monster_squad().get_squad(m_object);
    if (squad->is_cover_held(cover_point->level_vertex_id()))
        return;

    if (fis_zero(weight))
        return;

    float dest_distance = m_dest_position.distance_to(cover_point->position());

    if ((dest_distance <= m_min_distance) && (m_current_distance > dest_distance))
        return;

    if ((dest_distance >= m_max_distance) && (m_current_distance < dest_distance))
        return;

    Fvector direction;
    float y, p;
    direction.sub(m_dest_position, cover_point->position());
    direction.getHP(y, p);

    float high_cover_value = ai().level_graph().high_cover_in_direction(y, cover_point->level_vertex_id());
    float low_cover_value = ai().level_graph().low_cover_in_direction(y, cover_point->level_vertex_id());
    float cover_value = std::min(high_cover_value, low_cover_value);
    float value = cover_value;
    if (ai().level_graph().neighbour_in_direction(direction, cover_point->level_vertex_id()))
        value += g_cover_choice->cut_off;

    value /= weight;

    if (value >= m_best_value)
        return;

    m_selected = cover_point;
    m_best_value = value;
}

void CCoverEvaluator::evaluate_smart_cover(smart_cover::cover const* smart_cover, float const& weight) {}
//=============================================================================
// Cover Manager
//=============================================================================

CMonsterCoverManager::CMonsterCoverManager(CBaseMonster* monster) : m_object(monster) { m_ce_best = nullptr; }
CMonsterCoverManager::~CMonsterCoverManager() { xr_delete(m_ce_best); }
void CMonsterCoverManager::load()
{
    m_ce_best = xr_new<CCoverEvaluator>(&(m_object->control().path_builder().restrictions()));
}

const CCoverPoint* CMonsterCoverManager::find_cover(
    const Fvector& position, float min_pos_distance, float max_pos_distance, float deviation)
{
    m_ce_best->setup(m_object, position, min_pos_distance, max_pos_distance, deviation);
    const CCoverPoint* point =
        ai().cover_manager().best_cover(m_object->Position(), g_cover_choice->searched_within, *m_ce_best);

    return point;
}

// найти лучший ковер относительно "position"
const CCoverPoint* CMonsterCoverManager::find_cover(
    const Fvector& src_pos, const Fvector& dest_pos, float min_pos_distance, float max_pos_distance, float deviation)
{
    m_ce_best->setup(m_object, dest_pos, min_pos_distance, max_pos_distance, deviation);
    const CCoverPoint* point = ai().cover_manager().best_cover(src_pos, g_cover_choice->searched_within, *m_ce_best);
    return point;
}

//////////////////////////////////////////////////////////////////////////
// Find Less Cover Direction (e.g. look at the most open place)
//////////////////////////////////////////////////////////////////////////

void CMonsterCoverManager::less_cover_direction(Fvector& dir)
{
    const float to_side = deg(g_open_side->to_side);
    const float step = deg(g_open_side->traced_every);
    const float wall_within = g_open_side->wall_within;

    float angle = ai().level_graph().vertex_high_cover_angle(
        m_object->ai_location().level_vertex_id(), deg(g_open_side->directions_every), std::greater<float>());

    collide::rq_result l_rq;

    float angle_from = angle_normalize(angle - to_side);
    float angle_to = angle_normalize(angle + to_side);

    Fvector trace_from;
    m_object->Center(trace_from);
    Fvector direction;

    // trace discretely left
    for (float ang = angle; angle_difference(ang, angle) < to_side; ang = angle_normalize(ang - step))
    {
        direction.setHP(ang, 0.f);

        if (Level().ObjectSpace.RayPick(trace_from, direction, wall_within, collide::rqtStatic, l_rq, m_object))
        {
            if ((l_rq.range < wall_within))
            {
                angle_from = ang;
                break;
            }
        }
    }

    // trace discretely right
    for (float ang = angle; angle_difference(ang, angle) < to_side; ang = angle_normalize(ang + step))
    {
        direction.setHP(ang, 0.f);

        if (Level().ObjectSpace.RayPick(trace_from, direction, wall_within, collide::rqtStatic, l_rq, m_object))
        {
            if ((l_rq.range < wall_within))
            {
                angle_to = ang;
                break;
            }
        }
    }

    angle = angle_normalize(angle_from + angle_difference(angle_from, angle_to) / 2);
    dir.setHP(angle, 0.f);
}
//////////////////////////////////////////////////////////////////////////
