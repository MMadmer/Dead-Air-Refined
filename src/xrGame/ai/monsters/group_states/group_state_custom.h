#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateCustomGroup : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateCustomGroup(_Object* obj);
    ~CStateCustomGroup() override;

    void execute() override;
    void setup_substates() override;
    bool check_completion() override { return (this->object->b_state_end); }
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "group_state_custom_inline.h"
