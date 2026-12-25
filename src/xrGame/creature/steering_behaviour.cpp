////////////////////////////////////////////////////////////////////////////
//	Module 		: steering_behaviour.cpp
//	Created 	: 25.04.2008
//  Modified 	: 25.04.2008
//	Author		: Lain
//	Description : steering behaviour classes
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/steering_behaviour.h"

//----------------------------------------------------------
// Steering Behaviour Namespace
//----------------------------------------------------------

namespace steering_behaviour
{
#define STEER_ASSERT VERIFY

namespace detail
{
const float near_zero = 0.0001f;
static vec zero_vec = {0.f, 0.f, 0.f};

vec random_vec()
{
    struct local
    {
        static float random_component() { return Random.randFs(1.f); }
    };

    return normalize(cr_fvector3(local::random_component(), local::random_component(), local::random_component()));
}

ICF float min(float a, float b) { return a < b ? a : b; }
} // namespace detail

//----------------------------------------------------------
// base
//----------------------------------------------------------

float base::calc_dist_factor(vec_arg factor, float dist) const
{
    STEER_ASSERT(m_p_params->min_factor_dist >= s_min_factor_dist);
    const float r = detail::min(dist, m_p_params->min_factor_dist);
    const float r2 = r * r;

    return factor.x + factor.y / r + factor.z / r2;
}

//----------------------------------------------------------
// grouping: cohesion + separation
//----------------------------------------------------------

vec grouping::calc_acceleration()
{
    vec steer = detail::zero_vec;
    vec sum_nearest = detail::zero_vec;

    int num_nearest = 0;
    vec cur_nearest;
    for (m_p_params->first_nearest(cur_nearest); !m_p_params->nomore_nearest(); m_p_params->next_nearest(cur_nearest))
    {
        const vec point2pos = m_p_params->pos - cur_nearest;
        const float point2pos_mag = magnitude(point2pos);

        if (point2pos_mag < m_p_params->max_separate_range)
        {
            const vec pos2dest_norm = (point2pos_mag > detail::near_zero) ? (point2pos * (1.f / point2pos_mag)) :
                                                                            normalize((*m_p_params->pf_random_dir)());

            steer = steer + pos2dest_norm * calc_dist_factor(m_p_params->separation_factor, point2pos_mag);
        }

        sum_nearest = sum_nearest + cur_nearest;
        ++num_nearest;
    }

    if (!num_nearest)
    {
        return detail::zero_vec;
    }

    const vec center = sum_nearest * (1.f / num_nearest);
    const vec pos2center = center - m_p_params->pos;
    const float pos2center_mag = magnitude(pos2center);

    // add cohesion force
    if (pos2center_mag > detail::near_zero)
    {
        steer = steer + normalize(pos2center) * calc_dist_factor(m_p_params->cohesion_factor, pos2center_mag);
    }

    return steer;
}

//----------------------------------------------------------
// manager
//----------------------------------------------------------

vec manager::calc_acceleration()
{
    remove_scheduled();

    vec v = detail::zero_vec;
    for (Behaviours::iterator i = m_behaviours.begin(), e = m_behaviours.end(); i != e; ++i)
    {
        base* p_base = (*i);
        base::params* p_params = p_base->get_supplier();
        STEER_ASSERT(p_params != nullptr);

        if (!p_params->update())
        {
            schedule_remove(p_base);
        }

        if (p_params->enabled)
        {
            v = v + p_base->calc_acceleration();
        }
    }

    return v;
}

void manager::add(base* behaviour) { m_behaviours.insert(behaviour); }
void manager::schedule_remove(base* behaviour) { m_schedule_remove.insert(behaviour); }
void manager::clear()
{
    for_each(m_behaviours.begin(), m_behaviours.end(), &deleter);
    m_behaviours.clear();
    m_schedule_remove.clear();
}

void manager::remove_scheduled()
{
    for (Behaviours::iterator i = m_schedule_remove.begin(), e = m_schedule_remove.end(); i != e; ++i)
    {
        Behaviours::iterator it = m_behaviours.find(*i);
        if (it != m_behaviours.end())
        {
            deleter(*it);
            m_behaviours.erase(it);
        }
    }

    m_schedule_remove.clear();
}

void manager::deleter(base* p) { xr_delete(p); }
} // namespace steering_behaviour
