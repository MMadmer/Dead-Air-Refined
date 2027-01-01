#include "StdAfx.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/ai_space.h"
#include "creature/ai/monsters/control_combase.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\monster_ways.ltx
struct PathEnd
{
    float ends_within;
    void Read(const Tuning::Section& in) { in(ends_within, "ends_within"); }
};
const Tuning::Table<PathEnd> g_path_end{"engine_beast_path"};

struct UsualPath
{
    u32 looked_over; // ms
    float ends_within;
    Fvector2 cover_away;
    float cover_deviation, cover_radius;

    void Read(const Tuning::Section& in)
    {
        in(looked_over, "looked_over");
        in(ends_within, "ends_within");
        in(cover_away, "cover_away");
        in(cover_deviation, "cover_deviation");
        in(cover_radius, "cover_radius");
    }
};
const Tuning::Table<UsualPath> g_usual_path{"engine_beast_usual_path"};
} // namespace

void CControlPathBuilderBase::set_generic_parameters()
{
    const UsualPath& usual = *g_usual_path;
    CControlPathBuilderBase::set_rebuild_time(usual.looked_over);
    CControlPathBuilderBase::set_distance_to_end(usual.ends_within);
    CControlPathBuilderBase::set_use_covers();
    CControlPathBuilderBase::set_cover_params(
        usual.cover_away.x, usual.cover_away.y, usual.cover_deviation, usual.cover_radius);
}

//////////////////////////////////////////////////////////////////////////
// Method: prepare_builder
// Desc: reset path builder params to defaults
//////////////////////////////////////////////////////////////////////////
void CControlPathBuilderBase::prepare_builder()
{
    m_time = 0;
    m_distance_to_path_end = g_path_end->ends_within;
    m_failed = false;
    m_cover_info.use_covers = false;

    m_target_actual = false;

    m_target_set.init();

    set_target_accessible(m_target_found, m_object->Position());

    m_last_time_target_set = 0;

    m_time_global_failed_started = 0;
    m_time_path_updated_external = 0;

    m_game_graph_target_vertex = u32(-1);
}

//////////////////////////////////////////////////////////////////////////
// Method: set_target_point
// Desc: just set desirable position and update actuality
// all checkings will be made on update stage
//////////////////////////////////////////////////////////////////////////
void CControlPathBuilderBase::set_target_point(const Fvector& position, u32 node)
{
    // обновить актуальность
    m_target_actual = m_target_actual && (m_target_set.position().similar(position) && (m_target_set.node() == node));

    // установить позицию
    m_target_set.set(position, node);

    // установить глобальные параметры передвижения
    m_target_type = eMoveToTarget;

    set_level_path_type();
}

void CControlPathBuilderBase::set_target_point(u32 node)
{
    set_target_point(ai().level_graph().vertex_position(node), node);
}

void CControlPathBuilderBase::set_retreat_from_point(const Fvector& position)
{
    // обновить актуальность
    m_target_actual = m_target_actual && (m_target_set.position().similar(position));

    // установить позицию
    m_target_set.set(position, u32(-1));

    // установить глобальные параметры передвижения
    m_target_type = eRetreatFromTarget;

    set_level_path_type();
}
