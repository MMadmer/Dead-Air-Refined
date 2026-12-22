#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStatePsyDogPsyAttack : public CState<_Object>
{
protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;
    using inherited::select_state;

public:
    CStatePsyDogPsyAttack(_Object* obj);
    ~CStatePsyDogPsyAttack() override {}
    void reselect_state() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "psy_dog_state_psy_attack_inline.h"
