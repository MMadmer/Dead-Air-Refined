#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateMonsterHearDangerousSound : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

public:
    CStateMonsterHearDangerousSound(_Object* obj);
    ~CStateMonsterHearDangerousSound() override {}
    void reselect_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "monster_state_hear_danger_sound_inline.h"
