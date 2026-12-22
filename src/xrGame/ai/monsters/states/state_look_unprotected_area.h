#pragma once
#include "ai/monsters/state.h"
#include "state_data.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "ai_space.h"
#include "xrAICore/Navigation/level_graph.h"

template <typename _Object>
class CStateMonsterLookToUnprotectedArea : public CState<_Object>
{
    using inherited = CState<_Object>;

    SStateDataAction data;

    Fvector target_point;

public:
    CStateMonsterLookToUnprotectedArea(_Object* obj);
    ~CStateMonsterLookToUnprotectedArea() override;

    void initialize() override;
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_completion() override;
};

#include "state_look_unprotected_area_inline.h"
