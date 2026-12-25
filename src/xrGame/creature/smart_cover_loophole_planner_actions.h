////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_loophole_planner_actions.h
//	Created 	: 04.09.2007
//	Author		: Alexander Dudin
//	Description	: Smart cover loophole planner action classes
////////////////////////////////////////////////////////////////////////////

#include "creature/smart_cover_planner_actions.h"
#include "base/stalker_decision_space.h"

#ifndef SMART_COVER_LOOPHOLE_PLANNER_ACTIONS_H_INCLUDED
#define SMART_COVER_LOOPHOLE_PLANNER_ACTIONS_H_INCLUDED

#include "creature/smart_cover_detail.h"
#include "creature/smart_cover_planner_actions.h"
#include "Common/Noncopyable.hpp"
#include "base/xrServer_Space.h"

class CAI_Stalker;
class CPropertyStorage;

namespace StalkerDecisionSpace
{
enum EWorldProperties : u32;
}

namespace smart_cover
{
class animation_planner;

class loophole_action_base : public action_base
{
private:
    using inherited = action_base;

private:
    Fvector nearest_loophole_direction(Fvector const& position) const;
    void process_fire_position(bool const& change_sight);
    void process_fire_object(bool const& change_sight);
    void process_default(bool const& change_sight);
    bool enemy_in_fov() const;
    bool process_enemy(bool const& change_sight);

protected:
    bool setup_sight(bool const& change_sight);

public:
    loophole_action_base(CAI_Stalker* object, LPCSTR action_name);
};

class loophole_action : public loophole_action_base
{
private:
    using inherited = loophole_action_base;

public:
    using Animations = xr_vector<shared_str>;

protected:
    shared_str m_action_id;
    shared_str m_animation;

public:
    loophole_action(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void execute() override;
    void finalize() override;
    void select_animation(shared_str& result) override;
    void on_animation_end() override;
};

class loophole_action_no_sight : public loophole_action
{
private:
    using inherited = loophole_action;

public:
    loophole_action_no_sight(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void finalize() override;
}; // class loophole_action_no_sight

class loophole_lookout final : public loophole_action
{
private:
    using inherited = loophole_action;

public:
    loophole_lookout(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void execute() override;
    void finalize() override;
};

class loophole_fire final : public loophole_action
{
private:
    using inherited = loophole_action;

    bool m_firing;

public:
    loophole_fire(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void execute() override;
    void finalize() override;
    void select_animation(shared_str& result) override;
    void on_animation_end() override;
    void on_mark() override;
    void on_no_mark() override;
};

class loophole_reload final : public loophole_action_no_sight
{
private:
    using inherited = loophole_action_no_sight;

public:
    loophole_reload(CAI_Stalker* object, LPCSTR action_name);
    void select_animation(shared_str& result) override;
};

class transition : public loophole_action_base
{
private:
    using inherited = loophole_action_base;

private:
    shared_str m_action_from;
    shared_str m_action_to;
    StalkerDecisionSpace::EWorldProperties m_state_from;
    StalkerDecisionSpace::EWorldProperties m_state_to;
    animation_planner* m_planner;

protected:
    shared_str m_animation;

public:
    transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from, LPCSTR action_to,
        StalkerDecisionSpace::EWorldProperties state_from, StalkerDecisionSpace::EWorldProperties state_to,
        animation_planner* planner);
    void initialize() override;
    void finalize() override;
    void select_animation(shared_str& result) override;
    void on_animation_end() override;
};

class idle_2_fire_transition : public transition
{
private:
    using inherited = transition;

public:
    idle_2_fire_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from, LPCSTR action_to,
        StalkerDecisionSpace::EWorldProperties state_from, StalkerDecisionSpace::EWorldProperties state_to,
        animation_planner* planner, bool const& use_weapon);
    void initialize() override;
    void finalize() override;
}; // class idle_2_fire_transition

class fire_2_idle_transition : public transition
{
private:
    using inherited = transition;

public:
    fire_2_idle_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from, LPCSTR action_to,
        StalkerDecisionSpace::EWorldProperties state_from, StalkerDecisionSpace::EWorldProperties state_to,
        animation_planner* planner);
    void initialize() override;
    void finalize() override;
}; // class idle_2_fire_transition

class idle_2_lookout_transition : public transition
{
private:
    using inherited = transition;

public:
    idle_2_lookout_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from, LPCSTR action_to,
        StalkerDecisionSpace::EWorldProperties state_from, StalkerDecisionSpace::EWorldProperties state_to,
        animation_planner* planner);
    void initialize() override;
    void finalize() override;
}; // class idle_2_fire_transition

class lookout_2_idle_transition : public transition
{
private:
    using inherited = transition;

public:
    lookout_2_idle_transition(CAI_Stalker* object, LPCSTR action_name, LPCSTR action_from, LPCSTR action_to,
        StalkerDecisionSpace::EWorldProperties state_from, StalkerDecisionSpace::EWorldProperties state_to,
        animation_planner* planner);
    void initialize() override;
    void finalize() override;
}; // class lookout_2_idle_transition

} // namespace smart_cover

#include "creature/smart_cover_loophole_planner_actions_inline.h"

#endif // SMART_COVER_LOOPHOLE_PLANNER_ACTIONS_H_INCLUDED
