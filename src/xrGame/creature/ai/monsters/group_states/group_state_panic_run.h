#pragma once
#include "creature/ai/monsters/dog/dog_state.h"

class CStateGroupPanicRun : public CDogState
{
    using inherited = CDogState;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;

    bool check_completion() override;
};
