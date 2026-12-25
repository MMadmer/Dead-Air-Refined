////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_planner_actions.h
//	Created 	: 04.09.2007
//	Author		: Alexander Dudin
//	Description : Smart cover planner action classes
////////////////////////////////////////////////////////////////////////////

#include "creature/stalker_combat_action_base.h"

#ifndef SMART_COVER_PLANNER_ACTIONS_H_INCLUDED
#define SMART_COVER_PLANNER_ACTIONS_H_INCLUDED

#include "creature/smart_cover_detail.h"
#include "Common/Noncopyable.hpp"
#include "creature/stalker_combat_action_base.h"

class CAI_Stalker;

namespace smart_cover
{
class animation_planner;

////////////////////////////////////////////////////////////////////////////
// action_base
////////////////////////////////////////////////////////////////////////////

class action_base : public CStalkerActionCombatBase, private Noncopyable
{
private:
    using inherited = CStalkerActionCombatBase;

public:
    action_base(CAI_Stalker* object, LPCSTR action_name = "");
    virtual void select_animation(shared_str& result) = 0;
    virtual void on_animation_end() = 0;
    virtual void on_mark();
    virtual void on_no_mark();
    virtual bool is_animated_action();
    void setup_orientation();
};

////////////////////////////////////////////////////////////////////////////
// change_loophole
////////////////////////////////////////////////////////////////////////////

class change_loophole final : public action_base
{
private:
    using inherited = action_base;

public:
    change_loophole(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void execute() override;
    void finalize() override;
    void select_animation(shared_str& result) override;
    void on_animation_end() override;
};

////////////////////////////////////////////////////////////////////////////
// non_animated_change_loophole
////////////////////////////////////////////////////////////////////////////

class non_animated_change_loophole final : public action_base
{
private:
    using inherited = action_base;

public:
    non_animated_change_loophole(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void execute() override;
    void finalize() override;
    bool is_animated_action() override;
    void select_animation(shared_str& result) override;
    void on_animation_end() override;
};

////////////////////////////////////////////////////////////////////////////
// exit
////////////////////////////////////////////////////////////////////////////

class exit final : public action_base
{
private:
    using inherited = action_base;

public:
    exit(CAI_Stalker* object, LPCSTR action_name);
    void initialize() override;
    void execute() override;
    void finalize() override;
    bool is_animated_action() override;
    void select_animation(shared_str& result) override;
    void on_animation_end() override;
};

} // namespace smart_cover

#include "creature/smart_cover_planner_actions_inline.h"

#endif // SMART_COVER_PLANNER_ACTIONS_H_INCLUDED
