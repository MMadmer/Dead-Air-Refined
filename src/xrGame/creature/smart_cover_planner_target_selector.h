////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_planner_target_selector.h
//	Created 	: 18.09.2007
//	Author		: Alexander Dudin
//	Description : Target selector for smart covers animation planner
////////////////////////////////////////////////////////////////////////////

#include "creature/action_planner_action.h"

class CPropertyStorage;

#ifndef SMART_COVER_PLANNER_TARGET_SELECTOR_H_INCLUDED
#define SMART_COVER_PLANNER_TARGET_SELECTOR_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "creature/smart_cover_detail.h"
#include "creature/action_planner_action.h"
#include "xrScriptEngine/script_callback_ex.h"

namespace smart_cover
{
class animation_planner;

class target_selector final : public CActionPlannerAction<animation_planner>, private Noncopyable
{
private:
    using inherited = CActionPlannerAction<animation_planner>;

public:
    using callback_type = CScriptCallbackEx<void>;

private:
    callback_type m_script_callback;

private:
    void add_evaluators();
    void add_actions();

public:
    void setup(animation_planner* object, CPropertyStorage* storage) override;
    void update() override;
    LPCSTR object_name() const override;
    void callback(callback_type const& callback);
    IC callback_type const& callback() const;
};

} // namespace smart_cover

#include "creature/smart_cover_planner_target_selector_inline.h"

#endif // SMART_COVER_PLANNER_TARGET_SELECTOR_H_INCLUDED
