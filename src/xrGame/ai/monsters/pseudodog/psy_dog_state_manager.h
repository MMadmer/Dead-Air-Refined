#pragma once
#include "pseudodog_state_manager.h"

class CStateManagerPsyDog : public CStateManagerPseudodog
{
    using inherited = CStateManagerPseudodog;

public:
    CStateManagerPsyDog(CAI_PseudoDog* monster);
    void execute() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};
