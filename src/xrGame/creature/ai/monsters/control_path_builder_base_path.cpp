#include "StdAfx.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/cover_point.h"
#include "creature/cover_manager.h"
#include "creature/cover_evaluators.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "level/restricted_object.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\monster_ways.ltx
struct PlaceSearch
{
    float place_within;
    u32 tries;
    float tries_at, stands_there;

    void Read(const Tuning::Section& in)
    {
        in(place_within, "place_within");
        in(tries, "tries");
        in(tries_at, "tries_at");
        in(stands_there, "stands_there");
    }
};
const Tuning::Table<PlaceSearch> g_place_search{"engine_beast_path"};
} // namespace

//////////////////////////////////////////////////////////////////////////
bool CControlPathBuilderBase::target_point_need_update()
{
    if ((m_state & eStatePathFailed) == eStatePathFailed)
        return true;
    else if (m_state == eStatePathValid)
    {
        // если путь ещё не завершен
        if (!m_man->path_builder().is_path_end(m_distance_to_path_end))
        {
            if (m_target_actual && !global_failed())
                return false; // если global_failed - игнорировать актуальность

            // если первый раз строим
            if (m_last_time_target_set == 0)
                return true;

            // если время движения по пути не вышло, не перестраивать
            return (m_last_time_target_set + m_time < time());
        }

        // return (!m_target_actual); // логический конец пути
        return (true);
    }
    else if ((m_state & eStateWaitNewPath) == eStateWaitNewPath)
    {
        return false;
    }
    else if ((m_state & eStateNoPath) == eStateNoPath)
    {
        return true;
    }
    else if ((m_state & eStatePathEnd) == eStatePathEnd)
    {
        if (m_target_set.node() != m_object->ai_location().level_vertex_id())
            return true; // физический конец пути
    }

    return false;
}

//////////////////////////////////////////////////////////////////////////
// Нахождение m_target_found
// На входе есть установленные нода и позиция m_target_set
void CControlPathBuilderBase::find_target_point_set()
{
    m_target_found.set(m_target_set.position(), m_target_set.node());

    //---------------------------------------------------
    // Быстрые тесты

    if (m_target_type == eMoveToTarget)
    {
        // 1. быстрый тест на достижимость цели
        Fvector new_position = m_target_found.position();
        if (m_man->path_builder().valid_and_accessible(new_position, m_target_found.node()))
        {
            m_target_found.set_position(new_position);
            return;
        }
        m_target_found.set_position(new_position);
        // 2. быстрый тест на недостижимость цели (выбрать случайную позицию)
        if (!m_man->path_builder().accessible(m_target_found.position()))
        {
            Fvector new_position = m_target_found.position();
            m_target_found.set_node(
                m_man->path_builder().restrictions().accessible_nearest(m_target_found.position(), new_position));
            m_target_found.set_position(new_position);
            Fvector pos_random;
            Fvector dir;
            dir.random_dir();

            pos_random.mad(m_object->Position(), dir, g_place_search->tries_at);
            set_target_accessible(m_target_found, pos_random);

            if (m_target_found.node() != u32(-1))
                return;
        }
    }

    m_target_found.set_node(u32(-1));

    //---------------------------------------------------
    // I. Выбрать позицию

    if (m_target_type == eRetreatFromTarget)
    {
        Fvector dir;

        dir.sub(m_object->Position(), m_target_found.position());
        dir.normalize_safe();
        m_target_found.set_position(
            Fvector(m_target_found.position()).mad(m_object->Position(), dir, g_place_search->tries_at));
    }

    // проверить позицию на accessible
    if (!m_man->path_builder().accessible(m_target_found.position()))
    {
        Fvector new_position = m_target_found.position();
        m_target_found.set_node(m_man->path_builder().restrictions().accessible_nearest(
            Fvector().set(m_target_found.position()), new_position));
        m_target_found.set_position(new_position);
    }

    // если новая позиция = позиции монстра - выбрать рандомную валидную позицию
    for (u32 i = 0; i < g_place_search->tries; i++)
    {
        if (m_target_found.position().similar(m_object->Position(), g_place_search->stands_there))
        {
            Fvector pos_random;
            Fvector dir;
            dir.random_dir();

            pos_random.mad(m_object->Position(), dir, g_place_search->tries_at);
            set_target_accessible(m_target_found, pos_random);
        }
        else
            break;
    }

    if (m_target_found.node() != u32(-1))
        return;

    if (!ai().level_graph().valid_vertex_position(m_target_found.position()))
    {
        find_target_point_failed();
        return;
    }
    //---------------------------------------------------
    // II. Выбрана позиция, ищем ноду

    find_node();
}

//////////////////////////////////////////////////////////////////////////
// if path FAILED
void CControlPathBuilderBase::find_target_point_failed()
{
    // если новая позиция = позиции монстра - выбрать рандомную валидную позицию
    for (u32 i = 0; i < g_place_search->tries; i++)
    {
        Fvector pos_random;
        Fvector dir;
        dir.random_dir();

        pos_random.mad(m_object->Position(), dir, g_place_search->tries_at);
        set_target_accessible(m_target_found, pos_random);

        if (!m_target_found.position().similar(m_object->Position(), g_place_search->stands_there))
            break;
    }

    if (m_target_found.node() != u32(-1))
        return;

    //---------------------------------------------------
    // II. Выбрана позиция, ищем ноду
    find_node();
}

void CControlPathBuilderBase::find_node()
{
    // нода в прямой видимости?
    m_man->path_builder().restrictions().add_border(m_object->Position(), m_target_found.position());
    m_target_found.set_node(ai().level_graph().check_position_in_direction(
        m_object->ai_location().level_vertex_id(), m_object->Position(), m_target_found.position()));
    m_man->path_builder().restrictions().remove_border();

    if (ai().level_graph().valid_vertex_id(m_target_found.node()) &&
        m_man->path_builder().accessible(m_target_found.node()))
    {
        // корректировка позиции
        Fvector new_position = m_target_found.position();
        m_man->path_builder().fix_position(
            Fvector().set(m_target_found.position()), m_target_found.node(), new_position);
        m_target_found.set_position(new_position);
        return;
    }

    // искать ноду по прямому запросу
    if (ai().level_graph().valid_vertex_position(m_target_found.position()))
    {
        m_target_found.set_node(ai().level_graph().vertex_id(m_target_found.position()));
        if (ai().level_graph().valid_vertex_id(m_target_found.node()) &&
            m_man->path_builder().accessible(m_target_found.node()))
        {
            // корректировка позиции
            Fvector new_position = m_target_found.position();
            m_man->path_builder().fix_position(
                Fvector().set(m_target_found.position()), m_target_found.node(), new_position);
            m_target_found.set_position(new_position);
            return;
        }
    }

    // находим с помощью каверов
    if (m_cover_info.use_covers)
    {
        m_cover_approach->setup(
            m_target_found.position(), m_cover_info.min_dist, m_cover_info.max_dist, m_cover_info.deviation);
        const CCoverPoint* point =
            ai().cover_manager().best_cover(m_object->Position(), m_cover_info.radius, *m_cover_approach);
        // нашли кавер?
        if (point)
        {
            m_target_found.set_node(point->m_level_vertex_id);
            m_target_found.set_position(point->m_position);
            return;
        }
    }

    // нода не найдена. на следующем этапе будет использован селектор
    m_target_found.set_node(m_man->path_builder().find_nearest_vertex(
        m_object->ai_location().level_vertex_id(), m_target_found.position(), g_place_search->place_within));
    m_target_found.set_position(ai().level_graph().vertex_position(m_target_found.node()));
}
