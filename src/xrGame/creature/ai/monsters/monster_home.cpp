#include "StdAfx.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/cover_point.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/game_graph.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "level/restricted_object.h"
#include "object/carrion.h"
#include "object/entity_alive.h"
#include "object/Level.h"
#include "xrEngine/env/EnvironmentFrame.h"

#include <algorithm>
#include <cmath>

#define check_path(a, b)

void CMonsterHome::load(LPCSTR line)
{
    m_path = nullptr;
    m_level_vertex_id = u32(-1);
    m_radius_min = 20.f;
    m_radius_middle = 30.f;
    m_radius_max = 40.f;
    min_move_dist = u32(7);
    max_move_dist = u32(10);
    m_may_have_round = false;
    forget_places();

    if (m_object->spawn_ini() && m_object->spawn_ini()->section_exist(line))
    {
        m_path = ai().patrol_paths().path(m_object->spawn_ini()->r_string(line, "path"));
        check_path(m_object, m_path);
        if (m_object->spawn_ini()->line_exist(line, "radius_min"))
            m_radius_min = m_object->spawn_ini()->r_float(line, "radius_min");
        if (m_object->spawn_ini()->line_exist(line, "radius_max"))
            m_radius_max = m_object->spawn_ini()->r_float(line, "radius_max");

        VERIFY3(m_radius_max > m_radius_min, "Error: Wrong home point radius specified for monster ",
            m_object->cName().c_str());

        if (m_object->spawn_ini()->line_exist(line, "radius_middle"))
        {
            m_radius_middle = m_object->spawn_ini()->r_float(line, "radius_middle");
            if (m_radius_middle > m_radius_max || m_radius_middle < m_radius_min)
            {
                m_radius_middle = (m_radius_max + m_radius_min) / 2;
            }
        }
        else
        {
            m_radius_middle = (m_radius_max + m_radius_min) / 2;
        }
        if (m_object->spawn_ini()->line_exist(line, "min_move_dist"))
        {
            min_move_dist = m_object->spawn_ini()->r_u32(line, "min_move_dist");
            ;
        }
        if (m_object->spawn_ini()->line_exist(line, "max_move_dist"))
        {
            max_move_dist = m_object->spawn_ini()->r_u32(line, "max_move_dist");
            ;
        }
        if (min_move_dist >= max_move_dist)
        {
            min_move_dist = u32(7);
            max_move_dist = u32(10);
        }
    }

    m_aggressive = false;
}

void CMonsterHome::setup(LPCSTR path_name, float min_radius, float max_radius, bool aggressive, float middle_radius)
{
    m_path = ai().patrol_paths().path(path_name);
    check_path(m_object, m_path);
    m_radius_min = min_radius;
    m_radius_max = max_radius;
    if (middle_radius > max_radius || middle_radius < min_radius)
    {
        m_radius_middle = (m_radius_max + m_radius_min) / 2;
    }
    else
    {
        m_radius_middle = middle_radius;
    }

    m_aggressive = aggressive;
    m_may_have_round = false;
    forget_places();
}
void CMonsterHome::setup(u32 lv_ID, float min_radius, float max_radius, bool aggressive, float middle_radius)
{
    m_path = nullptr;
    m_level_vertex_id = lv_ID;
    m_radius_min = min_radius;
    m_radius_max = max_radius;
    if (middle_radius > max_radius || middle_radius < min_radius)
    {
        m_radius_middle = (m_radius_max + m_radius_min) / 2;
    }
    else
    {
        m_radius_middle = middle_radius;
    }

    m_aggressive = aggressive;
    m_may_have_round = ai().level_graph().valid_vertex_id(lv_ID) && belongs_to_a_free_squad();
    forget_places();
}

u32 CMonsterHome::get_place_in_min_home()
{
    u32 result = u32(-1);
    u32 input_node;

    if (!m_path)
    {
        if (!ai().level_graph().valid_vertex_id(m_level_vertex_id))
            input_node = m_object->ai_location().level_vertex_id();
        else
            input_node = m_level_vertex_id;
    }
    else
    {
        const CPatrolPath::CVertex* vertex = m_path->vertex(Random.randI(m_path->vertex_count()));
        input_node = vertex->data().level_vertex_id();
    }
    m_object->control().path_builder().get_node_in_radius(input_node, 1, m_radius_min, 5, result);

    if (result == u32(-1))
    {
        // TODO: find more acceptable decision, than return its level_vertex_id, if !accessible
        if (!m_object->control().path_builder().accessible(input_node))
            result = m_object->ai_location().level_vertex_id();
        else
            result = input_node;
    }

    return result;
}

u32 CMonsterHome::get_place_in_mid_home()
{
    u32 result = u32(-1);
    u32 input_node;
    const CPatrolPath::CVertex* vertex;

    int m_move_dist = min_move_dist + Random.randI(max_move_dist - min_move_dist);
    float m_res_dist = 0.f + m_move_dist;
    if (!at_mid_home(m_object->Position()) || at_min_home(m_object->Position()))
    {
        if (!m_path)
        {
            if (!ai().level_graph().valid_vertex_id(m_level_vertex_id))
                input_node = m_object->ai_location().level_vertex_id();
            else
                input_node = m_level_vertex_id;
        }
        else
        {
            vertex = m_path->vertex(Random.randI(m_path->vertex_count()));
            input_node = vertex->data().level_vertex_id();
        }
        m_object->control().path_builder().get_node_in_radius(input_node, m_radius_min, m_radius_middle, 5, result);
    }
    else
    {
        int i = 0;
        Fvector m_dest_direction;
        do
        {
            i++;
            float m_heading, m_pitch;
            m_object->Direction().getHP(m_heading, m_pitch);
            float mAngle;
            if (i > 5)
            {
                if (Random.randI(2) == 1)
                {
                    mAngle = Random.randF(-PI / 3, -PI / 4);
                }
                else
                {
                    mAngle = Random.randF(PI / 4, PI / 3);
                }
            }
            else
            {
                mAngle = Random.randF(-PI / 4, PI / 4);
            }
            m_heading = angle_normalize(m_heading + mAngle);
            m_dest_direction.setHP(m_heading, m_pitch);
            m_dest_direction.mul(m_res_dist);
            m_dest_direction.add(m_object->Position(), m_dest_direction);
        } while (!ai().level_graph().valid_vertex_position(m_dest_direction) && i <= 10);
        if (ai().level_graph().valid_vertex_position(m_dest_direction))
        {
            result = ai().level_graph().vertex_id(m_dest_direction);
            input_node = result;
        }
        else
        {
            input_node = m_object->ai_location().level_vertex_id();
            m_object->control().path_builder().get_node_in_radius(input_node, m_res_dist - 1, m_res_dist, 5, result);
        }
    }

    if (result == u32(-1))
    {
        // TODO: find more acceptable decision, than return its level_vertex_id, if !accessible
        if (ai().level_graph().valid_vertex_id(input_node) && m_object->control().path_builder().accessible(input_node))
            result = input_node;
        else
            result = m_object->ai_location().level_vertex_id();
    }

    if (!ai().level_graph().valid_vertex_id(result) || !at_mid_home(ai().level_graph().vertex_position(result)))
        return get_place_in_min_home();

    return result;
}

u32 CMonsterHome::get_place_in_max_home_to_direction(Fvector to_direction)
{
    Fvector m_home_point = get_home_point();
    u32 input_node = u32(-1);
    u32 result = u32(-1);
    int i = 0;
    float mAngle;
    Fvector m_dest_direction;
    float m_res_dist = (m_radius_max + m_radius_middle) / 2 - (m_radius_max - m_radius_middle) / 10;
    float m_heading, m_pitch;
    do
    {
        i++;
        to_direction.getHP(m_heading, m_pitch);
        if (i > 5)
        {
            if (Random.randI(2) == 1)
            {
                mAngle = Random.randF(-PI / 4, -PI / 5);
            }
            else
            {
                mAngle = Random.randF(PI / 5, PI / 4);
            }
        }
        else
        {
            mAngle = Random.randF(-PI / 5, PI / 5);
        }
        m_heading = angle_normalize(m_heading + mAngle);
        m_dest_direction.setHP(m_heading, m_pitch);
        m_dest_direction.x = m_home_point.x + m_res_dist * m_dest_direction.x;
        m_dest_direction.y = m_home_point.y + m_res_dist * m_dest_direction.y;
        m_dest_direction.z = m_home_point.z + m_res_dist * m_dest_direction.z;

    } while (!ai().level_graph().valid_vertex_position(m_dest_direction) && i <= 10);

    if (ai().level_graph().valid_vertex_position(m_dest_direction))
        input_node = ai().level_graph().vertex_id(m_dest_direction);

    if (input_node != u32(-1))
        m_object->control().path_builder().get_node_in_radius(
            input_node, 1, (m_radius_max - m_radius_middle) / 2, 5, result);

    if (result == u32(-1))
    {
        if (ai().level_graph().valid_vertex_id(input_node) && m_object->control().path_builder().accessible(input_node))
        {
            result = input_node;
        }
        else
        {
            m_res_dist = m_radius_min + (m_radius_middle - m_radius_min) / 2 - (m_radius_middle - m_radius_min) / 10;
            i = 0;
            input_node = u32(-1);
            do
            {
                i++;
                to_direction.getHP(m_heading, m_pitch);
                if (i > 5)
                {
                    if (Random.randI(2) == 1)
                    {
                        mAngle = Random.randF(-PI / 3, -PI / 5);
                    }
                    else
                    {
                        mAngle = Random.randF(PI / 5, PI / 3);
                    }
                }
                else
                {
                    mAngle = Random.randF(-PI / 3, PI / 3);
                }
                m_heading = angle_normalize(m_heading + mAngle);
                m_dest_direction.setHP(m_heading, m_pitch);
                m_dest_direction.x = m_home_point.x + m_res_dist * m_dest_direction.x;
                m_dest_direction.y = m_home_point.y + m_res_dist * m_dest_direction.y;
                m_dest_direction.z = m_home_point.z + m_res_dist * m_dest_direction.z;
            } while (!ai().level_graph().valid_vertex_position(m_dest_direction) && i <= 10);

            if (ai().level_graph().valid_vertex_position(m_dest_direction))
                input_node = ai().level_graph().vertex_id(m_dest_direction);

            if (input_node != u32(-1))
                m_object->control().path_builder().get_node_in_radius(
                    input_node, 1, (m_radius_max - m_radius_middle) / 2, 5, result);

            if (result == u32(-1))
            {
                if (ai().level_graph().valid_vertex_id(input_node) &&
                    m_object->control().path_builder().accessible(input_node))
                {
                    result = input_node;
                }
                else
                {
                    result = get_place_in_min_home();
                }
            }
        }
    }

    if (result == u32(-1))
        result = get_place_in_max_home();

    return (result);
}

u32 CMonsterHome::get_place_in_max_home()
{
    u32 result = u32(-1);
    u32 input_node;

    if (!m_path)
    {
        if (!ai().level_graph().valid_vertex_id(m_level_vertex_id))
            input_node = m_object->ai_location().level_vertex_id();
        else
            input_node = m_level_vertex_id;
    }
    else
    {
        const CPatrolPath::CVertex* vertex = m_path->vertex(Random.randI(m_path->vertex_count()));
        input_node = vertex->data().level_vertex_id();
    }
    m_object->control().path_builder().get_node_in_radius(input_node, m_radius_min, m_radius_max, 5, result);

    if (result == u32(-1))
    {
        // TODO: find more acceptable decision, than return its level_vertex_id, if !accessible
        if (!m_object->control().path_builder().accessible(input_node))
            result = m_object->ai_location().level_vertex_id();
        else
            result = input_node;
    }

    return result;
}

u32 CMonsterHome::get_place()
{
    u32 result = u32(-1);
    if (!m_path)
    {
        if (ai().level_graph().valid_vertex_id(m_level_vertex_id))
            m_object->control().path_builder().get_node_in_radius(
                m_level_vertex_id, m_radius_min, (m_radius_max + m_radius_min) / 2, 5, result);

        if (result == u32(-1))
        {
            m_object->control().path_builder().get_node_in_radius(
                m_object->ai_location().level_vertex_id(), 5, 15, 5, result);
            if (result == u32(-1))
            {
                m_object->control().path_builder().get_node_in_radius(
                    m_object->ai_location().level_vertex_id(), 2, 3, 10, result);
                if (result == u32(-1))
                    return m_object->ai_location().level_vertex_id();
            }
        }
    }
    else
    {
        VERIFY(m_path);

        // get_random_point
        const CPatrolPath::CVertex* vertex = m_path->vertex(Random.randI(m_path->vertex_count()));

        // get_random node
        m_object->control().path_builder().get_node_in_radius(vertex->data().level_vertex_id(), m_radius_min,
            (m_radius_max + m_radius_min) / 2, 5, result);
        if (result == u32(-1))
        {
            // TODO: find more acceptable decision, than return its level_vertex_id, if !accessible
            if (m_object->control().path_builder().accessible(vertex->data().level_vertex_id()))
                return vertex->data().level_vertex_id();
            else
                return m_object->ai_location().level_vertex_id();
        }
    }

    // if node was not found - return vertex selected

    return result;
}

u32 CMonsterHome::get_place_in_cover()
{
    if (!m_path)
    {
        if (ai().level_graph().valid_vertex_id(m_level_vertex_id))
        {
            const CCoverPoint* point =
                m_object->CoverMan->find_cover(ai().level_graph().vertex_position(m_level_vertex_id),
                    ai().level_graph().vertex_position(m_level_vertex_id), m_radius_min,
                    (m_radius_max + m_radius_min) / 2);
            if (point)
                return point->level_vertex_id();
        }
    }
    else
    {
        VERIFY(m_path);

        // get_random_point
        const CPatrolPath::CVertex* vertex = m_path->vertex(Random.randI(m_path->vertex_count()));

        // find cover
        const CCoverPoint* point = m_object->CoverMan->find_cover(vertex->data().position(), vertex->data().position(),
            m_radius_min, (m_radius_max + m_radius_min) / 2);
        if (point)
            return point->level_vertex_id();
    }
    return u32(-1);
}

bool CMonsterHome::at_home() { return at_home(m_object->Position()); }
bool CMonsterHome::at_home(const Fvector& pos) { return at_home(pos, m_radius_max); }
bool CMonsterHome::at_min_home(const Fvector& pos) { return at_home(pos, m_radius_min); }
bool CMonsterHome::at_mid_home(const Fvector& pos) { return at_home(pos, m_radius_middle); }
bool CMonsterHome::at_home(const Fvector& pos, float const radius)
{
    if (!m_path)
    {
        if (!ai().level_graph().valid_vertex_id(m_level_vertex_id))
            return true;

        float dist = pos.distance_to(ai().level_graph().vertex_position(m_level_vertex_id));

        if (dist < radius)
            return true;
    }
    else
    {
        // check every point and distance to it
        for (u32 i = 0; i < m_path->vertex_count(); i++)
        {
            const CPatrolPath::CVertex* vertex = m_path->vertex(i);

            u32 const level_vertex = vertex->data().level_vertex_id();
            if (!ai().level_graph().valid_vertex_id(level_vertex))
                continue;

            float dist = pos.distance_to(ai().level_graph().vertex_position(level_vertex));
            if (dist < radius)
                return true;
        }
    }
    return false;
}

void CMonsterHome::remove_home()
{
    m_path = nullptr;
    m_level_vertex_id = u32(-1);
    m_aggressive = false;
    m_may_have_round = false;
    forget_places();
}

void CMonsterHome::set_move_dists(u32 min_dist, u32 max_dist)
{
    if (max_dist > min_dist)
    {
        min_move_dist = min_dist;
        max_move_dist = max_dist;
    }
}

Fvector CMonsterHome::get_home_point()
{
    if (!m_path)
    {
        if (ai().level_graph().valid_vertex_id(m_level_vertex_id))
            return ai().level_graph().vertex_position(m_level_vertex_id);
        else
            return (m_object->Position());
    }

    if (!m_path->vertices().empty())
        return (ai().level_graph().vertex_position(m_path->vertex(0)->data().level_vertex_id()));

    return (m_object->Position());
}

void CMonsterHome::forget_places()
{
    m_places = {};
    m_struck_off.clear();
}

bool CMonsterHome::belongs_to_a_free_squad() const
{
    if (!ai().get_alife())
        return false;
    const CALifeObjectRegistry& objects = ai().alife().objects();
    const auto* const self = smart_cast<const CSE_ALifeMonsterAbstract*>(objects.object(m_object->ID(), true));
    if (!self || self->m_story_id != INVALID_STORY_ID)
        return false;
    // The two ways a config names somebody of a story.
    if (m_object->spawn_ini() && m_object->spawn_ini()->section_exist("story_object"))
        return false;
    const CSE_ALifeDynamicObject* const squad = objects.object(self->m_group_id, true);
    return !squad || !pSettings->line_exist(squad->s_name.c_str(), "story_id");
}

bool CMonsterHome::may_go_to(const u32 node) const
{
    const CLevelGraph& graph = ai().level_graph();
    return graph.valid_vertex_id(node) &&
        graph.vertex_position(node).distance_to(graph.vertex_position(m_level_vertex_id)) <= place_radius() &&
        m_object->control().path_builder().restrictions().accessible(node);
}

void CMonsterHome::strike_off(const u32 node)
{
    for (std::optional<Spots>& known : m_places)
        if (known)
            std::erase_if(*known, [node](const Spot& spot) { return spot.node == node; });
    if (!std::ranges::contains(m_struck_off, node))
        m_struck_off.push_back(node);
}

std::optional<CMonsterHome::Spot> CMonsterHome::find_place(const HomePlace kind)
{
    if (!m_may_have_round)
        return {};
    if (kind == HomePlace::Carrion)
        return find_carrion();

    std::optional<Spots>& known = m_places[size_t(kind)];
    if (!known)
        known = kind == HomePlace::Water ? find_banks() : kind == HomePlace::Den ? find_dens() : find_shelters();
    if (known->empty())
        return {};
    const Spot& spot = Random.pick(*known);
    // Under ice there is nothing to drink; it may have thawed by the next trip.
    if (kind == HomePlace::Water && env::frame().water.map->IceAt(spot.face) > 0.5f)
        return {};
    return spot;
}

// The most closed in of some places near the middle of the home, a roof before all.
CMonsterHome::Spots CMonsterHome::find_dens() const
{
    constexpr u32 tries = 24;
    constexpr float roof_is_worth = 0.3f;

    const CLevelGraph& graph = ai().level_graph();
    Spot best;
    float least = flt_max;
    for (u32 i = 0; i < tries; ++i)
    {
        u32 node = u32(-1);
        if (!m_object->control().path_builder().get_node_in_radius(m_level_vertex_id, 0.f, m_radius_min, 5, node) ||
            !may_go_to(node))
            continue;
        const Fvector place = graph.vertex_position(node);
        const bool roofed = !env::frame().UnderSky(Fvector{place.x, place.y + 1.f, place.z});
        const float openness = graph.vertex_high_cover(node) - (roofed ? roof_is_worth : 0.f);
        if (openness < least)
        {
            least = openness;
            best.node = node;
        }
    }
    return best.node == u32(-1) ? Spots{} : Spots{best};
}

// Of each side of the home the nearest bank.
CMonsterHome::Spots CMonsterHome::find_banks() const
{
    const env::WaterMap& water = *env::frame().water.map;
    if (!water.HasWater())
        return {};

    constexpr float step = 3.f; // m
    constexpr float above_water = 1.2f; // m, the greatest height of a bank to drink from
    constexpr u32 sides = 6;
    constexpr s32 ways[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

    const CLevelGraph& graph = ai().level_graph();
    const Fvector home = graph.vertex_position(m_level_vertex_id);
    std::array<Spot, sides> found;
    std::array<float, sides> nearest;
    nearest.fill(place_radius());

    const s32 steps = s32(place_radius() / step);
    for (s32 row = -steps; row <= steps; ++row)
        for (s32 column = -steps; column <= steps; ++column)
        {
            const float x = float(column) * step, z = float(row) * step;
            const float distance = std::hypot(x, z);
            const u32 side = std::min(u32((std::atan2(z, x) + PI) / PI_MUL_2 * float(sides)), sides - 1);
            const Fvector dry{home.x + x, home.y, home.z + z};
            if (distance >= nearest[side] || water.SurfaceAt(dry) > -flt_max)
                continue;
            for (const auto& [across, along] : ways)
            {
                const Fvector wet{dry.x + float(across) * step, home.y, dry.z + float(along) * step};
                const float surface = water.SurfaceAt(wet);
                const Fvector above{dry.x, surface + above_water, dry.z};
                if (surface == -flt_max || !graph.valid_vertex_position(above))
                    continue;
                const u32 node = graph.vertex_id(above);
                if (!may_go_to(node) || std::abs(graph.vertex_position(node).y - surface) > above_water)
                    continue;
                found[side] = {node, Fvector{wet.x, surface, wet.z}};
                nearest[side] = distance;
                break;
            }
        }

    Spots banks;
    std::ranges::copy_if(found, std::back_inserter(banks), [](const Spot& spot) { return spot.node != u32(-1); });
    return banks;
}

CMonsterHome::Spots CMonsterHome::find_shelters() const
{
    const Fvector home = ai().level_graph().vertex_position(m_level_vertex_id);
    const CCoverPoint* const cover = m_object->CoverMan->find_cover(home, home, 0.f, place_radius());
    return cover && may_go_to(cover->level_vertex_id()) ? Spots{Spot{cover->level_vertex_id(), {}}} : Spots{};
}

std::optional<CMonsterHome::Spot> CMonsterHome::find_carrion() const
{
    std::optional<Spot> best;
    float nearest = flt_max;
    Level().m_Carrion.each([&](CEntityAlive& body) {
        const float distance = body.Position().distance_to(m_object->Position());
        const u32 node = body.ai_location().level_vertex_id();
        if (distance >= nearest || body.m_fFood < 1.f || body.is_locked_corpse() || !may_go_to(node) ||
            std::ranges::contains(m_struck_off, node))
            return;
        nearest = distance;
        best = Spot{node, body.Position()};
    });
    return best;
}
