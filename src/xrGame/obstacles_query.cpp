////////////////////////////////////////////////////////////////////////////
//	Module 		: obstacles_query.cpp
//	Created 	: 10.04.2007
//  Modified 	: 10.04.2007
//	Author		: Dmitriy Iassenev
//	Description : obstacles query
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "obstacles_query.h"
#include "GameObject.h"
#include "ai_obstacle.h"
#include "ai_space.h"
#include "xrAICore/Navigation/level_graph.h"

const obstacles_query::OBSTACLE* obstacles_query::find(const ObjectHandle object) const
{
    for (const OBSTACLE& it : m_obstacles)
    {
        if (it.object.handle() == object)
            return &it;
    }
    return nullptr;
}

// The area keeps the place of an obstacle that is gone until something else makes it be computed again.
void obstacles_query::forget_lost() { erase_lost(m_obstacles, &OBSTACLE::object); }

void obstacles_query::add(const CGameObject* object)
{
    VERIFY(object);
    const OBSTACLE added{object, u32(-1)};
    if (find(added.object.handle()))
        return;

    m_actual = false;
    m_obstacles.push_back(added);
}

void obstacles_query::set_intersection(const obstacles_query& query)
{
    forget_lost();
    if (m_obstacles.empty())
        return;

    const auto missing = [&query](const OBSTACLE& it) {
        const OBSTACLE* other = query.find(it.object.handle());
        return !other || other->crc != it.crc;
    };
    if (std::erase_if(m_obstacles, missing))
        m_actual = false;
}

void obstacles_query::merge(const AREA& object_area)
{
    AREA temp(std::move(m_area));
    const u32 area_size = temp.size();
    const u32 destination_size = area_size + object_area.size();
    m_area.resize(destination_size);
    m_area.erase(
        std::set_union(temp.begin(), temp.end(), object_area.begin(), object_area.end(), m_area.begin()), m_area.end());
}

void obstacles_query::compute_area()
{
    m_actual = true;

    m_area.clear();

    m_crc = 0;

    forget_lost();
    for (OBSTACLE& it : m_obstacles)
    {
        ai_obstacle& obstacle = it.object->obstacle();
        merge(obstacle.area());
        it.crc = obstacle.crc();
        m_crc ^= it.crc;
    }
}

void obstacles_query::merge(const obstacles_query& query)
{
    for (const OBSTACLE& it : query.obstacles())
    {
        if (const CGameObject* object = it.object)
            add(object);
    }
}

bool obstacles_query::merge(const Fvector& position, const float& radius, const obstacles_query& query)
{
    merge(query);

    if (actual())
    {
        if (!objects_changed(position, radius))
            return (false);

        update_objects(position, radius);
        return (true);
    }

    const u32 crc_before = crc();
    compute_area();
    return crc() != crc_before;
}

bool obstacles_query::objects_changed(const Fvector& position, const float& radius) const
{
    for (const OBSTACLE& it : obstacles())
    {
        const CGameObject* object = it.object;
        // (The distance first: the check sum of a body that moved takes its area anew.)
        if (!object || object->obstacle().distance_to(position) >= radius || object->obstacle().crc() == it.crc)
            continue;

        return true;
    }

    return false;
}

struct too_far_predicate
{
    Fvector m_position;
    float m_radius_sqr;

    IC too_far_predicate(const Fvector& position, const float& radius)
    {
        m_position = position;
        m_radius_sqr = _sqr(radius);
    }

    bool operator()(const auto& obstacle) const
    {
        for (const auto& it : obstacle.object->obstacle().area())
        {
            Fvector vertex_position = ai().level_graph().vertex_position(it);
            const float distance_sqr = vertex_position.distance_to_sqr(m_position);
            if (distance_sqr < m_radius_sqr)
                return false;
        }

        return true;
    }
};

bool obstacles_query::remove_objects(const Fvector& position, const float& radius)
{
    forget_lost();
    update_objects(position, radius);

    if (!std::erase_if(m_obstacles, too_far_predicate(position, radius)))
        return false;

    m_actual = false;
    const u32 crc_before = crc();
    compute_area();
    return crc_before != crc();
}
