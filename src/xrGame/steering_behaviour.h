////////////////////////////////////////////////////////////////////////////
//	Module 		: steering_behaviour.h
//	Created 	: 25.04.2008
//  Modified 	: 25.04.2008
//	Author		: Lain
//	Description : steering behaviour classes
////////////////////////////////////////////////////////////////////////////

#pragma once
#ifndef STEERING_BEHAVIOUR_INCLUDED
#define STEERING_BEHAVIOUR_INCLUDED

#include "xrCore/xrDebug_macros.h" // only for the todo on the next line
#pragma todo("This file is using std:: containers. Everything else uses xr_* specializations.")

#include <set>
#include "xrCore/_vector3d_ext.h"

//----------------------------------------------------------
// Steering Behaviour Namespace
//----------------------------------------------------------

namespace steering_behaviour
{
//----------------------------------------------------------
// Helper and Types
//----------------------------------------------------------

using vec = Fvector;
using vec_arg = const vec&;

namespace detail
{
vec random_vec();

} // namespace detail

//----------------------------------------------------------
// base
//----------------------------------------------------------

class base
{
public:
    struct params
    {
        bool enabled;
        float min_factor_dist;

        params(float min_factor_dist) : enabled(true), min_factor_dist(min_factor_dist) {}

        virtual bool update() = 0;
        virtual ~params() {}
    };

public:
    base(params* params_) : m_p_params(params_) {}
    virtual vec calc_acceleration() = 0;

    void set_enabled(bool value) { m_p_params->enabled = value; }
    bool is_enabled() const { return m_p_params->enabled; }
    params* get_supplier() { return m_p_params; }
    virtual ~base() { xr_delete(m_p_params); }
protected:
    float calc_dist_factor(vec_arg factor, float dist) const;

    const static int s_min_factor_dist = 1;

private:
    params* m_p_params;
};

//----------------------------------------------------------
// grouping: cohesion + separation
//----------------------------------------------------------

class grouping : public base
{
public:
    struct params : base::params
    {
        vec pos;
        vec cohesion_factor;
        vec separation_factor;
        float max_separate_range;
        vec (*pf_random_dir)();

        params(vec_arg cohesion_factor, vec_arg separation_factor, float max_separate_range,
            float min_factor_dist = base::s_min_factor_dist, vec (*pf_random_dir)() = &detail::random_vec)
            : base::params(min_factor_dist), pf_random_dir(pf_random_dir),
              cohesion_factor(cohesion_factor), separation_factor(separation_factor),
              max_separate_range(max_separate_range)
        {
        }

        // this function should supply nearest object to group with
        virtual void first_nearest(vec& v) = 0; // start supplying nearest
        virtual bool nomore_nearest() = 0;
        virtual void next_nearest(vec& v) = 0; // next nearest, false if finished

        virtual bool update() = 0;
        virtual ~params() {}
    };

public:
    grouping(params* params_) : base(params_), m_p_params(params_) {}
    virtual vec calc_acceleration();

private:
    params* m_p_params;
};

//----------------------------------------------------------
// manager
//----------------------------------------------------------

class manager
{
public:
    vec calc_acceleration();
    void add(base* behaviour);
    void schedule_remove(base* behaviour);
    void clear();

    virtual ~manager() { clear(); }
protected:
    void remove_scheduled();
    static void deleter(base* p);

    using Behaviours = std::set<base*>;

    Behaviours m_behaviours;
    Behaviours m_schedule_remove;
};

} // namespace steering_behaviour

#endif
