////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_default_behaviour_planner.hpp
//	Created 	: 15.11.2007
//	Author		: Alexander Dudin
//	Description : Default behaviour planner for target selector
////////////////////////////////////////////////////////////////////////////

#include "creature/action_planner_action.h"

class CPropertyStorage;

#ifndef SMART_COVER_DEFAULT_BEHAVIOUR_PLANNER_HPP_INCLUDED
#define SMART_COVER_DEFAULT_BEHAVIOUR_PLANNER_HPP_INCLUDED

#include "Common/Noncopyable.hpp"
#include "creature/smart_cover_detail.h"
#include "creature/action_planner_action.h"

namespace smart_cover
{
class animation_planner;

class default_behaviour_planner final : public CActionPlannerAction<animation_planner>, private Noncopyable
{
private:
    using inherited = CActionPlannerAction<animation_planner>;

private:
    void add_evaluators();
    void add_actions();

public:
    default_behaviour_planner(animation_planner* object, LPCSTR action_name);
    void setup(animation_planner* object, CPropertyStorage* storage) override;
    void initialize() override;
    void update() override;
    void finalize() override;
    IC u32 const& idle_time() const;
    IC void idle_time(u32 const& value);
    IC u32 const& lookout_time() const;
    IC void lookout_time(u32 const& value);
    LPCSTR object_name() const override;

private:
    u32 m_idle_time;
    u32 m_lookout_time;
};

} // namespace smart_cover

#include "creature/smart_cover_default_behaviour_planner_inline.hpp"

#endif // SMART_COVER_DEFAULT_BEHAVIOUR_PLANNER_HPP_INCLUDED
