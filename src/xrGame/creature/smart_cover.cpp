////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover.cpp
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Smart cover class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "creature/smart_cover.h"
#include "creature/smart_cover_object.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/GameObject.h"
#include "creature/smart_cover_loophole.h"
#include "creature/smart_cover_data.h"

namespace smart_cover
{
cover::cover(smart_cover::object const& object, DescriptionPtr description, bool const is_combat_cover,
    bool const can_fire, luabind::object const& loopholes_availability)
    : inherited(object.Position(), object.ai_location().level_vertex_id()), m_description(description),
      m_object(object), m_id(m_object.cName()), m_is_combat_cover(is_combat_cover), m_can_fire(can_fire)
{
    m_is_smart_cover = 1;

    // A table of a script says which loopholes are offered, all are without one.
    const bool chosen = loopholes_availability.is_valid() && luabind::type(loopholes_availability) == LUA_TTABLE;
    const auto offered = [&](loophole const& current)
    {
        if (!chosen)
            return true;
        const luabind::object value = loopholes_availability[current.id().c_str()];
        return static_cast<bool>(value);
    };

    CLevelGraph const& graph = ai().level_graph();
    m_vertices.reserve(m_description->loopholes().size());
    m_loopholes.reserve(m_description->loopholes().size());
    for (loophole* const current : m_description->loopholes())
    {
        if (offered(*current))
            m_loopholes.push_back(current);

        Fvector position = fov_position(*current);
        position.y += g_smart_cover->node_above;
        u32 level_vertex_id = graph.valid_vertex_position(position) ? graph.vertex_id(position) : u32(-1);
        if (!graph.valid_vertex_id(level_vertex_id))
        {
            level_vertex_id = graph.vertex(u32(-1), position);
            Msg("* smart cover [%s], loophole [%s]: no AI node lies under it, the nearest one is taken, %.1f m away",
                m_id.c_str(), current->id().c_str(), graph.vertex_position(level_vertex_id).distance_to_xz(position));
        }
        m_vertices.emplace_back(current, level_vertex_id);
    }
}

cover::~cover() {}

smart_cover::loophole* cover::best_loophole(
    Fvector const& position, float& value, bool const& use_default_behaviour, bool is_smart_cover_entered) const
{
    value = flt_max;

    loophole* result = nullptr;
    Loopholes::const_iterator I = loopholes().begin();
    Loopholes::const_iterator E = loopholes().end();
    for (; I != E; ++I)
    {
        loophole* loophole = (*I);
        if (use_default_behaviour)
            evaluate_loophole_for_default_usage(position, loophole, result, value);
        else
            evaluate_loophole(position, loophole, result, value, is_smart_cover_entered);
    }

    return (result);
}

void cover::evaluate_loophole(Fvector const& position, smart_cover::loophole*& source, smart_cover::loophole*& result,
    float& value, bool const is_smart_cover_entered) const
{
    VERIFY(source);
    VERIFY2(_valid(position), make_string("[%f][%f][%f]", VPUSH(position)));

    if (!source->usable())
        return;

    Fvector fov_position = this->fov_position(*source);
    VERIFY2(_valid(fov_position), make_string("[%f][%f][%f]", VPUSH(fov_position)));
    float const distance_to_target = fov_position.distance_to(position);
    if (distance_to_target > source->range())
        return;

    float const min_enemy_distance =
        is_smart_cover_entered ? object().enter_min_enemy_distance() : object().exit_min_enemy_distance();
    if (distance_to_target <= min_enemy_distance)
        return;

    Fvector direction = Fvector().sub(position, fov_position);
    VERIFY2(_valid(direction), make_string("[%f][%f][%f]", VPUSH(direction)));
    if (direction.magnitude() < g_smart_cover->sees_from)
        return;

    direction.normalize();
    float cos_alpha = this->fov_direction(*source).dotproduct(direction);

    float alpha = _abs(acosf(cos_alpha));
    if (alpha >= source->fov() / 2)
        return;

    if (alpha >= value)
        return;

    value = 2.f * alpha / source->fov();
    result = source;
}

void cover::evaluate_loophole_for_default_usage(
    Fvector const& position, smart_cover::loophole*& source, smart_cover::loophole*& result, float& value) const
{
    VERIFY(source);

    if (!source->usable())
        return;

    Fvector fov_position = this->fov_position(*source);
    Fvector direction = Fvector().sub(position, fov_position);
    direction.normalize_safe();
    float cos_alpha = this->fov_direction(*source).dotproduct(direction);
    float alpha = acosf(cos_alpha);
    if (alpha >= value)
        return;

    value = alpha;
    result = source;
}

u32 cover::level_vertex_id(smart_cover::loophole const& loophole) const
{
    const auto found = std::ranges::find(m_vertices, &loophole, &Vertices::value_type::first);
    return (found != m_vertices.end() ? found->second : u32(-1));
}

static bool in_fov(
    Fvector const& position, Fvector const& fov_position, Fvector const& fov_direction, float const fov_angle)
{
    Fvector direction = Fvector().sub(position, fov_position);
    if (direction.magnitude() < g_smart_cover->sees_from)
        return (false);

    direction.normalize();
    float cos_alpha = fov_direction.dotproduct(direction);
    float alpha = acosf(cos_alpha);
    if (alpha >= fov_angle / 2)
        return (false);

    return (true);
}

bool cover::is_position_in_fov(smart_cover::loophole const& source, Fvector const& position) const
{
    return in_fov(position, fov_position(source), fov_direction(source), source.fov());
}

bool cover::is_position_in_danger_fov(smart_cover::loophole const& source, Fvector const& position) const
{
    return in_fov(position, fov_position(source), danger_fov_direction(source), source.danger_fov());
}

bool cover::is_position_in_range(smart_cover::loophole const& source, Fvector const& position) const
{
    Fvector fov_position = this->fov_position(source);
    if (fov_position.distance_to(position) > source.range())
        return (false);

    return (true);
}
} // namespace smart_cover
