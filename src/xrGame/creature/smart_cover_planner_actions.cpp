////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_planner_actions.cpp
//	Created 	: 04.09.2007
//	Author		: Alexander Dudin
//	Description : Smart cover planner action classes
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_planner_actions.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "creature/stalker_animation_manager.h"
#include "base/stalker_decision_space.h"
#include "base/ai_monster_space.h"
#include "creature/smart_cover_transition.hpp"
#include "creature/smart_cover_transition_animation.hpp"
#include "creature/smart_cover_transition_animation_inline.hpp"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"

namespace smart_cover
{
using namespace MonsterSpace;
using namespace StalkerDecisionSpace;

//////////////////////////////////////////////////////////////////////////
// action_base
//////////////////////////////////////////////////////////////////////////

action_base::action_base(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void action_base::on_mark() {}
void action_base::on_no_mark() {}
bool action_base::is_animated_action() { return (true); }
void action_base::setup_orientation()
{
    object().sight().enable(true);
    object().animation().weigh_bone_turns(poses::LayerWeight::Constant);
}

//////////////////////////////////////////////////////////////////////////
// change_loophole
//////////////////////////////////////////////////////////////////////////

change_loophole::change_loophole(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void change_loophole::initialize()
{
    inherited::initialize();
    object().sight().enable(false);
}

void change_loophole::execute() { inherited::execute(); }
void change_loophole::finalize()
{
    inherited::finalize();
    object().sight().enable(true);
}

void change_loophole::select_animation(shared_str& result)
{
    stalker_movement_manager_smart_cover& movement = object().movement();
    if (movement.exit_transition())
    {
        transitions::action const* const transition = movement.current_transition();
        result = transition ? transition->animation(movement.target_body_state()).animation_id() : shared_str();
        return;
    }

    transitions::animation_action const* const animation = movement.selected_transition_animation();
    result = animation ? animation->animation_id() : shared_str();
}

void change_loophole::on_animation_end()
{
    stalker_movement_manager_smart_cover& movement = object().movement();
    movement.go_next_loophole();
}

//////////////////////////////////////////////////////////////////////////
// non_animated_change_loophole
//////////////////////////////////////////////////////////////////////////

non_animated_change_loophole::non_animated_change_loophole(CAI_Stalker* object, LPCSTR action_name)
    : inherited(object, action_name)
{
}

void non_animated_change_loophole::initialize()
{
    inherited::initialize();

    object().sight().enable(false); // to force adjust_orientation
    setup_orientation();

    object().movement().set_movement_type(eMovementTypeRun);

    object().movement().start_non_animated_loophole_change();
}

void non_animated_change_loophole::execute() { inherited::execute(); }
void non_animated_change_loophole::finalize()
{
    object().movement().stop_non_animated_loophole_change();
    inherited::finalize();
}

bool non_animated_change_loophole::is_animated_action() { return (false); }
void non_animated_change_loophole::select_animation(shared_str& result) {}
void non_animated_change_loophole::on_animation_end() {}
//////////////////////////////////////////////////////////////////////////
// exit
//////////////////////////////////////////////////////////////////////////

exit::exit(CAI_Stalker* object, LPCSTR action_name) : inherited(object, action_name) {}
void exit::initialize()
{
    inherited::initialize();

    if (!object().movement().next_step_animated())
        return;

    object().sight().enable(false);
}

void exit::execute()
{
    inherited::execute();

    if (object().movement().next_step_animated())
        return;

    setup_orientation();
    object().movement().go_next_loophole();
    object().movement().set_movement_type(eMovementTypeRun);
}

void exit::finalize()
{
    inherited::finalize();
}

bool exit::is_animated_action() { return (object().movement().next_step_animated()); }
void exit::select_animation(shared_str& result)
{
    transitions::animation_action const* const animation = object().movement().selected_transition_animation();
    result = animation ? animation->animation_id() : shared_str();
}

void exit::on_animation_end()
{
    setup_orientation();
    object().movement().go_next_loophole();
    object().movement().set_movement_type(eMovementTypeRun);
}
} // namespace smart_cover
