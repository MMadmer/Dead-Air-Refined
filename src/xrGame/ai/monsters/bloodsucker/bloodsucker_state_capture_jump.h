#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateCaptureJumpBloodsucker : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;
    using inherited::prev_substate;
    using inherited::current_substate;
    using inherited::get_state_current;
    using inherited::select_state;

public:
    CStateCaptureJumpBloodsucker(_Object* obj);
    ~CStateCaptureJumpBloodsucker() override;

    void execute() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "bloodsucker_state_capture_jump_inline.h"
