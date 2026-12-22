#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterHearInterestingSound : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterHearInterestingSound(_Object* obj);
    ~CStateMonsterHearInterestingSound() override {}
    void reselect_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
private:
    Fvector get_target_position();
};

#include "monster_state_hear_int_sound_inline.h"
