#pragma once
#include "creature/ai/monsters/burer/burer_state.h"

class CStateBurerAntiAim : public CBurerState
{
    using inherited = CBurerState;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    bool m_allow_anti_aim{};
};
